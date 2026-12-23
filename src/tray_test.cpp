// Run only under dbus-run-session. The test owns org.kde.KWin on a private bus.
#include "bus.h"
#include "edge.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDateTime>
#include <QHostAddress>
#include <QNetworkRequest>
#include <QProcess>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QWebSocket>
#include <QWebSocketServer>

class TrayTest : public QObject {
    Q_OBJECT
    QDBusConnection bus = QDBusConnection::sessionBus();
    QScopedPointer<QTemporaryDir> config;
    QScopedPointer<QWebSocketServer> server;
    QScopedPointer<QWebSocket> socket;
    QProcess tray;
    quint16 port = 0;

    bool sendEdge(const QString &direction = QStringLiteral("right"))
    {
        auto edge = QDBusMessage::createTargetedSignal(FenceBus::service, FenceBus::path,
                                                       FenceBus::edgeInterface, FenceBus::signalName);
        edge << direction;
        return bus.send(edge);
    }

    // Record even frames that arrive before the test sees the new socket.
    void observeNextConnection(QObject &receiver, QScopedPointer<QSignalSpy> &frames)
    {
        connect(server.data(), &QWebSocketServer::newConnection, &receiver, [this, &frames] {
            socket.reset(server->nextPendingConnection());
            frames.reset(new QSignalSpy(socket.data(), &QWebSocket::textMessageReceived));
        }, Qt::SingleShotConnection);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(bus.registerService(FenceBus::kwin));
    }

    void init()
    {
        server.reset(new QWebSocketServer(QStringLiteral("Fence test"), QWebSocketServer::NonSecureMode));
        QVERIFY(server->listen(QHostAddress::LocalHost, 0));
        port = server->serverPort();
        config.reset(new QTemporaryDir);
        QVERIFY(config->isValid());
        QSettings(config->filePath("Fence/Fence.conf"), QSettings::IniFormat).setValue("askedAutostart", true);
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("XDG_CONFIG_HOME", config->path());
        env.insert("QT_QPA_PLATFORM", "offscreen");
        env.insert("FENCE_URL", QStringLiteral("ws://127.0.0.1:%1/ws").arg(port));
        env.insert("FENCE_DEVICE", "desk");
        env.insert("FENCE_AUTH_TOKEN", "fixture");
        tray.setProcessEnvironment(env);
        tray.start(qEnvironmentVariable("FENCE_TEST_TRAY"), QStringList{});
        QVERIFY(tray.waitForStarted());
        QTRY_VERIFY(server->hasPendingConnections());
        socket.reset(server->nextPendingConnection());
        QDBusInterface status(FenceBus::service, FenceBus::path, FenceBus::statusInterface, bus);
        QTRY_COMPARE(status.property("State").toString(), QStringLiteral("Connected"));
    }

    void cleanup()
    {
        tray.terminate();
        QVERIFY(tray.waitForFinished());
        socket.reset();
        server.reset();
    }

#ifndef FENCE_DESKTOP_SMOKE
    void legacyStatus()
    {
        QDBusInterface status(FenceBus::service, FenceBus::path, FenceBus::statusInterface, bus);
        QCOMPARE(status.property("Device").toString(), QStringLiteral("desk"));
        QSignalSpy paused(&status, SIGNAL(PausedChanged(bool)));
        QSignalSpy states(&status, SIGNAL(StateChanged(QString)));
        QVERIFY(QDBusReply<void>(status.call("Pause")).isValid());
        QCOMPARE(status.property("Paused").toBool(), true);
        QVERIFY(QDBusReply<void>(status.call("TogglePause")).isValid());
        QTRY_COMPARE(paused.size(), 2);
        QCOMPARE(paused.first().first().toBool(), true);
        QCOMPARE(paused.last().first().toBool(), false);
        QVERIFY(QDBusReply<void>(status.call("Disconnect")).isValid());
        QTRY_COMPARE(states.size(), 1);
        QCOMPARE(states.first().first().toString(), QStringLiteral("Disconnected"));
    }

