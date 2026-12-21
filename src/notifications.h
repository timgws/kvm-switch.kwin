#pragma once

#include "connection.h"

enum class Notice { None, Lost, Restored, Settings };

class NotificationPolicy {
public:
    explicit NotificationPolicy(bool supported = true) : m_supported(supported) {}
    Notice update(const Snapshot &snapshot, qint64 nowMs);
    qint64 deadlineMs() const { return m_deadline; }

private:
    bool m_supported;
    bool m_warned = false;
    qint64 m_deadline = -1;
};
