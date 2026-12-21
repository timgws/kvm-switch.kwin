#include "connection.h"
#include "edge.h"

#include <QTest>
#include <QUrl>

class ManualClock final : public ConnectionClock {
public:
    qint64 nowMs() const override { return time; }
    void arm(int delay, std::function<void()> callback) override
    {
        deadline = time + delay;
        wake = std::move(callback);
        ++arms;
    }
    void cancel() override { wake = {}; }
    void advance(int ms)
    {
        const auto end = time + ms;
        while (wake && deadline <= end) {
            time = deadline;
            std::exchange(wake, {})();
        }
        time = end;
    }
    qint64 time = 0, deadline = 0;
    int arms = 0;
    std::function<void()> wake;
};

class ScriptedPeer final : public Peer {
public:
    explicit ScriptedPeer(QStringList &frames) : frames(frames) {}
    void open(const QNetworkRequest &) override {}
    void abort() override { Q_EMIT closed(); }
    QList<QByteArray> pings;
    void ping(const QByteArray &data) override { pings.append(data); }
    bool send(const QString &frame) override
    {
        frames.append(frame);
        return true;
    }
    QStringList &frames;
};

struct Fixture {
    ManualClock clock;
    QStringList frames;
    ScriptedPeer *peer = nullptr;
    int dials = 0, samples = 0;
    Connection connection{QNetworkRequest(QUrl("ws://localhost/ws")), "desk", clock, [this] {
        ++dials;
        return peer = new ScriptedPeer(frames);
    }, [this] { ++samples; return 0; }};
};