    void manualRecovery()
    {
        QDBusInterface status(FenceBus::service, FenceBus::path, FenceBus::statusInterface, bus);
        QVERIFY(QDBusReply<void>(status.call("Connect")).isValid());
        QVERIFY(QDBusReply<void>(status.call("ResetBackoff")).isValid());
        QCOMPARE(status.property("State").toString(), QStringLiteral("Connected"));
        QVERIFY(QDBusReply<void>(status.call("SetAutoReconnect", false)).isValid());
        QCOMPARE(status.property("AutoReconnect").toBool(), false);
        QVERIFY(QDBusReply<void>(status.call("Reconnect")).isValid());
        QTRY_VERIFY(server->hasPendingConnections());
        socket.reset(server->nextPendingConnection());
        QTRY_COMPARE(status.property("State").toString(), QStringLiteral("Connected"));
        QVERIFY(QDBusReply<void>(status.call("Disconnect")).isValid());
        QVERIFY(QDBusReply<void>(status.call("SetAutoReconnect", true)).isValid());
        QCOMPARE(status.property("State").toString(), QStringLiteral("Disconnected"));
        QCOMPARE(status.property("NextRetryMs").toInt(), -1);
        QVERIFY(QDBusReply<void>(status.call("Connect")).isValid());
        QTRY_VERIFY(server->hasPendingConnections());
        QTRY_COMPARE(status.property("State").toString(), QStringLiteral("Connected"));
    }

    void noReplay()
    {
        QDBusInterface status(FenceBus::service, FenceBus::path, FenceBus::statusInterface, bus);
        QSignalSpy messages(socket.data(), &QWebSocket::textMessageReceived);
        QVERIFY(QDBusReply<void>(status.call("Pause")).isValid());
        QVERIFY(sendEdge());
        QTRY_COMPARE(status.property("EffectRunning").toBool(), true);
        QVERIFY(QDBusReply<void>(status.call("Resume")).isValid());
        QVERIFY(!messages.wait(150));
        const auto messagesAfterResume = messages.size();
        QCOMPARE(messagesAfterResume, 0);

        // Keep the peer unavailable until the disconnected edge has been processed.
        server->close();
        socket->close(QWebSocketProtocol::CloseCodePolicyViolated, QStringLiteral("Unauthorized"));
        QTRY_COMPARE(status.property("State").toString(), QStringLiteral("Disconnected"));
        QVERIFY(sendEdge());
        QVERIFY(status.property("LastError").isValid());
        QScopedPointer<QSignalSpy> afterReconnect;
        QObject receiver;
        observeNextConnection(receiver, afterReconnect);
        QVERIFY(server->listen(QHostAddress::LocalHost, port));
        QTRY_VERIFY(afterReconnect.data());
        QCOMPARE(socket->request().rawHeader("Authorization"), QByteArray("Bearer fixture"));
        QTRY_COMPARE(status.property("State").toString(), QStringLiteral("Connected"));
        QVERIFY(!afterReconnect->wait(150));
        QCOMPARE(afterReconnect->size(), 0);
        QVERIFY(sendEdge());
        QTRY_COMPARE(afterReconnect->size(), 1);
        QCOMPARE(afterReconnect->first().first().toString(), QStringLiteral(R"({"device":"desk","direction":"right"})"));
    }

