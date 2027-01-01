#include "figures.hpp"
#include "drawing.hpp"
#include "fonts.hpp"
#include "variant.hpp"
#include "../rt.hpp"
#include <algorithm>
#include <cmath>
#include <memory>

namespace e::rt {
namespace {
using Json = QJsonObject;
using List = QJsonArray;
constexpr int lastType = 110, maxFigures = 32768, maxDepth = 32;
constexpr double limit = 1000000;
constexpr auto mimeType = "application/x-ecc-figures+json";
bool validRect(QRectF r) {
    return std::abs(r.x()) <= limit && std::abs(r.y()) <= limit && r.width() >= 0 && r.width() <= limit &&
           r.height() >= 0 && r.height() <= limit;
}
bool truth(const QString &s) {
    return s == "真" || s.compare("true", Qt::CaseInsensitive) == 0 || s.toInt() != 0;
}
QTransform stretch(QRectF from, QRectF to) {
    QTransform t;
    t.translate(to.left(), to.top());
    t.scale(to.width() / qMax(.001, from.width()), to.height() / qMax(.001, from.height()));
    return t.translate(-from.left(), -from.top());
}
struct Outline {
    QPainterPath body, lines;
    void polygon(std::initializer_list<QPointF> points) {
        body.addPolygon(QVector<QPointF>(points));
        body.closeSubpath();
    }
    void line(double x, double y, double u, double v) {
        lines.moveTo(x, y);
        lines.lineTo(u, v);
    }
    void tip(QPointF from, QPointF to) {
        auto axis = to - from;
        auto length = std::hypot(axis.x(), axis.y());
        if (!length)
            return;
        axis /= length;
        auto side = QPointF(-axis.y(), axis.x()) * 6;
        lines.moveTo(to - 12 * axis - side);
        lines.lineTo(to);
        lines.lineTo(to - 12 * axis + side);
    }
    void radial(int n, double ratio = 1, double phase = 0) {
        QVector<QPointF> points;
        constexpr double pi = 3.141592653589793;
        for (int i = 0; i < n * (ratio == 1 ? 1 : 2); ++i) {
            double a = (ratio == 1 ? 2 : 1) * pi * i / n + phase, r = i % 2 ? 50 * ratio : 50;
            points << QPointF(50 + std::sin(a) * r, 50 - std::cos(a) * r);
        }
        body.addPolygon(points);
        body.closeSubpath();
    }
    void transform(const QTransform &t) {
        body = t.map(body);
        lines = t.map(lines);
    }
};

// Both painting and pointer hit testing use the same paths. Shapes are in a
// 100 by 100 design space, transformed to the document only after construction.
Outline outline(int kind, const QPainterPath &custom) {
    Outline o;
    auto &b = o.body;
    auto &l = o.lines;
    QRectF box(0, 0, 100, 100);
    switch (kind) {
        case 0:
            b = custom;
            break;
        case 1:
        case 3:
        case 29:
            b.addRect(box);
            break;
        case 2:
            l.moveTo(0, 100);
            l.cubicTo(5, -80, 95, 180, 100, 0);
            break;
        case 4:
        case 32:
            o.polygon({{23, 0}, {100, 0}, {77, 100}, {0, 100}});
            break;
        case 5:
            o.polygon({{22, 0}, {78, 0}, {100, 100}, {0, 100}});
            break;
        case 6:
        case 31:
        case 48:
            o.polygon({{50, 0}, {100, 50}, {50, 100}, {0, 50}});
            if (kind == 48)
                o.line(0, 50, 100, 50);
            break;
        case 7:
        case 30:
            b.addRoundedRect(box, 15, 15);
            break;
        case 8:
            o.polygon({{28, 0}, {72, 0}, {100, 28}, {100, 72}, {72, 100}, {28, 100}, {0, 72}, {0, 28}});
            break;
        case 9:
        case 49:
            o.polygon({{50, 0}, {100, 100}, {0, 100}});
            break;
        case 10:
            o.polygon({{0, 0}, {100, 100}, {0, 100}});
            break;
        case 11:
        case 41:
        case 45:
        case 46:
            b.addEllipse(box);
            if (kind == 45) {
                o.line(15, 15, 85, 85);
                o.line(15, 85, 85, 15);
            }
            if (kind == 46) {
                o.line(0, 50, 100, 50);
                o.line(50, 0, 50, 100);
            }
            break;
        case 12:
        case 38:
            o.polygon({{0, 50}, {23, 0}, {77, 0}, {100, 50}, {77, 100}, {23, 100}});
            break;
        case 13:
            o.polygon({{32, 0},
                       {68, 0},
                       {68, 32},
                       {100, 32},
                       {100, 68},
                       {68, 68},
                       {68, 100},
                       {32, 100},
                       {32, 68},
                       {0, 68},
                       {0, 32},
                       {32, 32}});
            break;
        case 14:
            o.radial(5);
            break;
        case 15:
        case 54:
            b.moveTo(0, 14);
            b.cubicTo(0, -5, 100, -5, 100, 14);
            b.lineTo(100, 86);
            b.cubicTo(100, 105, 0, 105, 0, 86);
            b.closeSubpath();
            l.moveTo(0, 14);
            l.cubicTo(0, 33, 100, 33, 100, 14);
            if (kind == 54)
                for (int y : {24, 34}) {
                    l.moveTo(0, y);
                    l.cubicTo(0, y + 19, 100, y + 19, 100, y);
                }
            break;
        case 16:
            b.moveTo(50, 0);
            b.lineTo(100, 83);
            b.cubicTo(100, 106, 0, 106, 0, 83);
            b.closeSubpath();
            l.moveTo(0, 83);
            l.cubicTo(0, 60, 100, 60, 100, 83);
            break;
        case 17:
            o.polygon({{0, 24}, {24, 0}, {100, 0}, {100, 76}, {76, 100}, {0, 100}});
            o.line(0, 24, 76, 24);
            o.line(76, 24, 100, 0);
            o.line(76, 24, 76, 100);
            break;
        case 18:
            b.addRect(box);
            l.addRect(20, 20, 60, 60);
            for (int x : {0, 100})
                for (int y : {0, 100})
                    o.line(x, y, 20 + x * .6, 20 + y * .6);
            break;
        case 19:
            o.polygon({{0, 0}, {100, 0}, {100, 72}, {72, 100}, {0, 100}});
            o.line(72, 100, 72, 72);
            o.line(72, 72, 100, 72);
            break;
        case 20:
            b.addEllipse(box);
            l.addEllipse(26, 26, 10, 13);
            l.addEllipse(64, 26, 10, 13);
            l.moveTo(20, 59);
            l.cubicTo(34, 89, 66, 89, 80, 59);
            break;
        case 21:
        case 22:
            b.addEllipse(box);
            b.addEllipse(14, 14, 72, 72);
            if (kind == 22) {
                QPainterPath slash;
                slash.addPolygon(QVector<QPointF>{{11, 22}, {22, 11}, {89, 78}, {78, 89}});
                b = b.united(slash);
            }
            break;
        case 23:
            o.polygon({{14, 0}, {63, 0}, {48, 34}, {94, 34}, {31, 100}, {45, 56}, {5, 56}});
            break;
        case 24:
            o.polygon({{0, 0}, {100, 0}, {100, 73}, {73, 73}, {73, 100}, {0, 100}});
            break;
        case 25:
            l.arcMoveTo(box, 0);
            l.arcTo(box, 0, 270);
            break;
        case 26:
        case 27:
            if (kind == 26)
                b.moveTo(50, 50);
            else
                b.arcMoveTo(box, 0);
            b.arcTo(box, 0, 270);
            b.closeSubpath();
            break;
        case 28:
            o.line(0, 0, 0, 100);
            o.line(100, 0, 100, 100);
            o.line(0, 50, 100, 50);
            o.tip({100, 50}, {0, 50});
            o.tip({0, 50}, {100, 50});
            break;
        case 33:
        case 34:
            b.addRect(box);
            o.line(14, 0, 14, 100);
            if (kind == 33)
                o.line(86, 0, 86, 100);
            else
                o.line(0, 14, 100, 14);
            break;
        case 35:
        case 36:
        case 44:
            if (kind == 36) {
                o.line(10, 10, 10, 5);
                o.line(10, 5, 95, 5);
                o.line(95, 5, 95, 83);
                o.line(95, 83, 90, 83);
                o.line(15, 5, 15, 0);
                o.line(15, 0, 100, 0);
                o.line(100, 0, 100, 78);
                o.line(100, 78, 95, 78);
            }
            b.moveTo(0, kind == 44 ? 12 : 0);
            if (kind == 44)
                b.cubicTo(40, 42, 60, -18, 100, 12);
            else
                b.lineTo(100, 0);
            b.lineTo(100, 87);
            b.cubicTo(60, 55, 40, 119, 0, 87);
            b.closeSubpath();
            if (kind == 36) {
                QTransform t;
                t.translate(0, 10);
                t.scale(.9, .9);
                b = t.map(b);
            }
            break;
        case 37:
            b.addRoundedRect(box, 45, 45);
            break;
        case 39:
            o.polygon({{0, 26}, {100, 0}, {100, 100}, {0, 100}});
            break;
        case 40:
            o.polygon({{0, 0}, {100, 0}, {76, 100}, {24, 100}});
            break;
        case 42:
            o.polygon({{0, 0}, {100, 0}, {100, 70}, {50, 100}, {0, 70}});
            break;
        case 43:
            o.polygon({{24, 0}, {100, 0}, {100, 100}, {0, 100}, {0, 24}});
            break;
        case 47:
            o.polygon({{0, 0}, {100, 0}, {0, 100}, {100, 100}});
            break;
        case 50:
            o.polygon({{0, 0}, {100, 0}, {50, 100}});
            break;
        case 51:
            b.moveTo(20, 0);
            b.lineTo(100, 0);
            b.cubicTo(74, 0, 74, 100, 100, 100);
            b.lineTo(20, 100);
            b.cubicTo(-6, 100, -6, 0, 20, 0);
            break;
        case 52:
            b.moveTo(0, 0);
            b.lineTo(52, 0);
            b.cubicTo(116, 0, 116, 100, 52, 100);
            b.lineTo(0, 100);
            b.closeSubpath();
            break;
        case 53:
            b.addEllipse(box);
            o.line(50, 100, 100, 100);
            o.line(100, 100, 78, 91);
            break;
        case 55:
            o = outline(15, {});
            o.transform(QTransform(0, -1, 1, 0, 0, 100));
            break;
        case 56:
            b.moveTo(22, 0);
            b.lineTo(80, 0);
            b.cubicTo(105, 0, 105, 100, 80, 100);
            b.lineTo(22, 100);
            b.lineTo(0, 50);
            b.closeSubpath();
            break;
        case 57:
        case 58: {
            b.addRoundedRect(QRectF(0, 0, 100, 76), kind == 58 ? 16 : 0, kind == 58 ? 16 : 0);
            QPainterPath tail;
            tail.addPolygon(QVector<QPointF>{{26, 72}, {18, 100}, {50, 72}});
            b = b.united(tail);
            break;
        }
        case 59:
            o.radial(13, .62);
            break;
        case 60:
            o.radial(19, .82);
            break;
        case 61:
            o.radial(4, .3);
            break;
        case 62:
            o.radial(5, .42);
            break;
        case 63:
            o.radial(8, .53);
            break;
        case 64:
        case 65:
        case 66:
        case 67:
            o.polygon({{0, 28}, {59, 28}, {59, 0}, {100, 50}, {59, 100}, {59, 72}, {0, 72}});
            if (kind == 64)
                o.transform(QTransform(-1, 0, 0, 1, 100, 0));
            if (kind == 66)
                o.transform(QTransform(0, -1, 1, 0, 0, 100));
            if (kind == 67)
                o.transform(QTransform(0, 1, -1, 0, 100, 0));
            break;
        case 68:
        case 69:
            o.polygon({{0, 50},
                       {29, 0},
                       {29, 30},
                       {71, 30},
                       {71, 0},
                       {100, 50},
                       {71, 100},
                       {71, 70},
                       {29, 70},
                       {29, 100}});
            if (kind == 69)
                o.transform(QTransform(0, 1, -1, 0, 100, 0));
            break;
        case 70:
        case 71:
            o.polygon({{0, 50},
                       {20, 30},
                       {20, 41},
                       {80, 41},
                       {80, 30},
                       {100, 50},
                       {80, 70},
                       {80, 59},
                       {20, 59},
                       {20, 70}});
            {
                QPainterPath up;
                up.addPolygon(
                    QVector<QPointF>{{50, 0}, {70, 20}, {59, 20}, {59, 50}, {41, 50}, {41, 20}, {30, 20}});
                b = b.united(up);
                if (kind == 70)
                    b = b.united(QTransform(1, 0, 0, -1, 0, 100).map(up));
            }
            break;
        case 72:
            b.moveTo(0, 100);
            b.lineTo(0, 55);
            b.quadTo(0, 21, 38, 21);
            b.lineTo(62, 21);
            b.lineTo(62, 0);
            b.lineTo(100, 35);
            b.lineTo(62, 70);
            b.lineTo(62, 49);
            b.lineTo(42, 49);
            b.quadTo(26, 49, 26, 65);
            b.lineTo(26, 100);
            b.closeSubpath();
            break;
        case 73:
            o.polygon(
                {{0, 70}, {51, 70}, {51, 34}, {30, 34}, {65, 0}, {100, 34}, {79, 34}, {79, 100}, {0, 100}});
            break;
        case 74:
            o.polygon({{22, 28}, {59, 28}, {59, 0}, {100, 50}, {59, 100}, {59, 72}, {22, 72}});
            b.addRect(0, 28, 5, 44);
            b.addRect(10, 28, 7, 44);
            break;
        case 75:
            o.polygon({{0, 28}, {59, 28}, {59, 0}, {100, 50}, {59, 100}, {59, 72}, {0, 72}, {19, 50}});
            break;
        case 76:
            o.polygon({{0, 0}, {60, 0}, {100, 50}, {60, 100}, {0, 100}});
            break;
        case 77:
            o.polygon({{0, 0}, {61, 0}, {100, 50}, {61, 100}, {0, 100}, {38, 50}});
            break;
        case 78:
            o.line(0, 100, 100, 0);
            break;
        case 79:
        case 80:
        case 81:
        case 82:
        case 83:
        case 84:
        case 85:
        case 86:
            o.line(0, 50, 100, 50);
            if (kind == 81 || kind == 83 || kind == 84 || kind == 86)
                o.tip({100, 50}, {0, 50});
            if (kind == 82 || kind == 83 || kind == 85 || kind == 86)
                o.tip({0, 50}, {100, 50});
            if (kind == 80 || kind >= 84)
                o.transform(QTransform(0, 1, -1, 0, 100, 0));
            break;
        default: {
            int style = (kind - 87) / 4, facing = (kind - 87) % 4;
            l.moveTo(100, 100);
            if (style <= 1) {
                l.lineTo(0, 100);
                l.lineTo(0, 0);
                if (style)
                    o.tip({0, 100}, {0, 0});
            } else if (style <= 3) {
                l = QPainterPath(QPointF(100, 0));
                l.lineTo(0, 0);
                l.lineTo(0, 100);
                l.lineTo(100, 100);
                o.tip({0, 0}, {100, 0});
            } else {
                l.lineTo(50, 100);
                l.lineTo(50, 0);
                l.lineTo(0, 0);
                o.tip({50, 0}, {0, 0});
            }
            if (style == 3 || style == 5)
                o.transform(QTransform(0, 1, 1, 0, 0, 0));
            if (style == 2 || style == 3)
                o.transform(style == 2 ? QTransform(-1, 0, 0, 1, 100, 0) : QTransform(1, 0, 0, -1, 0, 100));
            if (facing & 1)
                o.transform(QTransform(1, 0, 0, -1, 0, 100));
            if (facing & 2)
                o.transform(QTransform(-1, 0, 0, 1, 100, 0));
            break;
        }
    }
    return o;
}

// Native custom shapes accept SVG path geometry. No script, external resource,
// stylesheet or foreign object is evaluated when a shape is imported.
bool svgPath(const QString &data, QPainterPath &path) {
    static const QRegularExpression number(R"([+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[Ee][+-]?[0-9]+)?)");
    int at = 0;
    auto space = [&] {
        while (at < data.size() && (data[at].isSpace() || data[at] == ','))
            ++at;
    };
    char cmd = 0;
    for (space(); at < data.size(); space()) {
        if (path.elementCount() >= 8192)
            return false;
        if (data[at].isLetter())
            cmd = data[at++].toLatin1();
        bool relative = cmd >= 'a';
        char op = relative ? char(cmd - 32) : cmd;
        if (op == 'Z') {
            path.closeSubpath();
            cmd = 0;
            continue;
        }
        int n = op == 'M' || op == 'L' ? 2 : op == 'C' ? 6 : op == 'Q' ? 4 : op == 'H' || op == 'V' ? 1 : 0;
        if (!n || (path.elementCount() == 0 && op != 'M'))
            return false;
        double values[6] = {};
        for (int i = 0; i < n; ++i) {
            space();
            auto m = number.match(data, at, QRegularExpression::NormalMatch,
                                  QRegularExpression::AnchoredMatchOption);
            if (!m.hasMatch())
                return false;
            bool ok = false;
            values[i] = m.captured().toDouble(&ok);
            if (!ok || std::abs(values[i]) > limit)
                return false;
            at = m.capturedEnd();
        }
        auto prev = path.currentPosition(), base = relative ? prev : QPointF{};
        auto point = [&](int i) {
            return base + QPointF(values[i], values[i + 1]);
        };
        if (op == 'M') {
            path.moveTo(point(0));
            cmd = relative ? 'l' : 'L';
        }
        if (op == 'L')
            path.lineTo(point(0));
        if (op == 'H')
            path.lineTo(base.x() + values[0], prev.y());
        if (op == 'V')
            path.lineTo(prev.x(), base.y() + values[0]);
        if (op == 'Q')
            path.quadTo(point(0), point(2));
        if (op == 'C')
            path.cubicTo(point(0), point(2), point(4));
    }
    return true;
}
QPainterPath customPath(const QByteArray &data) {
    if (data.isEmpty() || data.size() > 1024 * 1024)
        return {};
    QXmlStreamReader xml(data);
    QPainterPath result;
    bool root = false;
    QRectF box;
    while (!xml.atEnd()) {
        auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference)
            return {};
        if (!xml.isStartElement())
            continue;
        auto name = xml.name();
        auto attr = xml.attributes();
        if (attr.hasAttribute("transform"))
            return {};
        if (!root) {
            if (name != "svg")
                return {};
            root = true;
            if (attr.hasAttribute("viewBox")) {
                auto fields = attr.value("viewBox").toString().split(QRegularExpression("[ ,\\t\\r\\n]+"),
                                                                     Qt::SkipEmptyParts);
                if (fields.size() != 4)
                    return {};
                box = QRectF(fields[0].toDouble(), fields[1].toDouble(), fields[2].toDouble(),
                             fields[3].toDouble());
                if (!validRect(box) || box.isEmpty())
                    return {};
            }
        } else if (name == "path") {
            if (!svgPath(attr.value("d").toString(), result))
                return {};
        } else if (name == "polygon" || name == "polyline") {
            if (!svgPath("M" + attr.value("points").toString() + (name == "polygon" ? "Z" : ""), result))
                return {};
        } else if (name != "g")
            return {};
    }
    if (xml.hasError() || result.isEmpty())
        return {};
    if (box.isEmpty())
        box = result.boundingRect();
    if (!validRect(box) || box.isEmpty())
        return {};
    result = stretch(box, {0, 0, 100, 100}).map(result);
    return validRect(result.boundingRect()) ? result : QPainterPath{};
}

QBrush hatch(int kind, int foreground, int background) {
    auto fg = rgbOf(foreground), bg = rgbOf(background);
    QImage tile(16, 16, QImage::Format_RGB32);
    tile.fill(bg);
    // Ordered thresholds give reproducible 5%-90% fills at every scale.
    constexpr int percent[]{5, 10, 20, 25, 30, 40, 50, 60, 70, 75, 80, 90};
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            int u = (x + y) & 15, v = (x - y + 16) & 15, a = x & 7, b = y & 7;
            int d = qAbs(a - 4) + qAbs(b - 4), h = (x * 13 + y * 17 + x * y * 3) & 31;
            bool mark = false;
            if (kind >= 6 && kind <= 17) {
                int rank = 0;
                for (int bit = 0; bit < 4; ++bit)
                    rank = rank * 4 + 2 * (((x ^ y) >> bit) & 1) + ((x >> bit) & 1);
                mark = 100 * rank < 256 * percent[kind - 6];
            } else
                switch (kind) {
                    case 0:
                        mark = u % 8 == 0;
                        break;
                    case 1:
                        mark = !a || !b;
                        break;
                    case 2:
                        mark = !(u % 8) || !(v % 8);
                        break;
                    case 3:
                        mark = v % 8 == 0;
                        break;
                    case 4:
                        mark = !b;
                        break;
                    case 5:
                        mark = !a;
                        break;
                    case 18:
                        mark = u % 4 == 0;
                        break;
                    case 19:
                        mark = v % 4 == 0;
                        break;
                    case 20:
                        mark = u % 4 < 2;
                        break;
                    case 21:
                        mark = v % 4 < 2;
                        break;
                    case 22:
                        mark = u < 5;
                        break;
                    case 23:
                        mark = v < 5;
                        break;
                    case 24:
                        mark = a == 1;
                        break;
                    case 25:
                        mark = b == 1;
                        break;
                    case 26:
                        mark = x % 4 == 0;
                        break;
                    case 27:
                        mark = y % 4 == 0;
                        break;
                    case 28:
                        mark = a < 4;
                        break;
                    case 29:
                        mark = b < 4;
                        break;
                    case 30:
                        mark = u % 4 == 0 && a < 4;
                        break;
                    case 31:
                        mark = v % 4 == 0 && a < 4;
                        break;
                    case 32:
                        mark = y % 4 == 0 && a < 5;
                        break;
                    case 33:
                        mark = x % 4 == 0 && b < 5;
                        break;
                    case 34:
                        mark = h < 5;
                        break;
                    case 35:
                        mark = ((x / 2 * 17 + y / 2 * 13) & 15) < 4;
                        break;
                    case 36:
                        mark = b == qAbs(a - 4);
                        break;
                    case 37:
                        mark = b == qRound(2 + 1.5 * std::sin(.7853981634 * x));
                        break;
                    case 38:
                        mark = !(v % 8) || u == ((v / 8) * 8);
                        break;
                    case 39:
                        mark = !b || x == (y / 8) * 8;
                        break;
                    case 40:
                        mark = ((a < 3 || b < 3) && (a + b) % 3 != 0);
                        break;
                    case 41:
                        mark = (x < 8 && (x + y) % 2 == 0) || (y < 8 && x >= 8);
                        break;
                    case 42:
                        mark = (b == a % 4 && a < 5) || (b == 4 - a % 4 && a >= 4);
                        break;
                    case 43:
                        mark = (!a && b % 2 == 0) || (!b && a % 2 == 0);
                        break;
                    case 44:
                        mark = d == 4 && a % 2 == 0;
                        break;
                    case 45:
                        mark = b == qAbs(a - 4) || (!a && b >= 4);
                        break;
                    case 46:
                        mark = u % 8 < 3 || v % 8 < 3;
                        break;
                    case 47:
                        mark = (a - 4) * (a - 4) + (b - 4) * (b - 4) < 13 && (a > 2 || b > 2);
                        break;
                    case 48:
                        mark = !(x % 4) || !(y % 4);
                        break;
                    case 49:
                        mark = x == 0 || y == 0;
                        break;
                    case 50:
                        mark = (a < 4) != (b < 4);
                        break;
                    case 51:
                        mark = (x < 8) != (y < 8);
                        break;
                    case 52:
                        mark = qAbs(x - 8) + qAbs(y - 8) == 8;
                        break;
                    case 53:
                        mark = d <= 3;
                        break;
                }
            if (mark)
                tile.setPixel(x, y, fg.rgb());
        }
    return QBrush(tile);
}

