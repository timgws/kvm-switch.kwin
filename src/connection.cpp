#include "connection.h"
#include "settings.h"

#include <QAuthenticator>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QTimer>
#include <QWebSocket>

namespace {
constexpr int dialMs = 5000;
constexpr int pingMs = 5000;
constexpr int watchdogMs = 15000;

class QtClock final : public ConnectionClock {
public:
    explicit QtClock(QObject *owner) : ConnectionClock(owner)
    {
        m_time.start();
        m_timer.setSingleShot(true);
        m_timer.setTimerType(Qt::PreciseTimer);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            auto callback = std::exchange(m_callback, {});
            if (callback)
                callback();
        });
    }
    qint64 nowMs() const override { return m_time.elapsed(); }
    void arm(int delay, std::function<void()> callback) override
    {
        m_callback = std::move(callback);
        m_timer.start(delay);
    }
    void cancel() override
    {
        m_timer.stop();
        m_callback = {};
    }
private:
    QElapsedTimer m_time;
    QTimer m_timer;
    std::function<void()> m_callback;
};

class SocketPeer final : public Peer {
public:
    SocketPeer()
    {
        connect(&m_socket, &QWebSocket::connected, this, &Peer::connected);
        connect(&m_socket, &QWebSocket::disconnected, this, &Peer::closed);
        connect(&m_socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError error) {
            Q_EMIT failed(error == QAbstractSocket::ConnectionRefusedError
                              ? Error::Refused : Error::Generic);
        });
#if QT_CONFIG(ssl)
        connect(&m_socket, &QWebSocket::sslErrors, this, [this](const QList<QSslError> &errors) {
            if (!errors.isEmpty())
                Q_EMIT failed(Error::Certificate);
        });
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        connect(&m_socket, &QWebSocket::authenticationRequired, this, [this](QAuthenticator *) {
            Q_EMIT failed(Error::Authentication);
        });
#endif
        connect(&m_socket, &QWebSocket::pong, this,
                [this](quint64, const QByteArray &data) { Q_EMIT pong(data); });
    }
    void open(const QNetworkRequest &request) override { m_socket.open(request); }
    void abort() override { m_socket.abort(); }
    void ping(const QByteArray &payload) override { m_socket.ping(payload); }
    bool send(const QString &frame) override
    {
        return m_socket.state() == QAbstractSocket::ConnectedState
            && m_socket.sendTextMessage(frame) > 0;
    }
private:
    QWebSocket m_socket;
};
}

Connection::Connection(const ClientSettings &s)
    : Connection(Settings::request(s), s.device.trimmed())
{
    m_snapshot.autoReconnect = s.autoReconnect;
    m_snapshot.serverAddress = Settings::serverAddress(s.url);
    if (const auto problem = Settings::error(s); !problem.isEmpty()) {
        m_snapshot.reason = Reason::Configuration;
        m_snapshot.lastError = problem;
        if (s.device.trimmed().isEmpty() || s.device.contains('\r') || s.device.contains('\n'))
            m_snapshot.device = QStringLiteral("home-computer");
    }
}

bool Connection::applySettings(const ClientSettings &s)
{
    if (!Settings::error(s).isEmpty())
        return false;
    const auto request = Settings::request(s);
    const bool sameToken = request.rawHeader("Authorization") == m_request.rawHeader("Authorization");
    if (sameToken && !Settings::sameOrigin(request.url(), m_request.url()))
        return false;
    if (sameToken && request.url() == m_request.url()) {
        setAutoReconnect(s.autoReconnect);
        return true;
    }
    // The first valid configuration supplies the name for this session.
    if (m_request.url().isEmpty())
        m_snapshot.device = s.device.trimmed();
    m_request = request;
    m_snapshot.serverAddress = Settings::serverAddress(s.url);
    m_snapshot.autoReconnect = s.autoReconnect;
    m_snapshot.lastError.clear();
    if (m_wanted)
        reconnectNow();
    else
        Q_EMIT changed();
    return true;
}

Connection::Connection(const QNetworkRequest &request, const QString &device)
    : Connection(request, device, *new QtClock(nullptr), [] { return new SocketPeer; },
                 [] { return QRandomGenerator::global()->bounded(-20, 21); })
{
    m_clock.setParent(this);
}

Connection::Connection(const QNetworkRequest &request, const QString &device,
                       ConnectionClock &clock, PeerFactory factory, std::function<int()> jitter)
    : m_request(request), m_clock(clock), m_factory(std::move(factory)),
      m_jitter(std::move(jitter))
{
    m_snapshot.device = device;
    m_snapshot.serverAddress = Settings::serverAddress(request.url());
}

Connection::~Connection()
{
    retire();
}

Snapshot Connection::snapshot() const
{
    auto result = m_snapshot;
    if (m_connectedAt >= 0)
        result.uptimeMs = nowMs() - m_connectedAt;
    return result;
}

