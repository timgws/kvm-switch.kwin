#include "notifications.h"
#include <QtTest>

class NotificationsTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void briefLoss()
    {
        NotificationPolicy policy;
        Snapshot s;
        s.state = "Connected";
        s.stable = true;
        QCOMPARE(policy.update(s, 0), Notice::None);
        s.paused = true;
        QCOMPARE(policy.update(s, 1), Notice::None);
        s = {};
        s.reason = Reason::Transient;
        QCOMPARE(policy.update(s, 2), Notice::None);
        s.reason = Reason::None;
        s.state = "Connected";
        QCOMPARE(policy.update(s, 10001), Notice::None);
        QCOMPARE(policy.deadlineMs(), -1);
        s.stable = true;
        QCOMPARE(policy.update(s, 40001), Notice::None);
    }

    void extendedOutage()
    {
        NotificationPolicy policy;
        Snapshot s;
        s.reason = Reason::Network;
        QCOMPARE(policy.update(s, 0), Notice::None);
        QCOMPARE(policy.deadlineMs(), 10000);
        QCOMPARE(policy.update(s, 9999), Notice::None);
        QCOMPARE(policy.update(s, 10000), Notice::Lost);
        QCOMPARE(policy.deadlineMs(), -1);
        QCOMPARE(policy.update(s, 20000), Notice::None);
    }

    void terminalDuringWarnedOutage()
    {
        NotificationPolicy policy;
        Snapshot s;
        s.reason = Reason::Transient;
        QCOMPARE(policy.update(s, 0), Notice::None);
        QCOMPARE(policy.update(s, 10000), Notice::Lost);
        s.reason = Reason::Certificate;
        QCOMPARE(policy.update(s, 11000), Notice::None);
        QCOMPARE(policy.deadlineMs(), -1);
        s.reason = Reason::None;
        s.state = "Connected";
        s.stable = true;
        QCOMPARE(policy.update(s, 42000), Notice::Restored);
        QCOMPARE(policy.update(s, 42001), Notice::None);
    }

    void flapping()
    {
        NotificationPolicy policy;
        Snapshot s;
        int warnings = 0;
        for (int i = 0; i < 20; ++i) {
            s.reason = Reason::Transient;
            s.state = "Disconnected";
            warnings += policy.update(s, i * 1000) == Notice::Lost;
            s.reason = Reason::None;
            s.state = "Connecting";
            warnings += policy.update(s, i * 1000 + 100) == Notice::Lost;
            if (i > 10) {
                s.state = "Connected";
                QCOMPARE(policy.update(s, i * 1000 + 500), Notice::None);
            }
        }
        QCOMPARE(warnings, 1);
        s.stable = Backoff::stable(29999, true);
        QCOMPARE(policy.update(s, 49499), Notice::None);
        s.stable = Backoff::stable(30000, true);
        QCOMPARE(policy.update(s, 49500), Notice::Restored);
        QCOMPARE(policy.update(s, 49501), Notice::None);
    }

    void manualSilence()
    {
        for (auto reason : {Reason::Manual, Reason::Sleep}) {
            NotificationPolicy policy;
            Snapshot s;
            s.reason = Reason::Transient;
            QCOMPARE(policy.update(s, 0), Notice::None);
            s.reason = reason;
            QCOMPARE(policy.update(s, 10000), Notice::None);
            QCOMPARE(policy.deadlineMs(), -1);
            s.reason = Reason::None;
            s.state = "Connected";
            s.stable = true;
            QCOMPARE(policy.update(s, 50000), Notice::None);
        }
    }

    void terminalError()
    {
        NotificationPolicy policy;
        Snapshot s;
        s.reason = Reason::Configuration;
        QCOMPARE(policy.update(s, 0), Notice::Settings);
        s.sleeping = true;
        QCOMPARE(policy.update(s, 200), Notice::None);
        s.sleeping = false;
        s.reason = Reason::Authentication;
        QCOMPARE(policy.update(s, 10000), Notice::None);
        s.reason = Reason::Certificate;
        QCOMPARE(policy.update(s, 20000), Notice::None);
    }

    void noBackend()
    {
        NotificationPolicy policy(false);
        Snapshot s;
        s.reason = Reason::Transient;
        QCOMPARE(policy.update(s, 0), Notice::None);
        QCOMPARE(policy.deadlineMs(), -1);
        QCOMPARE(policy.update(s, 10000), Notice::None);
        s.reason = Reason::Configuration;
        QCOMPARE(policy.update(s, 10001), Notice::None);
    }
};

QTEST_APPLESS_MAIN(NotificationsTest)
#include "notifications_test.moc"