struct Figure;
using FigureRef = std::shared_ptr<Figure>;
using Shapes = QVector<FigureRef>;
struct Figure {
    // Physical geometry is kept in tenths of a millimetre, including fractions
    // introduced by pixel-based interaction. Zooming never changes this data.
    QRectF bounds{10, 10, 100, 100};
    int kind = 3, line = 1, lineColor = 0xffffff, lineWidth = 0, alignX = 0, alignY = 0;
    int angle = 0, shadow = 0, shadowColor = 0x808080, shadowWidth = 2;
    int fill = 1, color = 0xffffff, pattern = 0, patternColor = 0xffffff, imageMode = 0;
    int textColor = 0, fontSize = 10, link = -1;
    bool bold = false, italic = false, underline = false, strike = false, flipX = false, flipY = false;
    bool locked = false, selected = false;
    QString caption, family = "宋体";
    QByteArray imageBytes, pathBytes;
    QImage image;
    QPainterPath path;
    Shapes children;
    QFont font() const {
        QFont f(family, qMax(1, fontSize));
        f.setBold(bold);
        f.setItalic(italic);
        f.setUnderline(underline);
        f.setStrikeOut(strike);
        return f;
    }
    void place(QRectF value) {
        if (!validRect(value))
            return;
        if (!children.isEmpty()) {
            auto t = stretch(bounds, value);
            for (auto &child : children)
                child->place(t.mapRect(child->bounds));
        }
        bounds = value;
    }
    Json store() const;
    bool restore(const Json &json, int depth, int &remaining, qint64 &pixels);
};
struct Document {
    QString name;
    Shapes items;
    Shapes selected() const {
        Shapes result;
        for (auto &s : items)
            if (s->selected)
                result.append(s);
        return result;
    }
    void deselect() {
        for (auto &s : items)
            s->selected = false;
    }
};
using Doc = std::shared_ptr<Document>;

