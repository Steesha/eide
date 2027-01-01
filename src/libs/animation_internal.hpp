#pragma once
#include "animation.hpp"
#include "drawing.hpp"

namespace e::rt::animation {
struct Frame {
    QImage image;
    int transparent = defaultColor, delay = 0;
};
using Frames = QVector<Frame>;
struct Motion {
    qint64 next = 0, end = 0, serial = 0;
    int step = 0, interval = 0, boundary = 0, repeat = 1;
    bool onHit = false, destroy = false;
    QPainterPath path;
    QPointF origin;
    double travelled = 0, limit = 0, length = 0;
};
struct Sprite {
    int id = 0, type = 0, lastHit = 0, fg = 0, layer = 0, angle = 0, flip = 0, light = 0, opacity = 0,
        tint = 0xffffff, tintAmount = 0;
    int scaleX = 1000, scaleY = 1000, frame = 0, extra = 0, interval = 0, cycles = 0;
    bool visible = true, follow = false, collide = false, removing = false, autoDestroy = false;
    qint64 expires = 0, next = 0;
    Motion move, turn;
    QPointF position;
    QString text, tag;
    QByteArray fontData, destroySound, hitSound;
    Frames source, rendered;
    QPoint at() const;
    QImage image() const;
    void transform();
    void setText(const QFont &fallback);
    void play(qint64 now, int times, bool destroy, int frameDelay, int wait);
    bool contains(QPoint point) const;
    int boundary(QPoint pos, QRect rect) const;
    bool touches(QPoint pos, QRect rect) const;
    bool overlaps(QPoint pos, const Sprite &other) const;
};
using Item = QSharedPointer<Sprite>;
struct Scene {
    Drawing background;
    int nextId = 1;
    QVector<Item> order;
    QHash<int, Item> byId;
    QByteArray save() const;
    bool restore(const QByteArray &wire, QFont font);
};
Frames frames(const QByteArray &data, int transparent);
int normalized(qint64 angle);
} // namespace e::rt::animation