void Connection::connectNow()
{
    if (!m_peer && m_snapshot.retryAtMs < 0)
        reconnectNow();
}

void Connection::resetRetries()
{
    m_backoff.reset();
    m_snapshot.attempts = 0;
}

void Connection::resetBackoff()
{
    // Keep an already announced deadline. Only the next delay changes.
    resetRetries();
    Q_EMIT changed();
}

void Connection::reconnectNow()
{
    m_wanted = true;
    resetRetries();
    if (m_request.url().isEmpty()) {
        m_snapshot.reason = Reason::Configuration;
        Q_EMIT changed();
        return;
    }
    if (blocked()) {
        m_restoreOnce = true;
        m_snapshot.reason = m_snapshot.sleeping ? Reason::Sleep : Reason::Network;
        Q_EMIT changed();
        return;
    }
    dial();
}

void Connection::disconnectNow()
{
    m_wanted = false;
    m_restoreOnce = false;
    m_snapshot.reason = Reason::Manual;
    retire();
    m_snapshot.state = QStringLiteral("Disconnected");
    Q_EMIT changed();
}

void Connection::retire()
{
    // abort() may synchronously deliver an error or close.
    ++m_generation;
    m_snapshot.attemptId = 0;
    m_clock.cancel();
    m_timeout = m_ping = m_snapshot.retryAtMs = m_connectedAt = -1;
    m_snapshot.connectedSinceUtc = {};
    m_pendingPing.clear();
    m_snapshot.stable = m_receivedPong = false;
    if (auto *peer = std::exchange(m_peer, nullptr)) {
        peer->abort();
        peer->deleteLater();
    }
}

void Connection::dial()
{
    retire();
    const auto id = m_snapshot.attemptId = m_generation;
    m_peer = m_factory();
    m_peer->setParent(this);
    auto failure = [this, id](Peer::Error error) {
        if (id == m_snapshot.attemptId)
            failed(error);
    };
    connect(m_peer, &Peer::failed, this, failure);
    connect(m_peer, &Peer::closed, this, [failure] { failure(Peer::Error::Generic); });
    connect(m_peer, &Peer::connected, this, [this, id] {
        if (id != m_snapshot.attemptId || m_snapshot.state != "Connecting")
            return;
        if (nowMs() >= m_timeout)
            return failed(Peer::Error::Timeout);
        m_snapshot.state = QStringLiteral("Connected");
        if (m_snapshot.lastConnectedUtc.isValid())
            ++m_snapshot.reconnects;
        m_snapshot.connectedSinceUtc = m_snapshot.lastConnectedUtc = QDateTime::currentDateTimeUtc();
        m_snapshot.lastPongUtc = {};
        m_snapshot.latencyMs = m_snapshot.meanLatencyMs = -1;
        m_snapshot.missedPongs = 0;
        m_totalLatency = m_pongCount = 0;
        m_connectedAt = nowMs();
        m_timeout = m_connectedAt + watchdogMs;
        m_ping = m_connectedAt + pingMs;
        schedule();
        Q_EMIT changed();
    });
    connect(m_peer, &Peer::pong, this, [this, id](const QByteArray &payload) {
        if (id != m_snapshot.attemptId || m_pendingPing.isEmpty() || payload != m_pendingPing)
            return;
        const auto now = nowMs();
        if (now >= m_timeout)
            return failed(Peer::Error::Timeout);
        m_pendingPing.clear();
        m_snapshot.latencyMs = now - m_sentAt;
        m_totalLatency += m_snapshot.latencyMs;
        m_snapshot.meanLatencyMs = m_totalLatency / ++m_pongCount;
        m_snapshot.missedPongs = 0;
        m_snapshot.lastPongUtc = QDateTime::currentDateTimeUtc();
        m_timeout = now + watchdogMs;
        m_receivedPong = true;
        checkStability();
        schedule();
        Q_EMIT changed();
    });
    m_snapshot.reason = Reason::None;
    m_snapshot.state = QStringLiteral("Connecting");
    m_timeout = nowMs() + dialMs;
    schedule();
    Q_EMIT changed();
    if (id == m_snapshot.attemptId)
        m_peer->open(m_request);
}

void Connection::checkStability()
{
    if (!m_snapshot.stable && Backoff::stable(m_clock.nowMs() - m_connectedAt, m_receivedPong)) {
        m_snapshot.stable = true;
        resetRetries();
        Q_EMIT changed();
    }
}