Json Figure::store() const {
    Json j{{"类型", kind},
           {"区域", List{bounds.x(), bounds.y(), bounds.width(), bounds.height()}},
           {"边线", List{line, lineColor, lineWidth}},
           {"填充", List{fill, color, pattern, patternColor, imageMode}},
           {"对齐", List{alignX, alignY}},
           {"旋转", angle},
           {"阴影", List{shadow, shadowColor, shadowWidth}},
           {"文本", caption},
           {"字体", List{family, fontSize, textColor, bold, italic, underline, strike}},
           {"锁定", locked},
           {"翻转", List{flipX, flipY}},
           {"链接文档", link}};
    if (!imageBytes.isEmpty())
        j["底图"] = QString::fromLatin1(imageBytes.toBase64());
    if (!pathBytes.isEmpty())
        j["绘图数据"] = QString::fromLatin1(pathBytes.toBase64());
    if (!children.isEmpty()) {
        List group;
        for (auto &c : children)
            group << c->store();
        j["组合"] = group;
    }
    return j;
}
bool Figure::restore(const Json &j, int depth, int &remaining, qint64 &pixels) {
    if (--remaining < 0 || depth > maxDepth)
        return false;
    kind = j["类型"].toInt(-2);
    if (kind < -1 || kind > lastType)
        return false;
    auto r = j["区域"].toArray();
    if (r.size() != 4 || !std::all_of(r.constBegin(), r.constEnd(), [](auto n) { return n.isDouble(); }))
        return false;
    bounds = {r.at(0).toDouble(), r.at(1).toDouble(), r.at(2).toDouble(), r.at(3).toDouble()};
    if (!validRect(bounds))
        return false;
    auto pen = j["边线"].toArray(), brush = j["填充"].toArray(), align = j["对齐"].toArray();
    auto shade = j["阴影"].toArray(), font = j["字体"].toArray(), flip = j["翻转"].toArray();
    line = pen.at(0).toInt(1);
    lineColor = pen.at(1).toInt(0xffffff);
    lineWidth = pen.at(2).toInt();
    fill = brush.at(0).toInt(1);
    color = brush.at(1).toInt(0xffffff);
    pattern = brush.at(2).toInt();
    patternColor = brush.at(3).toInt(0xffffff);
    imageMode = brush.at(4).toInt();
    alignX = align.at(0).toInt();
    alignY = align.at(1).toInt();
    angle = j["旋转"].toInt();
    shadow = shade.at(0).toInt();
    shadowColor = shade.at(1).toInt(0x808080);
    shadowWidth = shade.at(2).toInt(2);
    caption = j["文本"].toString();
    family = font.at(0).toString("宋体");
    fontSize = font.at(1).toInt(10);
    textColor = font.at(2).toInt();
    bold = font.at(3).toBool();
    italic = font.at(4).toBool();
    underline = font.at(5).toBool();
    strike = font.at(6).toBool();
    flipX = flip.at(0).toBool();
    flipY = flip.at(1).toBool();
    locked = j["锁定"].toBool();
    link = j["链接文档"].toInt(-1);
    if (line < 0 || line > 6 || lineWidth < 0 || lineWidth > 1024 || fill < 0 || fill > 4 || pattern < 0 ||
        pattern > 53 || imageMode < 0 || imageMode > 12 || alignX < 0 || alignX > 3 || alignY < 0 ||
        alignY > 3 || shadow < 0 || shadow > 8 || shadowWidth < 0 || shadowWidth > 32768 || fontSize < 0 ||
        fontSize > 1024)
        return false;
    if (j.contains("底图")) {
        imageBytes = QByteArray::fromBase64(j["底图"].toString().toLatin1());
        image = decodeImage(imageBytes);
        pixels -= qint64(image.width()) * image.height();
        if (image.isNull() || pixels < 0)
            return false;
    }
    if (j.contains("绘图数据")) {
        pathBytes = QByteArray::fromBase64(j["绘图数据"].toString().toLatin1());
        path = customPath(pathBytes);
        if (path.isEmpty())
            return false;
    }
    for (auto item : j["组合"].toArray()) {
        auto child = std::make_shared<Figure>();
        if (!child->restore(item.toObject(), depth + 1, remaining, pixels))
            return false;
        children << child;
    }
    return (kind == -1) == !children.isEmpty();
}

