#include "autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

static QString entryPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/autostart/io.github.timgws.Fence.desktop");
}

bool Autostart::enabled()
{
    QSettings entry(entryPath(), QSettings::IniFormat);
    return QFile::exists(entryPath()) && !entry.value("Desktop Entry/Hidden", false).toBool();
}

bool Autostart::setEnabled(bool enabled)
{
    const auto path = entryPath();
    if (!enabled)
        return !QFile::exists(path) || QFile::remove(path);

    // Exec quoting is parsed after desktop-entry string unescaping.
    QString executable = QCoreApplication::applicationFilePath();
    if (executable.isEmpty() || executable.contains('\n') || executable.contains('\r'))
        return false;
    executable.replace("\\", "\\\\");
    for (const auto ch : QStringLiteral("\"$`"))
        executable.replace(ch, QStringLiteral("\\") + ch);
    executable.replace("\\", "\\\\");
    executable.replace("%", "%%");
    const auto data = QStringLiteral("[Desktop Entry]\nType=Application\nName=Fence\n"
                                     "Icon=network-transmit-receive\nExec=\"%1\"\n").arg(executable).toUtf8();
    QSaveFile entry(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && entry.open(QIODevice::WriteOnly)
        && entry.write(data) == data.size() && entry.commit();
}

void Autostart::askOnce()
{
    QSettings store("Fence", "Fence");
    if (store.value("askedAutostart", false).toBool())
        return;
    if (!QFile::exists(entryPath())) {
        const auto answer = QMessageBox::question(nullptr, QObject::tr("Start Fence at login"),
            QObject::tr("Start Fence automatically when you log in?\n"
                        "You can change this later in the tray menu."),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes && !setEnabled(true)) {
            QMessageBox::warning(nullptr, QObject::tr("Fence"), QObject::tr("Could not enable automatic startup."));
            return;
        }
    }
    store.setValue("askedAutostart", true);
}
