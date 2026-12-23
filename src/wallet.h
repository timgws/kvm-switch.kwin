#pragma once

#include <QString>
#include <QUrl>
#include <QWindow>

namespace Wallet {
QString key(const QUrl &url, const QString &device);
QByteArray read(const QString &key);
bool update(const QString &previousKey, const QString &nextKey, const QByteArray &token, WId parent);
}
