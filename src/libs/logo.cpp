#include "logo.hpp"
#include "drawing.hpp"
#include "images.hpp"
#include "../rt.hpp"
#include <array>
#include <cmath>
#include <QtEndian>

namespace e::rt {
namespace {
constexpr int maxTurtles = 20;
constexpr double degrees = 57.2957795130823208768;
double normalized(double angle) {
    double result = std::fmod(angle, 360.);
    return result < 0 ? result + 360 : result;
}
double wrap(double x, int span) {
    auto result = std::fmod(x, span);
    return result < 0 ? result + span : result;
}
double snap(double n) {
    auto nearest = std::round(n);
    return std::abs(n - nearest) < 1e-11 ? nearest : n;
}
QByteArray initialFont() {
    QByteArray data(60, 0);
    qToLittleEndian<qint32>(-16, data.data());
    qToLittleEndian<qint32>(400, data.data() + 16);
    data[23] = char(134);
    data.replace(28, 4, ansi("宋体"));
    return data;
}
struct Turtle {
    QPointF pos;
    double heading = 0;
    bool pen = true, erasing = false, visible = true;
    int sprite = 1, frame = 0, interval = 0;
    QByteArray fontData = initialFont(), custom;
    QVector<QPixmap> frames;
    int *attribute(const QString &key) {
        if (key == "系统内部对象图片组索引")
            return &sprite;
        if (key == "指定对象图片索引")
            return &frame;
        if (key == "播放间隔")
            return &interval;
        return nullptr;
    }
};

// These vector cursors are drawn independently of the permanent ink layer.
// A moving or animated turtle must never affect the value returned by 取颜色.
void cursorShape(QPainter &p, const Turtle &t, qint64 elapsed) {
    auto frame = t.interval > 0 ? elapsed / t.interval : qint64(t.frame);
    int phase = frame % 2 ? 1 : -1;
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(32, 57, 55), 1));
    switch (t.sprite) {
        case 0:
            if (!t.frames.isEmpty()) {
                const auto &pix = t.frames.at(int(frame % t.frames.size()));
                p.drawPixmap(-pix.width() / 2, -pix.height() / 2, pix);
            }
            break;
        case 1:
            p.setBrush(QColor(160, 202, 84));
            for (int d : {-1, 1})
                for (int s : {-1, 1})
                    p.drawEllipse(QRectF(d * 7 - 2, s * 5 + d * phase - 2, 4, 5));
            p.drawEllipse(QRectF(-3, -12, 6, 7));
            p.setBrush(QColor(56, 138, 85));
            p.drawEllipse(QRectF(-7, -7, 14, 16));
            p.drawPolygon(QVector<QPointF>{{0, -5}, {4, -2}, {4, 3}, {0, 6}, {-4, 3}, {-4, -2}});
            break;
        case 2:
            p.setBrush(QColor(246, 164, 47));
            for (int d : {-1, 1}) {
                p.drawEllipse(QPointF(d * (7 + phase), -4), 5. + phase, 7.);
                p.drawEllipse(QPointF(d * 5, 5), 4. + phase, 5.);
                p.drawLine(0, -6, d * 3, -11);
            }
            p.setBrush(QColor(70, 45, 31));
            p.drawEllipse(QRect(-2, -8, 4, 16));
            break;
        case 3:
            p.setBrush(QColor(115, 138, 72));
            for (int d : {-1, 1})
                p.drawRoundedRect(QRect(d * 7 - 2, -9, 4, 18), 1, 1);
            p.drawRect(-5, -8, 10, 16);
            p.drawEllipse(QRect(-4, -4, 8, 8));
            p.drawRect(-1, -13, 2, 10);
            break;
        case 4:
        case 5:
            p.setBrush(t.sprite == 4 ? QColor(213, 58, 44) : QColor(44, 113, 196));
            p.drawPolygon(QVector<QPointF>{{0, -13},
                                           {3, -3},
                                           {12, 3},
                                           {12, 5},
                                           {3, 3},
                                           {2, 8},
                                           {5, 11},
                                           {0, 10},
                                           {-5, 11},
                                           {-2, 8},
                                           {-3, 3},
                                           {-12, 5},
                                           {-12, 3},
                                           {-3, -3}});
            break;
        case 6:
            p.setBrush(QColor(227, 80, 43));
            p.drawRoundedRect(QRect(-7, -11, 14, 22), 4, 4);
            p.setBrush(QColor(182, 219, 239));
            p.drawRect(-5, -7, 10, 5);
            p.drawRect(-5, 5, 10, 3);
            break;
        case 7:
        case 8:
            p.setBrush(t.sprite == 7 ? QColor(187, 192, 199) : QColor(78, 143, 232));
            p.drawRoundedRect(QRect(-7, -9, 14, 9), 3, 3);
            p.drawRect(-6, 0, 12, 8);
            for (int d : {-1, 1}) {
                p.drawLine(d * 7, 0, d * 10, d * phase * 6);
                p.drawLine(d * 3, 8, d * 4, 11);
                p.drawPoint(d * 3, -5);
            }
            break;
        case 9:
            p.setBrush(Qt::black);
            p.drawEllipse(QRect(-4, -10, 8, 7));
            p.setBrush(QColor(222, 45, 28));
            p.drawEllipse(QRect(-8, -7, 16, 17));
            p.drawLine(0, -7, 0, 10);
            p.setBrush(Qt::black);
            for (int d : {-1, 1})
                for (int j : {-2, 4})
                    p.drawEllipse(QPoint(d * 4, j), 1, 1);
            break;
        case 10:
            p.setBrush(QColor(252, 183, 55));
            p.drawEllipse(QRect(-8, -11, 16, 16));
            p.drawEllipse(QRect(-3, -11, 6, 16));
            p.drawLine(-5, 3, -2, 9);
            p.drawLine(5, 3, 2, 9);
            p.drawRect(-3, 8, 6, 4);
            break;
    }
}

