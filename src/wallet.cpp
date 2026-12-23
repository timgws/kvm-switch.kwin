#include "wallet.h"
#include "settings.h"

#include <KWallet>
#include <memory>

namespace {
const QString folder = QStringLiteral("Fence");
using Store = KWallet::Wallet;

std::unique_ptr<Store> openStore(WId parent)
{
    std::unique_ptr<Store> store(Store::openWallet(Store::NetworkWallet(), parent));
    if (!store || !store->isOpen())
        return {};
    return store;
}
}

QString Wallet::key(const QUrl &url, const QString &device)
{
    if (Settings::serverAddress(url).isEmpty() || device.trimmed().isEmpty())
        return {};
    QUrl origin = url;
    origin.setPath({});
    origin.setPort(url.port(url.scheme() == "wss" ? 443 : 80));
    return origin.toString(QUrl::FullyEncoded) + '/' + QString::fromLatin1(QUrl::toPercentEncoding(device.trimmed()));
}

QByteArray Wallet::read(const QString &key)
{
    auto store = openStore(0);
    QByteArray token;
    if (!store || !store->setFolder(folder) || store->readEntry(key, token) != 0)
        return {};
    return token;
}

bool Wallet::update(const QString &previousKey, const QString &nextKey, const QByteArray &token, WId parent)
{
    auto store = openStore(parent);
    if (!store)
        return false;
    if (!store->hasFolder(folder)) {
        if (nextKey.isEmpty())
            return true;
        if (!store->createFolder(folder))
            return false;
    }
    if (!store->setFolder(folder))
        return false;
    if (!nextKey.isEmpty() && store->writeEntry(nextKey, token) != 0)
        return false;
    if (!previousKey.isEmpty() && previousKey != nextKey && store->hasEntry(previousKey))
        return store->removeEntry(previousKey) == 0;
    return true;
}
