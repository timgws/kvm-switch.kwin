#pragma once

#include "connection.h"
#include "effectmonitor.h"

#include <QDialog>

class QLabel;
class QLineEdit;

class DetailsDialog final : public QDialog {
public:
    explicit DetailsDialog(const Connection &connection);
    void refresh(const Snapshot &snapshot, EffectState effect);
    void showEffectInstructions();

private:
    const Connection &m_connection;
    QLineEdit *m_device, *m_server;
    QLabel *m_state, *m_effect, *m_pause;
    QLabel *m_latest, *m_mean, *m_missed, *m_pong;
    QLabel *m_uptime, *m_connected, *m_attempts, *m_retry, *m_reconnects, *m_error;
};
