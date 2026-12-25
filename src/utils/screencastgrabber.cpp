// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// The ScreenCast capture itself: portal session, stream-to-monitor matching and
// frame conversion. D-Bus details are in screencastportal.cpp, PipeWire details
// in screencastpipewire.cpp.

#include "screencastgrabber.h"

#include <QRegularExpression>
#include <QtGlobal>
#include <cstring>

#ifdef FLAMESHOT_HAVE_PIPEWIRE
#include "screencastpipewire.h"
#include "screencastportal.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QDBusVariant>
#include <QVariantMap>
#include <fcntl.h>
#endif

ScreenCastGrabber::ScreenCastGrabber(QObject* parent)
  : QObject(parent)
{}

// ---------------------------------------------------------------------------
// Pure helpers
// ---------------------------------------------------------------------------

QList<int> ScreenCastGrabber::matchStreamsToScreens(
  const QList<ScreenCastStream>& streams,
  const QList<QRect>& screenGeometries,
  int tolerance)
{
    QList<int> result;
    for (const QRect& geo : screenGeometries) {
        QList<int> close;
        QList<int> exact;
        for (int i = 0; i < streams.size(); ++i) {
            const ScreenCastStream& s = streams.at(i);
            if (qAbs(s.position.x() - geo.x()) > tolerance ||
                qAbs(s.position.y() - geo.y()) > tolerance ||
                qAbs(s.size.width() - geo.width()) > tolerance ||
                qAbs(s.size.height() - geo.height()) > tolerance) {
                continue;
            }
            close.append(i);
            if (s.position == geo.topLeft() && s.size == geo.size()) {
                exact.append(i);
            }
        }
        if (exact.size() == 1) {
            result.append(exact.first());
        } else if (exact.isEmpty() && close.size() == 1) {
            result.append(close.first());
        } else {
            result.append(-1);
        }
    }
    // A stream must belong to exactly one screen
    for (int i = 0; i < result.size(); ++i) {
        for (int j = i + 1; j < result.size(); ++j) {
            if (result.at(i) >= 0 && result.at(i) == result.at(j)) {
                const int dup = result.at(i);
                for (int& r : result) {
                    if (r == dup) {
                        r = -1;
                    }
                }
            }
        }
    }
    return result;
}

bool ScreenCastGrabber::parsePointer(const QString& text, QPoint& out)
{
    static const QRegularExpression re(
      QStringLiteral("^\\s*(-?\\d+)[^\\d-]+(-?\\d+)"));
    const QRegularExpressionMatch m = re.match(text);
    if (!m.hasMatch()) {
        return false;
    }
    out = QPoint(m.captured(1).toInt(), m.captured(2).toInt());
    return true;
}

int ScreenCastGrabber::monitorAt(const QList<QRect>& screenGeometries,
                                 const QPoint& p)
{
    for (int i = 0; i < screenGeometries.size(); ++i) {
        if (screenGeometries.at(i).contains(p)) {
            return i;
        }
    }
    return -1;
}

QImage ScreenCastGrabber::imageFromBuffer(ScreenCastPixelFormat format,
                                          const QSize& size,
                                          int stride,
                                          const uchar* data,
                                          qint64 dataSize)
{
    if (!data || size.width() <= 0 || size.height() <= 0 ||
        size.width() > 32768 || size.height() > 32768) {
        return QImage();
    }
    const qint64 rowBytes = qint64(size.width()) * 4;
    if (stride < rowBytes) {
        return QImage();
    }
    if (dataSize < qint64(stride) * (size.height() - 1) + rowBytes) {
        return QImage();
    }

    QImage::Format qtFormat = QImage::Format_Invalid;
    switch (format) {
        case ScreenCastPixelFormat::BGRx:
            qtFormat = QImage::Format_RGB32;
            break;
        case ScreenCastPixelFormat::BGRA:
            qtFormat = QImage::Format_ARGB32_Premultiplied;
            break;
        case ScreenCastPixelFormat::RGBx:
            qtFormat = QImage::Format_RGBX8888;
            break;
        case ScreenCastPixelFormat::RGBA:
            qtFormat = QImage::Format_RGBA8888_Premultiplied;
            break;
    }
    QImage image(size, qtFormat);
    if (image.isNull()) {
        return QImage();
    }
    for (int y = 0; y < size.height(); ++y) {
        std::memcpy(image.scanLine(y), data + qint64(y) * stride, rowBytes);
    }
    if (format == ScreenCastPixelFormat::RGBx) {
        // Qt reads the unused byte of RGBX8888 as alpha in some code paths
        return image.convertToFormat(QImage::Format_RGB32);
    }
    return image;
}

