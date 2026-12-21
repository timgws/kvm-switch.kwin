#pragma once

#include "backoff.h"

#include <QDateTime>
#include <QNetworkRequest>
#include <QObject>
#include <functional>
#include <utility>

// One monotonic alarm for the earliest connection deadline.
class ConnectionClock : public QObject {
public:
    using QObject::QObject;
    virtual qint64 nowMs() const = 0;
    virtual void arm(int delayMs, std::function<void()> callback) = 0;
    virtual void cancel() = 0;
};

class Peer : public QObject {
    Q_OBJECT
public:
    enum class Error { Generic, Refused, Timeout, Authentication, Certificate };
    virtual void open(const QNetworkRequest &request) = 0;
    virtual void abort() = 0;
    virtual void ping(const QByteArray &payload) = 0;
    virtual bool send(const QString &frame) = 0;
Q_SIGNALS:
    void connected();
    void closed();
    void failed(Peer::Error error = Peer::Error::Generic);
    void pong(const QByteArray &payload);
};

enum class Reason { None, Transient, Configuration, Authentication, Certificate, Manual, Network, Sleep };

constexpr bool isTerminal(Reason reason)
{
    return reason == Reason::Configuration || reason == Reason::Authentication
        || reason == Reason::Certificate;
}

struct ClientSettings;

struct Snapshot {
    QString state = QStringLiteral("Disconnected");
    bool paused = false;
    bool autoReconnect = true;
    bool networkAvailable = true;
    bool sleeping = false;
    quint64 attemptId = 0;
    QString device;
    QString serverAddress;
    int attempts = 0;
    qint64 retryAtMs = -1;
    bool stable = false;
    Reason reason = Reason::None;
    QString lastError;
    qint64 latencyMs = -1, meanLatencyMs = -1, uptimeMs = -1;
    int missedPongs = 0, reconnects = 0;
    QDateTime lastPongUtc, connectedSinceUtc, lastConnectedUtc;
};

class Connection final : public QObject {
    Q_OBJECT
public:
    explicit Connection(const ClientSettings &settings);
    bool applySettings(const ClientSettings &settings);
    using PeerFactory = std::function<Peer *()>;
    Connection(const QNetworkRequest &request, const QString &device);
    Connection(const QNetworkRequest &request, const QString &device,
               ConnectionClock &clock, PeerFactory factory, std::function<int()> jitter);
    ~Connection() override;

    Snapshot snapshot() const;
    qint64 nowMs() const { return m_clock.nowMs(); }
    void connectNow();
    void reconnectNow();
    void disconnectNow();
    void resetBackoff();
    void setPaused(bool paused);
    void setAutoReconnect(bool enabled);
    void setNetworkAvailable(bool available);
    void setSleeping(bool sleeping);
    void activate(const QString &direction);

Q_SIGNALS:
    void changed();

private:
    bool blocked() const { return m_snapshot.sleeping || !m_snapshot.networkAvailable; }
    void availabilityChanged();
    void dial();
    void resetRetries();
    void checkStability();
    void retire();
    void failed(Peer::Error error = Peer::Error::Generic);
    void schedule();
    void wake();

    QNetworkRequest m_request;
    Snapshot m_snapshot;
    ConnectionClock &m_clock;
    PeerFactory m_factory;
    Peer *m_peer = nullptr;
    quint64 m_generation = 0;
    bool m_wanted = false;
    bool m_restoreOnce = false;
    Backoff m_backoff;
    std::function<int()> m_jitter;
    bool m_receivedPong = false;
    QByteArray m_pendingPing;
    quint64 m_sequence = 0;
    qint64 m_sentAt = -1, m_totalLatency = 0, m_pongCount = 0;
    qint64 m_connectedAt = -1;
    qint64 m_timeout = -1, m_ping = -1;
};