void Connection::failed(Peer::Error error)
{
    const bool dialing = m_snapshot.state == "Connecting";
    m_snapshot.reason = Reason::Transient;
    switch (error) {
    case Peer::Error::Certificate:
        m_snapshot.reason = Reason::Certificate;
        m_snapshot.lastError = tr("Server certificate validation failed.");
        break;
    case Peer::Error::Authentication:
        m_snapshot.reason = Reason::Authentication;
        m_snapshot.lastError = tr("Authentication failed. Check the token.");
        break;
    case Peer::Error::Timeout:
        if (!m_pendingPing.isEmpty())
            ++m_snapshot.missedPongs;
        m_snapshot.lastError = dialing ? tr("Connection timed out.") : tr("Heartbeat timed out.");
        break;
    case Peer::Error::Refused:
        m_snapshot.lastError = tr("Connection refused.");
        break;
    case Peer::Error::Generic:
        m_snapshot.lastError = dialing ? tr("Connection handshake failed.") : tr("Connection lost.");
        break;
    }

    // A close can arrive before the queued stability alarm.
    const bool immediate = Backoff::stable(m_clock.nowMs() - m_connectedAt, m_receivedPong);
    if (immediate && !m_snapshot.stable)
        resetRetries();
    retire();
    m_snapshot.state = QStringLiteral("Disconnected");
    if (m_wanted && m_snapshot.autoReconnect && !isTerminal(m_snapshot.reason)) {
        m_snapshot.retryAtMs = m_clock.nowMs() + (immediate ? 0 : m_backoff.nextMs(m_jitter()));
        schedule();
    }
    Q_EMIT changed();
}

void Connection::schedule()
{
    qint64 next = m_receivedPong && !m_snapshot.stable ? m_connectedAt + Backoff::stableMs : -1;
    for (const auto deadline : {m_timeout, m_ping, m_snapshot.retryAtMs}) {
        if (deadline >= 0 && (next < 0 || deadline < next))
            next = deadline;
    }
    if (next < 0) {
        m_clock.cancel();
        return;
    }
    m_clock.arm(int(qMax<qint64>(0, next - m_clock.nowMs())), [this, id = m_generation] {
        if (id == m_generation)
            wake();
    });
}

void Connection::wake()
{
    const auto now = m_clock.nowMs();
    if (m_snapshot.retryAtMs >= 0 && now >= m_snapshot.retryAtMs) {
        ++m_snapshot.attempts;
        return dial();
    }
    if (m_timeout >= 0 && now >= m_timeout)
        return failed(Peer::Error::Timeout);
    checkStability();
    if (m_ping >= 0 && now >= m_ping) {
        const bool missed = !m_pendingPing.isEmpty();
        if (missed)
            ++m_snapshot.missedPongs;
        m_ping = now + pingMs;
        m_sentAt = now;
        m_pendingPing = QByteArray::number(++m_sequence);
        m_peer->ping(m_pendingPing);
        if (missed)
            Q_EMIT changed();
    }
    schedule();
}

void Connection::setPaused(bool paused)
{
    if (m_snapshot.paused == paused)
        return;
    m_snapshot.paused = paused;
    Q_EMIT changed();
}

void Connection::setAutoReconnect(bool enabled)
{
    if (m_snapshot.autoReconnect == enabled)
        return;
    m_snapshot.autoReconnect = enabled;
    if (!enabled && m_snapshot.retryAtMs >= 0)
        retire();
    if (enabled && m_wanted && !m_peer && !blocked() && !isTerminal(m_snapshot.reason)) {
        ++m_snapshot.attempts;
        return dial();
    }
    Q_EMIT changed();
}

void Connection::setNetworkAvailable(bool available)
{
    if (m_snapshot.networkAvailable == available)
        return;
    m_snapshot.networkAvailable = available;
    availabilityChanged();
}

void Connection::setSleeping(bool sleeping)
{
    if (m_snapshot.sleeping == sleeping)
        return;
    m_snapshot.sleeping = sleeping;
    availabilityChanged();
}

void Connection::availabilityChanged()
{
    if (m_wanted && !isTerminal(m_snapshot.reason)) {
        if (blocked()) {
            // Overlapping sleep and network loss must preserve the first interruption.
            if (m_snapshot.state == "Connected")
                m_restoreOnce = true;
            if (m_peer || m_snapshot.retryAtMs >= 0)
                retire();
            m_snapshot.state = QStringLiteral("Disconnected");
            m_snapshot.reason = m_snapshot.sleeping ? Reason::Sleep : Reason::Network;
        } else if (m_restoreOnce || m_snapshot.autoReconnect) {
            m_restoreOnce = false;
            ++m_snapshot.attempts;
            return dial();
        } else {
            m_snapshot.reason = Reason::Transient;
        }
    }
    Q_EMIT changed();
}

void Connection::activate(const QString &direction)
{
    if (m_snapshot.paused || m_snapshot.state != "Connected")
        return;
    if (direction != "left" && direction != "right" && direction != "top" && direction != "bottom")
        return;
    const QJsonObject swap{{"device", m_snapshot.device}, {"direction", direction}};
    const auto json = QJsonDocument(swap).toJson(QJsonDocument::Compact);
    const auto id = m_snapshot.attemptId;
    if (nowMs() >= m_timeout)
        return failed(Peer::Error::Timeout);
    if (!m_peer->send(QString::fromUtf8(json)) && id == m_snapshot.attemptId)
        failed();
}
