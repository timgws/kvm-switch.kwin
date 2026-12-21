#include "availability.h"

#include <QTest>

class AvailabilityTest final : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void localOnly()
    {
        using Reach = QNetworkInformation::Reachability;
        const bool lanOnlyCanDial = Availability::canDial(Reach::Local);
        QVERIFY(lanOnlyCanDial);
        QVERIFY(Availability::canDial(Reach::Site));
        QVERIFY(Availability::canDial(Reach::Online));
        QVERIFY(Availability::canDial(Reach::Unknown));
        QVERIFY(!Availability::canDial(Reach::Disconnected));
    }
};

QTEST_GUILESS_MAIN(AvailabilityTest)
#include "availability_test.moc"
