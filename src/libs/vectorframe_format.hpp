#pragma once
// Private data model and codec for the version 1 EVA container.
#include "../rt.hpp"
#include "data.hpp"
#include <QtGui>
#include <QtEndian>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>

namespace e::rt::vec {
constexpr int maxBytes = 64 * 1024 * 1024;
constexpr int maxUnits = 350000;
constexpr int root = -1;
enum Kind { Invalid, Sprite, Button, Shape, Edit };
inline Kind kindOf(int tag) {
    switch (tag) {
        case 2:
        case 22:
        case 32:
            return Shape;
        case 7:
        case 34:
            return Button;
        case 37:
            return Edit;
        case 39:
            return Sprite;
        default:
            return Invalid;
    }
}
struct BadData {
    QString message;
};
inline void check(bool test, const QString &message = QStringLiteral("动画格式错误或数据不完整")) {
    if (!test)
        throw BadData{message};
}
struct Xform {
    QTransform matrix;
    std::array<int, 4> multiply{{256, 256, 256, 256}}, add{};
    QColor apply(QColor c) const {
        auto channel = [&](int n, int value) {
            return int(qBound<qint64>(0, qint64(value) * multiply[n] / 256 + add[n], 255));
        };
        return QColor(channel(0, c.red()), channel(1, c.green()), channel(2, c.blue()),
                      channel(3, c.alpha()));
    }
};
struct Fill {
    int type = 0;
    QColor color = Qt::transparent;
    QTransform matrix;
    QVector<QPair<int, QColor>> stops;
    int bitmap = 0;
    QTransform texture;
};
struct Line {
    int width = 0;
    QColor color;
};
struct Edge {
    QPoint from, to, control;
    bool quadratic = false;
    int line = -1, left = -1, right = -1;
};
struct Font {
    int flags = 0, language = 0;
    QString name;
};
struct Field {
    int flags = 0, font = 0, height = 240, limit = 0, align = 0, left = 0, right = 0, indent = 0,
        leading = 0;
    QColor ink = Qt::black, paper = Qt::transparent;
    QString value, family;
    int attributes = 0, position = 0, anchor = 0;
};
struct Item {
    int key = 0, depth = 0, clip = 0;
    Xform transform;
    bool visible = true;
};
struct Layer {
    int depth = 0, clip = 0;
    QVector<Item> items;
};
using Frame = QVector<Layer>;
struct Element {
    int id = 0, tag = 0, slot = 0;
    QString name;
    QRectF bounds;
    QVector<Edge> edges;
    QMap<int, QPainterPath> fills, lines;
    Field field;
    std::array<QVector<Item>, 4> states;
    QVector<Frame> frames;
    int fps = 12, current = 0, repeat = -1;
    bool playing = true, visible = true, active = true, mask = false;
    QColor background = Qt::white;
    int scaleX = 100, scaleY = 100, alpha = 100;
    float angle = 0;
    QPointF offset, stretch{1, 1};
    qint64 elapsed = 0;
    int played = 0;
    Kind kind() const { return kindOf(tag); }
};
struct Movie {
    QRectF stage;
    QMap<int, Element> elements;
    std::array<QVector<int>, 5> groups;
    QVector<Fill> fills;
    QVector<Line> lines;
    QMap<int, Font> fonts;
    QMap<int, QImage> images;
    QSet<int> alphaImages;
    int units = 0, duplicate = -1, nextId = 50000, pixels = 0;
    void checkImage(int id, int width, int height) {
        check(id > 0 && !images.contains(id) && width > 0 && height > 0 && width <= 16384 &&
                  height <= 16384 && qint64(width) * height <= maxBytes / 4 - pixels,
              "动画位图尺寸无效或超过限制");
        pixels += width * height;
    }
    void charge(int n = 1) {
        check(n >= 0 && n <= maxUnits - units, "动画元素过多");
        units += n;
    }
    Element &create(int id, int tag, bool allowDuplicate = false) {
        const auto kind = kindOf(tag);
        check(kind != Invalid && ((id > 0 && id <= 65535) || (id == root && kind == Sprite)));
        check(elements.size() < 65536);
        int key = id;
        if (elements.contains(id)) {
            check(allowDuplicate && id != root);
            key = --duplicate;
        }
        auto &e = elements[key];
        e.tag = tag;
        e.id = id;
        auto &group = groups[kind];
        e.slot = group.size();
        group.append(key);
        return e;
    }
    int resolve(int tag, int slot) const {
        const auto &group = groups[kindOf(tag)];
        check(slot >= 0 && slot < group.size());
        return group[slot];
    }
    Element *find(int key) {
        auto it = elements.find(key);
        return it == elements.end() || !it->active ? nullptr : &it.value();
    }
    void prepare() {
        check(elements.contains(root) && !elements[root].frames.isEmpty());
        for (auto &e : elements) {
            if (e.kind() == Edit) {
                auto font = fonts.value(e.field.font);
                e.field.family = font.name.isEmpty() ? QStringLiteral("宋体") : font.name;
                e.field.attributes = (font.flags & 3);
            }
            if (e.kind() == Shape)
                for (const auto &edge : e.edges) {
                    check(edge.line >= -1 && edge.line < lines.size());
                    check(edge.left >= -1 && edge.left < fills.size());
                    check(edge.right >= -1 && edge.right < fills.size());
                }
            auto verify = [&](const Item &item) {
                check(item.key != root && elements.contains(item.key));
            };
            for (const auto &state : e.states)
                for (const auto &item : state)
                    verify(item);
            for (const auto &frame : e.frames)
                for (const auto &layer : frame)
                    for (const auto &item : layer.items)
                        verify(item);
        }
    }
};

inline QByteArray inflate(const QByteArray &src, int expected) {
    check(expected > 0 && expected <= maxBytes && src.size() >= 8 && src.size() <= maxBytes);
    QByteArray out;
    const auto result = inflateZlib(src, expected, out);
    check(result != InflateResult::ChecksumMismatch, "动画校验失败");
    check(result == InflateResult::Ok, "动画解压失败");
    return out;
}

struct Reader {
    const char *p;
    int length;
    explicit Reader(const QByteArray &b) : p(b.constData()), length(b.size()) { check(length <= maxBytes); }
    Reader(const char *p, int length) : p(p), length(length) {}
    const char *take(int n) {
        check(n >= 0 && n <= length);
        const auto old = p;
        p += n;
        length -= n;
        return old;
    }
    void done() const { check(!length); }
    int byte() { return uchar(*take(1)); }
    int word() { return qFromLittleEndian<quint16>(take(2)); }
    int number() { return qFromLittleEndian<qint32>(take(4)); }
    int count(int minBytes = 1, int max = 65535) {
        int n = number();
        check(n >= 0 && n <= max && n <= length / minBytes);
        return n;
    }
    Reader part(int n) { return {take(n), n}; }
    Reader section() { return part(number()); }
    QByteArray rawString(int max = 1024 * 1024) {
        auto end = static_cast<const char *>(std::memchr(p, 0, size_t(qMin(length, max + 1))));
        check(end != nullptr);
        int n = int(end - p);
        return QByteArray(take(n + 1), n);
    }
    QString name() {
        auto data = QByteArray(take(30), 30);
        int end = data.indexOf('\0');
        return decode(end < 0 ? data : data.left(end));
    }
    QColor color(bool alpha = true) {
        const uchar *s = reinterpret_cast<const uchar *>(take(alpha ? 4 : 3));
        return QColor(s[0], s[1], s[2], alpha ? s[3] : 255);
    }
    static QRectF bounds(int left, int right, int top, int bottom) {
        check(left <= right && top <= bottom && left >= -100000000 && right <= 100000000 &&
              top >= -100000000 && bottom <= 100000000);
        return QRectF(left, top, right - left, bottom - top);
    }
    QRectF rect() {
        const int x = number(), right = number(), y = number(), bottom = number();
        return bounds(x, right, y, bottom);
    }
    float real() {
        quint32 bits = quint32(number());
        float n;
        std::memcpy(&n, &bits, 4);
        check(std::isfinite(n) && qAbs(n) <= 65536);
        return n;
    }
    QTransform matrix() {
        auto a = real(), b = real(), c = real(), d = real();
        auto x = number(), y = number();
        return QTransform(a, b, c, d, x, y);
    }
    Xform transform() {
        Xform t;
        t.matrix = matrix();
        take(8);
        for (auto &v : t.multiply)
            v = number();
        for (auto &v : t.add)
            v = number();
        return t;
    }
    QPoint point() {
        auto x = number(), y = number();
        return QPoint(x, y);
    }
};
inline Movie readEva(const QByteArray &src) {
    Reader file(src);
    check(QByteArray(file.take(4), 4) == "EVA " && file.number() == 1, "需要 EVA 版本 1 动画");
    file.take(8);
    Movie movie;
    movie.stage = file.rect();
    check(!movie.stage.isEmpty());
    auto compressed = file.number(), expected = file.number();
    check(compressed == file.length);
    auto bytes = inflate(src.mid(40), expected);
    Reader in(bytes);
    auto pictures = in.section();
    for (int i = pictures.count(24); i > 0; --i) {
        int id = pictures.number(), width = pictures.number(), height = pictures.number(),
            pitch = pictures.number();
        movie.checkImage(id, width, height);
        check(pitch >= width && pitch <= pictures.length / height);
        const auto indices = reinterpret_cast<const uchar *>(pictures.take(height * pitch));
        QVector<QRgb> palette;
        bool alpha = false;
        for (int j = pictures.count(4, 256); j > 0; --j) {
            auto color = pictures.color();
            alpha |= color.alpha() != 0;
            palette.append(color.rgba());
        }
        check(pictures.number() == 0, "不支持的 EVA 位图扩展数据");
        if (alpha)
            movie.alphaImages.insert(id);
        for (auto &pixel : palette) {
            if (!alpha)
                pixel |= 0xff000000u;
            else {
                int a = qAlpha(pixel);
                pixel = qUnpremultiply(
                    qRgba(qMin(qRed(pixel), a), qMin(qGreen(pixel), a), qMin(qBlue(pixel), a), a));
            }
        }
        QImage image(width, height, QImage::Format_ARGB32);
        check(!image.isNull());
        for (int y = 0; y < height; ++y) {
            auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                int index = indices[y * pitch + x];
                check(index < palette.size());
                row[x] = palette[index];
            }
        }
        movie.images[id] = image;
    }
    pictures.done();
    auto fills = in.section();
    for (int i = fills.count(61); i > 0; --i) {
        Fill fill;
        fill.type = fills.byte();
        fill.color = fills.color();
        fill.matrix = fills.matrix();
        for (int j = fills.count(16, 256); j > 0; --j) {
            int ratio = fills.number();
            fill.stops.append(qMakePair(ratio, fills.color()));
            fills.take(8);
        }
        fill.bitmap = fills.number();
        fill.texture = fills.matrix();
        check(fill.type == 0 || fill.type == 16 || fill.type == 18 ||
                  (fill.type >= 64 && fill.type <= 67 && movie.images.contains(fill.bitmap)),
              "未知的填充方式");
        movie.fills.append(fill);
    }
    fills.done();
    auto lines = in.section();
    for (int i = lines.count(8); i > 0; --i)
        movie.lines.append(Line{lines.number(), lines.color()});
    lines.done();
    auto empty = [&] {
        auto group = in.section();
        check(group.number() == 0, "EVA 包含尚未支持的资源");
        group.done();
    };
    empty();
    empty();
    auto fonts = in.section();
    for (int i = fonts.count(34); i > 0; --i) {
        int id = fonts.number();
        movie.fonts[id] = {fonts.byte(), fonts.number(), decode(fonts.rawString(1024))};
        fonts.take(24);
    }
    fonts.done();
    auto shapes = in.section();
    for (int i = shapes.count(54); i > 0; --i) {
        auto &e = movie.create(shapes.number(), 2, true);
        e.name = shapes.name();
        e.bounds = shapes.rect();
        int n = shapes.count(52, maxUnits);
        movie.charge(n);
        e.edges.reserve(n);
        for (int j = 0; j < n; ++j) {
            // Each serialized point starts with a legacy runtime word.
            shapes.take(4);
            Edge edge;
            edge.from = shapes.point();
            shapes.take(4);
            edge.to = shapes.point();
            shapes.take(4);
            auto end = shapes.point();
            if (end != QPoint(-1, -1)) {
                edge.control = edge.to;
                edge.to = end;
                edge.quadratic = true;
            }
            edge.line = shapes.number();
            edge.left = shapes.number();
            edge.right = shapes.number();
            shapes.take(4);
            e.edges.append(edge);
        }
    }
    shapes.done();
    auto edits = in.section();
    for (int i = edits.count(90); i > 0; --i) {
        auto &e = movie.create(edits.number(), 37, true);
        e.name = edits.name();
        e.bounds = edits.rect();
        auto &v = e.field;
        v.flags = edits.word();
        v.font = edits.number();
        v.height = edits.number();
        v.ink = edits.color();
        v.limit = edits.number();
        v.align = edits.byte();
        v.left = edits.number();
        v.right = edits.number();
        v.indent = edits.number();
        v.leading = edits.number();
        edits.take(4);
        v.value = decode(edits.rawString());
    }
    edits.done();
    auto buttons = in.section();
    for (int i = buttons.count(50); i > 0; --i) {
        auto &e = movie.create(buttons.number(), 34, true);
        e.name = buttons.name();
        for (auto &state : e.states) {
            int n = buttons.count(76);
            movie.charge(n);
            for (int j = 0; j < n; ++j) {
                Item item;
                int tag = buttons.number(), slot = buttons.number();
                item.key = tag == 39 ? slot : movie.resolve(tag, slot);
                item.depth = buttons.number();
                item.transform = buttons.transform();
                state.append(item);
            }
        }
    }
    buttons.done();
    empty();
    empty();
    empty();
    in.take(40); // unused runtime state, including obsolete Win32 addresses
    auto sprites = in.section();
    for (int i = sprites.count(51); i > 0; --i) {
        auto &e = movie.create(sprites.number(), 39);
        e.name = sprites.name();
        e.mask = sprites.byte() != 0;
        auto frames = sprites.section();
        e.fps = frames.number();
        e.background = frames.color();
        for (int k = frames.count(8); k > 0; --k) {
            auto record = frames.section();
            Frame frame;
            for (int j = record.count(16); j > 0; --j) {
                auto layer = record.section();
                Layer l;
                l.depth = layer.number();
                l.clip = layer.number();
                int n = layer.count(132);
                movie.charge(qMax(1, n));
                for (int index = 0; index < n; ++index) {
                    int tag = layer.word(), slot = layer.word();
                    layer.take(32);
                    Item item;
                    item.visible = layer.number() != 0;
                    layer.take(20);
                    item.transform = layer.transform();
                    int key = layer.number();
                    item.key = tag == 39 ? key : movie.resolve(tag, slot);
                    layer.take(4);
                    l.items.append(item);
                }
                layer.done();
                frame.append(l);
            }
            record.done();
            e.frames.append(frame);
        }
        frames.done();
    }
    sprites.done();
    if (in.length == 40)
        in.take(40);
    in.done();
    movie.prepare();
    return movie;
}