class ConnectionTest final : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void oneOwner()
    {
        Fixture f;
        f.connection.connectNow();
        auto *first = f.peer;
        const int before = f.clock.arms;
        Q_EMIT first->failed();
        Q_EMIT first->closed();
        const int retryCountAfterErrorAndClose = f.clock.arms - before;
        QCOMPARE(retryCountAfterErrorAndClose, 1);
        f.clock.advance(1000);
        QCOMPARE(f.dials, 2);
        Q_EMIT f.peer->closed();
        f.connection.disconnectNow();
        QVERIFY(!f.clock.wake);
        f.clock.advance(60000);
        QCOMPARE(f.dials, 2);
    }

    void staleCallbacks()
    {
        Fixture f;
        f.connection.connectNow();
        auto *old = f.peer;
        auto timeout = f.clock.wake;
        f.connection.reconnectNow();
        Q_EMIT f.peer->connected();
        Q_EMIT old->closed();
        Q_EMIT old->connected();
        Q_EMIT old->failed();
        const int arms = f.clock.arms;
        timeout();
        QCOMPARE(f.clock.arms, arms);
        const auto stateAfterOldSocketCloses = f.connection.snapshot().state;
        QCOMPARE(stateAfterOldSocketCloses, QString("Connected"));
        QCOMPARE(f.dials, 2);
    }

    void resetBackoff()
    {
        Fixture f;
        f.connection.connectNow();
        Q_EMIT f.peer->failed();
        f.clock.advance(250);
        Q_EMIT f.peer->failed();
        f.connection.resetBackoff();
        QCOMPARE(f.dials, 2);
        QCOMPARE(f.connection.snapshot().retryAtMs, 750);
        f.clock.advance(500);
        Q_EMIT f.peer->failed();
        QCOMPARE(f.connection.snapshot().retryAtMs, 1000);
    }

    void shortSession()
    {
        Fixture f;
        f.connection.connectNow();
        Q_EMIT f.peer->failed();
        QCOMPARE(f.connection.snapshot().retryAtMs, 250);
        f.clock.advance(249);
        QCOMPARE(f.samples, 1);
        QCOMPARE(f.dials, 1);
        f.clock.advance(1);
        QCOMPARE(f.connection.snapshot().attempts, 1);
        Q_EMIT f.peer->connected();
        Q_EMIT f.peer->closed();
        QCOMPARE(f.connection.snapshot().retryAtMs, 750);
        f.clock.advance(500);
        Q_EMIT f.peer->connected();
        for (int i = 0; i < 5; ++i) {
            f.clock.advance(5000);
            QCOMPARE(f.peer->pings.size(), i + 1);
            Q_EMIT f.peer->pong(f.peer->pings.last());
        }
        f.clock.advance(4999);
        QVERIFY(!f.connection.snapshot().stable);
        QCOMPARE(f.connection.snapshot().attempts, 2);
        f.clock.advance(1);

        QVERIFY(f.connection.snapshot().stable);
        QCOMPARE(f.connection.snapshot().attempts, 0);
        Q_EMIT f.peer->closed();
        f.clock.advance(0);
        QCOMPARE(f.dials, 4);
        QCOMPARE(f.connection.snapshot().attempts, 1);
        Q_EMIT f.peer->failed();
        QCOMPARE(f.connection.snapshot().retryAtMs, f.clock.time + 250);
    }

    void manualOverride()
    {
        Fixture f;
        f.connection.connectNow();
        f.connection.connectNow();
        QCOMPARE(f.dials, 1);
        Q_EMIT f.peer->failed();
        f.clock.advance(250);
        Q_EMIT f.peer->failed();
        const auto oldTimer = f.clock.wake;
        const int before = f.dials;
        f.connection.reconnectNow();
        QCOMPARE(f.connection.snapshot().attempts, 0);
        QCOMPARE(f.connection.snapshot().retryAtMs, -1);
        Q_EMIT f.peer->connected();
        f.connection.setAutoReconnect(false);
        QCOMPARE(f.connection.snapshot().state, QString("Connected"));
        f.clock.advance(500);
        oldTimer();
        const int dialsAfterOldDeadline = f.dials - before;
        QCOMPARE(dialsAfterOldDeadline, 1);
        Q_EMIT f.peer->closed();
        QVERIFY(!f.clock.wake);
        f.connection.setAutoReconnect(true);
        QCOMPARE(f.dials, before + 2);
        Q_EMIT f.peer->failed();
        QCOMPARE(f.connection.snapshot().retryAtMs, f.clock.time + 250);
        f.connection.setAutoReconnect(false);
        QCOMPARE(f.connection.snapshot().retryAtMs, -1);
        QVERIFY(!f.clock.wake);
    }

    void heartbeatDeadline()
    {
        Fixture f;
        f.connection.connectNow();
        Q_EMIT f.peer->connected();
        const auto first = f.connection.snapshot().connectedSinceUtc;
        QVERIFY(first.isValid());
        f.clock.advance(10000);
        const auto heartbeatsAt10000ms = f.peer->pings.size();
        QCOMPARE(heartbeatsAt10000ms, 2);
        QCOMPARE(f.connection.snapshot().missedPongs, 1);
        QCOMPARE(f.connection.snapshot().uptimeMs, 10000);
        Q_EMIT f.peer->pong(f.peer->pings.first());
        f.clock.advance(4999);
        QCOMPARE(f.connection.snapshot().state, QString("Connected"));
        f.clock.advance(1);
        const bool connectedAt15000msWithoutPong = f.connection.snapshot().state == "Connected";
        QVERIFY(!connectedAt15000msWithoutPong);
        QCOMPARE(f.connection.snapshot().lastConnectedUtc, first);
        QVERIFY(!f.connection.snapshot().connectedSinceUtc.isValid());
        QCOMPARE(f.connection.snapshot().reconnects, 0);
        f.clock.advance(250);
        QCOMPARE(f.connection.snapshot().reconnects, 0);
        Q_EMIT f.peer->connected();
        QCOMPARE(f.connection.snapshot().reconnects, 1);
    }

    void latePong()
    {
        Fixture f;
        f.connection.connectNow();
        Q_EMIT f.peer->connected();
        f.clock.advance(5012);
        QCOMPARE(f.peer->pings.size(), 1);
        const auto ping = f.peer->pings.first();
        Q_EMIT f.peer->pong(ping);
        f.clock.advance(5006);
        Q_EMIT f.peer->pong(f.peer->pings.last());
        QCOMPARE(f.connection.snapshot().latencyMs, 18);
        const auto meanOf12And18ms = f.connection.snapshot().meanLatencyMs;
        QCOMPARE(meanOf12And18ms, 15);
        QVERIFY(f.connection.snapshot().lastPongUtc.isValid());
        f.clock.advance(100);
        Q_EMIT f.peer->pong(f.peer->pings.last());
        QCOMPARE(f.connection.snapshot().latencyMs, 18);
        f.clock.advance(9882);
        Q_EMIT f.peer->pong(f.peer->pings.at(1));
        QCOMPARE(f.connection.snapshot().meanLatencyMs, 15);
        f.clock.advance(5018);
        QCOMPARE(f.connection.snapshot().state, QString("Disconnected"));
        auto *old = f.peer;
        f.connection.reconnectNow();
        Q_EMIT f.peer->connected();
        f.clock.advance(5000);
        QCOMPARE(f.peer->pings.size(), 1);
        Q_EMIT old->pong(f.peer->pings.first());
        Q_EMIT f.peer->pong(ping);
        QCOMPARE(f.connection.snapshot().latencyMs, -1);
        QCOMPARE(f.connection.snapshot().meanLatencyMs, -1);
    }

    void delayedAlarm()
    {
        Fixture f;
        f.connection.connectNow();
        // The event loop delivers the socket signal before an overdue timer.
        f.clock.time = 5001;
        Q_EMIT f.peer->connected();
        QCOMPARE(f.connection.snapshot().state, QString("Disconnected"));
        f.connection.reconnectNow();
        Q_EMIT f.peer->connected();
        f.clock.advance(5000);
        QCOMPARE(f.peer->pings.size(), 1);
        f.clock.time += 10001;
        Q_EMIT f.peer->pong(f.peer->pings.first());
        QCOMPARE(f.connection.snapshot().state, QString("Disconnected"));
        QCOMPARE(f.connection.snapshot().missedPongs, 1);

        // An edge can also arrive before the timer, right at the deadline.
        f.connection.reconnectNow();
        Q_EMIT f.peer->connected();
        f.clock.advance(5000);
        f.clock.time += 10000;
        f.connection.activate("left");
        QCOMPARE(f.frames.size(), 0);
        QCOMPARE(f.connection.snapshot().state, QString("Disconnected"));
        QCOMPARE(f.connection.snapshot().missedPongs, 1);
    }

    void resumeOffline()
    {
        Fixture f;
        auto &c = f.connection;
        c.connectNow();
        Q_EMIT f.peer->connected();
        const int before = f.dials;
        c.setSleeping(true);
        QVERIFY(!f.clock.wake);
        QCOMPARE(c.snapshot().reason, Reason::Sleep);
        c.activate("left");
        c.setNetworkAvailable(false);
        c.setSleeping(false);
        QCOMPARE(c.snapshot().reason, Reason::Network);
        f.clock.advance(60000);
        QCOMPARE(f.dials, before);
        c.setNetworkAvailable(true);
        c.setNetworkAvailable(true);
        c.setSleeping(false);
        const int dialsOnDuplicateOnlineAndResume = f.dials - before;
        QCOMPARE(dialsOnDuplicateOnlineAndResume, 1);
        Q_EMIT f.peer->connected();
        QVERIFY(f.frames.isEmpty());
        Q_EMIT f.peer->closed();
        c.setNetworkAvailable(false);
        QVERIFY(!f.clock.wake);
        c.setNetworkAvailable(true);
        QCOMPARE(f.dials, before + 2);
    }

    void disconnectWins()
    {
        Fixture f;
        auto &c = f.connection;
        c.connectNow();
        Q_EMIT f.peer->connected();
        c.setSleeping(true);
        c.setNetworkAvailable(false);
        c.disconnectNow();
        const auto before = f.dials;
        c.setNetworkAvailable(true);
        c.setSleeping(false);
        c.setAutoReconnect(false);
        c.setAutoReconnect(true);
        const int dialsAfterManualDisconnectAndWake = f.dials - before;
        QCOMPARE(dialsAfterManualDisconnectAndWake, 0);
        QCOMPARE(c.snapshot().reason, Reason::Manual);
        c.setNetworkAvailable(false);
        c.connectNow();
        c.disconnectNow();
        c.setNetworkAvailable(true);
        QCOMPARE(f.dials, before);
    }

    void restoreOnce()
    {
        Fixture f;
        auto &c = f.connection;
        c.setAutoReconnect(false);
        c.connectNow();
        Q_EMIT f.peer->connected();
        c.setNetworkAvailable(false);
        c.setSleeping(true);
        c.setNetworkAvailable(true);
        QCOMPARE(f.dials, 1);
        c.setSleeping(false);
        QCOMPARE(f.dials, 2);
        Q_EMIT f.peer->failed();
        c.setSleeping(true);
        c.setSleeping(false);
        f.clock.advance(60000);
        const int retriesAfterFailedOneShot = f.dials - 2;
        QCOMPARE(retriesAfterFailedOneShot, 0);
        c.setNetworkAvailable(false);
        c.connectNow();
        QCOMPARE(f.dials, 2);
        c.setNetworkAvailable(true);
        QCOMPARE(f.dials, 3);
        Q_EMIT f.peer->failed();
        QVERIFY(!f.clock.wake);
        c.setNetworkAvailable(false);
        c.setAutoReconnect(true);
        QCOMPARE(f.dials, 3);
        c.setNetworkAvailable(true);
        QCOMPARE(f.dials, 4);
    }

    void terminalFailure()
    {
        Fixture f;
        f.connection.connectNow();
        Q_EMIT f.peer->failed(Peer::Error::Certificate);
        QCOMPARE(f.connection.snapshot().reason, Reason::Certificate);
        f.connection.setSleeping(true);
        f.connection.setNetworkAvailable(false);
        f.connection.setSleeping(false);
        f.connection.setNetworkAvailable(true);
        QCOMPARE(f.connection.snapshot().reason, Reason::Certificate);
        f.connection.setAutoReconnect(false);
        f.connection.setAutoReconnect(true);
        f.clock.advance(60000);
        const int dialsAfterCertificateFailure = f.dials;
        QCOMPARE(dialsAfterCertificateFailure, 1);
        f.connection.reconnectNow();
        Q_EMIT f.peer->failed(Peer::Error::Authentication);
        QCOMPARE(f.connection.snapshot().reason, Reason::Authentication);
        QVERIFY(!f.clock.wake);
        QVERIFY(!f.connection.snapshot().lastError.isEmpty());
    }

    void genericHandshake()
    {
        Fixture f;
        f.connection.connectNow();
        Q_EMIT f.peer->failed();
        QCOMPARE(f.connection.snapshot().reason, Reason::Transient);
        QVERIFY(!f.connection.snapshot().lastError.isEmpty());
        f.clock.advance(250);
        Q_EMIT f.peer->failed(Peer::Error::Refused);
        QCOMPARE(f.connection.snapshot().reason, Reason::Transient);
        f.clock.advance(500);
        QCOMPARE(f.dials, 3);
        f.clock.advance(4999);
        QCOMPARE(f.connection.snapshot().state, QString("Connecting"));
        f.clock.advance(1);
        QCOMPARE(f.connection.snapshot().state, QString("Disconnected"));
        QCOMPARE(f.connection.snapshot().reason, Reason::Transient);
        QCOMPARE(f.connection.snapshot().retryAtMs, f.clock.time + 1000);
    }

    void pauseAndDrop()
    {
        Fixture f;
        f.connection.connectNow();
        Q_EMIT f.peer->connected();
        f.connection.activate("diagonal");
        f.connection.setPaused(true);
        f.connection.activate("left");
        Q_EMIT f.peer->closed();
        QVERIFY(f.connection.snapshot().paused);
        f.connection.setPaused(false);
        EdgeLatch latch;
        auto move = [&](int x) {
            if (latch.update(x, 10, 100, 100) == Edge::Right)
                f.connection.activate("right");
        };
        move(99);
        f.connection.reconnectNow();
        Q_EMIT f.peer->connected();
        move(99);
        const auto framesAfterResumeAndReconnect = f.frames.size();
        QCOMPARE(framesAfterResumeAndReconnect, 0);
        move(50);
        move(99);
        QCOMPARE(f.frames.size(), 1);
    }
};

QTEST_GUILESS_MAIN(ConnectionTest)
#include "connection_test.moc"
