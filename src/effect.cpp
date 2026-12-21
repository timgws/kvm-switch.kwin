#include "bus.h"
#include "edge.h"

#include <effect/effect.h>
#include <effect/effecthandler.h>
#include <QDBusConnection>
#include <QDBusMessage>

namespace KWin {

class FenceProbe final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.timgws.Fence.Edges")
public Q_SLOTS:
    bool Ping() const { return true; }
};

class FenceEffect final : public Effect {
    Q_OBJECT
public:
    FenceEffect()
    {
        m_registered = QDBusConnection::sessionBus().registerObject(
            QString::fromLatin1(FenceBus::effectPath), &m_probe, QDBusConnection::ExportAllSlots);
        // Seed the latch without switching when the effect loads under a parked cursor.
        sample(effects->cursorPos());
        connect(effects, &EffectsHandler::virtualScreenGeometryChanged, this, [this] {
            sample(effects->cursorPos());
        });
        connect(effects, &EffectsHandler::mouseChanged, this,
                [this](const QPointF &pos, const QPointF &previous) {
            if (pos == previous)
                return;

            const Edge edge = sample(pos);
            if (edge == Edge::None || effects->isScreenLocked())
                return;

            QString direction;
            switch (edge) {
            case Edge::Left: direction = QStringLiteral("left"); break;
            case Edge::Right: direction = QStringLiteral("right"); break;
            case Edge::Top: direction = QStringLiteral("top"); break;
            case Edge::Bottom: direction = QStringLiteral("bottom"); break;
            case Edge::None: return;
            }

            auto message = QDBusMessage::createTargetedSignal(
                QString::fromLatin1(FenceBus::service), QString::fromLatin1(FenceBus::path),
                QString::fromLatin1(FenceBus::edgeInterface), QString::fromLatin1(FenceBus::signalName));
            message << direction;
            QDBusConnection::sessionBus().send(message);
        });
    }

    ~FenceEffect() override
    {
        if (m_registered)
            QDBusConnection::sessionBus().unregisterObject(QString::fromLatin1(FenceBus::effectPath));
    }

    bool isActive() const override { return false; }
    bool blocksDirectScanout() const override { return false; }

private:
    Edge sample(const QPointF &pos)
    {
        const auto area = effects->virtualScreenGeometry();
        return m_latch.update(pos.x() - area.x(), pos.y() - area.y(), area.width(), area.height());
    }
    FenceProbe m_probe;
    bool m_registered = false;
    EdgeLatch m_latch;
};

KWIN_EFFECT_FACTORY(FenceEffect, "../metadata.json")

} // namespace KWin

#include "effect.moc"