QTransform posture(const Figure &s, QRectF box) {
    QTransform t;
    auto center = box.center();
    t.translate(center.x(), center.y());
    t.rotate((s.angle % 3600) / 10.);
    t.scale(s.flipX ? -1 : 1, s.flipY ? -1 : 1);
    return t.translate(-center.x(), -center.y());
}
void picture(QPainter &p, const Figure &s, const QPainterPath &path, QRectF box) {
    if (s.image.isNull())
        return;
    p.save();
    p.setClipPath(path, Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto size = QSizeF(s.image.size());
    if (!s.imageMode)
        p.drawImage(box, s.image);
    else if (s.imageMode <= 9) {
        auto left = box.x() + (box.width() - size.width()) * ((s.imageMode - 1) % 3) / 2;
        auto top = box.y() + (box.height() - size.height()) * ((s.imageMode - 1) / 3) / 2;
        p.drawImage(QPointF(left, top), s.image);
    } else if (s.imageMode == 12) {
        size.scale(box.size(), Qt::KeepAspectRatio);
        p.drawImage(QRectF(box.center() - QPointF(size.width() / 2, size.height() / 2), size), s.image);
    } else {
        QBrush brush(s.image);
        if (s.imageMode == 11) {
            auto scale = qMin(box.width() / size.width(), box.height() / size.height());
            brush.setTransform(QTransform::fromScale(scale, scale));
        }
        p.setBrushOrigin(box.topLeft());
        p.fillRect(box, brush);
    }
    p.restore();
}

class FigureView final : public QAbstractScrollArea {
    int current = 0, background = defaultColor, border = 3, rate = 100;
    bool scrolling = true, editable = false, textEditable = true, context = true;
    QPoint anchor;
    QVector<QPair<std::weak_ptr<Figure>, QRectF>> drag;
    std::weak_ptr<Figure> hover, editing;
    QPointer<QPlainTextEdit> editor;
    bool resizing = false;
    QByteArray original;
    QVector<Doc> docs;
    QPoint offset() const { return {horizontalScrollBar()->value(), verticalScrollBar()->value()}; }
    void updateFrame();
    void draw(QPainter &p, const Figure &s, bool nested = false);
    int hit(QPoint pos) const;
    void notify(const QString &name, int index);
    void setHover(int index);
    void edit(FigureRef s);
    void finish(bool save = true);
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *ev) override;
    void mouseMoveEvent(QMouseEvent *ev) override;
    void mousePressEvent(QMouseEvent *ev) override;
    void mouseReleaseEvent(QMouseEvent *ev) override;
    void mouseDoubleClickEvent(QMouseEvent *ev) override;
    void contextMenuEvent(QContextMenuEvent *ev) override;
    void keyPressEvent(QKeyEvent *ev) override;
    bool viewportEvent(QEvent *ev) override;
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void scrollContentsBy(int, int) override;

public:
    const bool single;
    QHash<QString, EventHandler> events;
    FigureView(bool one, const Json &settings, QWidget *parent);
    ~FigureView() override { finish(false); }
    Doc document() const { return docs.value(current); }
    void changeDoc(int index);
    void refresh(bool changed = true);
    double zoom() const { return rate / 100.; }
    QTransform toPixels() const {
        return QTransform::fromScale(zoom() * logicalDpiX() / 254., zoom() * logicalDpiY() / 254.);
    }
    QRectF pixels(const Figure &s) const {
        if (single)
            return QRectF(viewport()->rect()).adjusted(.5, .5, -.5, -.5);
        return toPixels().mapRect(s.bounds);
    }
    QRectF realRect(const Figure &s, bool px) const;
    void moveFigure(Figure &s, QRectF area, bool px);
    std::optional<QString> read(const QString &key) const;
    bool write(const QString &key, const QString &value);
    QByteArray data() const;
    bool restore(const QByteArray &bytes);
    std::optional<QVariant> command(int op, const QVariantList &args);
};

struct FigureInterface final : NativeObject {
    QPointer<FigureView> owner;
    std::weak_ptr<Document> document;
    QVector<std::weak_ptr<Figure>> targets;
    FigureInterface() = default;
    FigureInterface(FigureView *view, const Shapes &items) : owner(view), document(view->document()) {
        set(items);
    }
    FigureInterface *clone() const override { return new FigureInterface(*this); }
    void set(const Shapes &items) {
        targets.clear();
        for (const auto &s : items)
            targets << s;
    }
    Shapes all() const {
        Shapes result;
        if (!owner || document.expired())
            return result;
        for (const auto &ref : targets)
            if (auto s = ref.lock())
                result << s;
        return result;
    }
    FigureRef first() const {
        return !owner || document.expired() || targets.isEmpty() ? FigureRef{} : targets.first().lock();
    }
    template <class F> bool apply(F update) {
        auto items = all();
        if (items.isEmpty())
            return false;
        for (auto &s : items)
            update(*s);
        owner->refresh();
        return true;
    }
    void action(int op, int value = 0);
};

