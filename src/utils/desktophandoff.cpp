// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

#include "desktophandoff.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

bool DesktopHandoff::copyTextPersistent(const QString& text)
{
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        return false;
    }
    const QString program =
      QStandardPaths::findExecutable(QStringLiteral("wl-copy"));
    if (program.isEmpty()) {
        return false;
    }
    QProcess wlCopy;
    wlCopy.start(program, {});
    if (!wlCopy.waitForStarted(2000)) {
        return false;
    }
    wlCopy.write(text.toUtf8());
    wlCopy.closeWriteChannel();
    // wl-copy forks into the background after reading stdin and the foreground
    // process exits
    if (!wlCopy.waitForFinished(3000)) {
        wlCopy.kill();
        return false;
    }
    return wlCopy.exitStatus() == QProcess::NormalExit &&
           wlCopy.exitCode() == 0;
}

void DesktopHandoff::pause(int ms)
{
    QElapsedTimer elapsed;
    elapsed.start();
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
    // The loop returns at once when the application is already quitting;
    // still give the compositor / notification daemon the time.
    if (elapsed.elapsed() < ms) {
        QThread::msleep(ms - elapsed.elapsed());
    }
}
