#pragma once

#include <QNetworkInformation>
#include <QObject>

class Availability final : public QObject {
    Q_OBJECT
public:
    void start();
    static bool canDial(QNetworkInformation::Reachability reachability);

Q_SIGNALS:
    void networkChanged(bool available);
    void sleepingChanged(bool sleeping);

private Q_SLOTS:
    void prepareForSleep(bool sleeping) { Q_EMIT sleepingChanged(sleeping); }
};
