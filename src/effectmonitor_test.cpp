// Run under dbus-run-session. Distinct bus connections simulate KWin restarting.
#include "bus.h"
#include "effectmonitor.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QSignalSpy>
#include <QTest>

class Probe final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.timgws.Fence.Edges")
public:
    QList<QDBusMessage> calls;
public Q_SLOTS:
    bool Ping(const QDBusMessage &call)
    {
        call.setDelayedReply(true);
        calls.append(call);
        return false;
    }
};

class EffectMonitorTest final : public QObject {
    Q_OBJECT
    QDBusConnection first = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "first");
    QDBusConnection second = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "second");
    Probe probe;
    bool staleEdgeDelivered = false;

    static bool sendEdge(QDBusConnection &bus, const QString &direction)
    {
        auto message = QDBusMessage::createTargetedSignal(
            FenceBus::service, FenceBus::path, FenceBus::edgeInterface, FenceBus::signalName);
        message << direction;
        return bus.send(message);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(QDBusConnection::sessionBus().registerService(FenceBus::service));
    }

    void init()
    {
        probe.calls.clear();
        QVERIFY(first.registerObject(FenceBus::effectPath, &probe, QDBusConnection::ExportAllSlots));
        QVERIFY(first.registerService(FenceBus::kwin));
    }

    void cleanup()
    {
        first.unregisterService(FenceBus::kwin);
        second.unregisterService(FenceBus::kwin);
        first.unregisterObject(FenceBus::effectPath);
        second.unregisterObject(FenceBus::effectPath);
    }

    void observeStaleEdge(const QString &) { staleEdgeDelivered = true; }

    void ownerReplaced()
    {
        EffectMonitor monitor;
        QVERIFY(monitor.start());
        QTRY_COMPARE(probe.calls.size(), 1);
        QVERIFY(first.unregisterService(FenceBus::kwin));
        QTRY_COMPARE(monitor.state(), EffectState::Missing);
        QVERIFY(second.registerObject(FenceBus::effectPath, &probe, QDBusConnection::ExportAllSlots));
        QVERIFY(second.registerService(FenceBus::kwin));
        QTRY_COMPARE(probe.calls.size(), 2);
        bool availableAfterOldOwnerReply = false;
        connect(&monitor, &EffectMonitor::changed, this, [&](EffectState state) {
            availableAfterOldOwnerReply |= state == EffectState::Available;
        });
        // Observe the old sender by unique name on the same receiving connection.
        // Its edge follows the stale reply, so wait for both before the new reply.
        staleEdgeDelivered = false;
        QVERIFY(QDBusConnection::sessionBus().connect(first.baseService(), FenceBus::path,
            FenceBus::edgeInterface, FenceBus::signalName, this, SLOT(observeStaleEdge(QString))));
        QSignalSpy edges(&monitor, &EffectMonitor::activated);
        QVERIFY(first.send(probe.calls[0].createReply(QVariant(true))));
        QVERIFY(sendEdge(first, "right"));
        QTRY_VERIFY(staleEdgeDelivered);
        QVERIFY(edges.isEmpty());
        QCOMPARE(monitor.state(), EffectState::Checking);
        QVERIFY(second.send(probe.calls[1].createReply(QVariant(false))));
        QTRY_COMPARE(monitor.state(), EffectState::Missing);
        QVERIFY(!availableAfterOldOwnerReply);
    }

    void missingService()
    {
        QVERIFY(first.unregisterService(FenceBus::kwin));
        EffectMonitor monitor;
        QVERIFY(monitor.start());
        QTRY_COMPARE(monitor.state(), EffectState::Missing);
    }

    void missingObject()
    {
        first.unregisterObject(FenceBus::effectPath);
        EffectMonitor monitor;
        QVERIFY(monitor.start());
        QTRY_COMPARE(monitor.state(), EffectState::Missing);
    }

    void olderInterface()
    {
        EffectMonitor monitor;
        QVERIFY(monitor.start());
        QTRY_COMPARE(probe.calls.size(), 1);
        QVERIFY(first.send(probe.calls.first().createErrorReply(
            QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"), QStringLiteral("No Ping"))));
        QTRY_COMPARE(monitor.state(), EffectState::Unknown);
    }

    void unansweredProbe()
    {
        EffectMonitor monitor;
        QVERIFY(monitor.start());
        QTRY_COMPARE(probe.calls.size(), 1);
        QCOMPARE(monitor.state(), EffectState::Checking);
        QTRY_VERIFY(monitor.state() != EffectState::Checking);
        const auto stateOnProbeTimeout = monitor.state();
        QCOMPARE(stateOnProbeTimeout, EffectState::Unknown);
    }

    void edgeDuringCheck()
    {
        EffectMonitor monitor;
        QSignalSpy edges(&monitor, &EffectMonitor::activated);
        QVERIFY(monitor.start());
        QTRY_COMPARE(probe.calls.size(), 1);
        QVERIFY(sendEdge(first, "diagonal"));
        QVERIFY(sendEdge(first, "left"));
        QTRY_COMPARE(edges.size(), 1);
        const auto validEdgesDuringCheck = edges.size();
        QCOMPARE(validEdgesDuringCheck, 1);
        QCOMPARE(edges.first().first().toString(), QStringLiteral("left"));
        QCOMPARE(monitor.state(), EffectState::Available);
        QSignalSpy changes(&monitor, &EffectMonitor::changed);
        QVERIFY(first.send(probe.calls[0].createReply(QVariant(false))));
        QVERIFY(sendEdge(first, "bottom"));
        QTRY_COMPARE(edges.size(), 2);
        QVERIFY(changes.isEmpty());
        QCOMPARE(monitor.state(), EffectState::Available);
        QVERIFY(first.unregisterService(FenceBus::kwin));
        QTRY_COMPARE(monitor.state(), EffectState::Missing);
    }

    void successfulProbe()
    {
        EffectMonitor monitor;
        QSignalSpy edges(&monitor, &EffectMonitor::activated);
        QVERIFY(monitor.start());
        QTRY_COMPARE(probe.calls.size(), 1);
        QVERIFY(first.send(probe.calls.first().createReply(QVariant(true))));
        QTRY_COMPARE(monitor.state(), EffectState::Available);
        QVERIFY(edges.isEmpty());
    }
};

QTEST_GUILESS_MAIN(EffectMonitorTest)
#include "effectmonitor_test.moc"