FigureView::FigureView(bool one, const Json &settings, QWidget *parent)
    : QAbstractScrollArea(parent), single(one) {
    auto doc = std::make_shared<Document>();
    doc->name = "文档1";
    docs << doc;
    if (single) {
        doc->items << std::make_shared<Figure>();
        border = 0;
        scrolling = false;
        textEditable = false;
        context = false;
    }
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    updateFrame();
    auto raw = QByteArray::fromBase64(settings["原属性"].toString().toLatin1());
    if (!raw.isEmpty() && !restore(raw))
        original = raw;
    auto key = single ? "基本属性" : "文档属性";
    if (settings.contains(key))
        restore(QByteArray::fromBase64(settings[key].toString().toLatin1()));
    for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
        // The form discriminator and the standalone shape property are both 类型.
        if (it.key() == "类型" && it.value().toString() == "图形")
            continue;
        if (it.key() != "原属性" && it.key() != key)
            write(it.key(), it.value().toVariant().toString());
    }
    refresh(false);
}
void FigureView::updateFrame() {
    static const int styles[]{QFrame::NoFrame,
                              int(QFrame::StyledPanel) | QFrame::Sunken,
                              int(QFrame::StyledPanel) | QFrame::Raised,
                              int(QFrame::Panel) | QFrame::Sunken,
                              int(QFrame::Box) | QFrame::Raised,
                              int(QFrame::Box) | QFrame::Plain};
    setFrameStyle(styles[border]);
    auto policy = scrolling ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    setHorizontalScrollBarPolicy(policy);
    setVerticalScrollBarPolicy(policy);
}
void FigureView::refresh(bool changed) {
    if (changed)
        original.clear();
    auto doc = document();
    QSize extent;
    if (scrolling && doc)
        for (const auto &s : doc->items) {
            auto r = pixels(*s);
            auto box = posture(*s, r).mapRect(r);
            extent = extent.expandedTo(QSize(qCeil(box.right() + 8), qCeil(box.bottom() + 8)));
        }
    auto updateAxis = [](QScrollBar *bar, int range, int span) {
        bar->setPageStep(span);
        bar->setRange(0, qMax(0, range - span));
    };
    updateAxis(horizontalScrollBar(), extent.width(), viewport()->width());
    updateAxis(verticalScrollBar(), extent.height(), viewport()->height());
    viewport()->update();
}
void FigureView::changeDoc(int index) {
    if (index < 0 || index >= docs.size() || current == index)
        return;
    finish();
    drag.clear();
    hover.reset();
    current = index;
    horizontalScrollBar()->setValue(0);
    verticalScrollBar()->setValue(0);
    refresh(false);
}
QRectF FigureView::realRect(const Figure &s, bool px) const {
    if (single)
        return px ? QRectF(geometry()) : toPixels().inverted().mapRect(geometry());
    return px ? pixels(s) : s.bounds;
}
void FigureView::moveFigure(Figure &s, QRectF area, bool px) {
    if (!validRect(area))
        return;
    if (single)
        setGeometry((px ? area : toPixels().mapRect(area)).toRect());
    else
        s.place(px ? toPixels().inverted().mapRect(area) : area);
}
void FigureView::draw(QPainter &p, const Figure &s, bool nested) {
    auto box = pixels(s);
    if (box.isEmpty())
        return;
    auto t = posture(s, box);
    p.save();
    p.setWorldTransform(t, true);
    if (!s.children.isEmpty()) {
        for (const auto &child : s.children)
            draw(p, *child, true);
    } else {
        auto geom = outline(s.kind, s.path);
        geom.transform(stretch({0, 0, 100, 100}, box));
        auto &path = geom.body;
        if (s.shadow) {
            static const QPoint directions[] = {{0, 0}, {-1, -1}, {0, -1}, {1, -1}, {1, 0},
                                                {1, 1}, {0, 1},   {-1, 1}, {-1, 0}};
            p.save();
            p.translate(QPointF(directions[s.shadow]) * s.shadowWidth * zoom());
            auto color = rgbOf(s.shadowColor);
            p.fillPath(path, color);
            p.strokePath(geom.lines, QPen(color, 1));
            p.restore();
        }
        if (s.fill <= 1)
            p.fillPath(path, rgbOf(s.color));
        if (s.fill == 2)
            p.fillPath(path, hatch(s.pattern, s.color, s.patternColor));
        if (s.fill == 3)
            picture(p, s, path, box);
        if (s.line) {
            static const Qt::PenStyle styles[]{Qt::NoPen,         Qt::SolidLine, Qt::SolidLine,
                                               Qt::DashLine,      Qt::DotLine,   Qt::DashDotLine,
                                               Qt::DashDotDotLine};
            QPen pen(rgbOf(s.lineColor), s.lineWidth * zoom() * logicalDpiX() / 72., styles[s.line],
                     s.line == 1 ? Qt::RoundCap : Qt::SquareCap, Qt::RoundJoin);
            p.strokePath(path, pen);
            p.strokePath(geom.lines, pen);
        }
        if (!s.caption.isEmpty()) {
            auto font = s.font();
            font.setPointSizeF(qMax(1., s.fontSize * zoom()));
            p.setFont(font);
            p.setPen(rgbOf(s.textColor));
            int flags = s.alignX == 1 ? Qt::AlignLeft : s.alignX == 3 ? Qt::AlignRight : Qt::AlignHCenter;
            flags |= s.alignY == 1 ? Qt::AlignTop : s.alignY == 3 ? Qt::AlignBottom : Qt::AlignVCenter;
            p.drawText(box.adjusted(2, 1, -2, -1), flags | Qt::TextWordWrap, s.caption);
        }
    }
    if (s.selected && !nested && !single) {
        QColor accent = s.locked ? QColor(107, 107, 107) : palette().highlight().color();
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(accent, 1, Qt::DashLine));
        p.drawRect(box.adjusted(-2, -2, 2, 2));
        p.setPen(accent);
        p.setBrush(Qt::white);
        for (auto pt : {box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight()})
            p.drawRect(QRectF(pt - QPointF(2, 2), QSizeF(5, 5)));
    }
    p.restore();
}
void FigureView::paintEvent(QPaintEvent *) {
    QPainter p(viewport());
    p.fillRect(viewport()->rect(),
               background == defaultColor ? palette().window() : QBrush(rgbOf(background)));
    auto doc = document();
    if (!doc)
        return;
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(-offset());
    auto clip = QRectF(viewport()->rect().translated(offset()));
    for (auto &s : doc->items) {
        auto r = pixels(*s);
        double extra = 8 + zoom() * (s->shadowWidth + s->lineWidth * logicalDpiX() / 72.);
        if (posture(*s, r).mapRect(r).adjusted(-extra, -extra, extra, extra).intersects(clip))
            draw(p, *s);
    }
}
void FigureView::resizeEvent(QResizeEvent *ev) {
    QAbstractScrollArea::resizeEvent(ev);
    refresh(false);
}
void FigureView::scrollContentsBy(int dx, int dy) {
    if (editor)
        editor->move(editor->pos() + QPoint(dx, dy));
    viewport()->update();
}
std::optional<QString> FigureView::read(const QString &key) const {
    auto doc = document();
    if (single) {
        if (key == "类型")
            return QString::number(doc->items.first()->kind);
        if (key == "底色")
            return QString::number(background);
    } else {
        if (key == "文档个数")
            return QString::number(docs.size());
        if (key == "文档索引")
            return QString::number(current);
        if (key == "图形个数")
            return QString::number(doc ? doc->items.size() : 0);
        if (key == "背景颜色")
            return QString::number(background);
        if (key == "边框")
            return QString::number(border);
        if (key == "显示比例")
            return QString::number(rate);
        if (key == "允许滚动")
            return scrolling ? "真" : "假";
        if (key == "允许编辑")
            return editable ? "真" : "假";
        if (key == "允许编辑文本")
            return textEditable ? "真" : "假";
        if (key == "允许右键菜单")
            return context ? "真" : "假";
    }
    return std::nullopt;
}
bool FigureView::write(const QString &key, const QString &value) {
    int n = value.toInt();
    if (single) {
        if (key == "类型") {
            if (n >= 0 && n <= lastType) {
                auto s = document()->items.first();
                s->kind = n;
                s->children.clear();
                original.clear();
            }
        } else if (key == "底色")
            background = n;
        else
            return false;
    } else if (key == "文档索引")
        changeDoc(n);
    else if (key == "背景颜色")
        background = n;
    else if (key == "边框") {
        border = qBound(0, n, 5);
        updateFrame();
    } else if (key == "允许滚动") {
        scrolling = truth(value);
        updateFrame();
    } else if (key == "显示比例") {
        if (n > 0 && n <= 3200)
            rate = n;
    } else if (key == "允许编辑")
        editable = truth(value);
    else if (key == "允许编辑文本")
        textEditable = truth(value);
    else if (key == "允许右键菜单")
        context = truth(value);
    else
        return false;
    refresh(false);
    return true;
}
QByteArray FigureView::data() const {
    if (!original.isEmpty())
        return original;
    Json root{{"版本", 1}, {"格式", single ? "图形" : "图形窗口"}};
    if (single)
        root["图形"] = document()->items.first()->store();
    else {
        List list;
        for (auto &d : docs) {
            List objects;
            for (auto &s : d->items)
                objects.append(s->store());
            list.append(Json{{"名称", d->name}, {"图形", objects}});
        }
        root["文档"] = list;
        root["文档索引"] = current;
    }
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
bool FigureView::restore(const QByteArray &bytes) {
    if (bytes.size() > 64 * 1024 * 1024)
        return false;
    auto root = QJsonDocument::fromJson(bytes).object();
    if (root["版本"].toInt() != 1 || root["格式"].toString() != (single ? "图形" : "图形窗口"))
        return false;
    int remaining = maxFigures;
    qint64 pixels = 32000000;
    QVector<Doc> result;
    int index = 0;
    if (single) {
        auto s = std::make_shared<Figure>();
        if (!s->restore(root["图形"].toObject(), 0, remaining, pixels) || s->kind < 0)
            return false;
        *document()->items.first() = *s;
    } else {
        if (!root["文档"].isArray() || root["文档"].toArray().size() > 4096)
            return false;
        for (auto d : root["文档"].toArray()) {
            auto json = d.toObject();
            if (!json["图形"].isArray())
                return false;
            auto doc = std::make_shared<Document>();
            doc->name = json["名称"].toString();
            for (auto item : json["图形"].toArray()) {
                auto s = std::make_shared<Figure>();
                if (!s->restore(item.toObject(), 0, remaining, pixels))
                    return false;
                doc->items << s;
            }
            result << doc;
        }
        index = root["文档索引"].toInt();
        if (result.isEmpty())
            index = -1;
        else if (index < 0 || index >= result.size())
            return false;
        docs = std::move(result);
        current = index;
    }
    finish(false);
    drag.clear();
    hover.reset();
    refresh();
    return true;
}
std::optional<QVariant> FigureView::command(int op, const QVariantList &args) {
    auto doc = document();
    auto index = args.value(0).toInt();
    switch (op) {
        case 20: {
            if (single || docs.size() >= 4096)
                return -1;
            auto pos = args.value(1).isValid() ? args[1].toInt() : docs.size();
            if (pos < 0 || pos > docs.size())
                pos = docs.size();
            auto added = std::make_shared<Document>();
            added->name =
                args.value(0).isValid() ? args[0].toString() : "文档" + QString::number(docs.size() + 1);
            docs.insert(pos, added);
            if (current >= pos || current < 0)
                ++current;
            refresh();
            return pos;
        }
        case 22:
            if (single || index < 0 || index >= docs.size())
                return false;
            finish();
            drag.clear();
            hover.reset();
            docs.removeAt(index);
            if (current > index || current >= docs.size())
                --current;
            refresh();
            return true;
        case 25:
        case 40: {
            Shapes items;
            if (doc) {
                auto indices = args.value(0).type() == QVariant::List ? args.at(0).toList()
                                                                      : QVariantList{op == 40 ? 0 : index};
                QSet<int> seen;
                for (auto entry : indices) {
                    auto id = entry.toInt();
                    if (id >= 0 && id < doc->items.size() && !seen.contains(id)) {
                        items << doc->items[id];
                        seen.insert(id);
                    }
                }
            }
            return QVariant::fromValue<void *>(static_cast<Object *>(new FigureInterface(this, items)));
        }
        case 26: {
            int kind = args.value(0).isValid() ? index : 3;
            if (single || !doc || kind < 0 || kind > lastType || doc->items.size() >= maxFigures)
                return -1;
            auto s = std::make_shared<Figure>();
            s->kind = kind;
            doc->items << s;
            refresh();
            return doc->items.size() - 1;
        }
        case 27:
            return drawingUnits(viewport()->width(), 3, 1, *this);
        case 28:
            return drawingUnits(viewport()->height(), 4, 1, *this);
        case 29:
        case 30: {
            QVariantList result;
            if (doc)
                for (int i = 0; i < doc->items.size(); ++i)
                    if (op == 29 || doc->items[i]->selected)
                        result << i;
            return result;
        }
        case 39:
        case 41:
            refresh(false);
            return QVariant();
        default:
            return std::nullopt;
    }
}

int FigureView::hit(QPoint pos) const {
    auto doc = document();
    if (!doc)
        return -1;
    for (int i = doc->items.size() - 1; i >= 0; --i) {
        const auto &s = *doc->items[i];
        auto box = pixels(s);
        auto p = posture(s, box).inverted().map(QPointF(pos + offset()));
        auto radius = qMax(4., s.lineWidth * zoom() * logicalDpiX() / 144.);
        if (!box.adjusted(-radius, -radius, radius, radius).contains(p))
            continue;
        if (s.selected || s.kind < 0)
            return i;
        auto geometry = outline(s.kind, s.path);
        geometry.transform(stretch({0, 0, 100, 100}, box));
        if (geometry.body.contains(p))
            return i;
        QPainterPathStroker stroker;
        stroker.setWidth(2 * radius);
        if (stroker.createStroke(geometry.lines).contains(p) ||
            stroker.createStroke(geometry.body).contains(p))
            return i;
    }
    return -1;
}
void FigureView::notify(const QString &name, int index) {
    auto handler = events.value(name);
    if (handler && index >= 0) {
        QVariantList args{index};
        handler(&args);
    }
}
void FigureView::setHover(int index) {
    auto doc = document();
    if (!doc) {
        hover.reset();
        return;
    }
    auto previous = hover.lock(), next = doc->items.value(index);
    if (previous == next)
        return;
    hover = next;
    QPointer<FigureView> self(this);
    if (previous)
        notify("图形鼠标离开", doc->items.indexOf(previous));
    if (self && next && doc == document())
        notify("图形鼠标进入", doc->items.indexOf(next));
}
bool FigureView::viewportEvent(QEvent *ev) {
    if (ev->type() == QEvent::Leave) {
        QPointer<FigureView> self(this);
        setHover(-1);
        if (!self)
            return true;
    }
    return QAbstractScrollArea::viewportEvent(ev);
}
void FigureView::mousePressEvent(QMouseEvent *ev) {
    auto doc = document();
    if (!doc || single)
        return;
    finish();
    auto index = hit(ev->pos());
    auto s = doc->items.value(index);
    if (editable && (ev->button() == Qt::LeftButton || ev->button() == Qt::RightButton)) {
        bool add = ev->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
        if (!add && (!s || !s->selected))
            doc->deselect();
        if (s)
            s->selected = add ? !s->selected : true;
        drag.clear();
        if (s && s->selected && !s->locked && ev->button() == Qt::LeftButton) {
            anchor = ev->pos() + offset();
            auto r = pixels(*s);
            resizing = (posture(*s, r).map(r.bottomRight()) - anchor).manhattanLength() <= 9;
            for (auto &item : doc->items)
                if (item->selected && !item->locked && (!resizing || item == s))
                    drag.append({item, item->bounds});
        }
        viewport()->update();
    }
    if (ev->button() == Qt::LeftButton)
        notify("图形鼠标左键被单击", index);
}
void FigureView::mouseMoveEvent(QMouseEvent *ev) {
    if (single)
        return;
    if (!drag.isEmpty()) {
        auto delta = toPixels().inverted().map(QPointF(ev->pos() + offset() - anchor));
        for (auto &entry : drag)
            if (auto s = entry.first.lock()) {
                if (s->locked)
                    continue;
                auto box = entry.second;
                if (resizing)
                    box.setSize({qMax(1., box.width() + delta.x()), qMax(1., box.height() + delta.y())});
                else
                    box.translate(delta);
                s->place(box);
            }
        refresh();
    }
    auto index = hit(ev->pos());
    auto doc = document();
    auto s = doc ? doc->items.value(index) : FigureRef{};
    if (editable && s && s->selected && !s->locked) {
        auto r = pixels(*s);
        bool handle = (posture(*s, r).map(r.bottomRight()) - ev->pos() - offset()).manhattanLength() <= 9;
        viewport()->setCursor(handle ? Qt::SizeFDiagCursor : Qt::SizeAllCursor);
    } else
        viewport()->unsetCursor();
    QPointer<FigureView> self(this);
    setHover(index);
    if (self && s && doc == document())
        notify("图形鼠标位置被移动", doc->items.indexOf(s));
}
void FigureView::mouseReleaseEvent(QMouseEvent *ev) {
    drag.clear();
    if (!single && ev->button() == Qt::LeftButton)
        notify("图形鼠标左键被放开", hit(ev->pos()));
}
void FigureView::mouseDoubleClickEvent(QMouseEvent *ev) {
    auto doc = document();
    if (!doc || single || ev->button() != Qt::LeftButton)
        return;
    auto item = doc->items.value(hit(ev->pos()));
    if (!item)
        return;
    drag.clear();
    if (item->link >= 0)
        changeDoc(item->link);
    else if (textEditable && !item->locked && item->kind >= 0)
        edit(item);
}
void FigureView::edit(FigureRef s) {
    finish();
    editing = s;
    editor = new QPlainTextEdit(s->caption, viewport());
    auto rect = pixels(*s).translated(-offset()).toRect();
    rect.setSize(rect.size().expandedTo({60, 32}));
    editor->setGeometry(rect.intersected(viewport()->rect()));
    editor->setFont(s->font());
    editor->installEventFilter(this);
    editor->show();
    editor->selectAll();
    editor->setFocus();
}
void FigureView::finish(bool save) {
    if (!editor)
        return;
    auto input = editor.data();
    auto s = editing.lock();
    editor.clear();
    editing.reset();
    input->removeEventFilter(this);
    if (s && save)
        s->caption = input->toPlainText();
    input->hide();
    input->deleteLater();
    if (save)
        refresh();
}
bool FigureView::eventFilter(QObject *obj, QEvent *ev) {
    if (editor && obj == editor) {
        if (ev->type() == QEvent::FocusOut)
            finish();
        if (ev->type() == QEvent::KeyPress) {
            auto key = static_cast<QKeyEvent *>(ev);
            if (key->key() == Qt::Key_Escape ||
                (key->key() == Qt::Key_Return && (key->modifiers() & Qt::ControlModifier))) {
                finish(key->key() != Qt::Key_Escape);
                return true;
            }
        }
    }
    return QAbstractScrollArea::eventFilter(obj, ev);
}
void FigureView::keyPressEvent(QKeyEvent *event) {
    auto doc = document();
    if (!editable || single || !doc) {
        QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    auto selected = doc->selected();
    FigureInterface control(this, selected);
    if (event->matches(QKeySequence::SelectAll)) {
        control.set(doc->items);
        control.action(103);
    } else if (event->matches(QKeySequence::Copy))
        control.action(105);
    else if (event->matches(QKeySequence::Paste))
        control.action(106);
    else if (event->matches(QKeySequence::Cut))
        control.action(108);
    else if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace)
        control.action(107);
    else if (event->key() == Qt::Key_Escape) {
        doc->deselect();
        refresh(false);
    } else if (event->key() == Qt::Key_F2 && textEditable && !selected.isEmpty() &&
               !selected.first()->locked)
        edit(selected.first());
    else {
        int dir = event->key() == Qt::Key_Up      ? 1
                  : event->key() == Qt::Key_Down  ? 2
                  : event->key() == Qt::Key_Left  ? 3
                  : event->key() == Qt::Key_Right ? 4
                                                  : 0;
        if (dir)
            control.action(113, dir + ((event->modifiers() & Qt::ShiftModifier) ? 4 : 0));
        else
            QAbstractScrollArea::keyPressEvent(event);
    }
}
void FigureView::contextMenuEvent(QContextMenuEvent *ev) {
    if (!context || single || !document())
        return;
    auto menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto add = [&](const QString &name, int op, int value = 0) {
        auto action = menu->addAction(name);
        action->setEnabled((editable || op == 105) && (op == 106 || !document()->selected().isEmpty()));
        connect(action, &QAction::triggered, this, [this, op, value] {
            if (auto d = document())
                FigureInterface(this, d->selected()).action(op, value);
        });
    };
    add("剪切", 108);
    add("复制", 105);
    add("粘贴", 106);
    add("删除", 107);
    menu->addSeparator();
    add("移到顶层", 111, 1);
    add("移到底层", 111, 2);
    add("组合", 116);
    add("分解", 117);
    add("锁定", 109);
    add("取消锁定", 110);
    menu->popup(ev->globalPos());
}
int depthOf(const Figure &s) {
    int depth = 0;
    for (auto &c : s.children)
        depth = qMax(depth, 1 + depthOf(*c));
    return depth;
}
void FigureInterface::action(int op, int value) {
    auto d = document.lock();
    if (!owner || !d)
        return;
    auto items = all();
    if (op == 64 || op == 102) {
        owner->refresh(false);
        return;
    }
    if (op == 115) {
        if (!items.isEmpty())
            owner->changeDoc(items.first()->link);
        return;
    }
    if (op == 109 || op == 110) {
        apply([&](Figure &s) { s.locked = op == 109; });
        return;
    }
    if (op == 103) {
        d->deselect();
        for (auto &item : items)
            item->selected = true;
        owner->refresh(false);
        return;
    }
    if (op == 105 || op == 108) {
        if (items.isEmpty())
            return;
        List copy;
        for (auto &s : items)
            copy << s->store();
        auto mime = new QMimeData;
        mime->setData(mimeType, QJsonDocument(copy).toJson(QJsonDocument::Compact));
        QApplication::clipboard()->setMimeData(mime);
        if (op == 105 || !owner)
            return;
    }
    if (owner->single)
        return;
    auto &objects = d->items;
    if (op == 106) {
        auto mime = QApplication::clipboard()->mimeData();
        if (!mime || !mime->hasFormat(mimeType))
            return;
        const auto bytes = mime->data(mimeType);
        if (bytes.size() > 64 * 1024 * 1024)
            return;
        auto list = QJsonDocument::fromJson(bytes).array();
        if (list.isEmpty())
            return;
        int remaining = maxFigures - objects.size();
        qint64 pixels = 32000000;
        Shapes added;
        for (auto item : list) {
            auto s = std::make_shared<Figure>();
            if (!s->restore(item.toObject(), 0, remaining, pixels))
                return;
            s->place(s->bounds.translated(10, 10));
            s->selected = true;
            added << s;
        }
        d->deselect();
        objects += added;
        set(added);
        owner->refresh();
        return;
    }
    QSet<Figure *> selected;
    for (auto &s : items)
        if (!s->locked)
            selected.insert(s.get());
    if (selected.isEmpty())
        return;
    auto wanted = [&](const FigureRef &s) {
        return selected.contains(s.get());
    };
    if (op == 107 || op == 108) {
        objects.erase(std::remove_if(objects.begin(), objects.end(), wanted), objects.end());
    } else if (op == 111 && (value == 1 || value == 2)) {
        std::stable_partition(objects.begin(), objects.end(),
                              [&](const auto &item) { return wanted(item) == (value == 2); });
    } else if (op == 112 && value >= 1 && value <= 6) {
        auto anchor = items.first()->bounds;
        for (const auto &s : items)
            if (!s->locked) {
                auto r = s->bounds;
                if (value == 1)
                    r.moveTop(anchor.top());
                if (value == 2)
                    r.moveBottom(anchor.bottom());
                if (value == 3)
                    r.moveLeft(anchor.left());
                if (value == 4)
                    r.moveRight(anchor.right());
                if (value == 5)
                    r.setWidth(anchor.width());
                if (value == 6)
                    r.setHeight(anchor.height());
                s->place(r);
            }
    } else if (op == 113 && value >= 1 && value <= 8) {
        for (auto &s : items)
            if (!s->locked) {
                auto r = owner->pixels(*s);
                auto delta = value % 2 ? -1 : 1;
                if (value <= 2)
                    r.translate(0, delta);
                else if (value <= 4)
                    r.translate(delta, 0);
                else if (value <= 6)
                    r.setHeight(qMax(1., r.height() + delta));
                else
                    r.setWidth(qMax(1., r.width() + delta));
                owner->moveFigure(*s, r, true);
            }
    } else if (op == 114 && (value == 1 || value == 2)) {
        for (auto &s : items)
            if (!s->locked) {
                if (value == 1)
                    s->flipX = !s->flipX;
                else
                    s->flipY = !s->flipY;
            }
    } else if (op == 116) {
        auto group = std::make_shared<Figure>();
        group->kind = -1;
        group->bounds = {};
        group->selected = true;
        for (auto &s : objects)
            if (wanted(s)) {
                if (depthOf(*s) >= maxDepth)
                    return;
                group->bounds = group->bounds.united(s->bounds);
                group->children << s;
            }
        if (group->children.size() < 2 || !validRect(group->bounds))
            return;
        for (auto &s : group->children)
            s->selected = false;
        objects.erase(std::remove_if(objects.begin(), objects.end(), wanted), objects.end());
        objects << group;
        set({group});
    } else if (op == 117) {
        Shapes result, children;
        for (auto &s : objects) {
            if (!wanted(s) || s->children.isEmpty()) {
                result << s;
                continue;
            }
            auto matrix = posture(*s, s->bounds);
            for (auto child : s->children) {
                auto area = child->bounds;
                area.moveCenter(matrix.map(area.center()));
                child->place(area);
                child->angle =
                    ((s->angle % 3600) + (s->flipX != s->flipY ? -1 : 1) * (child->angle % 3600)) % 3600;
                child->flipX ^= s->flipX;
                child->flipY ^= s->flipY;
                child->selected = true;
                result << child;
                children << child;
            }
        }
        if (!children.isEmpty()) {
            objects = std::move(result);
            set(children);
        }
    }
    owner->refresh();
}

using Interface = FigureInterface;
template <class T> void output(T *ptr, int value) {
    if (ptr)
        *ptr = T(value);
}
bool setArea(Interface *control, bool pixels, i32 x, i32 hasX, i32 y, i32 hasY, i32 w, i32 hasW, i32 h,
             i32 hasH) {
    auto list = control->all();
    if (list.isEmpty())
        return false;
    QVector<QRectF> areas;
    for (auto &s : list) {
        auto box = control->owner->realRect(*s, pixels);
        if (hasX)
            box.moveLeft(x);
        if (hasY)
            box.moveTop(y);
        if (hasW)
            box.setWidth(w);
        if (hasH)
            box.setHeight(h);
        if (!validRect(box) || (pixels && !validRect(control->owner->toPixels().inverted().mapRect(box))))
            return false;
        areas << box;
    }
    for (int i = 0; i < list.size(); ++i)
        control->owner->moveFigure(*list[i], areas[i], pixels);
    control->owner->refresh();
    return true;
}
bool getArea(Interface *control, bool pixels, i32 *x, i32 *y, i32 *w, i32 *h) {
    auto s = control->first();
    if (!s)
        return false;
    auto box = control->owner->realRect(*s, pixels);
    output(x, qRound(box.x()));
    output(y, qRound(box.y()));
    output(w, qRound(box.width()));
    output(h, qRound(box.height()));
    return true;
}
} // namespace