struct Writer {
    QByteArray data;
    void byte(int n) { data.append(char(n)); }
    void word(int n) {
        quint16 value = qToLittleEndian(quint16(n));
        data.append(reinterpret_cast<const char *>(&value), 2);
    }
    void number(int n) {
        qint32 value = qToLittleEndian(qint32(n));
        data.append(reinterpret_cast<const char *>(&value), 4);
    }
    void zeros(int n) { data.append(QByteArray(n, 0)); }
    void real(float n) {
        qint32 bits;
        std::memcpy(&bits, &n, 4);
        number(bits);
    }
    void color(QColor c) {
        byte(c.red());
        byte(c.green());
        byte(c.blue());
        byte(c.alpha());
    }
    void rect(QRectF r) {
        number(int(r.left()));
        number(int(r.right()));
        number(int(r.top()));
        number(int(r.bottom()));
    }
    void matrix(const QTransform &t) {
        real(t.m11());
        real(t.m12());
        real(t.m21());
        real(t.m22());
        number(int(t.dx()));
        number(int(t.dy()));
    }
    void transform(const Xform &t) {
        matrix(t.matrix);
        zeros(8);
        for (auto v : t.multiply)
            number(v);
        for (auto v : t.add)
            number(v);
    }
    void point(QPoint p) {
        number(0);
        number(p.x());
        number(p.y());
    }
    void name(const Element &e) {
        number(e.id);
        auto bytes = ansi(e.name);
        check(bytes.size() < 30, "实例名超出 EVA 的 29 字节限制");
        data.append(bytes);
        zeros(30 - bytes.size());
    }
    void string(const QString &s) {
        auto bytes = ansi(s);
        check(bytes.size() <= 1024 * 1024, "文本过长");
        data.append(bytes);
        byte(0);
    }
    template <class F> void section(F write) {
        int index = data.size();
        number(0);
        write();
        check(data.size() <= maxBytes, "动画文件过大");
        qToLittleEndian<qint32>(data.size() - index - 4, data.data() + index);
    }
};
inline QByteArray writeEva(const Movie &m) {
    Writer out;
    auto empty = [&] {
        out.number(4);
        out.number(0);
    };
    out.section([&] {
        out.number(m.images.size());
        for (auto it = m.images.cbegin(); it != m.images.cend(); ++it) {
            auto image = it.value().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            bool alpha = m.alphaImages.contains(it.key());
            out.number(it.key());
            out.number(image.width());
            out.number(image.height());
            out.number(image.width());
            // EVA stores one byte per pixel and a palette of quantized RGBA
            // entries. Start with the original three high RGB bits per channel.
            QByteArray indices(image.width() * image.height(), Qt::Uninitialized);
            QVector<QRgb> palette;
            auto encode = [&](bool reduce) {
                QHash<QRgb, int> mapped;
                palette.clear();
                for (int y = 0; y < image.height(); ++y) {
                    auto row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x) {
                        QRgb c = row[x] & (alpha ? 0xffe0e0e0u : 0x00e0e0e0u);
                        if (reduce) {
                            if (alpha)
                                c = (c & 0x00c0c0c0u) | (quint32(qAlpha(c) / 64 * 85) << 24);
                            else
                                c &= 0x00e0e0c0u;
                        }
                        auto found = mapped.constFind(c);
                        if (found == mapped.cend()) {
                            if (palette.size() == 256)
                                return false;
                            found = mapped.insert(c, palette.size());
                            palette.append(c);
                        }
                        indices[y * image.width() + x] = char(found.value());
                    }
                }
                return true;
            };
            check(encode(false) || encode(true));
            out.data += indices;
            out.number(palette.size());
            for (auto c : std::as_const(palette))
                out.color(QColor::fromRgba(c));
            out.number(0);
        }
    });
    out.section([&] {
        out.number(m.fills.size());
        for (const auto &fill : m.fills) {
            out.byte(fill.type);
            out.color(fill.color);
            out.matrix(fill.matrix);
            out.number(fill.stops.size());
            for (const auto &stop : fill.stops) {
                out.number(stop.first);
                out.color(stop.second);
                out.number(0);
                out.color(Qt::black);
            }
            out.number(fill.bitmap);
            out.matrix(fill.texture);
        }
    });
    out.section([&] {
        out.number(m.lines.size());
        for (const auto &line : m.lines) {
            out.number(line.width);
            out.color(line.color);
        }
    });
    empty();
    empty();
    out.section([&] {
        out.number(m.fonts.size());
        for (auto it = m.fonts.begin(); it != m.fonts.end(); ++it) {
            out.number(it.key());
            out.byte(it->flags);
            out.number(it->language);
            out.string(it->name);
            out.zeros(24);
        }
    });
    auto element = [&](int key) -> const Element & {
        auto it = m.elements.constFind(key);
        check(it != m.elements.cend());
        return it.value();
    };
    out.section([&] {
        out.number(m.groups[Shape].size());
        for (int key : m.groups[Shape]) {
            const auto &e = element(key);
            out.name(e);
            out.rect(e.bounds);
            out.number(e.edges.size());
            for (const auto &edge : e.edges) {
                out.point(edge.from);
                out.point(edge.quadratic ? edge.control : edge.to);
                out.point(edge.quadratic ? edge.to : QPoint(-1, -1));
                out.number(edge.line);
                out.number(edge.left);
                out.number(edge.right);
                out.number(0);
            }
        }
    });
    out.section([&] {
        out.number(m.groups[Edit].size());
        for (int key : m.groups[Edit]) {
            const auto &e = element(key);
            out.name(e);
            out.rect(e.bounds);
            const auto &v = e.field;
            out.word(v.flags);
            out.number(v.font);
            out.number(v.height);
            out.color(v.ink);
            out.number(v.limit);
            out.byte(v.align);
            out.number(v.left);
            out.number(v.right);
            out.number(v.indent);
            out.number(v.leading);
            out.number(0);
            out.string(v.value);
        }
    });
    out.section([&] {
        out.number(m.groups[Button].size());
        for (int key : m.groups[Button]) {
            const auto &e = element(key);
            out.name(e);
            for (const auto &state : e.states) {
                out.number(state.size());
                for (const auto &item : state) {
                    const auto &part = element(item.key);
                    out.number(part.tag);
                    out.number(part.kind() == Sprite ? part.id : part.slot);
                    out.number(item.depth);
                    out.transform(item.transform);
                }
            }
        }
    });
    empty();
    empty();
    empty();
    int childFrames = 0, placements = 0;
    for (int key : m.groups[Sprite]) {
        const auto &e = element(key);
        if (key != root)
            childFrames += e.frames.size();
        for (const auto &frame : e.frames)
            for (const auto &layer : frame)
                placements += layer.items.size();
    }
    out.zeros(24);
    out.number(childFrames * 24);
    out.number(placements);
    out.zeros(8);
    out.section([&] {
        out.number(m.groups[Sprite].size());
        for (int key : m.groups[Sprite]) {
            const auto &e = element(key);
            out.name(e);
            out.byte(e.mask);
            out.section([&] {
                out.number(e.fps);
                out.color(e.background);
                out.number(e.frames.size());
                for (const auto &frame : e.frames)
                    out.section([&] {
                        out.number(frame.size());
                        for (const auto &layer : frame)
                            out.section([&] {
                                out.number(layer.depth);
                                out.number(layer.clip);
                                out.number(layer.items.size());
                                for (const auto &item : layer.items) {
                                    const auto &part = element(item.key);
                                    out.word(part.tag);
                                    out.word(part.slot);
                                    out.zeros(32);
                                    out.number(item.visible);
                                    out.zeros(20);
                                    out.transform(item.transform);
                                    out.number(part.id);
                                    out.number(0);
                                }
                            });
                    });
            });
        }
    });
    const auto compressed = qCompress(out.data, 6).mid(4);
    check(!compressed.isEmpty() && compressed.size() <= maxBytes - 40);
    Writer result;
    result.data = "EVA ";
    result.number(1);
    result.zeros(8);
    result.rect(m.stage);
    result.number(compressed.size());
    result.number(out.data.size());
    result.data += compressed;
    return result.data;
}
} // namespace e::rt::vec
