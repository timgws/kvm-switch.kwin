#include "bus.h"
#include "connection.h"
#include "settings.h"

#include <QApplication>
#include <QCheckBox>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

struct TestClock : ConnectionClock {
    qint64 nowMs() const override { return 0; }
    void arm(int, std::function<void()>) override {}
    void cancel() override {}
};

struct Recorder : Peer {
    explicit Recorder(QList<QNetworkRequest> &requests) : requests(requests) {}
    QList<QNetworkRequest> &requests;
    void open(const QNetworkRequest &request) override { requests.append(request); }
    void abort() override {}
    void ping(const QByteArray &) override {}
    bool send(const QString &) override { return true; }
};

class SettingsTest : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void init()
    {
        qunsetenv("FENCE_DEVICE");
        qunsetenv("FENCE_URL");
        qunsetenv("FENCE_AUTH_TOKEN");
        QSettings("Fence", "Fence").clear();
    }

    void missingToken()
    {
        Connection connection(Settings::load());
        connection.connectNow();
        QCOMPARE(connection.snapshot().reason, Reason::Configuration);
        QCOMPARE(connection.snapshot().attemptId, 0ull);

        QProcess tray;
        tray.start(qEnvironmentVariable("FENCE_TEST_TRAY"), QStringList{});
        QVERIFY(tray.waitForStarted());
        const auto bus = QDBusConnection::sessionBus();
        QTRY_VERIFY(bus.interface()->isServiceRegistered(FenceBus::service).value());
        QDBusInterface status(FenceBus::service, FenceBus::path, "io.github.timgws.Fence.Status", bus);
        QCOMPARE(status.property("State").toString(), QString("Disconnected"));
        tray.terminate();
        QVERIFY(tray.waitForFinished());
    }

    void originChange()
    {
        qputenv("FENCE_AUTH_TOKEN", "original");
        auto s = Settings::load();
        TestClock clock;
        QList<QNetworkRequest> requests;
        Connection c(Settings::request(s), s.device, clock, [&] { return new Recorder(requests); }, [] { return 0; });
        c.connectNow();
        QCOMPARE(requests.size(), 1);
        s.device = "next";
        QVERIFY(c.applySettings(s));
        QCOMPARE(requests.size(), 1);
        s.url = QUrl("wss://other.example/private");
        QVERIFY(!c.applySettings(s));
        QCOMPARE(requests.size(), 1);
        s.token = "replacement";
        QVERIFY(c.applySettings(s));
        QCOMPARE(requests.size(), 2);
        QCOMPARE(requests.last().rawHeader("Authorization"), QByteArray("Bearer replacement"));
        QCOMPARE(c.snapshot().device, QString("home-computer"));
        QCOMPARE(c.snapshot().serverAddress, QString("wss://other.example"));
        c.disconnectNow();
        s.url.setPath("/new");
        QVERIFY(c.applySettings(s));
        QCOMPARE(requests.size(), 2);
        QCOMPARE(c.snapshot().reason, Reason::Manual);
    }

    void cancelEdit()
    {
        qputenv("FENCE_AUTH_TOKEN", "original");
        auto s = Settings::load();
        TestClock clock;
        QList<QNetworkRequest> requests;
        Connection c(Settings::request(s), s.device, clock, [&] { return new Recorder(requests); }, [] { return 0; });
        c.connectNow();
        QCOMPARE(requests.size(), 1);
        const auto before = requests.size();
        bool edited = false;
        QTimer::singleShot(0, &c, [&] {
            auto *dialog = qobject_cast<SettingsDialog *>(QApplication::activeModalWidget());
            if (!dialog) {
                if (auto *widget = QApplication::activeModalWidget())
                    widget->close();
                return;
            }
            dialog->findChild<QLineEdit *>("server")->setText("ws://127.0.0.1:8787/changed");
            edited = true;
            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
        });
        Settings::edit(s, c);
        QVERIFY(edited);
        QCOMPARE(requests.size() - before, 0);
        QCOMPARE(s.url, QUrl("ws://127.0.0.1:8787/ws"));
        QVERIFY(QSettings("Fence", "Fence").allKeys().isEmpty());
    }

    void encodedPathRoundTrip()
    {
        qputenv("FENCE_AUTH_TOKEN", "original");
        qputenv("FENCE_URL", "wss://example.com/my%20server/ws");
        SettingsDialog dialog(Settings::load());
        QSignalSpy applied(&dialog, &SettingsDialog::applied);
        dialog.findChild<QCheckBox *>()->setChecked(false);
        dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
        QCOMPARE(applied.size(), 1);
        const auto result = applied.first().first().value<ClientSettings>();
        QCOMPARE(result.url.toEncoded(), QByteArray("wss://example.com/my%20server/ws"));
        QVERIFY(!result.autoReconnect);
    }

    void requireFreshToken()
    {
        qputenv("FENCE_AUTH_TOKEN", "original");
        SettingsDialog dialog(Settings::load());
        QSignalSpy applied(&dialog, &SettingsDialog::applied);
        dialog.findChild<QLineEdit *>("server")->setText("wss://other.example");
        auto *ok = dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        ok->click();
        QCOMPARE(applied.size(), 0);
        for (auto *field : dialog.findChildren<QLineEdit *>()) {
            if (field->echoMode() == QLineEdit::Password)
                field->setText("fresh");
        }
        ok->click();
        QCOMPARE(applied.size(), 1);
    }

    void restartOverrides()
    {
        qputenv("FENCE_AUTH_TOKEN", "original");
        auto s = Settings::load();
        QCOMPARE(s.token, QByteArray("original"));
        s.url = QUrl("wss://other.example/ws");
        s.token = "replacement";
        s.autoReconnect = false;
        Settings::save(s);
        QVERIFY(!QSettings("Fence", "Fence").allKeys().contains("token"));
        QVERIFY(Settings::load().token.isEmpty());
        qputenv("FENCE_URL", "ws://example.com/ws");
        qputenv("FENCE_DEVICE", "work");
        s = Settings::load();
        QCOMPARE(s.url, QUrl("ws://example.com/ws"));
        QCOMPARE(s.device, QString("work"));
        QCOMPARE(s.token, QByteArray("original"));
        QVERIFY(!s.autoReconnect);
    }

    void invalidInput()
    {
        qputenv("FENCE_AUTH_TOKEN", "original");
        auto s = Settings::load();
        for (auto url : {"https://host", "ws:///ws", "ws://@host", "ws://user@host",
                         "wss://host?token=secret", "ws://host#secret"}) {
            auto bad = s;
            bad.url = QUrl(url);
            QVERIFY(!Settings::error(bad).isEmpty());
            QVERIFY(Connection(bad).snapshot().serverAddress.isEmpty());
        }
        s.token = "value\r\n";
        QVERIFY(!Settings::error(s).isEmpty());
        s.token = "ok";
        s.device = "name\n";
        QVERIFY(!Settings::error(s).isEmpty());
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir config;
    if (!config.isValid())
        return 1;
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    qputenv("XDG_CONFIG_DIRS", config.path().toUtf8());
    QApplication app(argc, argv);
    SettingsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "settings_test.moc"