QWidget *makeFigures(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "图形窗口" || kind == "图形")
        return new FigureView(kind == "图形", settings, parent);
    return nullptr;
}
bool bindFigures(QObject *object, const QString &event, EventHandler handler) {
    static const QSet<QString> names{"图形鼠标位置被移动", "图形鼠标进入", "图形鼠标离开",
                                     "图形鼠标左键被单击", "图形鼠标左键被放开"};
    auto view = dynamic_cast<FigureView *>(object);
    if (!view || view->single || !names.contains(event))
        return false;
    view->events[event] = std::move(handler);
    return true;
}
std::optional<QString> readFigures(QObject *object, const QString &key) {
    if (auto view = dynamic_cast<FigureView *>(object))
        return view->read(key);
    return std::nullopt;
}
bool writeFigures(QObject *object, const QString &key, const QString &value) {
    auto view = dynamic_cast<FigureView *>(object);
    return view && view->write(key, value);
}
std::optional<QByteArray> readFiguresBytes(QObject *object, const QString &key) {
    auto view = dynamic_cast<FigureView *>(object);
    if (view && key == (view->single ? "基本属性" : "文档属性"))
        return view->data();
    return std::nullopt;
}
bool writeFiguresBytes(QObject *object, const QString &key, const QByteArray &value) {
    auto view = dynamic_cast<FigureView *>(object);
    if (!view || key != (view->single ? "基本属性" : "文档属性"))
        return false;
    view->restore(value);
    return true;
}
std::optional<QVariant> figuresCommand(QObject *object, int op, const QVariantList &args) {
    if (auto view = dynamic_cast<FigureView *>(object))
        return view->command(op, args);
    return std::nullopt;
}

