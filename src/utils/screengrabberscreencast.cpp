// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// The fork's part of ScreenGrabber: deciding when to use the ScreenCast
// backend, which monitor the pointer is on, and keeping the portal's restore
// tokens. Kept out of screengrabber.cpp so that file stays close to upstream.

#include "screengrabber.h"
#include "utils/abstractlogger.h"
#include "utils/confighandler.h"
#include "utils/screencastgrabber.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QMap>
#include <QPixmap>
#include <QProcess>
#include <QRegularExpression>
#include <QScreen>

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
namespace {
// After a ScreenCast failure skip the backend for a while, so a daemon is not
// slowed down by repeated timeouts or permission dialogs.
constexpr qint64 kScreenCastRetryDelayMs = 5 * 60 * 1000;
qint64 s_screenCastRetryAfterMs = 0;

// The portal remembers permissions per launching application (a terminal, a
// GNOME shortcut and another app each get their own entry), so a restore token
// only works for the launcher that created it. Label tokens with the systemd
// scope name of this process (without the pid) to notice a mismatch.
QString launcherLabel()
{
    QFile f(QStringLiteral("/proc/self/cgroup"));
    if (!f.open(QIODevice::ReadOnly)) {
        return QString();
    }
    const QString text = QString::fromUtf8(f.readAll()).trimmed();
    QString unit = text.section(QLatin1Char('/'), -1);
    unit.remove(QRegularExpression(QStringLiteral("\\.scope$")));
    unit.remove(QRegularExpression(QStringLiteral("-\\d+$")));
    return unit;
}

// Restore tokens are only valid while every monitor they cover still exists,
// so keep one per launcher and monitor layout: "launcher|layout|token;...".
QString layoutSignature()
{
    QStringList parts;
    for (QScreen* screen : QGuiApplication::screens()) {
        parts << QStringLiteral("%1:%2x%3")
                   .arg(screen->name())
                   .arg(screen->geometry().width())
                   .arg(screen->geometry().height());
    }
    parts.sort();
    return parts.join(QLatin1Char(','));
}

// Parses the screenCastRestoreToken config value.
QMap<QString, QString> loadTokens(const QString& raw)
{
    QMap<QString, QString> tokens; // "launcher|layout" -> token
    for (const QString& entry :
         raw.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList f = entry.split(QLatin1Char('|'));
        if (f.size() == 3 && !f[2].isEmpty()) {
            tokens.insert(f[0] + QLatin1Char('|') + f[1], f[2]);
        }
    }
    return tokens;
}

// Formats the config value back, keeping at most 8 entries.
QString saveTokens(QMap<QString, QString> tokens)
{
    while (tokens.size() > 8) {
        tokens.erase(tokens.begin());
    }
    QStringList out;
    for (auto it = tokens.cbegin(); it != tokens.cend(); ++it) {
        out << it.key() + QLatin1Char('|') + it.value();
    }
    return out.join(QLatin1Char(';'));
}

// Milliseconds since the first call, for the retry delay.
qint64 monotonicMs()
{
    static QElapsedTimer timer = []() {
        QElapsedTimer t;
        t.start();
        return t;
    }();
    return timer.elapsed();
}
} // namespace
#endif

// Monitor under the pointer according to the user's pointer command, or -1.
// Qt cannot read the pointer on Wayland, hence the external command.
int ScreenGrabber::pointerMonitor()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    ConfigHandler config;
    const QString command = config.screenCastPointerCommand();
    if (!config.useScreenCastCapture() ||
        config.screenCastShowMonitorSelector() || command.isEmpty() ||
        QGuiApplication::screens().size() < 2) {
        return -1;
    }
    QProcess process;
    process.start(QStringLiteral("/bin/sh"), { QStringLiteral("-c"), command });
    QPoint point;
    if (!process.waitForFinished(1500) ||
        !ScreenCastGrabber::parsePointer(
          QString::fromUtf8(process.readAllStandardOutput()), point)) {
        AbstractLogger::warning(AbstractLogger::Stderr |
                                AbstractLogger::LogFile)
          << tr("Pointer command failed or printed no \"x, y\"; showing "
                "the monitor selector");
        return -1;
    }
    QList<QRect> geometries;
    for (QScreen* screen : QGuiApplication::screens()) {
        geometries.append(screen->geometry());
    }
    const int index = ScreenCastGrabber::monitorAt(geometries, point);
    if (index < 0) {
        AbstractLogger::warning(AbstractLogger::Stderr |
                                AbstractLogger::LogFile)
          << tr("Pointer %1,%2 is on no monitor; showing the monitor selector")
               .arg(point.x())
               .arg(point.y());
    }
    return index;
