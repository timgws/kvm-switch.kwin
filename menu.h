#pragma once

#include "details.h"

#include <QAction>
#include <QMap>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QTimer>

enum class Primary { Pause, Resume, Connect, Reconnect, Cancel, Settings, Details, EnableEffect };

struct MenuModel {
    QString headline, explanation, primaryText, icon, tooltip, secondary;
    Primary primary;
};

MenuModel present(const Snapshot &snapshot, EffectState effect, qint64 nowMs);

class TrayIcon final : public QSystemTrayIcon {
public:
    TrayIcon(ClientSettings &settings, Connection &connection, EffectMonitor &effect);
    void start();
    void showDetails();

private:
    void refresh();
    void runPrimary(Primary action);

    ClientSettings &m_settings;
    Connection &m_connection;
    EffectMonitor &m_effect;
    DetailsDialog m_details;
    QMenu m_menu;
    QAction *m_headline, *m_explanation, *m_secondary;
    QMap<Primary, QAction *> m_primary;
    QAction *m_reconnect, *m_disconnect, *m_automatic, *m_detailsAction, *m_settingsAction;
    QString m_iconName;
    QTimer m_tick;
};
