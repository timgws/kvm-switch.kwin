#include "availability.h"

#include <QDBusConnection>

bool Availability::canDial(QNetworkInformation::Reachability reachability)
{
    return reachability != QNetworkInformation::Reachability::Disconnected;
}

void Availability::start()
{
    // Both services are optional. Without events, normal retries continue.
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"),
                                         QStringLiteral("/org/freedesktop/login1"),
                                         QStringLiteral("org.freedesktop.login1.Manager"),
                                         QStringLiteral("PrepareForSleep"),
                                         this, SLOT(prepareForSleep(bool)));
    QNetworkInformation::loadDefaultBackend();
    if (auto *network = QNetworkInformation::instance()) {
        connect(network, &QNetworkInformation::reachabilityChanged, this,
                [this](QNetworkInformation::Reachability value) { Q_EMIT networkChanged(canDial(value)); });
        Q_EMIT networkChanged(canDial(network->reachability()));
    }
}
