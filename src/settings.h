#pragma once

#include <QDialog>
#include <QNetworkRequest>
#include <QUrl>

struct ClientSettings {
    QUrl url;
    QString device;
    QByteArray token;
    bool autoReconnect = true;
    bool urlFromEnvironment = false;
    bool deviceFromEnvironment = false;
    bool tokenFromEnvironment = false;
};

class Connection;

namespace Settings {
void edit(ClientSettings &current, Connection &connection);
ClientSettings load();
void save(const ClientSettings &settings);
void saveAutoReconnect(bool enabled);
QString error(const ClientSettings &settings);
QString serverAddress(const QUrl &url);
bool sameOrigin(const QUrl &a, const QUrl &b);
QNetworkRequest request(const ClientSettings &settings);
}

class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(const ClientSettings &current, QWidget *parent = nullptr);
Q_SIGNALS:
    void applied(ClientSettings settings);
};
