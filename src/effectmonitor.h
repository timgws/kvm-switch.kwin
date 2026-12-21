#pragma once

#include <QObject>
#include <QTimer>

class QDBusPendingCallWatcher;

enum class EffectState { Checking, Available, Missing, Unknown };

class EffectMonitor final : public QObject {
    Q_OBJECT
public:
    bool start();
    EffectState state() const { return m_state; }

Q_SIGNALS:
    void changed(EffectState state);
    void activated(const QString &direction);

private Q_SLOTS:
    void edge(const QString &direction);

private:
    void setState(EffectState state);
    void probe();
    void cancelProbe();

    EffectState m_state = EffectState::Checking;
    QTimer m_poll;
    QDBusPendingCallWatcher *m_pending = nullptr;
};
