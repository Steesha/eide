#include "canvas.hpp"
#include "../rt.hpp"
#include <cmath>

namespace e::rt {
namespace {
QHash<int, QImage> images;
int nextImage = 0;

int dimension(int value, int base) {
    if (value > 0)
        return value;
    if (value == 0)
        return base;
    return int(qBound<qint64>(1, qMax<qint64>(10, -qint64(value)) * base / 100, 32769));
}
int bound(int n) {
    return qBound(-1000000, n, 1000000);
}
void blit(QImage &dest, QRect area, QImage input, int mode) {
    if (dest.isNull() || area.isEmpty() || input.isNull())
        return;
    QPainter p(&dest);
    blitImage(p, area, std::move(input), mode);
}
} // namespace
QByteArray sizedBitmap(const QImage &pixels, int width, int height) {
    const QSize target(dimension(width, pixels.width()), dimension(height, pixels.height()));
    if (pixels.isNull() || target.isEmpty() || target.width() > 32768 || target.height() > 32768 ||
        qint64(target.width()) * target.height() > 32000000)
        return {};
    if (target == pixels.size())
        return bitmap(pixels, 24);
    return bitmap(pixels.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation), 24);
}
QImage loadedImage(int handle) {
    return images.value(handle);
}
void blitImage(QPainter &p, QRect area, QImage input, int mode) {
    if (mode < 0) {
        auto key = rgbOf(int(-qint64(mode))).rgb() & 0xffffff;
        input = input.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < input.height(); ++y) {
            auto row = reinterpret_cast<QRgb *>(input.scanLine(y));
            for (int x = 0; x < input.width(); ++x)
                if ((row[x] & 0xffffff) == key)
                    row[x] = 0;
        }
    }
    if (mode > 0)
        p.setCompositionMode(copyOperation(mode));
    p.drawImage(area, input);
}
extern "C" i32 e_load_image(Object *data, i32 file) {
    QByteArray source;
    if (file) {
        QFile f(str(data).replace('\\', '/'));
        if (!f.open(QIODevice::ReadOnly) || f.size() > 128 * 1024 * 1024)
            return 0;
        source = f.readAll();
    } else
        source = bytes(data);
    auto image = decodeImage(source);
    if (image.isNull() || images.size() >= 65536)
        return 0;
    do {
        nextImage = nextImage == INT_MAX ? 1 : nextImage + 1;
    } while (images.contains(nextImage));
    images.insert(nextImage, std::move(image));
    return nextImage;
}
extern "C" void e_free_image(i32 handle) {
    images.remove(handle);
}

