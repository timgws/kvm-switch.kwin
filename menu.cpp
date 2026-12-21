#include "menu.h"
#include "settings.h"

#include <QApplication>
#include <QStyle>

MenuModel present(const Snapshot &s, EffectState effect, qint64 nowMs)
{
    const auto tr = [](const char *text) { return QCoreApplication::translate("Menu", text); };
    auto model = [&](QString status, QString explanation, Primary action, QString label, QString icon) {
        const QString headline = tr("Fence · %1").arg(status);
        const QString secondary = s.paused && action != Primary::Resume ? tr("Switching paused") : QString();
        QString tooltip = headline + '\n' + explanation;
        if (!secondary.isEmpty())
            tooltip += '\n' + secondary;
        return MenuModel{headline, explanation, label, icon, tooltip, secondary, action};
    };
    const auto device = s.device.size() > 40 ? s.device.left(39) + "…" : s.device;
    if (s.reason == Reason::Manual)
        return model(tr("Disconnected"), device, Primary::Connect, tr("Connect"), "network-disconnect");
    if (isTerminal(s.reason))
        return model(tr("Check settings"), s.lastError, Primary::Settings, tr("Open settings"), "configure");
    if (s.sleeping || !s.networkAvailable)
        return model(tr("Waiting for network"), tr("Reconnect to the network"), Primary::Details,
                     tr("Details…"), "network-offline");
    if (s.state == "Connecting")
        return model(tr("Connecting…"), device, Primary::Cancel, tr("Cancel"), "network-idle");
    if (s.state != "Connected") {
        const auto remaining = s.retryAtMs - nowMs;
        const bool lost = s.lastConnectedUtc.isValid();
        const auto reason = !s.autoReconnect ? tr("Automatic reconnect is off")
            : remaining > 0 ? tr("Trying again in %1 s").arg((remaining + 999) / 1000)
            : tr("Trying again now");
        return model(lost ? tr("Connection lost") : tr("Cannot reach server"), reason,
                     Primary::Reconnect, tr("Reconnect now"), lost ? "network-error" : "dialog-warning");
    }
    if (s.paused)
        return model(tr("Switching paused"), device, Primary::Resume, tr("Resume switching"), "media-playback-pause");
    switch (effect) {
    case EffectState::Missing:
        return model(tr("Edge detection unavailable"), device, Primary::EnableEffect,
                     tr("Enable Fence effect…"), "input-mouse");
    case EffectState::Unknown:
        return model(tr("Edge detection unverified"), device, Primary::Details, tr("Details…"), "help-about");
    case EffectState::Checking:
        return model(tr("Checking edge detection…"), device, Primary::Details, tr("Details…"), "view-refresh");
    case EffectState::Available:
        return model(tr("Ready"), device, Primary::Pause, tr("Pause switching"), "network-transmit-receive");
    }
    Q_UNREACHABLE();
}

TrayIcon::TrayIcon(ClientSettings &settings, Connection &connection, EffectMonitor &effect)
    : m_settings(settings), m_connection(connection), m_effect(effect), m_details(connection)
{
    m_headline = m_menu.addAction(QString());
    m_explanation = m_menu.addAction(QString());
    m_secondary = m_menu.addAction(QString());
    for (auto *line : {m_headline, m_explanation, m_secondary})
        line->setEnabled(false);
    m_menu.addSeparator();
    // A tray host may deliver a click after the connection has changed.
    for (auto action : {Primary::Pause, Primary::Resume, Primary::Connect, Primary::Reconnect,
                        Primary::Cancel, Primary::Settings, Primary::Details, Primary::EnableEffect}) {
        auto *item = m_menu.addAction(QString(), this, [this, action] { runPrimary(action); });
        item->setVisible(false);
        m_primary.insert(action, item);
    }
    auto *submenu = m_menu.addMenu(tr("Connection"));
    m_reconnect = submenu->addAction(tr("Reconnect"), &connection, &Connection::reconnectNow);
    m_disconnect = submenu->addAction(tr("Disconnect"), &connection, &Connection::disconnectNow);
    m_automatic = submenu->addAction(tr("Reconnect automatically"));
    m_automatic->setCheckable(true);
    connect(m_automatic, &QAction::triggered, this, [this](bool enabled) {
        Settings::saveAutoReconnect(enabled);
        m_connection.setAutoReconnect(enabled);
    });
    m_detailsAction = m_menu.addAction(tr("Details…"), this, &TrayIcon::showDetails);
    m_settingsAction = m_menu.addAction(tr("Settings…"), this, [this] {
        Settings::edit(m_settings, m_connection);
    });
    m_menu.addAction(tr("Quit"), qApp, &QCoreApplication::quit);
    setContextMenu(&m_menu);
    connect(&connection, &Connection::changed, this, &TrayIcon::refresh);
    connect(&effect, &EffectMonitor::changed, this, &TrayIcon::refresh);
    connect(&m_menu, &QMenu::aboutToShow, this, &TrayIcon::refresh);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        if (m_details.isVisible() || m_connection.snapshot().retryAtMs >= 0)
            refresh();
    });
}

void TrayIcon::start()
{
    refresh();
    show();
    m_tick.start(1000);
}

void TrayIcon::refresh()
{
    const auto s = m_connection.snapshot();
    const auto view = present(s, m_effect.state(), m_connection.nowMs());
    m_headline->setText(view.headline);
    m_explanation->setText(QString(view.explanation).replace("&", "&&"));
    m_secondary->setText(view.secondary);
    m_secondary->setVisible(!view.secondary.isEmpty());
    auto *current = m_primary.value(view.primary);
    current->setText(view.primaryText);
    for (auto *item : m_primary)
        item->setVisible(item == current);
    m_detailsAction->setVisible(view.primary != Primary::Details);
    m_settingsAction->setVisible(view.primary != Primary::Settings);
    m_reconnect->setVisible(view.primary != Primary::Reconnect && view.primary != Primary::Connect);
    m_reconnect->setEnabled(s.reason != Reason::Configuration && s.state != "Connecting" && !s.sleeping);
    m_disconnect->setVisible(view.primary != Primary::Connect && view.primary != Primary::Cancel);
    m_automatic->setChecked(s.autoReconnect);
    setToolTip(view.tooltip);
    if (m_iconName != view.icon) {
        m_iconName = view.icon;
        setIcon(QIcon::fromTheme(view.icon, qApp->style()->standardIcon(QStyle::SP_ComputerIcon)));
    }
    if (m_details.isVisible())
        m_details.refresh(s, m_effect.state());
}

void TrayIcon::runPrimary(Primary action)
{
    if (!m_primary.value(action)->isVisible())
        return;
    switch (action) {
    case Primary::Pause: m_connection.setPaused(true); break;
    case Primary::Resume: m_connection.setPaused(false); break;
    case Primary::Connect: m_connection.connectNow(); break;
    case Primary::Reconnect: m_connection.reconnectNow(); break;
    case Primary::Cancel: m_connection.disconnectNow(); break;
    case Primary::Settings: Settings::edit(m_settings, m_connection); break;
    case Primary::Details: showDetails(); break;
    case Primary::EnableEffect: m_details.showEffectInstructions(); break;
    }
}

void TrayIcon::showDetails()
{
    m_details.refresh(m_connection.snapshot(), m_effect.state());
    m_details.showNormal();
    m_details.raise();
    m_details.activateWindow();
}
