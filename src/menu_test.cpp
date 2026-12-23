#include "menu.h"
#include "settings.h"

#include <QLabel>
#include <QApplication>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QPushButton>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

class MenuTest final : public QObject {
    Q_OBJECT
    QTemporaryDir config;

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(config.isValid());
        QVERIFY(qputenv("XDG_CONFIG_HOME", config.path().toUtf8()));
        QApplication::setAttribute(Qt::AA_DontShowIconsInMenus);
        QApplication::setQuitOnLastWindowClosed(false);
    }

    void readyMenu()
    {
        Snapshot s;
        s.state = "Connected";
        s.device = "home-computer";
        const auto ready = present(s, EffectState::Available, 0);
        QCOMPARE(ready.headline, QString("Fence · Ready"));
        QCOMPARE(ready.explanation, s.device);
        QCOMPARE(ready.primaryText, QString("Pause switching"));
        s.device = QString(500, 'x');
        QVERIFY(present(s, EffectState::Available, 0).explanation.size() < 100);
        QCOMPARE(present(s, EffectState::Missing, 0).primaryText, QString("Enable Fence effect…"));
        QCOMPARE(present(s, EffectState::Unknown, 0).headline, QString("Fence · Edge detection unverified"));
        QCOMPARE(present(s, EffectState::Unknown, 0).primaryText, QString("Details…"));
        QCOMPARE(present(s, EffectState::Checking, 0).headline, QString("Fence · Checking edge detection…"));
    }

    void outageIconTransitions()
    {
        Snapshot s;
        const auto icon = [&] { return present(s, EffectState::Available, 0).icon; };
        s.state = "Connecting";
        QCOMPARE(icon(), QString("network-idle"));
        s.state = "Disconnected";
        s.reason = Reason::Transient;
        QCOMPARE(icon(), QString("fence-offline"));
        s.lastConnectedUtc = QDateTime::fromMSecsSinceEpoch(100);
        QCOMPARE(icon(), QString("fence-offline"));
        s.reason = Reason::None;
        s.state = "Connecting";
        QCOMPARE(icon(), QString("fence-offline"));
        s.state = "Connected";
        QCOMPARE(icon(), QString("network-transmit-receive"));
        s.paused = true;
        QCOMPARE(icon(), QString("media-playback-pause"));
        s.state = "Disconnected";
        s.reason = Reason::Manual;
        QCOMPARE(icon(), QString("network-disconnect"));
    }

    void offlinePixmap()
    {
        ClientSettings settings{QUrl("ws://127.0.0.1/ws"), "desk", "fixture"};
        Connection connection(settings);
        EffectMonitor effect;
        TrayIcon tray(settings, connection, effect);
        connection.setNetworkAvailable(false);
        connection.connectNow();
        const auto image = tray.icon().pixmap(32, 32).toImage();
        QVERIFY(!image.isNull());
        QCOMPARE(image.pixelColor(image.width() / 8, image.height() / 2), QColor(220, 38, 38));
    }

    void countdown()
    {
        Snapshot s;
        s.retryAtMs = 12001;
        QCOMPARE(present(s, EffectState::Missing, 0).headline, QString("Fence · Cannot reach server"));
        s.lastConnectedUtc = QDateTime::fromMSecsSinceEpoch(100);
        const auto retrying = present(s, EffectState::Missing, 1000);
        QCOMPARE(retrying.headline, QString("Fence · Connection lost"));
        QCOMPARE(retrying.explanation, QString("Trying again in 12 s"));
        QCOMPARE(retrying.primaryText, QString("Reconnect now"));
        QCOMPARE(present(s, EffectState::Unknown, 12000).explanation, QString("Trying again in 1 s"));
        QVERIFY(!present(s, EffectState::Unknown, 12001).explanation.contains("0 s"));
        s.autoReconnect = false;
        s.retryAtMs = -1;
        QCOMPARE(present(s, EffectState::Unknown, 12001).explanation, QString("Automatic reconnect is off"));
    }

    void pausedAndOffline()
    {
        Snapshot s;
        s.paused = true;
        s.networkAvailable = false;
        auto offline = present(s, EffectState::Available, 0);
        QCOMPARE(offline.headline, QString("Fence · Waiting for network"));
        QVERIFY(offline.tooltip.contains("Switching paused"));
        s.reason = Reason::Authentication;
        QCOMPARE(present(s, EffectState::Available, 0).primaryText, QString("Open settings"));
        s.reason = Reason::Manual;
        QCOMPARE(present(s, EffectState::Available, 0).primaryText, QString("Connect"));
        s.networkAvailable = true;
        s.reason = Reason::None;
        s.state = "Connecting";
        QCOMPARE(present(s, EffectState::Available, 0).primaryText, QString("Cancel"));
        s.state = "Connected";
        QCOMPARE(present(s, EffectState::Missing, 0).primaryText, QString("Resume switching"));
    }

    void noSecretInDetails()
    {
        const QString secretFixture = "unique-secret";
        ClientSettings settings{QUrl("wss://example.org/unique-secret"), "desk", secretFixture.toUtf8()};
        Connection connection(settings);
        DetailsDialog dialog(connection);
        dialog.refresh(connection.snapshot(), EffectState::Missing);
        QString detailsText;
        for (auto *label : dialog.findChildren<QLabel *>())
            detailsText += label->text();
        for (auto *field : dialog.findChildren<QLineEdit *>())
            detailsText += field->text();
        QVERIFY(detailsText.contains("wss://example.org"));
        QVERIFY(detailsText.contains("Unavailable"));
        QVERIFY(!detailsText.contains(secretFixture));
        dialog.show();
        auto *buttons = dialog.findChild<QDialogButtonBox *>();
        QVERIFY(buttons);
        QString instructions;
        for (auto *button : buttons->buttons()) {
            if (buttons->buttonRole(button) == QDialogButtonBox::HelpRole) {
                QTimer::singleShot(0, &dialog, [&] {
                    if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                        instructions = box->text();
                        box->accept();
                    }
                });
                button->click();
            }
        }
        QVERIFY(instructions.contains("Desktop Effects"));
    }

    void staleReconnectCannotCancel()
    {
        // Leave the WebSocket handshake pending while the menu changes.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QUrl url(QStringLiteral("ws://127.0.0.1:%1/ws").arg(server.serverPort()));
        ClientSettings settings{url, "desk", "fixture"};
        Connection connection(settings);
        EffectMonitor effect;
        TrayIcon icon(settings, connection, effect);
        connection.setAutoReconnect(false);
        auto visibleAction = [&](const QString &text) -> QAction * {
            for (auto *action : icon.contextMenu()->actions()) {
                if (action->isVisible() && action->text() == text)
                    return action;
            }
            return nullptr;
        };
        auto *retry = visibleAction("Reconnect now");
        QVERIFY(retry);
        connection.reconnectNow();
        auto *cancel = visibleAction("Cancel");
        QVERIFY(cancel);
        retry->trigger();
        QCOMPARE(connection.snapshot().state, QString("Connecting"));
        QVERIFY(!retry->isVisible());
        cancel->trigger();
        QCOMPARE(connection.snapshot().reason, Reason::Manual);
    }

    void missingToken()
    {
        ClientSettings settings{QUrl("wss://example.org/ws"), "desk", {}};
        Connection connection(settings);
        EffectMonitor effect;
        TrayIcon icon(settings, connection, effect);
        connection.connectNow();
        icon.start();
        QVERIFY(icon.isVisible());
        QVERIFY(!icon.icon().isNull());
        auto *menu = icon.contextMenu();
        QVERIFY(menu);
        QStringList actions;
        for (auto *action : menu->actions()) {
            if (action->isVisible() && action->isEnabled() && !action->isSeparator())
                actions << action->text();
        }
        QCOMPARE(actions, QStringList({"Open settings", "Connection", "Details…", "Start Fence at login", "Quit"}));
        menu->popup(QPoint(10, 10));
        QTest::keyClick(menu, Qt::Key_Down);
        QVERIFY(menu->activeAction());
        QCOMPARE(menu->activeAction()->text(), QString("Open settings"));
        bool opened = false;
        QTimer::singleShot(0, menu, [&] {
            if (auto *dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget())) {
                opened = true;
                dialog->reject();
            }
        });
        QTest::keyClick(menu, Qt::Key_Return);
        QVERIFY(opened);
    }
};

QTEST_MAIN(MenuTest)
#include "menu_test.moc"
