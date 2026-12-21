#include "notifications.h"

Notice NotificationPolicy::update(const Snapshot &s, qint64 nowMs)
{
    if (!m_supported)
        return Notice::None;
    if (s.reason == Reason::Manual) {
        m_deadline = -1;
        m_warned = false;
        return Notice::None;
    }
    if (s.sleeping || s.reason == Reason::Sleep) {
        m_deadline = -1;
        return Notice::None;
    }
    if (s.state == "Connected") {
        // A short connection ends continuous loss but cannot close a warned incident.
        m_deadline = -1;
        if (s.stable && m_warned) {
            m_warned = false;
            return Notice::Restored;
        }
        return Notice::None;
    }
    if (m_warned)
        return Notice::None;

    const bool terminal = isTerminal(s.reason);
    if (!terminal) {
        if (m_deadline < 0 && (s.reason == Reason::Transient || s.reason == Reason::Network))
            m_deadline = nowMs + 10000;
        if (m_deadline < 0 || nowMs < m_deadline)
            return Notice::None;
    }
    m_deadline = -1;
    m_warned = true;
    return terminal ? Notice::Settings : Notice::Lost;
}
