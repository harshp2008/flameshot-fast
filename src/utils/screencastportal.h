// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// Helpers for talking to the org.freedesktop.portal.ScreenCast D-Bus interface,
// used by ScreenCastGrabber::grab().

#pragma once

#include "screencastgrabber.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QList>
#include <QString>
#include <QVariant>
#include <QVariantMap>

namespace ScreenCastPortal {

inline const QString kService =
  QStringLiteral("org.freedesktop.portal.Desktop");
inline const QString kPath = QStringLiteral("/org/freedesktop/portal/desktop");
inline const QString kScreenCast =
  QStringLiteral("org.freedesktop.portal.ScreenCast");

/// A fresh random token for portal request and session handles.
QString newToken();

/// Outcome of one portal request: the results, or why it failed.
struct PortalResponse
{
    QVariantMap results;
    QString error;
    bool ok() const { return error.isEmpty(); }
};

/// Calls a portal method that answers through a Request/Response signal.
/// The Response listener is installed before the call (no race).
PortalResponse callRequest(const QString& method,
                           const QList<QVariant>& args,
                           QVariantMap options,
                           int timeoutMs);

/// Closes the portal session on every path out of grab().
struct SessionGuard
{
    QString handle;
    /// Ends the session now (stops screen sharing).
    void close()
    {
        if (handle.isEmpty()) {
            return;
        }
        QDBusMessage m = QDBusMessage::createMethodCall(
          kService,
          handle,
          QStringLiteral("org.freedesktop.portal.Session"),
          QStringLiteral("Close"));
        QDBusConnection::sessionBus().call(m, QDBus::Block, 500);
        handle.clear();
    }
    ~SessionGuard() { close(); }
};

/// The monitor streams listed in the `streams` value of a Start response.
QList<ScreenCastStream> parseStreams(const QVariant& streamsVariant);

} // namespace ScreenCastPortal
