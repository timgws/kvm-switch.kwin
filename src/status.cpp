#include "status.h"
#include "effectmonitor.h"
#include "settings.h"

Status::Status(Connection &connection, EffectMonitor &effect)
    : m_connection(connection), m_effect(effect), m_view(connection.snapshot())
{
    connect(&connection, &Connection::changed, this, &Status::refresh);
}

QString Status::effectState() const
{
    switch (m_effect.state()) {
    case EffectState::Available: return QStringLiteral("Available");
    case EffectState::Checking: return QStringLiteral("Checking");
    case EffectState::Missing: return QStringLiteral("Missing");
    case EffectState::Unknown: return QStringLiteral("Unknown");
    }
    Q_UNREACHABLE();
}

bool Status::effectRunning() const
{
    return m_effect.state() == EffectState::Available;
}

int Status::nextRetryMs() const
{
    if (m_view.retryAtMs < 0)
        return -1;
    return int(qMax<qint64>(0, m_view.retryAtMs - m_connection.nowMs()));
}

void Status::SetAutoReconnect(bool enabled)
{
    Settings::saveAutoReconnect(enabled);
    m_connection.setAutoReconnect(enabled);
}

void Status::refresh()
{
    const auto previous = std::exchange(m_view, m_connection.snapshot());
    if (previous.device != device())
        Q_EMIT DeviceChanged(device());
    if (previous.state != state())
        Q_EMIT StateChanged(state());
    if (previous.paused != paused())
        Q_EMIT PausedChanged(paused());
    if (previous.latencyMs != latencyMs())
        Q_EMIT LatencyChanged(latencyMs());

    if (m_view.reason == Reason::Manual)
        m_outage = false;
    if (state() == "Connected" && std::exchange(m_outage, false))
        Q_EMIT ConnectionRestored();

    // A deliberate redial, sleep or network change can also retire a socket.
    // Only a failed attempt carries a new transport error.
    const bool failed = previous.attemptId && (isTerminal(m_view.reason) || m_view.reason == Reason::Transient);
    const bool invalidSettings = m_view.reason == Reason::Configuration && !m_configurationReported;
    m_configurationReported = m_view.reason == Reason::Configuration;
    if (state() == "Disconnected" && (failed || invalidSettings) && !lastError().isEmpty()) {
        if (previous.state == "Connected") {
            m_outage = true;
            Q_EMIT ConnectionLost(lastError());
        }
        Q_EMIT ErrorOccurred(lastError());
    }
    if (m_view.retryAtMs >= 0 && m_view.retryAtMs != previous.retryAtMs)
        Q_EMIT ReconnectScheduled(nextRetryMs());
}