#else
    return -1;
#endif
}

// Try the optional ScreenCast backend. On success m_screenCastShots holds one
// image for every monitor that may be needed; on any failure nothing changes
// and the caller uses the regular Screenshot portal path.
bool ScreenGrabber::tryScreenCast(int preSelectedMonitor)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    m_screenCastShots.clear();
    ConfigHandler config;
    if (!config.useScreenCastCapture() || !m_info.waylandDetected() ||
        config.useX11LegacyScreenshot()) {
        return false;
    }
    if (monotonicMs() < s_screenCastRetryAfterMs) {
        return false;
    }
    // The permission dialog needs a human and blocks the screenshot, so a
    // normal capture never opens it. It is shown when asked for explicitly
    // (FLAMESHOT_SCREENCAST_SETUP=1) or, for shortcut launchers, only when
    // this layout has no saved permission (FLAMESHOT_SCREENCAST_SETUP=auto).
    const QString setupEnv = qEnvironmentVariable("FLAMESHOT_SCREENCAST_SETUP");
    const QString tokenKey =
      launcherLabel() + QLatin1Char('|') + layoutSignature();
    QMap<QString, QString> tokens = loadTokens(config.screenCastRestoreToken());
    QString token = tokens.value(tokenKey);
    const bool setupMode =
      setupEnv == QLatin1String("1") ||
      (setupEnv == QLatin1String("auto") && token.isEmpty());
    if (setupMode) {
        token.clear(); // send none: Start waits for the user (long timeout)
    } else if (token.isEmpty()) {
        AbstractLogger::info(AbstractLogger::Stderr | AbstractLogger::LogFile)
          << tr("ScreenCast capture has no saved permission for this launcher "
                "and monitor layout, using the screenshot portal. Run once: "
                "FLAMESHOT_SCREENCAST_SETUP=1 flameshot gui");
        return false;
    }

    const QList<QScreen*> screens = QGuiApplication::screens();
    QList<QRect> geometries;
    for (QScreen* screen : screens) {
        geometries.append(screen->geometry());
    }
    QList<int> wanted;
    if (preSelectedMonitor >= 0 && preSelectedMonitor < screens.size()) {
        wanted.append(preSelectedMonitor);
    } else if (screens.size() == 1) {
        wanted.append(0);
    } else {
        // The monitor is chosen after the grab (selector), so grab them all
        for (int i = 0; i < screens.size(); ++i) {
            wanted.append(i);
        }
    }

    QElapsedTimer timer;
    timer.start();
    ScreenCastGrabber::Options options;
    options.restoreToken = token;
    options.embedCursor = config.screenCastEmbedCursor();
    ScreenCastGrabber::Result result =
      ScreenCastGrabber().grab(geometries, wanted, options);

    const QMap<QString, QString> before = tokens;
    if (result.forgetToken) {
        tokens.remove(tokenKey);
    } else if (!result.restoreToken.isEmpty()) {
        tokens.insert(tokenKey, result.restoreToken);
    } else if (!result.ok() && !token.isEmpty()) {
        // The portal did not accept the saved token (changed monitors, dialog
        // came up): drop it so the next capture can start a setup.
        tokens.remove(tokenKey);
    }
    if (tokens != before) {
        config.setScreenCastRestoreToken(saveTokens(tokens));
    }
    if (!result.ok()) {
        AbstractLogger::warning(AbstractLogger::Stderr |
                                AbstractLogger::LogFile)
          << tr("ScreenCast capture failed, using the screenshot portal: %1")
               .arg(result.error);
        // A permission that misses a monitor is fixed by the dialog on the
        // next capture, so do not back off in that case.
        if (!result.forgetToken) {
            s_screenCastRetryAfterMs = monotonicMs() + kScreenCastRetryDelayMs;
        }
        return false;
    }

    m_screenCastShots.clear();
    for (auto it = result.images.cbegin(); it != result.images.cend(); ++it) {
        m_screenCastShots.insert(it.key(), QPixmap::fromImage(it.value()));
    }
    AbstractLogger::info(AbstractLogger::Stderr | AbstractLogger::LogFile)
      << QStringLiteral("screencast-capture-ms=%1 screens=%2")
           .arg(timer.elapsed())
           .arg(wanted.size());
    return true;
#else
    Q_UNUSED(preSelectedMonitor)
    return false;
#endif
}
