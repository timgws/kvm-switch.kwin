#include "settings.h"
#include "connection.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSettings>

namespace {
const QUrl defaultUrl(QStringLiteral("ws://127.0.0.1:8787/ws"));

bool validAddress(const QUrl &url)
{
    return url.isValid() && (url.scheme() == "ws" || url.scheme() == "wss")
        && !url.host().isEmpty() && !url.authority().contains('@')
        && !url.hasFragment() && !url.hasQuery();
}

int port(const QUrl &url)
{
    return url.port(url.scheme() == "wss" ? 443 : 80);
}
}

bool Settings::sameOrigin(const QUrl &a, const QUrl &b)
{
    return validAddress(a) && validAddress(b) && a.scheme() == b.scheme()
        && a.host() == b.host() && port(a) == port(b);
}

QString Settings::serverAddress(const QUrl &url)
{
    return validAddress(url) ? url.toDisplayString(QUrl::RemovePath) : QString();
}

ClientSettings Settings::load()
{
    QSettings store("Fence", "Fence");
    ClientSettings s;
    s.urlFromEnvironment = qEnvironmentVariableIsSet("FENCE_URL");
    s.deviceFromEnvironment = qEnvironmentVariableIsSet("FENCE_DEVICE");
    s.tokenFromEnvironment = qEnvironmentVariableIsSet("FENCE_AUTH_TOKEN");
    s.url = QUrl(s.urlFromEnvironment ? qEnvironmentVariable("FENCE_URL")
                                     : store.value("url", defaultUrl.toString()).toString(), QUrl::StrictMode);
    s.device = s.deviceFromEnvironment ? qEnvironmentVariable("FENCE_DEVICE")
                                       : store.value("device", "home-computer").toString();
    s.autoReconnect = store.value("autoReconnect", true).toBool();
    // A saved URL alone cannot authorize sending the launch token to a new host.
    if (validAddress(s.url) && (s.urlFromEnvironment || sameOrigin(s.url, defaultUrl)))
        s.token = qgetenv("FENCE_AUTH_TOKEN");
    return s;
}

void Settings::save(const ClientSettings &s)
{
    if (!error(s).isEmpty())
        return;
    QSettings store("Fence", "Fence");
    store.setValue("url", s.url.toString(QUrl::FullyEncoded));
    store.setValue("device", s.device.trimmed());
    store.setValue("autoReconnect", s.autoReconnect);
}

void Settings::saveAutoReconnect(bool enabled)
{
    QSettings("Fence", "Fence").setValue("autoReconnect", enabled);
}

QString Settings::error(const ClientSettings &s)
{
    if (!validAddress(s.url))
        return QObject::tr("Enter a ws:// or wss:// address without credentials, query or fragment.");
    if (s.device.trimmed().isEmpty() || s.device.contains('\r') || s.device.contains('\n'))
        return QObject::tr("Enter a computer name on one line.");
    if (s.token.trimmed().isEmpty() || s.token.contains('\r') || s.token.contains('\n'))
        return QObject::tr("Enter a token on one line.");
    return {};
}

QNetworkRequest Settings::request(const ClientSettings &s)
{
    if (!error(s).isEmpty())
        return QNetworkRequest();
    QNetworkRequest result(s.url);
    result.setRawHeader("Authorization", "Bearer " + s.token);
    return result;
}

SettingsDialog::SettingsDialog(const ClientSettings &current, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Fence settings"));
    auto *form = new QFormLayout(this);
    auto *server = new QLineEdit(validAddress(current.url) ? current.url.toString(QUrl::FullyEncoded) : QString());
    server->setObjectName("server");
    auto *device = new QLineEdit(current.device);
    auto *token = new QLineEdit;
    token->setEchoMode(QLineEdit::Password);
    if (!current.token.isEmpty())
        token->setPlaceholderText(tr("Leave blank to keep current token"));
    auto *automatic = new QCheckBox(tr("Reconnect automatically"));
    automatic->setChecked(current.autoReconnect);
    form->addRow(tr("Server address"), server);
    form->addRow(tr("Computer name"), device);
    form->addRow(QString(), new QLabel(tr("Applies after restart")));
    form->addRow(tr("Token for this session"), token);
    form->addRow(QString(), new QLabel(tr("For this session only")));
    form->addRow(automatic);
    if (current.urlFromEnvironment)
        form->addRow(new QLabel(tr("FENCE_URL overrides the saved address at launch.")));
    if (current.deviceFromEnvironment)
        form->addRow(new QLabel(tr("FENCE_DEVICE overrides the saved name at launch.")));
    if (current.tokenFromEnvironment)
        form->addRow(new QLabel(tr("At launch FENCE_AUTH_TOKEN requires FENCE_URL for a non-default server.")));
    auto *message = new QLabel;
    message->setWordWrap(true);
    form->addRow(message);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [=, this] {
        auto next = current;
        next.url = QUrl(server->text(), QUrl::StrictMode);
        next.device = device->text().trimmed();
        next.autoReconnect = automatic->isChecked();
        if (!token->text().isEmpty())
            next.token = token->text().toUtf8();
        if (const auto problem = Settings::error(next); !problem.isEmpty()) {
            message->setText(problem);
            return;
        }
        if (!Settings::sameOrigin(next.url, current.url) && next.token == current.token) {
            message->setText(tr("Enter a new token for this server."));
            return;
        }
        Q_EMIT applied(next);
        accept();
    });
}

void Settings::edit(ClientSettings &current, Connection &connection)
{
    current.autoReconnect = connection.snapshot().autoReconnect;
    SettingsDialog dialog(current);
    QObject::connect(&dialog, &SettingsDialog::applied, &connection, [&](const ClientSettings &settings) {
        if (connection.applySettings(settings)) {
            save(settings);
            current = settings;
        }
    });
    dialog.exec();
}
