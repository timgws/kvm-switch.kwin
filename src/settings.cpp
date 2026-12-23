#include "settings.h"
#include "connection.h"
#include "wallet.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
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
    if (!s.tokenFromEnvironment) {
        const auto key = store.value("walletKey").toString();
        if (!key.isEmpty() && key == Wallet::key(s.url, s.device)) {
            s.token = Wallet::read(key);
            if (s.token.isEmpty())
                qWarning("Fence could not retrieve its token from KWallet.");
        }
    }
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
    const bool setup = !Settings::error(current).isEmpty();
    setWindowTitle(setup ? tr("Set up Fence") : tr("Fence settings"));
    auto *layout = new QVBoxLayout(this);
    auto *group = new QGroupBox(tr("Server connection"));
    layout->addWidget(group);
    auto *form = new QFormLayout(group);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);

    auto *server = new QLineEdit(validAddress(current.url) ? current.url.toString(QUrl::FullyEncoded) : QString());
    server->setObjectName("server");
    server->setPlaceholderText(QStringLiteral("wss://example.com/ws"));
    server->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("wss://fence.example.com:8787/ws    ")));
    form->addRow(tr("Server &URL"), server);
    auto *hint = new QLabel(tr("Use wss:// for an encrypted connection. Plain ws:// sends the token unencrypted."));
    hint->setWordWrap(true);
    form->addRow(QString(), hint);

    auto *token = new QLineEdit;
    token->setObjectName("token");
    token->setEchoMode(QLineEdit::Password);
    token->setPlaceholderText(current.token.isEmpty() ? tr("Paste the server’s auth_token")
                                                     : tr("Leave blank to keep the current token"));
    form->addRow(tr("Authentication &token"), token);

    const auto previousKey = QSettings("Fence", "Fence").value("walletKey").toString();
    auto *remember = new QCheckBox(tr("Remember token in KWallet"));
    remember->setObjectName("rememberToken");
    remember->setChecked(!previousKey.isEmpty());
    form->addRow(QString(), remember);

    auto *device = new QLineEdit(current.device);
    device->setObjectName("device");
    form->addRow(tr("&Computer name"), device);
    form->addRow(QString(), new QLabel(setup ? tr("Match the name in your Fence layout.")
                                            : tr("Name changes apply after restart.")));
    auto *automatic = new QCheckBox(tr("Reconnect automatically"));
    automatic->setObjectName("autoReconnect");
    automatic->setChecked(current.autoReconnect);
    form->addRow(QString(), automatic);
    if (!previousKey.isEmpty() && current.token.isEmpty() && !current.tokenFromEnvironment)
        form->addRow(new QLabel(tr("No matching token was loaded. Unlock KWallet and restart or enter a token.")));
    if (!previousKey.isEmpty() && current.tokenFromEnvironment)
        form->addRow(new QLabel(tr("Enter a token to replace the saved KWallet entry.")));
    if (current.urlFromEnvironment)
        form->addRow(new QLabel(tr("FENCE_URL overrides the saved address at launch.")));
    if (current.deviceFromEnvironment)
        form->addRow(new QLabel(tr("FENCE_DEVICE overrides the saved name at launch.")));
    if (current.tokenFromEnvironment)
        form->addRow(new QLabel(tr("At launch FENCE_AUTH_TOKEN requires FENCE_URL for a non-default server.")));
    auto *message = new QLabel;
    message->setWordWrap(true);
    message->setObjectName("validationMessage");
    message->hide();
    layout->addWidget(message);
    const auto report = [message](QWidget *field, const QString &problem) {
        message->setText(problem);
        message->show();
        field->setFocus();
    };
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Save"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [=, this] {
        auto next = current;
        next.url = QUrl(server->text().trimmed(), QUrl::StrictMode);
        next.device = device->text().trimmed();
        next.autoReconnect = automatic->isChecked();
        if (!token->text().isEmpty()) {
            next.token = token->text().toUtf8();
            next.tokenFromEnvironment = false;
        }
        if (const auto problem = Settings::error(next); !problem.isEmpty()) {
            report(!validAddress(next.url) ? server : next.device.isEmpty() ? device : token, problem);
            return;
        }
        if (!Settings::sameOrigin(next.url, current.url) && next.token == current.token) {
            report(token, tr("Enter a new token for this server."));
            return;
        }
        const auto nextKey = remember->isChecked() ? Wallet::key(next.url, next.device) : QString();
        if (!nextKey.isEmpty() && !previousKey.isEmpty() && next.tokenFromEnvironment
            && nextKey != previousKey) {
            report(token, tr("Enter a token to save for this server and computer."));
            return;
        }
        if (nextKey != previousKey || (!nextKey.isEmpty() && !token->text().isEmpty())) {
            if (!Wallet::update(previousKey, nextKey, next.token, winId())) {
                report(remember, tr("Could not update KWallet. Unlock your wallet and try again."));
                return;
            }
            QSettings store("Fence", "Fence");
            if (nextKey.isEmpty())
                store.remove("walletKey");
            else
                store.setValue("walletKey", nextKey);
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