Canvas::Canvas(const QJsonObject &props, QWidget *parent) : QFrame(parent) {
    auto properties = props;
    properties["背景图片"] = props["底图"];
    sheet.setup(properties, this);
    frame(sheet.border);
    setFont(sheet.font);
    setProperty("_ecc_font", sheet.fontData);
    setProperty("_ecc_retained", props["自动重画"].toBool());
    write("底图方式", QString::number(props["底图方式"].toInt(1)));
    unit = props["绘画单位"].toInt();
    setFocusPolicy(Qt::ClickFocus);
}
void Canvas::frame(int value) {
    setFrameShape(value == 0 ? QFrame::NoFrame : value == 5 ? QFrame::Box : QFrame::Panel);
    setFrameShadow(value == 2 ? QFrame::Raised : value == 5 ? QFrame::Plain : QFrame::Sunken);
    setLineWidth(value == 0 ? 0 : (value == 1 || value == 2) ? 2 : 1);
}
int Canvas::convert(int value, int direction) const {
    return drawingUnits(value, direction, unit, *this);
}
void Canvas::prepare() {
    auto size = contentsRect().size();
    if (size.isEmpty())
        return;
    if (sheet.mode == 2 && size != sheet.pixels.size())
        sheet.pixels = {};
    sheet.prepare(size);
    if (sheet.pixels.isNull())
        error("画板过大");
}
void Canvas::invalidate() {
    if (!property("drawing").toBool())
        update();
}
void Canvas::paintEvent(QPaintEvent *event) {
    QFrame::paintEvent(event);
    prepare();
    QPainter painter(this);
    painter.drawImage(contentsRect().topLeft(), sheet.pixels);
}
std::optional<QString> Canvas::read(const QString &name) {
    if (name == "画板宽度")
        return QString::number(convert(contentsRect().width(), 3));
    if (name == "画板高度")
        return QString::number(convert(contentsRect().height(), 4));
    if (name == "内容") {
        auto text = sheet.transcript;
        if (text.endsWith('\n'))
            text.chop(1);
        return text;
    }
    if (name == "绘画单位")
        return QString::number(unit);
    if (name == "自动重画")
        return property("_ecc_retained").toBool() ? "真" : "假";
    if (name == "底图方式")
        return QString::number(sheet.mode == 3 ? 1 : sheet.mode);
    if (auto value = sheet.attribute(name))
        return QString::number(*value);
    return {};
}
bool Canvas::write(const QString &name, const QString &value) {
    if (name == "绘画单位")
        unit = qBound(0, value.toInt(), 5);
    else if (name == "自动重画")
        setProperty("_ecc_retained", value == "真" || value.toInt() != 0);
    else if (name == "底图方式") {
        sheet.mode = value.toInt() == 1 ? 3 : value.toInt();
        sheet.reset(sheet.pixels.rect());
    } else if (auto field = sheet.attribute(name)) {
        *field = value.toInt();
        if (name == "边框")
            frame(*field);
        if (name == "画板背景色")
            sheet.reset(sheet.pixels.rect());
    } else
        return false;
    invalidate();
    return true;
}
void Canvas::setPicture(const QByteArray &data) {
    sheet.background = data;
    sheet.picture = decodeImage(data);
    sheet.reset(sheet.pixels.rect());
    invalidate();
}
const QImage &Canvas::image() {
    prepare();
    return sheet.pixels;
}
void Canvas::gradient(const QVariantList &args) {
    auto at = [&](int i) {
        return bound(args.at(i).toInt());
    };
    QRect r(at(0), at(1), at(2), at(3));
    if (r.isEmpty())
        return;
    int direction = at(4);
    if (direction < 1 || direction > 8)
        direction = 2;
    // The last column still belongs to the last colour interval. Components
    // are stepped from the left colour using integer truncation, including
    // descending ramps. Diagonals advance by one step along each axis.
    const auto clipped = r.intersected(sheet.pixels.rect());
    const auto axis = (direction - 1) % 4;
    const auto extent = axis == 0 ? r.height() : axis == 1 ? r.width() : 2 * qMin(r.width(), r.height());
    const int count = args.size() - 6;
    if (count <= 0 || extent <= 0 || clipped.isEmpty())
        return;
    QVector<QColor> colors;
    for (int i = 5; i < args.size(); ++i)
        colors << rgbOf(args[i].toInt());
    auto shade = [&](int x, int y) {
        if (direction == 4 || direction == 6 || direction == 7)
            x = r.width() - 1 - x;
        if (direction == 5 || direction == 7 || direction == 8)
            y = r.height() - 1 - y;
        int offset = axis == 0 ? y : axis == 1 ? x : x + y;
        int t = count * qBound(0, offset, extent);
        auto i = qMin(count - 1, t / extent);
        auto a = colors[i], b = colors[i + 1];
        auto mix = [&](int from, int to) {
            return from + (to - from) * (t - i * extent) / extent;
        };
        return qRgb(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()));
    };
    for (int y = clipped.top(); y <= clipped.bottom(); ++y) {
        auto line = reinterpret_cast<QRgb *>(sheet.pixels.scanLine(y));
        for (int x = clipped.left(); x <= clipped.right(); ++x)
            line[x] = shade(x - r.x(), y - r.y());
    }
}
void Canvas::copy(const QVariantList &args) {
    auto target = args[4].isValid() ? dynamic_cast<Canvas *>(args[4].value<QObject *>()) : this;
    if (!target)
        error("复制的目的必须是画板");
    target->prepare();
    auto &src = sheet.pixels;
    auto n = [&](int i, int d = 0) {
        return args[i].isValid() ? bound(args[i].toInt()) : d;
    };
    QPoint at(n(0), n(1));
    auto rect = QRect(at, QSize(n(2, src.width()), n(3, src.height()))).intersected(src.rect());
    if (rect.isEmpty())
        return;
    QPoint to(bound(target->convert(n(5), 1)), bound(target->convert(n(6), 2)));
    blit(target->sheet.pixels, QRect(to + rect.topLeft() - at, rect.size()), src.copy(rect),
         args[7].toInt());
    target->invalidate();
}
void Canvas::scroll(int rows) {
    auto &area = sheet.pixels;
    int top = qMin(area.height(), rows * fontMetrics().height());
    int overflow = qMax(0, sheet.cursor.y() + top - area.height());
    if (!overflow)
        return;
    int amount = qMin(overflow, area.height());
    if (amount < area.height()) {
        auto chunk = area.copy(0, amount, area.width(), area.height() - amount);
        QPainter(&area).drawImage(0, 0, chunk);
    }
    sheet.reset(QRect(0, area.height() - amount, area.width(), amount));
    sheet.cursor.ry() -= overflow;
}
QVariant Canvas::invoke(int op, QVariantList args) {
    prepare();
    sheet.font = font();
    auto &pixels = sheet.pixels;
    auto n = [&](int i, int d = 0) {
        return args.value(i).isValid() ? args[i].toInt() : d;
    };
    if (op == 624)
        return convert(n(0), n(1));
    auto coords = [&](int first, int count) {
        for (int i = 0; i < count; ++i)
            if (args[first + i].isValid())
                args[first + i] = bound(convert(n(first + i), i % 2 + 1));
    };
    if (op == 454)
        return sizedBitmap(pixels, n(0), n(1));
    if (op == 282) {
        coords(0, 2);
        auto point = QPoint(n(0), n(1));
        return pixels.rect().contains(point) ? colorOf(pixels.pixelColor(point)) : -1;
    }
    if (op >= 302 && op <= 304) {
        auto img = images.value(n(0));
        if (op == 303)
            return convert(img.width(), 3);
        if (op == 304)
            return convert(img.height(), 4);
        coords(1, 4);
        blit(pixels, QRect(n(1), n(2), n(3, img.width()), n(4, img.height())), img, n(5));
    } else if (op == 305) {
        coords(0, 4);
        copy(args);
    } else if (op == 290) {
        coords(0, 4);
        gradient(args);
    } else {
        // The animation frame and the core canvas use the same drawing primitives.
        static const int operations[] = {97,  0,   98,  99,  100, 101, 102, 103, 104, 0,  105,
                                         106, 107, 108, 109, 110, 110, 111, 112, 113, 114};
        if (op < 281 || op > 301)
            error("未支持的画板命令");
        int code = operations[op - 281];
        if (code == 98 || code == 109 || code == 112)
            coords(0, 2);
        else if (code == 101 || code == 102 || code == 103)
            coords(0, 8);
        else if (code == 106)
            coords(0, 6);
        else if (code == 108) {
            auto numbers = args[0].toList();
            for (int i = 0; i < numbers.size(); ++i)
                numbers[i] = bound(convert(numbers[i].toInt(), i % 2 + 1));
            args[0] = numbers;
        } else if (code < 109)
            coords(0, 4);
        if (op == 297) {
            int lines = 1;
            for (auto &arg : args)
                lines = qMin(32768, lines + arg.toString().count('\n'));
            scroll(lines);
        }
        QScopedValueRollback<int> width(sheet.penWidth, convert(sheet.penWidth, 1));
        auto result = sheet.draw(code, args);
        if (op == 300 || op == 301)
            return convert(result.toInt(), op == 300 ? 3 : 4);
    }
    invalidate();
    return {};
}
} // namespace e::rt
