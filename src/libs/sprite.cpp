#include "animation_internal.hpp"
#include <cmath>

namespace e::rt::animation {
namespace {
bool safe(QSize size, int count = 1) {
    return size.width() > 0 && size.height() > 0 && size.width() <= 32768 && size.height() <= 32768 &&
           qint64(size.width()) * size.height() * count <= 32000000;
}
QPoint point(const QPointF &f) {
    return {int(qBound(-10000000., f.x(), 10000000.)), int(qBound(-10000000., f.y(), 10000000.))};
}
int roundProduct(int n, int factor, int denominator) {
    auto v = qint64(n) * factor;
    return int(
        qBound<qint64>(-10000000, (v + (v < 0 ? -1 : 1) * (denominator / 2)) / denominator, 10000000));
}
bool opaque(const QImage &image, int x, int y) {
    return qAlpha(reinterpret_cast<const QRgb *>(image.constScanLine(y))[x]) != 0;
}
} // namespace
int normalized(qint64 angle) {
    angle %= 360;
    return int(angle < 0 ? angle + 360 : angle);
}
Frames frames(const QByteArray &data, int transparent) {
    Frames frames;
    if (data.isEmpty())
        return frames;
    QBuffer input;
    input.setData(data);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input);
    bool animated = reader.supportsAnimation();
    while (reader.canRead() && frames.size() < 4096) {
        if (!safe(reader.size(), frames.size() + 1))
            break;
        auto img = reader.read().convertToFormat(QImage::Format_ARGB32);
        if (!safe(img.size(), frames.size() + 1))
            break;
        int key = transparent == -2 ? colorOf(img.pixelColor(0, 0)) : transparent;
        if (key < 0)
            key = defaultColor;
        if (key != defaultColor) {
            QRgb value = rgbOf(key).rgb() & 0xffffff;
            for (int y = 0; y < img.height(); ++y) {
                auto line = reinterpret_cast<QRgb *>(img.scanLine(y));
                for (int x = 0; x < img.width(); ++x)
                    if ((line[x] & 0xffffff) == value)
                        line[x] &= 0xffffff;
            }
        }
        frames.append(Frame{img, key, animated ? qMax(1, reader.nextImageDelay()) : 0});
        if (!animated)
            break;
    }
    return frames;
}
QPoint Sprite::at() const {
    return point(position);
}
QImage Sprite::image() const {
    return rendered.isEmpty() ? QImage{} : rendered.at(qBound(0, frame, rendered.size() - 1)).image;
}
void Sprite::setText(const QFont &fallback) {
    source.clear();
    if (!text.isEmpty()) {
        auto font = logFont(fontData, fallback);
        QFontMetrics fm(font);
        const auto lines = QString(text).replace("\r\n", "\n").split('\n');
        int width = 1;
        for (auto &line : lines)
            width = qMax(width, fm.horizontalAdvance(line));
        auto img = checkedImage(QSize(width, int(qMin<qint64>(32769, qint64(fm.height()) * lines.size()))),
                                QImage::Format_ARGB32);
        if (!img.isNull()) {
            img.fill(Qt::transparent);
            QPainter p(&img);
            p.setFont(font);
            p.setPen(rgbOf(fg));
            for (int i = 0; i < lines.size(); ++i)
                p.drawText(0, fm.height() * i + fm.ascent(), lines.at(i));
            p.end();
            source.append(Frame{img, fg == 0xffffff ? 0 : 0xffffff, 0});
        }
    }
    transform();
}
void Sprite::transform() {
    rendered.clear();
    if (frame >= source.size())
        frame = 0;
    if (!flip && (!follow || !angle) && !tintAmount && !light && scaleX == 1000 && scaleY == 1000) {
        rendered = source;
        return;
    }
    if (source.isEmpty())
        return;
    auto color = rgbOf(tint);
    const int amount = qBound(0, tintAmount, 100);
    auto adjust = [&](int n, int target) {
        n += roundProduct(target - n, amount, 100);
        return qBound(0, n + roundProduct(n, light, 100), 255);
    };
    for (auto &original : std::as_const(source)) {
        auto img = original.image;
        if (flip)
            img = img.mirrored(flip & 1, flip & 2);
        if (follow && angle) {
            QTransform rotation;
            rotation.rotate(normalized(angle));
            if (!safe(rotation.mapRect(img.rect()).size(), source.size()))
                return;
            img = img.transformed(rotation, Qt::FastTransformation);
        }
        if (scaleX != 1000 || scaleY != 1000) {
            QSize target(qMax(1, roundProduct(img.width(), scaleX, 1000)),
                         qMax(1, roundProduct(img.height(), scaleY, 1000)));
            if (!safe(target, source.size()))
                return;
            img = img.scaled(target, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        }
        img = img.convertToFormat(QImage::Format_ARGB32);
        if (light || amount) {
            for (int y = 0; y < img.height(); ++y) {
                auto line = reinterpret_cast<QRgb *>(img.scanLine(y));
                for (int x = 0; x < img.width(); ++x) {
                    auto v = line[x];
                    if (qAlpha(v))
                        line[x] = qRgba(adjust(qRed(v), color.red()), adjust(qGreen(v), color.green()),
                                        adjust(qBlue(v), color.blue()), qAlpha(v));
                }
            }
        }
        rendered.append(Frame{img, original.transparent, original.delay});
    }
}
void Sprite::play(qint64 now, int times, bool destroy, int frameDelay, int wait) {
    cycles = times;
    autoDestroy = destroy;
    extra = qMax(0, frameDelay);
    interval = qMax(0, wait);
    next = 0;
    if (times >= 0 && rendered.size() > 1)
        next = now + qMax<qint64>(1, qint64(rendered[frame].delay) + extra);
}
bool Sprite::contains(QPoint pos) const {
    auto img = image();
    auto local = pos - at();
    return img.rect().contains(local) && opaque(img, local.x(), local.y());
}
bool Sprite::touches(QPoint pos, QRect rect) const {
    auto img = image();
    auto area = rect.intersected(img.rect().translated(pos)).translated(-pos);
    if (area.isEmpty())
        return false;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            if (opaque(img, x, y))
                return true;
    return false;
}
int Sprite::boundary(QPoint pos, QRect rect) const {
    auto img = image();
    auto bounds = img.rect().translated(pos);
    if (rect.contains(bounds) && !bounds.isEmpty())
        return 0;
    if (!rect.intersects(bounds))
        return -1;
    int result = 0;
    bool inside = false;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            if (!opaque(img, x, y))
                continue;
            QPoint here = pos + QPoint(x, y);
            if (rect.contains(here))
                inside = true;
            if (here.x() < rect.left())
                result |= 1;
            if (here.y() < rect.top())
                result |= 2;
            if (here.x() > rect.right())
                result |= 4;
            if (here.y() > rect.bottom())
                result |= 8;
        }
    return inside ? result : -1;
}
bool Sprite::overlaps(QPoint pos, const Sprite &other) const {
    auto a = image(), b = other.image();
    auto target = other.at();
    auto area = a.rect().translated(pos).intersected(b.rect().translated(target));
    if (area.isEmpty())
        return false;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            if (opaque(a, x - pos.x(), y - pos.y()) && opaque(b, x - target.x(), y - target.y()))
                return true;
    return false;
}
} // namespace e::rt::animation