extern "C" {
Object *e_figure_graphics() {
    return new Interface;
}
void e_figure_refresh(Interface *c) {
    c->action(64);
}
i32 e_figure_set_mm(Interface *c, i32 x, i32 a, i32 y, i32 b, i32 w, i32 d, i32 h, i32 e) {
    return setArea(c, false, x, a, y, b, w, d, h, e);
}
i32 e_figure_set_px(Interface *c, i32 x, i32 a, i32 y, i32 b, i32 w, i32 d, i32 h, i32 e) {
    return setArea(c, true, x, a, y, b, w, d, h, e);
}
i32 e_figure_get_mm(Interface *c, i32 *x, i32 *y, i32 *w, i32 *h) {
    return getArea(c, false, x, y, w, h);
}
i32 e_figure_get_px(Interface *c, i32 *x, i32 *y, i32 *w, i32 *h) {
    return getArea(c, true, x, y, w, h);
}
i32 e_figure_set_line(Interface *c, i32 type, i32 hasType, i32 color, i32 hasColor, i32 width,
                      i32 hasWidth) {
    if ((hasType && (type < 0 || type > 6)) || (hasWidth && (width < 0 || width > 1024)))
        return false;
    return c->apply([&](Figure &s) {
        if (hasType)
            s.line = type;
        if (hasColor)
            s.lineColor = color;
        if (hasWidth)
            s.lineWidth = width;
    });
}
i32 e_figure_get_line(Interface *c, i32 *type, i32 *color, i32 *width) {
    auto s = c->first();
    if (!s)
        return false;
    output(type, s->line);
    output(color, s->lineColor);
    output(width, s->lineWidth);
    return true;
}
i32 e_figure_set_align(Interface *c, i32 horizontal, i32 hx, i32 vertical, i32 vy) {
    if ((hx && (horizontal < 0 || horizontal > 3)) || (vy && (vertical < 0 || vertical > 3)))
        return false;
    return c->apply([&](Figure &s) {
        if (hx)
            s.alignX = horizontal;
        if (vy)
            s.alignY = vertical;
    });
}
i32 e_figure_get_align(Interface *c, i32 *x, i32 *y) {
    auto s = c->first();
    if (!s)
        return false;
    output(x, s->alignX);
    output(y, s->alignY);
    return true;
}
i32 e_figure_set_text(Interface *c, Object *value) {
    auto caption = str(value);
    return c->apply([&](Figure &s) { s.caption = caption; });
}
Object *e_figure_get_text(Interface *c) {
    auto s = c->first();
    return text(s ? s->caption : QString());
}
i32 e_figure_font(Interface *c, Object *font, i32 color, i32 hasColor) {
    auto raw = font ? encodeFont(font) : QByteArray{};
    return c->apply([&](Figure &s) {
        if (font) {
            auto f = logFont(raw, s.font());
            s.family = f.family();
            s.fontSize = f.pixelSize() > 0 ? qRound(f.pixelSize() * 72. / 96.) : f.pointSize();
            s.bold = f.bold();
            s.italic = f.italic();
            s.underline = f.underline();
            s.strike = f.strikeOut();
        }
        if (hasColor)
            s.textColor = color;
    });
}
i32 e_figure_set_font(Interface *c, Object *name, i32 size, i32 hasSize, i32 color, i32 hasColor, i32 bold,
                      i32 hasBold, i32 italic, i32 hasItalic, i32 underline, i32 hasUnderline, i32 strike,
                      i32 hasStrike) {
    if (hasSize && (size < 0 || size > 1024))
        return false;
    return c->apply([&](Figure &s) {
        if (name)
            s.family = str(name);
        if (hasSize)
            s.fontSize = size;
        if (hasColor)
            s.textColor = color;
        if (hasBold)
            s.bold = bold;
        if (hasItalic)
            s.italic = italic;
        if (hasUnderline)
            s.underline = underline;
        if (hasStrike)
            s.strike = strike;
    });
}
i32 e_figure_get_font(Interface *c, Object **name, i32 *size, i32 *color, quint8 *bold, quint8 *italic,
                      quint8 *underline, quint8 *strike) {
    auto s = c->first();
    if (!s)
        return false;
    replace(name, s->family);
    output(size, s->fontSize);
    output(color, s->textColor);
    output(bold, s->bold);
    output(italic, s->italic);
    output(underline, s->underline);
    output(strike, s->strike);
    return true;
}
i32 e_figure_set_angle(Interface *c, i32 angle, i32 present) {
    return c->apply([&](Figure &s) {
        if (present)
            s.angle = angle;
    });
}
i32 e_figure_get_angle(Interface *c, i32 *angle) {
    auto s = c->first();
    if (!s)
        return false;
    output(angle, s->angle);
    return true;
}
i32 e_figure_set_shadow(Interface *c, i32 dir, i32 hasDir, i32 color, i32 hasColor, i32 width,
                        i32 hasWidth) {
    if ((hasDir && (dir < 0 || dir > 8)) || (hasWidth && (width < 0 || width > 32768)))
        return false;
    return c->apply([&](Figure &s) {
        if (hasDir)
            s.shadow = dir;
        if (hasColor)
            s.shadowColor = color;
        if (hasWidth)
            s.shadowWidth = width;
    });
}
i32 e_figure_get_shadow(Interface *c, i32 *dir, i32 *color, i32 *width) {
    auto s = c->first();
    if (!s)
        return false;
    output(dir, s->shadow);
    output(color, s->shadowColor);
    output(width, s->shadowWidth);
    return true;
}
i32 e_figure_style(Interface *c, i32 type, i32 present) {
    if (present && (type < 0 || type > 4))
        return false;
    return c->apply([&](Figure &s) {
        if (present)
            s.fill = type;
    });
}
i32 e_figure_pattern(Interface *c, i32 pattern, i32 present) {
    if (present && (pattern < 0 || pattern > 53))
        return false;
    return c->apply([&](Figure &s) {
        if (present)
            s.pattern = pattern;
    });
}
i32 e_figure_color(Interface *c, i32 color, i32 hasColor, i32 background, i32 hasBackground) {
    return c->apply([&](Figure &s) {
        if (hasColor)
            s.color = color;
        if (hasBackground)
            s.patternColor = background;
    });
}
i32 e_figure_image(Interface *c, i32 mode, i32 present, const ComponentValue *source, i32 supplied) {
    if (present && (mode < 0 || mode > 12))
        return false;
    QByteArray data;
    QImage image;
    if (supplied) {
        if (!source)
            return false;
        if (source->kind() == ir::Binary)
            data = source->value.toByteArray();
        else if (source->kind() == ir::Text) {
            QFile file(source->value.toString().replace('\\', '/'));
            if (!file.open(QIODevice::ReadOnly) || file.size() > 128 * 1024 * 1024)
                return false;
            data = file.readAll();
        } else
            return false;
        image = decodeImage(data);
        if (image.isNull())
            return false;
    }
    return c->apply([&](Figure &s) {
        if (present)
            s.imageMode = mode;
        if (supplied) {
            s.imageBytes = data;
            s.image = image;
        }
    });
}
i32 e_figure_get_fill(Interface *c, i32 *style, i32 *color, i32 *pattern, i32 *background, i32 *mode) {
    auto s = c->first();
    if (!s)
        return false;
    output(style, s->fill);
    output(color, s->color);
    output(pattern, s->pattern);
    output(background, s->patternColor);
    output(mode, s->imageMode);
    return true;
}
i32 e_figure_set_type(Interface *c, i32 type) {
    if (type < 0 || type > lastType)
        return false;
    auto items = c->all();
    for (const auto &item : items)
        if (!item->children.isEmpty())
            return false;
    return c->apply([&](Figure &s) { s.kind = type; });
}
i32 e_figure_get_type(Interface *c) {
    auto s = c->first();
    return s ? s->kind : -1;
}
i32 e_figure_set_path(Interface *c, Object *source) {
    auto data = bytes(source);
    auto path = customPath(data);
    if (path.isEmpty())
        return false;
    for (auto &s : c->all())
        if (!s->children.isEmpty())
            return false;
    return c->apply([&](Figure &s) {
        s.kind = 0;
        s.path = path;
        s.pathBytes = data;
    });
}
Object *e_figure_get_path(Interface *c) {
    auto s = c->first();
    return new Text(s ? s->pathBytes : QByteArray());
}
void e_figure_select(Interface *c) {
    c->action(103);
}
i32 e_figure_selected(Interface *c) {
    auto s = c->first();
    return s && s->selected;
}
void e_figure_copy(Interface *c) {
    c->action(105);
}
void e_figure_paste(Interface *c) {
    c->action(106);
}
void e_figure_delete(Interface *c) {
    c->action(107);
}
void e_figure_cut(Interface *c) {
    c->action(108);
}
void e_figure_lock(Interface *c) {
    c->action(109);
}
void e_figure_unlock(Interface *c) {
    c->action(110);
}
void e_figure_order(Interface *c, i32 value) {
    c->action(111, value);
}
void e_figure_align(Interface *c, i32 value) {
    c->action(112, value);
}
void e_figure_nudge(Interface *c, i32 value) {
    c->action(113, value);
}
void e_figure_flip(Interface *c, i32 value) {
    c->action(114, value);
}
void e_figure_jump(Interface *c) {
    c->action(115);
}
void e_figure_group(Interface *c) {
    c->action(116);
}
void e_figure_ungroup(Interface *c) {
    c->action(117);
}
}
} // namespace e::rt