void placeImage(QPainter &p, QRect area, const QImage &image, int mode) {
    if (image.isNull() || area.isEmpty())
        return;
    p.save();
    p.setClipRect(area, Qt::IntersectClip);
    if (mode == 2) {
        p.setBrushOrigin(area.topLeft());
        p.fillRect(area, QBrush(image));
    } else if (mode == 1) {
        auto offset = (area.size() - image.size()) / 2;
        p.drawImage(area.topLeft() + QPoint(offset.width(), offset.height()), image);
    } else
        p.drawImage(area, image);
    p.restore();
}

class Logo final : public QWidget {
    std::array<Turtle, maxTurtles> turtles;
    QImage ink, background;
    QByteArray backgroundBytes;
    QElapsedTimer clock;
    QTimer animation;
    int backColor = 0xffffff, backStyle = 0, mode = 0, current = 0, count = 1, color = 0, weight = 1;
    Turtle &active() { return turtles[current]; }
    void setupPen(QPainter &p) {
        if (active().erasing)
            p.setCompositionMode(QPainter::CompositionMode_Clear);
        p.setPen(QPen(rgbOf(color), weight, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    }
    QPointF center() const { return {double(width() / 2), double(height() / 2)}; }
    QPointF screen(QPointF pos) const { return center() + QPointF(pos.x(), -pos.y()); }
    void prepare();
    void tick();
    void clear();
    void activate(int i);
    void moveTo(QPointF target);
    void shape(int op, double a, double b);
    void flood();
    int pixel(QPointF pos);
    bool load(const QVariantList &args);
    void paintEvent(QPaintEvent *) override;

public:
    Logo(const QJsonObject &settings, QWidget *parent);
    int *attribute(const QString &key);
    bool set(const QString &key, int n);
    std::optional<QByteArray> data(const QString &key);
    bool setData(const QString &key, const QByteArray &v);
    std::optional<QVariant> command(int op, const QVariantList &args);
};
Logo::Logo(const QJsonObject &settings, QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent);
    clock.start();
    connect(&animation, &QTimer::timeout, this, [this] { update(); });
    activate(settings.value("置当前对象").toInt());
    for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
        if (it.key() == "底图" || it.key() == "自定义对象图片组")
            setData(it.key(), QByteArray::fromBase64(it.value().toString().toLatin1()));
        else if (it.key() != "置当前对象")
            set(it.key(), it.value().toVariant().toInt());
    }
}
void Logo::tick() {
    int interval = 0;
    for (int i = 0; i < count; ++i) {
        auto &t = turtles[i];
        if (t.visible && t.interval > 0 && (!interval || t.interval < interval))
            interval = t.interval;
    }
    if (interval)
        animation.start(qMax(10, interval));
    else
        animation.stop();
}
void Logo::activate(int i) {
    if (i < 0 || i >= maxTurtles)
        return;
    current = i;
    count = qMax(count, i + 1);
    tick();
    update();
}
void Logo::clear() {
    if (!ink.isNull())
        ink.fill(Qt::transparent);
    for (auto &t : turtles) {
        t.pos = {};
        t.heading = 0;
        t.pen = true;
        t.erasing = false;
    }
    count = 1;
    activate(0);
}
int *Logo::attribute(const QString &key) {
    // The original component exposes both names for the same global color.
    if (key == "画笔颜色" || key == "填充颜色")
        return &color;
    if (key == "画笔尺寸")
        return &weight;
    if (key == "背景颜色")
        return &backColor;
    if (key == "绘图模式")
        return &mode;
    if (key == "底图方式")
        return &backStyle;
    if (key == "置当前对象")
        return &current;
    return active().attribute(key);
}
bool Logo::set(const QString &key, int n) {
    auto dst = attribute(key);
    if (!dst)
        return false;
    if (key == "置当前对象") {
        activate(n);
        return true;
    }
    if (key == "绘图模式" && n != mode && n == 1)
        clear();
    if ((key == "绘图模式" || key == "底图方式") && (n < 0 || n > 2))
        return true;
    if (key == "系统内部对象图片组索引" && (n < 0 || n > 10))
        return true;
    if (key == "画笔尺寸")
        n = qBound(0, n, 65535);
    if (key == "播放间隔" || key == "指定对象图片索引")
        n = qMax(0, n);
    *dst = n;
    if (key == "播放间隔")
        tick();
    update();
    return true;
}
std::optional<QByteArray> Logo::data(const QString &key) {
    if (key == "底图")
        return backgroundBytes;
    if (key == "自定义对象图片组")
        return active().custom;
    return std::nullopt;
}
bool Logo::setData(const QString &key, const QByteArray &v) {
    if (key == "底图") {
        backgroundBytes = v;
        background = decodeImage(v);
    } else if (key == "自定义对象图片组") {
        auto &t = active();
        t.custom = v;
        t.frames = imageList(v);
        if (t.frames.isEmpty()) {
            auto frame = decodeImage(v);
            if (!frame.isNull())
                t.frames.append(QPixmap::fromImage(frame));
        }
    } else
        return false;
    update();
    return true;
}
void Logo::prepare() {
    if (size() == ink.size())
        return;
    auto next = checkedImage(size(), QImage::Format_ARGB32_Premultiplied);
    if (next.isNull()) {
        ink = {};
        return;
    }
    next.fill(Qt::transparent);
    if (!ink.isNull())
        QPainter(&next).drawImage(width() / 2 - ink.width() / 2, height() / 2 - ink.height() / 2, ink);
    ink = std::move(next);
}
void Logo::paintEvent(QPaintEvent *) {
    prepare();
    QPainter p(this);
    p.fillRect(rect(), rgbOf(backColor));
    placeImage(p, rect(), background, backStyle);
    p.drawImage(0, 0, ink);
    for (int i = 0; i < count; ++i) {
        const auto &t = turtles[i];
        if (!t.visible)
            continue;
        p.save();
        p.translate(screen(t.pos));
        p.rotate(t.heading);
        cursorShape(p, t, clock.elapsed());
        p.restore();
    }
}

