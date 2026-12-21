#include "details.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

DetailsDialog::DetailsDialog(const Connection &connection)
    : m_connection(connection)
{
    setWindowTitle(tr("Fence details"));
    auto *form = new QFormLayout(this);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto field = [form](const QString &name) {
        auto *text = new QLineEdit;
        text->setReadOnly(true);
        form->addRow(name, text);
        return text;
    };
    auto reading = [form](const QString &name) {
        auto *text = new QLabel;
        text->setTextFormat(Qt::PlainText);
        text->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        form->addRow(name, text);
        return text;
    };
    m_device = field(tr("Device"));
    m_server = field(tr("Server"));
    m_state = reading(tr("Connection"));
    m_effect = reading(tr("Edge detection"));
    m_pause = reading(tr("Switching paused"));
    m_latest = reading(tr("Latest round trip"));
    m_mean = reading(tr("Mean round trip"));
    m_missed = reading(tr("Missed replies"));
    m_pong = reading(tr("Last pong"));
    m_uptime = reading(tr("Uptime"));
    m_connected = reading(tr("Last connected"));
    m_attempts = reading(tr("Retry attempts"));
    m_retry = reading(tr("Next retry"));
    m_reconnects = reading(tr("Session reconnects"));
    m_error = reading(tr("Last error"));
    m_error->setWordWrap(true);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *help = buttons->addButton(tr("Enable Fence effect…"), QDialogButtonBox::HelpRole);
    connect(help, &QPushButton::clicked, this, &DetailsDialog::showEffectInstructions);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    form->addRow(buttons);
}

void DetailsDialog::showEffectInstructions()
{
    QMessageBox::information(isVisible() ? this : nullptr, tr("Enable Fence effect"),
        tr("In System Settings, search for Desktop Effects. Enable Fence and click Apply. "
           "If Fence is missing, check the effect installation, then sign out and back in."));
}

void DetailsDialog::refresh(const Snapshot &s, EffectState effect)
{
    const auto unavailable = tr("Unavailable");
    auto timestamp = [&](const QDateTime &time) {
        return time.isValid() ? time.toLocalTime().toString(Qt::ISODate) : unavailable;
    };
    auto latency = [&](qint64 ms) { return ms < 0 ? unavailable : tr("%1 ms").arg(ms); };
    // Preserve selection and scroll position while measurements update.
    auto updateField = [&](QLineEdit *field, const QString &value) {
        const auto text = value.isEmpty() ? unavailable : value;
        if (field->text() != text) {
            field->setText(text);
            field->setCursorPosition(0);
        }
    };
    updateField(m_device, s.device);
    updateField(m_server, s.serverAddress);
    m_state->setText(s.state);
    switch (effect) {
    case EffectState::Checking: m_effect->setText(tr("Checking…")); break;
    case EffectState::Available: m_effect->setText(tr("Available")); break;
    case EffectState::Missing: m_effect->setText(unavailable); break;
    case EffectState::Unknown: m_effect->setText(tr("Unverified")); break;
    }
    m_pause->setText(s.paused ? tr("Yes") : tr("No"));
    m_latest->setText(latency(s.latencyMs));
    m_mean->setText(latency(s.meanLatencyMs));
    m_missed->setNum(s.missedPongs);
    m_pong->setText(timestamp(s.lastPongUtc));
    const auto seconds = s.uptimeMs / 1000;
    m_uptime->setText(s.uptimeMs < 0 ? unavailable : tr("%1 h %2 min %3 s")
        .arg(seconds / 3600).arg(seconds / 60 % 60).arg(seconds % 60));
    m_connected->setText(timestamp(s.lastConnectedUtc));
    m_attempts->setNum(s.attempts);
    const auto remaining = s.retryAtMs - m_connection.nowMs();
    m_retry->setText(s.retryAtMs < 0 ? unavailable :
        remaining > 0 ? tr("In %1 s").arg((remaining + 999) / 1000) : tr("Now"));
    m_reconnects->setNum(s.reconnects);
    m_error->setText(s.lastError.isEmpty() ? unavailable : s.lastError);
}