#ifndef FLAMESHOT_HAVE_PIPEWIRE

ScreenCastGrabber::Result ScreenCastGrabber::grab(const QList<QRect>&,
                                                  const QList<int>&,
                                                  const Options&)
{
    Result r;
    r.error =
      tr("Flameshot was built without ScreenCast (libpipewire) support");
    return r;
}

#else // FLAMESHOT_HAVE_PIPEWIRE

using namespace ScreenCastPortal;

ScreenCastGrabber::Result ScreenCastGrabber::grab(
  const QList<QRect>& screenGeometries,
  const QList<int>& wanted,
  const Options& options)
{
    Result r;
    if (wanted.isEmpty()) {
        r.error = tr("No screen requested");
        return r;
    }
    for (int idx : wanted) {
        if (idx < 0 || idx >= screenGeometries.size()) {
            r.error = tr("Screen index %1 out of range").arg(idx);
            return r;
        }
    }
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        r.error = tr("No D-Bus session bus");
        return r;
    }

    // 0. Is there a ScreenCast portal that can remember permissions?
    {
        QDBusMessage get = QDBusMessage::createMethodCall(
          kService,
          kPath,
          QStringLiteral("org.freedesktop.DBus.Properties"),
          QStringLiteral("Get"));
        get.setArguments({ kScreenCast, QStringLiteral("version") });
        const QDBusMessage reply =
          bus.call(get, QDBus::Block, options.portalTimeoutMs);
        if (reply.type() == QDBusMessage::ErrorMessage ||
            reply.arguments().isEmpty()) {
            r.error =
              tr("ScreenCast portal unavailable: %1").arg(reply.errorMessage());
            return r;
        }
        const uint version =
          reply.arguments().first().value<QDBusVariant>().variant().toUInt();
        if (version < 4) {
            r.error = tr("ScreenCast portal version %1 cannot restore "
                         "permissions (need 4)")
                        .arg(version);
            return r;
        }
    }

    SessionGuard session;

    // 1. CreateSession
    {
        const PortalResponse resp = callRequest(
          QStringLiteral("CreateSession"),
          {},
          { { QStringLiteral("session_handle_token"), newToken() } },
          options.portalTimeoutMs);
        if (!resp.ok()) {
            r.error = resp.error;
            return r;
        }
        const QVariant h = resp.results.value(QStringLiteral("session_handle"));
        session.handle = h.metaType() == QMetaType::fromType<QDBusObjectPath>()
                           ? h.value<QDBusObjectPath>().path()
                           : h.toString();
        if (session.handle.isEmpty()) {
            r.error = tr("CreateSession returned no session handle");
            return r;
        }
    }
    const QVariant sessionArg =
      QVariant::fromValue(QDBusObjectPath(session.handle));

    // 2. SelectSources: monitors, all of them (one permission dialog, once)
    {
        QVariantMap opts{
            { QStringLiteral("types"), QVariant::fromValue<uint>(1) },
            { QStringLiteral("multiple"), true },
            { QStringLiteral("cursor_mode"),
              QVariant::fromValue<uint>(options.embedCursor ? 2 : 1) },
            { QStringLiteral("persist_mode"), QVariant::fromValue<uint>(2) },
        };
        if (!options.restoreToken.isEmpty()) {
            opts.insert(QStringLiteral("restore_token"), options.restoreToken);
        }
        const PortalResponse resp = callRequest(QStringLiteral("SelectSources"),
                                                { sessionArg },
                                                opts,
                                                options.portalTimeoutMs);
        if (!resp.ok()) {
            r.error = resp.error;
            return r;
        }
    }

    // 3. Start (shows the permission dialog when there is no valid token)
    QList<ScreenCastStream> streams;
    {
        const int timeout = options.restoreToken.isEmpty()
                              ? options.interactiveTimeoutMs
                              : options.portalTimeoutMs;
        const PortalResponse resp =
          callRequest(QStringLiteral("Start"),
                      { sessionArg, options.parentWindow },
                      {},
                      timeout);
        // The token is single use: keep the new one even if we fail later.
        r.restoreToken =
          resp.results.value(QStringLiteral("restore_token")).toString();
        if (!resp.ok()) {
            r.error = resp.error;
            return r;
        }
        streams = parseStreams(resp.results.value(QStringLiteral("streams")));
        if (streams.isEmpty()) {
            r.error = tr("Start returned no monitor streams");
            return r;
        }
    }

    // 4. Which stream is which screen
    const QList<int> match = matchStreamsToScreens(streams, screenGeometries);
    PwCapture capture;
    for (int idx : wanted) {
        if (match.at(idx) < 0) {
            r.error = tr("No ScreenCast stream matches screen %1 (%2x%3+%4+%5)."
                         " The remembered permission may not include every "
                         "monitor; it will be asked again next time.")
                        .arg(idx)
                        .arg(screenGeometries.at(idx).width())
                        .arg(screenGeometries.at(idx).height())
                        .arg(screenGeometries.at(idx).x())
                        .arg(screenGeometries.at(idx).y());
            r.restoreToken = QString();
            r.forgetToken = true;
            return r;
        }
        capture.addStream(idx, streams.at(match.at(idx)).nodeId);
    }

    // 5. PipeWire remote
    int pwFd = -1;
    {
        QDBusMessage open = QDBusMessage::createMethodCall(
          kService, kPath, kScreenCast, QStringLiteral("OpenPipeWireRemote"));
        open.setArguments({ sessionArg, QVariantMap() });
        const QDBusMessage reply =
          bus.call(open, QDBus::Block, options.portalTimeoutMs);
        if (reply.type() == QDBusMessage::ErrorMessage ||
            reply.arguments().isEmpty()) {
            r.error =
              tr("OpenPipeWireRemote failed: %1").arg(reply.errorMessage());
            return r;
        }
        const auto fd =
          reply.arguments().first().value<QDBusUnixFileDescriptor>();
        if (!fd.isValid()) {
            r.error = tr("OpenPipeWireRemote returned no file descriptor");
            return r;
        }
        pwFd = fcntl(fd.fileDescriptor(), F_DUPFD_CLOEXEC, 3);
        if (pwFd < 0) {
            r.error = tr("Could not duplicate the PipeWire file descriptor");
            return r;
        }
    }

    // 6. First frame of each wanted stream
    const QString runError = capture.run(pwFd, options.frameTimeoutMs);
    session.close(); // frames are in memory; end sharing right away
    if (!runError.isEmpty()) {
        r.error = runError;
        return r;
    }
    for (const auto& slot : capture.streamSlots()) {
        if (!slot->error.isEmpty() || slot->image.isNull()) {
            r.error =
              slot->error.isEmpty() ? tr("No frame received") : slot->error;
            r.images.clear();
            return r;
        }
        QImage img = slot->image;
        const int logicalW = screenGeometries.at(slot->screenIndex).width();
        img.setDevicePixelRatio(qreal(img.width()) / qreal(logicalW));
        r.images.insert(slot->screenIndex, img);
    }
    return r;
}

#endif // FLAMESHOT_HAVE_PIPEWIRE