void Logo::moveTo(QPointF target) {
    auto &t = active();
    target = {snap(target.x()), snap(target.y())};
    auto start = screen(t.pos), end = screen(target);
    if (mode == 1 && !size().isEmpty()) {
        // Stop at the first edge, without changing the direction of the line.
        QPointF delta = end - start;
        double fraction = 1;
        if (end.x() < 0 && delta.x() < 0)
            fraction = qMin(fraction, -start.x() / delta.x());
        if (end.x() >= width() && delta.x() > 0)
            fraction = qMin(fraction, (width() - 1 - start.x()) / delta.x());
        if (end.y() < 0 && delta.y() < 0)
            fraction = qMin(fraction, -start.y() / delta.y());
        if (end.y() >= height() && delta.y() > 0)
            fraction = qMin(fraction, (height() - 1 - start.y()) / delta.y());
        end = start + qMax(0., fraction) * delta;
    }
    if (t.pen)
        prepare();
    if (t.pen && !ink.isNull()) {
        QPainter p(&ink);
        setupPen(p);
        if (mode != 0)
            p.drawLine(start, end);
        else {
            // Clip one segment per crossed edge. Drawing directly to the
            // wrapped endpoint would add a spurious diagonal across the page.
            auto delta = end - start;
            QPointF a(wrap(start.x(), width()), wrap(start.y(), height()));
            for (int i = 0; i < 65536; ++i) {
                double tx = delta.x() > 0   ? (width() - a.x()) / delta.x()
                            : delta.x() < 0 ? -a.x() / delta.x()
                                            : 2.;
                double ty = delta.y() > 0   ? (height() - a.y()) / delta.y()
                            : delta.y() < 0 ? -a.y() / delta.y()
                                            : 2.;
                double step = qMax(0., qMin(1., qMin(tx, ty)));
                auto b = a + step * delta;
                if (step > 0)
                    p.drawLine(a, b);
                if (step >= 1)
                    break;
                if (tx <= ty)
                    b.setX(delta.x() > 0 ? 0 : width());
                if (ty <= tx)
                    b.setY(delta.y() > 0 ? 0 : height());
                delta *= 1 - step;
                a = b;
            }
        }
    }
    if (mode == 0 && !size().isEmpty())
        end = {wrap(end.x(), width()), wrap(end.y(), height())};
    t.pos = {snap(end.x() - center().x()), snap(center().y() - end.y())};
    update();
}
void Logo::shape(int op, double a, double b) {
    bool solid = op % 2 == 0;
    if (solid && mode != 2)
        return;
    if (op == 19 || op == 20)
        b = a;
    if (a < 0 || b < 0 || a > 1000000 || b > 1000000)
        return;
    prepare();
    if (ink.isNull())
        return;
    auto &t = active();
    QPainter p(&ink);
    setupPen(p);
    if (solid)
        p.setBrush(rgbOf(color));
    int repeat = mode == 0 ? 1 : 0;
    for (int x = -repeat; x <= repeat; ++x)
        for (int y = -repeat; y <= repeat; ++y) {
            p.save();
            p.translate(screen(t.pos) + QPointF(x * width(), y * height()));
            p.rotate(t.heading);
            if (op == 17 || op == 18)
                p.drawRect(QRectF(-b / 2, -a / 2, b, a));
            else
                p.drawEllipse(QPointF(), a, b);
            p.restore();
        }
    update();
}
int Logo::pixel(QPointF pos) {
    prepare();
    auto point = screen(pos).toPoint();
    if (!ink.rect().contains(point))
        return -1;
    auto pixel = ink.pixel(point);
    if (qAlpha(pixel) == 255)
        return colorOf(QColor::fromRgb(pixel));
    QImage sample(1, 1, QImage::Format_RGB32);
    sample.fill(rgbOf(backColor));
    QPainter p(&sample);
    p.translate(-point);
    placeImage(p, rect(), background, backStyle);
    p.drawImage(0, 0, ink);
    p.end();
    return colorOf(sample.pixelColor(0, 0));
}
void Logo::flood() {
    prepare();
    const auto &t = active();
    auto seed = screen(t.pos).toPoint();
    if (!ink.rect().contains(seed))
        return;
    auto composed = checkedImage(ink.size());
    if (composed.isNull())
        return;
    composed.fill(rgbOf(backColor));
    {
        QPainter p(&composed);
        placeImage(p, rect(), background, backStyle);
        p.drawImage(0, 0, ink);
    }
    auto source = composed.pixel(seed), dest = t.erasing ? QRgb(0) : rgbOf(color).rgb();
    if (source == dest)
        return;
    // Mark visited scanlines in the copy, so erasing ink over a picture can
    // still compare against the original composite without recursive calls.
    QVector<QPoint> todo{seed};
    while (!todo.isEmpty()) {
        auto pt = todo.takeLast();
        auto y = pt.y();
        auto row = reinterpret_cast<QRgb *>(composed.scanLine(y));
        if (row[pt.x()] != source)
            continue;
        int left = pt.x(), right = pt.x();
        while (left > 0 && row[left - 1] == source)
            --left;
        while (right + 1 < width() && row[right + 1] == source)
            ++right;
        std::fill(row + left, row + right + 1, source ^ 1);
        auto output = reinterpret_cast<QRgb *>(ink.scanLine(y));
        std::fill(output + left, output + right + 1, dest);
        for (int next : {y - 1, y + 1})
            if (next >= 0 && next < height()) {
                auto other = reinterpret_cast<const QRgb *>(composed.constScanLine(next));
                for (int x = left; x <= right; ++x)
                    if (other[x] == source && (x == left || other[x - 1] != source))
                        todo.append({x, next});
            }
    }
    update();
}
bool Logo::load(const QVariantList &args) {
    auto source = args.value(0);
    QByteArray bytes;
    if (source.type() == QVariant::ByteArray)
        bytes = source.toByteArray();
    else if (source.type() == QVariant::String) {
        QFile file(source.toString().replace('\\', '/'));
        if (!file.open(QIODevice::ReadOnly) || file.size() > 128 * 1024 * 1024)
            return false;
        bytes = file.readAll();
    } else
        return false;
    auto picture = decodeImage(bytes);
    if (picture.isNull())
        return false;
    auto w = args.value(3).isValid() ? args[3].toInt() : picture.width();
    auto h = args.value(4).isValid() ? args[4].toInt() : picture.height();
    auto style = args.value(5).toInt(), x = args.value(1).toInt(), y = args.value(2).toInt();
    if (w <= 0 || h <= 0 || w > 1000000 || h > 1000000 || style < 0 || style > 2 || x < -1000000 ||
        x > 1000000 || y < -1000000 || y > 1000000)
        return false;
    prepare();
    if (ink.isNull())
        return false;
    QPainter p(&ink);
    placeImage(p, QRect(x, y, w, h), picture, style);
    update();
    return true;
}
std::optional<QVariant> Logo::command(int op, const QVariantList &args) {
    auto &t = active();
    auto a = args.value(0).toDouble(), b = args.value(1).toDouble();
    if (!std::isfinite(a) || !std::isfinite(b))
        return QVariant();
    if ((op == 1 || op == 2 || (op >= 12 && op <= 14) || op == 37) &&
        (std::abs(a) > 1e8 || std::abs(b) > 1e8))
        return op == 37 ? QVariant(-1) : QVariant();
    switch (op) {
        case 0:
            set("绘图模式", args.value(0).toInt());
            break;
        case 1:
        case 2: {
            auto angle = t.heading / degrees;
            moveTo(t.pos + QPointF(std::sin(angle), std::cos(angle)) * (op == 1 ? a : -a));
            break;
        }
        case 3:
            t.heading = normalized(t.heading - a);
            break;
        case 4:
            t.heading = normalized(t.heading + a);
            break;
        case 5:
            t.pen = true;
            break;
        case 6:
            t.pen = false;
            break;
        case 7:
            clear();
            break;
        case 8:
            moveTo({});
            t.heading = 0;
            break;
        case 9:
            t.erasing = args.value(0).toBool();
            break;
        case 10:
            flood();
            break;
        case 11:
            t.heading = normalized(a);
            break;
        case 12:
            moveTo({a, t.pos.y()});
            break;
        case 13:
            moveTo({t.pos.x(), a});
            break;
        case 14:
            moveTo({a, b});
            break;
        case 15:
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
            shape(op, a, b);
            break;
        case 21:
        case 22:
            t.visible = op == 21;
            tick();
            break;
        case 23:
            return t.pos.x();
        case 24:
            return t.pos.y();
        case 25:
            return QVariantList{t.pos.x(), t.pos.y()};
        case 26:
            return t.heading;
        case 27:
            return snap(normalized(std::atan2(a - t.pos.x(), b - t.pos.y()) * degrees));
        case 28:
            activate(args.value(0).toInt());
            break;
        case 29:
            break;
        case 30:
            return current;
        case 31:
            return count;
        case 32: {
            prepare();
            if (ink.isNull())
                break;
            QPainter p(&ink);
            setupPen(p);
            p.translate(screen(t.pos));
            p.rotate(t.heading - 90);
            p.setFont(logFont(t.fontData, font()));
            p.drawText(QPoint(0, 0), args.value(0).toString().left(255));
            break;
        }
        case 33: {
            auto data = args.value(0).toByteArray();
            if (data.size() != 60)
                return 0;
            data.replace(8, 8, QByteArray(8, 0));
            t.fontData = std::move(data);
            return 1;
        }
        case 34:
            return t.fontData;
        case 35:
            return load(args);
        case 36: {
            auto id = args.value(0).isValid() ? args[0].toInt() : current;
            return id >= 0 && id < count && turtles[id].visible;
        }
        case 37:
            return pixel({a, b});
        default:
            return std::nullopt;
    }
    update();
    return QVariant();
}
} // namespace

QWidget *makeLogo(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "Logo对象" ? new Logo(settings, parent) : nullptr;
}
bool bindLogo(QObject *, const QString &, EventHandler) {
    return false;
}
std::optional<QString> readLogo(QObject *object, const QString &key) {
    if (auto logo = dynamic_cast<Logo *>(object))
        if (auto value = logo->attribute(key))
            return QString::number(*value);
    return std::nullopt;
}
bool writeLogo(QObject *object, const QString &key, const QString &value) {
    auto logo = dynamic_cast<Logo *>(object);
    return logo && logo->set(key, value.toInt());
}
std::optional<QByteArray> readLogoBytes(QObject *object, const QString &key) {
    if (auto logo = dynamic_cast<Logo *>(object))
        return logo->data(key);
    return std::nullopt;
}
bool writeLogoBytes(QObject *object, const QString &key, const QByteArray &value) {
    auto logo = dynamic_cast<Logo *>(object);
    return logo && logo->setData(key, value);
}
std::optional<QVariant> logoCommand(QObject *object, int op, const QVariantList &args) {
    if (auto logo = dynamic_cast<Logo *>(object))
        return logo->command(op, args);
    return std::nullopt;
}
} // namespace e::rt
