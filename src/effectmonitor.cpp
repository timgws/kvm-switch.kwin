#include "effectmonitor.h"
#include "bus.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

bool EffectMonitor::start()
{
    auto bus = QDBusConnection::sessionBus();
    // Qt tracks the unique sender for this well-known service across restarts.
    if (!bus.connect(FenceBus::kwin, FenceBus::path, FenceBus::edgeInterface,
                     FenceBus::signalName, this, SLOT(edge(QString))))
        return false;

    auto *owners = new QDBusServiceWatcher(FenceBus::kwin, bus,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(owners, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        cancelProbe();
        if (owner.isEmpty()) {
            setState(EffectState::Missing);
            return;
        }
        setState(EffectState::Checking);
        probe();
    });
    connect(&m_poll, &QTimer::timeout, this, &EffectMonitor::probe);
    m_poll.start(15000);
    probe();
    return true;
}

void EffectMonitor::setState(EffectState state)
{
    if (state == m_state)
        return;
    m_state = state;
    Q_EMIT changed(state);
}

void EffectMonitor::cancelProbe()
{
    if (m_pending) {
        delete m_pending;
        m_pending = nullptr;
    }
}

void EffectMonitor::probe()
{
    if (m_pending)
        return;
    auto call = QDBusMessage::createMethodCall(FenceBus::kwin, FenceBus::effectPath,
                                                FenceBus::edgeInterface, QStringLiteral("Ping"));
    call.setAutoStartService(false);
    m_pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 2000), this);
    connect(m_pending, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher) {
        QDBusPendingReply<bool> reply = *watcher;
        watcher->deleteLater();
        m_pending = nullptr;
        if (!reply.isError()) {
            setState(reply.value() ? EffectState::Available : EffectState::Missing);
            return;
        }
        const auto error = reply.error();
        if (error.type() == QDBusError::ServiceUnknown || error.type() == QDBusError::UnknownObject
            || error.name() == QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner"))
            setState(EffectState::Missing);
        else
            setState(EffectState::Unknown);
    });
}

void EffectMonitor::edge(const QString &direction)
{
    if (direction != "left" && direction != "right" && direction != "top" && direction != "bottom")
        return;
    // A real entry is newer evidence than any pending reply or timeout.
    cancelProbe();
    setState(EffectState::Available);
    Q_EMIT activated(direction);
}
