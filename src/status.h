#pragma once

#include "connection.h"

class EffectMonitor;

class Status final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.timgws.Fence.Status")
    Q_PROPERTY(QString State READ state NOTIFY StateChanged)
    Q_PROPERTY(QString Device READ device NOTIFY DeviceChanged)
    Q_PROPERTY(bool Paused READ paused NOTIFY PausedChanged)
    Q_PROPERTY(QString Server READ server)
    Q_PROPERTY(QString LastError READ lastError)
    Q_PROPERTY(QString LastConnected READ lastConnected)
    Q_PROPERTY(QString ConnectedSince READ connectedSince)
    Q_PROPERTY(QString EffectState READ effectState)
    Q_PROPERTY(bool AutoReconnect READ autoReconnect)
    Q_PROPERTY(bool EffectRunning READ effectRunning)
    Q_PROPERTY(int ReconnectAttempts READ reconnectAttempts)
    Q_PROPERTY(int NextRetryMs READ nextRetryMs)
    Q_PROPERTY(int LatencyMs READ latencyMs NOTIFY LatencyChanged)

public:
    Status(Connection &connection, EffectMonitor &effect);

    QString state() const { return m_view.state; }
    QString device() const { return m_view.device; }
    bool paused() const { return m_view.paused; }
    QString server() const { return m_view.serverAddress; }
    QString lastError() const { return m_view.lastError; }
    QString lastConnected() const { return m_view.lastConnectedUtc.toString(Qt::ISODate); }
    QString connectedSince() const { return m_view.connectedSinceUtc.toString(Qt::ISODate); }
    QString effectState() const;
    bool autoReconnect() const { return m_view.autoReconnect; }
    bool effectRunning() const;
    int reconnectAttempts() const { return m_view.attempts; }
    int nextRetryMs() const;
    int latencyMs() const { return int(m_view.latencyMs); }

public Q_SLOTS:
    Q_SCRIPTABLE void Connect() { m_connection.connectNow(); }
    Q_SCRIPTABLE void Disconnect() { m_connection.disconnectNow(); }
    Q_SCRIPTABLE void Reconnect() { m_connection.reconnectNow(); }
    Q_SCRIPTABLE void Pause() { m_connection.setPaused(true); }
    Q_SCRIPTABLE void Resume() { m_connection.setPaused(false); }
    Q_SCRIPTABLE void TogglePause() { m_connection.setPaused(!paused()); }
    Q_SCRIPTABLE void ResetBackoff() { m_connection.resetBackoff(); }
    Q_SCRIPTABLE void SetAutoReconnect(bool enabled);

Q_SIGNALS:
    Q_SCRIPTABLE void DeviceChanged(const QString &device);
    Q_SCRIPTABLE void StateChanged(const QString &state);
    Q_SCRIPTABLE void PausedChanged(bool paused);
    Q_SCRIPTABLE void ConnectionLost(const QString &reason);
    Q_SCRIPTABLE void ConnectionRestored();
    Q_SCRIPTABLE void ReconnectScheduled(int delayMs);
    Q_SCRIPTABLE void LatencyChanged(int latencyMs);
    Q_SCRIPTABLE void ErrorOccurred(const QString &message);

private:
    void refresh();
    Connection &m_connection;
    EffectMonitor &m_effect;
    Snapshot m_view;
    bool m_outage = false;
    bool m_configurationReported = false;
};
