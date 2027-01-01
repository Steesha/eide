#include "drawing.hpp"
#include "../rt.hpp"
#include <cmath>

namespace e::rt {
QColor rgbOf(int value) {
    return QColor(value & 255, (value >> 8) & 255, (value >> 16) & 255);
}
int colorOf(QColor c) {
    return c.red() | (c.green() << 8) | (c.blue() << 16);
}

int drawingUnits(int value, int direction, int unit, const QPaintDevice &device) {
    static constexpr double perInch[] = {0, 254, 2540, 100, 1000, 1440};
    if (unit < 1 || unit > 5 || direction < 1 || direction > 4)
        return value;
    auto dpi = direction & 1 ? device.logicalDpiX() : device.logicalDpiY();
    double ratio = qMax(1, dpi) / perInch[unit];
    auto v = direction <= 2 ? value * ratio : value / ratio;
    return int(std::round(qBound(double(INT_MIN), v, double(INT_MAX))));
}

// The old designer stores an ANSI LOGFONT even on a Unicode host.
QFont logFont(const QByteArray &data, QFont font) {
    if (data.size() != 60)
        return font;
    auto family = decode(data.mid(28, 32).split(0).first());
    if (!family.isEmpty())
        font.setFamily(family);
    int size = qFromLittleEndian<qint32>(data.constData());
    if (size)
        font.setPixelSize(qAbs(qBound(-1024, size, 1024)));
    int weight = qFromLittleEndian<qint32>(data.constData() + 16);
    font.setBold(weight >= 600);
    font.setItalic(data.at(20) != 0);
    font.setUnderline(data.at(21) != 0);
    font.setStrikeOut(data.at(22) != 0);
    return font;
}
QImage checkedImage(QSize size, QImage::Format format) {
    if (size.isEmpty() || size.width() > 32768 || size.height() > 32768 ||
        qint64(size.width()) * size.height() > 32000000)
        return {};
    return QImage(size, format);
}
QImage decodeImage(const QByteArray &data) {
    if (data.isEmpty())
        return {};
    QBuffer file;
    file.setData(data);
    file.open(QIODevice::ReadOnly);
    QImageReader reader(&file);
    auto size = reader.size();
    if (size.isEmpty() || size.width() > 32768 || size.height() > 32768 ||
        qint64(size.width()) * size.height() > 32000000)
        return {};
    return reader.read();
}
QByteArray bitmap(const QImage &image, int depth) {
    if (image.isNull())
        return {};
    QByteArray result;
    QDataStream out(&result, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    int stride = (image.width() * (depth / 8) + 3) & ~3;
    auto size = quint32(stride * image.height());
    out << quint16(0x4d42) << quint32(54 + size) << quint32(0) << quint32(54) << quint32(40)
        << qint32(image.width()) << qint32(image.height()) << quint16(1) << quint16(depth) << quint32(0)
        << size << quint64(0) << quint64(0);
    if (depth == 24) {
        auto src = image.convertToFormat(QImage::Format_BGR888);
        result.reserve(int(54 + size));
        int length = src.width() * 3;
        QByteArray padding(stride - length, 0);
        for (int y = src.height() - 1; y >= 0; --y) {
            result.append(reinterpret_cast<const char *>(src.constScanLine(y)), length);
            result += padding;
        }
        return result;
    }
    auto src = image.convertToFormat(QImage::Format_RGB32);
    for (int y = src.height() - 1; y >= 0; --y) {
        auto row = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        for (int x = 0; x < src.width(); ++x)
            out << quint32(row[x] & 0xffffff);
    }
    return result;
}
int *Drawing::attribute(const QString &name) {
    static const QMap<QString, int Drawing::*> properties{
        {"边框", &Drawing::border},         {"背景颜色", &Drawing::bg},
        {"画板背景色", &Drawing::bg},       {"显示方式", &Drawing::mode},
        {"画笔类型", &Drawing::style},      {"画出方式", &Drawing::raster},
        {"画笔粗细", &Drawing::penWidth},   {"画笔颜色", &Drawing::pen},
        {"刷子类型", &Drawing::brushStyle}, {"刷子颜色", &Drawing::brush},
        {"文本颜色", &Drawing::fg},         {"文本背景颜色", &Drawing::textBg}};
    auto member = properties.value(name);
    return member ? &(this->*member) : nullptr;
}
void Drawing::setup(const QJsonObject &props, QWidget *widget) {
    for (auto it = props.begin(); it != props.end(); ++it)
        if (auto p = attribute(it.key()))
            *p = it.value().toInt(*p);
    background = QByteArray::fromBase64(props["背景图片"].toString().toLatin1());
    picture = decodeImage(background);
    fontData = QByteArray::fromHex(props["字体数据"].toString().toLatin1());
    font = logFont(fontData, widget->font());
    paper = widget->palette().color(QPalette::Window);
}
void Drawing::prepare(QSize target) {
    if (target == pixels.size())
        return;
    auto previous = pixels;
    pixels = checkedImage(target);
    if (pixels.isNull())
        return;
    reset(pixels.rect());
    if (!previous.isNull())
        QPainter(&pixels).drawImage(0, 0, previous);
}
void Drawing::reset(QRect area) {
    if (pixels.isNull())
        return;
    QPainter painter(&pixels);
    painter.setClipRect(area);
    painter.fillRect(area, bg == defaultColor ? paper : rgbOf(bg));
    if (picture.isNull())
        return;
    if (mode == 1)
        painter.drawImage(pixels.rect(), picture);
    else if (mode == 2)
        painter.drawImage(pixels.rect().center() - picture.rect().center(), picture);
    else if (mode == 3)
        painter.fillRect(pixels.rect(), QBrush(picture));
    else
        painter.drawImage(0, 0, picture);
}
namespace {
QPainter::CompositionMode operation(int code) {
    static constexpr QPainter::CompositionMode operations[]{
        QPainter::RasterOp_ClearDestination,        QPainter::RasterOp_NotSourceAndNotDestination,
        QPainter::RasterOp_NotSourceAndDestination, QPainter::RasterOp_NotSource,
        QPainter::RasterOp_SourceAndNotDestination, QPainter::RasterOp_NotDestination,
        QPainter::RasterOp_SourceXorDestination,    QPainter::RasterOp_NotSourceOrNotDestination,
        QPainter::RasterOp_SourceAndDestination,    QPainter::RasterOp_NotSourceXorDestination,
        QPainter::CompositionMode_Destination,      QPainter::RasterOp_NotSourceOrDestination,
        QPainter::CompositionMode_SourceOver,       QPainter::RasterOp_SourceOrNotDestination,
        QPainter::RasterOp_SourceOrDestination,     QPainter::RasterOp_SetDestination};
    return operations[code >= 0 && code < 16 ? code : 12];
}
Qt::BrushStyle pattern(int index) {
    static constexpr Qt::BrushStyle styles[]{
        Qt::NoBrush,       Qt::SolidPattern,  Qt::BDiagPattern,  Qt::CrossPattern,  Qt::DiagCrossPattern,
        Qt::FDiagPattern,  Qt::HorPattern,    Qt::VerPattern,    Qt::Dense7Pattern, Qt::Dense7Pattern,
        Qt::Dense6Pattern, Qt::Dense6Pattern, Qt::Dense5Pattern, Qt::Dense5Pattern, Qt::Dense4Pattern,
        Qt::Dense3Pattern, Qt::Dense3Pattern, Qt::Dense2Pattern, Qt::Dense2Pattern, Qt::Dense1Pattern,
        Qt::BDiagPattern,  Qt::FDiagPattern,  Qt::BDiagPattern,  Qt::FDiagPattern,  Qt::BDiagPattern,
        Qt::FDiagPattern,  Qt::VerPattern,    Qt::HorPattern};
    return styles[index >= 0 && index < int(std::size(styles)) ? index : 1];
}
} // namespace
QPainter::CompositionMode copyOperation(int n) {
    switch (n) {
        case 0x000042:
            return operation(0);
        case 0x1100A6:
            return operation(1);
        case 0x330008:
            return operation(3);
        case 0x440328:
            return operation(4);
        case 0x550009:
            return operation(5);
        case 0x660046:
            return operation(6);
        case 0x8800C6:
            return operation(8);
        case 0xBB0226:
            return operation(11);
        case 0xEE0086:
            return operation(14);
        case 0xFF0062:
            return operation(15);
        default:
            return operation(12);
    }
}
QVariant Drawing::draw(int op, const QVariantList &args) {
    auto n = [&](int i, int d = 0) {
        return args.value(i).isValid() ? args[i].toInt() : d;
    };
    auto coord = [&](int i, int d = 0) {
        return qBound(-1000000, n(i, d), 1000000);
    };
    QPoint at(coord(0), coord(1));
    if (pixels.isNull())
        return {};
    if (op == 97) {
        cursor = at;
        transcript.clear();
        reset(QRect(at, QSize(coord(2, pixels.width() - at.x()), coord(3, pixels.height() - at.y()))));
        return {};
    }
    if (op == 115) {
        auto from = QRect(at, QSize(coord(2, pixels.width()), coord(3, pixels.height())))
                        .intersected(pixels.rect());
        if (from.isEmpty())
            return {};
        auto source = pixels.copy(from);
        QPainter p(&pixels);
        p.setCompositionMode(copyOperation(n(6)));
        p.drawImage(QPoint(coord(4), coord(5)) + from.topLeft() - at, source);
        return {};
    }
    QPainter p(&pixels);
    return paint(p, op, args);
}
QVariant Drawing::paint(QPainter &p, int op, const QVariantList &args) {
    auto n = [&](int i, int d = 0) {
        return args.value(i).isValid() ? args[i].toInt() : d;
    };
    auto coord = [&](int i, int d = 0) {
        return qBound(-1000000, n(i, d), 1000000);
    };
    QPoint at(coord(0), coord(1)), end(coord(2), coord(3));
    if (op == 109) {
        cursor = QPoint(coord(0, cursor.x()), coord(1, cursor.y()));
        return {};
    }
    if (textBg != defaultColor && textBg != -1) {
        p.setBackgroundMode(Qt::OpaqueMode);
        p.setBackground(rgbOf(textBg));
    }
    if (op >= 110 && op <= 114) {
        p.setFont(font);
        p.setPen(rgbOf(fg));
        auto fm = p.fontMetrics();
        auto penAt = op == 112 ? QPoint(coord(0, cursor.x()), coord(1, cursor.y())) : cursor;
        QString line;
        for (int i = op == 112 ? 2 : 0; i < args.size(); ++i)
            line += args[i].toString();
        auto lines = line.replace("\r\n", "\n").split('\n');
        int width = 0;
        for (int i = 0; i < lines.size(); ++i) {
            if (i) {
                penAt.rx() = 0;
                penAt.ry() += fm.height();
            }
            if (op < 113)
                p.drawText(penAt + QPoint(0, fm.ascent()), lines.at(i));
            int w = fm.horizontalAdvance(lines.at(i));
            width = qMax(width, w);
            penAt.rx() += w;
        }
        if (op == 113)
            return width;
        if (op == 114)
            return fm.height() * lines.size();
        if (!pixels.isNull()) {
            transcript += line;
            if (op == 110)
                transcript += '\n';
        }
        if (op == 110)
            cursor = {0, penAt.y() + fm.height()};
        if (op == 111)
            cursor = penAt;
        return {};
    }
    if (op == 98) {
        p.setPen(rgbOf(n(2)));
        p.drawPoint(at);
        return {};
    }
    if (raster != 12)
        p.setCompositionMode(operation(raster));
    p.setPen(QPen(rgbOf(pen), style >= 2 && style <= 5 ? 1 : qBound(1, penWidth, 1024),
                  style >= 0 && style <= 5 ? Qt::PenStyle(style) : Qt::SolidLine, Qt::FlatCap,
                  Qt::MiterJoin));
    p.setBrush(QBrush(rgbOf(brush), pattern(brushStyle)));
    auto rect = QRect(at, end).normalized().adjusted(0, 0, -1, -1);
    auto outline = rect.adjusted(0, 0, -1, -1);
    switch (op) {
        case 99:
            p.drawLine(at, end);
            break;
        case 100:
            p.drawEllipse(outline);
            break;
        case 101:
        case 102:
        case 103: {
            if (rect.isEmpty())
                break;
            auto angle = [&](int i) {
                auto point = QPoint(coord(i), coord(i + 1)) - rect.center();
                return qRound(
                    16 * std::atan2(-double(point.y()) * rect.width(), double(point.x()) * rect.height()) *
                    180 / 3.141592653589793);
            };
            int start = angle(4), length = angle(6) - start;
            if (length <= 0)
                length += 360 * 16;
            if (op == 101)
                p.drawArc(outline, start, length);
            else if (op == 102)
                p.drawChord(outline, start, length);
            else
                p.drawPie(outline, start, length);
            break;
        }
        case 104:
            p.drawRect(outline);
            break;
        case 105:
            p.fillRect(rect, p.brush());
            break;
        case 106:
            p.drawRoundedRect(outline, coord(4) / 2., coord(5, coord(4)) / 2., Qt::AbsoluteSize);
            break;
        case 107:
            p.setCompositionMode(QPainter::RasterOp_NotDestination);
            p.fillRect(rect, Qt::white);
            break;
        case 108: {
            auto numbers = args.value(0).toList();
            int count = qMin(n(1, numbers.size() / 2), numbers.size() / 2);
            QPolygon poly;
            for (int i = 0; i < count; ++i)
                poly << QPoint(numbers[2 * i].toInt(), numbers[2 * i + 1].toInt());
            p.drawPolygon(poly);
            break;
        }
    }
    return {};
}
} // namespace e::rt
