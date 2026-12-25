// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2017-2019 Alejandro Sirgo Rica & Contributors

// D-Bus side of the ScreenCast backend: request/response round trips and
// decoding of the portal's answers.

#ifdef FLAMESHOT_HAVE_PIPEWIRE

#include "screencastportal.h"
#include "request.h"

#include <QDBusArgument>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QEventLoop>
#include <QTimer>
#include <QUuid>

namespace ScreenCastPortal {

QString newToken()
{
    return QUuid::createUuid().toString(QUuid::Id128);
}

PortalResponse callRequest(const QString& method,
                           const QList<QVariant>& args,
                           QVariantMap options,
                           int timeoutMs)
{
    PortalResponse out;
    const QString token = newToken();
    options.insert(QStringLiteral("handle_token"), token);
    const QString expectedPath =
      QStringLiteral("/org/freedesktop/portal/desktop/request/") +
      QDBusConnection::sessionBus().baseService().remove(':').replace('.',
                                                                      '_') +
      QLatin1Char('/') + token;

    OrgFreedesktopPortalRequestInterface request(
      kService, expectedPath, QDBusConnection::sessionBus());

    QEventLoop loop;
    bool answered = false;
    uint code = 2;
    QVariantMap results;
    QObject::connect(&request,
                     &org::freedesktop::portal::Request::Response,
                     &loop,
                     [&](uint c, const QVariantMap& r) {
                         answered = true;
                         code = c;
                         results = r;
                         loop.quit();
                     });
    bool timedOut = false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        loop.quit();
    });

    QDBusMessage msg =
      QDBusMessage::createMethodCall(kService, kPath, kScreenCast, method);
    QList<QVariant> all = args;
    all.append(options);
    msg.setArguments(all);
    const QDBusMessage reply =
      QDBusConnection::sessionBus().call(msg, QDBus::Block, timeoutMs);
    if (reply.type() == QDBusMessage::ErrorMessage) {
        out.error = QObject::tr("ScreenCast %1 failed: %2")
                      .arg(method, reply.errorMessage());
        return out;
    }
    if (!reply.arguments().isEmpty() &&
        reply.arguments().first().value<QDBusObjectPath>().path() !=
          expectedPath) {
        out.error =
          QObject::tr("ScreenCast %1: unexpected request handle").arg(method);
        return out;
    }

    timer.start(timeoutMs);
    loop.exec();
    timer.stop();

    if (timedOut && !answered) {
        request.Close().waitForFinished();
        out.error = QObject::tr("ScreenCast %1 timed out after %2 ms")
                      .arg(method)
                      .arg(timeoutMs);
    } else if (code == 1) {
        out.error =
          QObject::tr("ScreenCast %1 cancelled by the user").arg(method);
    } else if (code != 0) {
        out.error = QObject::tr("ScreenCast %1 ended with response code %2")
                      .arg(method)
                      .arg(code);
    } else {
        out.results = results;
    }
    return out;
}

namespace {

bool readPair(const QVariant& v, int& a, int& b)
{
    const QDBusArgument arg = v.value<QDBusArgument>();
    if (arg.currentType() != QDBusArgument::StructureType) {
        return false;
    }
    arg.beginStructure();
    arg >> a >> b;
    arg.endStructure();
    return true;
}

} // namespace

QList<ScreenCastStream> parseStreams(const QVariant& streamsVariant)
{
    QList<ScreenCastStream> out;
    const QDBusArgument arg = streamsVariant.value<QDBusArgument>();
    if (arg.currentType() != QDBusArgument::ArrayType) {
        return out;
    }
    arg.beginArray();
    while (!arg.atEnd()) {
        ScreenCastStream stream;
        bool havePos = false;
        bool haveSize = false;
        arg.beginStructure();
        arg >> stream.nodeId;
        arg.beginMap();
        while (!arg.atEnd()) {
            QString key;
            QDBusVariant value;
            arg.beginMapEntry();
            arg >> key >> value;
            arg.endMapEntry();
            int a = 0;
            int b = 0;
            if (key == QLatin1String("position") &&
                readPair(value.variant(), a, b)) {
                stream.position = QPoint(a, b);
                havePos = true;
            } else if (key == QLatin1String("size") &&
                       readPair(value.variant(), a, b)) {
                stream.size = QSize(a, b);
                haveSize = true;
            }
        }
        arg.endMap();
        arg.endStructure();
        if (havePos && haveSize) {
            out.append(stream);
        }
    }
    arg.endArray();
    return out;
}

} // namespace ScreenCastPortal

#endif // FLAMESHOT_HAVE_PIPEWIRE