    void busParity()
    {
        QDBusInterface status(FenceBus::service, FenceBus::path, FenceBus::statusInterface, bus);
        QDBusInterface inspector(FenceBus::service, FenceBus::path, "org.freedesktop.DBus.Introspectable", bus);
        QDBusReply<QString> reply = inspector.call("Introspect");
        QVERIFY(reply.isValid());
        const auto introspection = reply.value();
        QVERIFY(!introspection.contains("Token"));
        QVERIFY(!introspection.contains("activate"));
        QCOMPARE(status.property("Server").toString(), QStringLiteral("ws://127.0.0.1:%1").arg(port));
        QCOMPARE(status.property("ReconnectAttempts").toInt(), 0);
        QCOMPARE(status.property("LatencyMs").toInt(), -1);
        const auto since = status.property("ConnectedSince").toString();
        QVERIFY(since.endsWith('Z') && QDateTime::fromString(since, Qt::ISODate).isValid());
        QCOMPARE(status.property("LastConnected").toString(), since);
        QSignalSpy lost(&status, SIGNAL(ConnectionLost(QString)));
        QSignalSpy restored(&status, SIGNAL(ConnectionRestored()));
        QSignalSpy scheduled(&status, SIGNAL(ReconnectScheduled(int)));
        QSignalSpy errors(&status, SIGNAL(ErrorOccurred(QString)));
        QSignalSpy latency(&status, SIGNAL(LatencyChanged(int)));
        QVERIFY(sendEdge());
        QTRY_COMPARE(status.property("EffectState").toString(), QStringLiteral("Available"));
        QTRY_VERIFY_WITH_TIMEOUT(!latency.isEmpty(), 8000);
        QCOMPARE(status.property("LatencyMs").toInt(), latency.last().first().toInt());
        server->close();
        socket->close(QWebSocketProtocol::CloseCodeNormal, QStringLiteral("fixture"));
        QTRY_COMPARE(lost.size(), 1);
        QTRY_VERIFY(!scheduled.isEmpty());
        QTRY_VERIFY(!errors.isEmpty());
        QVERIFY(!lost.first().first().toString().contains("fixture"));
        QVERIFY(!errors.first().first().toString().contains("fixture"));
        QVERIFY(!status.property("LastError").toString().contains("fixture"));
        QCOMPARE(status.property("ConnectedSince").toString(), QString());
        QCOMPARE(status.property("LastConnected").toString(), since);
        QVERIFY(server->listen(QHostAddress::LocalHost, port));
        QTRY_COMPARE(restored.size(), 1);
    }

    void edgeToServer()
    {
        QCOMPARE(socket->request().url().path(), QStringLiteral("/ws"));
        QCOMPARE(socket->request().rawHeader("Authorization"), QByteArray("Bearer fixture"));
        QSignalSpy messages(socket.data(), &QWebSocket::textMessageReceived);
        QVERIFY(sendEdge("diagonal"));
        QVERIFY(sendEdge());
        QTRY_COMPARE(messages.size(), 1);
        QCOMPARE(messages.first().first().toString(), QStringLiteral(R"({"device":"desk","direction":"right"})"));
    }
#else
    void desktopSmoke()
    {
        QDBusInterface status(FenceBus::service, FenceBus::path, FenceBus::statusInterface, bus);
        EdgeLatch latch;
        QVERIFY(QDBusReply<void>(status.call("Pause")).isValid());
        QCOMPARE(latch.update(0, 50, 200, 100), Edge::Left);
        QVERIFY(sendEdge("left"));
        QTRY_VERIFY(status.property("EffectRunning").toBool());
        QScopedPointer<QSignalSpy> frames;
        QObject receiver;
        observeNextConnection(receiver, frames);
        QVERIFY(QDBusReply<void>(status.call("Reconnect")).isValid());
        QTRY_VERIFY(frames.data());
        QTRY_COMPARE(status.property("State").toString(), QStringLiteral("Connected"));
        QVERIFY(status.property("Paused").toBool());
        QVERIFY(QDBusReply<void>(status.call("Resume")).isValid());
        QCOMPARE(latch.update(0, 51, 200, 100), Edge::None);
        QVERIFY(!frames->wait(150));
        QCOMPARE(frames->size(), 0);

        QCOMPARE(latch.update(1, 51, 200, 100), Edge::None);
        QCOMPARE(latch.update(0, 52, 200, 100), Edge::Left);
        QVERIFY(sendEdge("left"));
        QCOMPARE(latch.update(0, 53, 200, 100), Edge::None);
        QTRY_VERIFY(!frames->isEmpty());
        QVERIFY(!frames->wait(150));
        const auto framesFromOneFreshEntry = frames->size();
        QCOMPARE(framesFromOneFreshEntry, 1);
        QCOMPARE(frames->first().first().toString(), QStringLiteral(R"({"device":"desk","direction":"left"})"));
    }
#endif
};

QTEST_GUILESS_MAIN(TrayTest)
#include "tray_test.moc"
