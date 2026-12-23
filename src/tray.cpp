#include "availability.h"
#include "autostart.h"
#include "bus.h"
#include "connection.h"
#include "effectmonitor.h"
#include "menu.h"
#include "notifications.h"
#include "settings.h"
#include "status.h"

#include <KGlobalAccel>
#include <QApplication>
#include <QKeySequence>
#include <QDBusConnection>
#include <QDBusError>
#include <QTimer>

class FenceTray final : public QObject {
public:
    explicit FenceTray(const ClientSettings &settings)
        : m_settings(settings), m_connection(settings), m_status(m_connection, m_effect),
          m_icon(m_settings, m_connection, m_effect)
    {
        connect(qApp, &QCoreApplication::aboutToQuit, &m_connection, &Connection::disconnectNow);
    }

    bool start()
    {
        connect(&m_effect, &EffectMonitor::activated, &m_connection, &Connection::activate);
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerService(FenceBus::service)
            || !bus.registerObject(FenceBus::path, &m_status,
                    QDBusConnection::ExportScriptableProperties | QDBusConnection::ExportScriptableSignals
                    | QDBusConnection::ExportScriptableSlots)
            || !m_effect.start()) {
            qCritical() << "Cannot start Fence on session D-Bus:" << bus.lastError().message();
            return false;
        }
        connect(&m_availability, &Availability::networkChanged, &m_connection, &Connection::setNetworkAvailable);
        connect(&m_availability, &Availability::sleepingChanged, &m_connection, &Connection::setSleeping);
        m_availability.start();
        m_icon.start();
        auto *toggle = new QAction(tr("Pause or resume edge switching"), this);
        toggle->setObjectName(QStringLiteral("toggle-edge-switching"));
        toggle->setAutoRepeat(false);
        connect(toggle, &QAction::triggered, &m_status, &Status::TogglePause);
        const QList<QKeySequence> keys{QKeySequence(Qt::META | Qt::SHIFT | Qt::Key_P)};
        KGlobalAccel::self()->setDefaultShortcut(toggle, keys);
        if (!KGlobalAccel::self()->setShortcut(toggle, keys))
            qWarning("Fence could not register its global shortcut. Check Plasma shortcut settings.");
        QTimer::singleShot(0, this, [this] {
            Autostart::askOnce();
            if (!Settings::error(m_settings).isEmpty())
                Settings::edit(m_settings, m_connection);
        });
        m_alarm.setSingleShot(true);
        m_alarm.setTimerType(Qt::PreciseTimer);
        connect(&m_alarm, &QTimer::timeout, this, &FenceTray::notify);
        // Missing credentials already open setup. Avoid a duplicate warning.
        m_connection.connectNow();
        connect(&m_connection, &Connection::changed, this, &FenceTray::notify);
        connect(&m_icon, &QSystemTrayIcon::messageClicked, this, [this] {
            if (isTerminal(m_connection.snapshot().reason))
                Settings::edit(m_settings, m_connection);
            else
                m_icon.showDetails();
        });
        return true;
    }

private:
    void notify()
    {
        const auto now = m_connection.nowMs();
        const auto notice = m_policy.update(m_connection.snapshot(), now);
        if (m_policy.deadlineMs() >= 0)
            m_alarm.start(int(m_policy.deadlineMs() - now));
        else
            m_alarm.stop();

        if (notice == Notice::None)
            return;
        const auto message = notice == Notice::Settings ? tr("Check Fence settings")
            : notice == Notice::Lost ? tr("Fence cannot reach the server") : tr("Fence reconnected");
        m_icon.showMessage(qApp->applicationName(), message,
            notice == Notice::Restored ? QSystemTrayIcon::Information : QSystemTrayIcon::Warning);
    }

    ClientSettings m_settings;
    Connection m_connection;
    Availability m_availability;
    EffectMonitor m_effect;
    Status m_status;
    TrayIcon m_icon;
    NotificationPolicy m_policy{QSystemTrayIcon::supportsMessages()};
    QTimer m_alarm;
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Fence"));
    app.setQuitOnLastWindowClosed(false);

    FenceTray tray(Settings::load());
    return tray.start() ? app.exec() : 1;
}
