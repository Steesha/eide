#pragma once
#include "vectorframe_format.hpp"

namespace e::rt::vec {
// SWF records are bit-packed MSB first. Byte-oriented fields resume on the
// following byte, even if the last bit field ended in the middle of a byte.
struct Bits {
    Reader &in;
    int remain = 0, buffer = 0;
    int get(int n = 1) {
        check(n >= 0 && n <= 31);
        int value = 0;
        while (n) {
            if (!remain) {
                buffer = in.byte();
                remain = 8;
            }
            int part = qMin(n, remain);
            remain -= part;
            value = (value << part) | ((buffer >> remain) & ((1 << part) - 1));
            n -= part;
        }
        return value;
    }
    int signedValue(int n) {
        if (!n)
            return 0;
        int value = get(n);
        return value & (1 << (n - 1)) ? int(qint64(value) - (qint64(1) << n)) : value;
    }
    QPoint point(int n) {
        int x = signedValue(n), y = signedValue(n);
        return QPoint(x, y);
    }
    static QRectF rect(Reader &in) {
        Bits b{in};
        int n = b.get(5);
        int x = b.signedValue(n), right = b.signedValue(n), y = b.signedValue(n), bottom = b.signedValue(n);
        return Reader::bounds(x, right, y, bottom);
    }
    static QTransform matrix(Reader &in) {
        Bits b{in};
        QPointF scale(1, 1), skew;
        if (b.get())
            scale = QPointF(b.point(b.get(5))) / 65536;
        if (b.get())
            skew = QPointF(b.point(b.get(5))) / 65536;
        QPoint offset = b.point(b.get(5));
        return QTransform(scale.x(), skew.x(), skew.y(), scale.y(), offset.x(), offset.y());
    }
    static void colorTransform(Reader &in, Xform &t, bool alpha) {
        Bits b{in};
        bool add = b.get(), multiply = b.get();
        int n = b.get(4), channels = alpha ? 4 : 3;
        if (multiply)
            for (int i = 0; i < channels; ++i)
                t.multiply[i] = b.signedValue(n);
        if (add)
            for (int i = 0; i < channels; ++i)
                t.add[i] = b.signedValue(n);
    }
};

class SwfReader {
    Movie movie;
    int version = 0, rate = 0;
    QString string(Reader &in, int cap = 1024 * 1024) const {
        auto raw = in.rawString(cap);
        return version >= 6 ? QString::fromUtf8(raw) : decode(raw);
    }
    void bitmap(Reader &in, int type) {
        int id = in.word();
        if (type == 35 || type == 36)
            movie.alphaImages.insert(id);
        if (type == 21 || type == 35) {
            int length = type == 35 ? in.number() : in.length;
            auto data = QByteArray(in.take(length), length);
            if (data.startsWith("\xff\xd9\xff\xd8"))
                data.remove(0, 2);
            check(data.startsWith("\xff\xd8"), "SWF 中的图像不是 JPEG");
            QBuffer stream(&data);
            stream.open(QIODevice::ReadOnly);
            QImageReader reader(&stream, "JPEG");
            auto size = reader.size();
            movie.checkImage(id, size.width(), size.height());
            auto image = reader.read().convertToFormat(QImage::Format_ARGB32);
            check(!image.isNull() && image.size() == size, "无法解码动画中的 JPEG 图像");
            if (type == 35) {
                int n = in.length;
                auto alpha = inflate(QByteArray(in.take(n), n), size.width() * size.height());
                for (int y = 0; y < size.height(); ++y) {
                    auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
                    for (int x = 0; x < size.width(); ++x)
                        row[x] =
                            (row[x] & 0xffffffu) | (quint32(uchar(alpha.at(y * size.width() + x))) << 24);
                }
            }
            movie.images[id] = image;
            return;
        }
        int format = in.byte(), width = in.word(), height = in.word();
        bool alpha = type == 36;
        check(format == 3 || format == 5 || (!alpha && format == 4), "不支持的无损位图格式");
        movie.checkImage(id, width, height);
        int colors = format == 3 ? in.byte() + 1 : 0;
        int stride = (width * (format == 3 ? 1 : format == 4 ? 2 : 4) + 3) & ~3;
        int n = in.length;
        auto data = inflate(QByteArray(in.take(n), n), stride * height + colors * (alpha ? 4 : 3));
        Reader source(data);
        QVector<QRgb> palette;
        for (int i = 0; i < colors; ++i)
            palette.append(source.color(alpha).rgba());
        QImage image(width, height, QImage::Format_ARGB32);
        check(!image.isNull());
        for (int y = 0; y < height; ++y) {
            auto row = source.part(stride);
            auto *dst = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                if (format == 3) {
                    int index = row.byte();
                    check(index < colors);
                    dst[x] = palette[index];
                } else if (format == 4) {
                    int rgb = row.word();
                    dst[x] = qRgb((rgb >> 10 & 31) * 255 / 31, (rgb >> 5 & 31) * 255 / 31,
                                  (rgb & 31) * 255 / 31);
                } else {
                    int a = row.byte(), r = row.byte(), g = row.byte(), b = row.byte();
                    dst[x] = alpha ? qUnpremultiply(qRgba(qMin(r, a), qMin(g, a), qMin(b, a), a))
                                   : qRgb(r, g, b);
                }
            }
        }
        movie.images[id] = image;
    }
    void shape(Reader &in, int type) {
        auto &e = movie.create(in.word(), type);
        e.bounds = Bits::rect(in);
        bool alpha = type == 32;
        int fillFirst = 0, lineFirst = 0, fillBits = 0, lineBits = 0;
        auto count = [&] {
            int n = in.byte();
            return n == 255 && type > 2 ? in.word() : n;
        };
        auto styles = [&] {
            fillFirst = movie.fills.size();
            int fills = count();
            check(fills <= 65535 - fillFirst);
            for (int i = 0; i < fills; ++i) {
                Fill f;
                f.type = in.byte();
                if (f.type == 0)
                    f.color = in.color(alpha);
                else if (f.type == 16 || f.type == 18) {
                    f.matrix = Bits::matrix(in);
                    int stops = in.byte();
                    check(stops > 0 && stops <= 15, "不支持的渐变填充模式");
                    for (int j = 0; j < stops; ++j) {
                        int ratio = in.byte();
                        f.stops.append(qMakePair(ratio, in.color(alpha)));
                    }
                } else if (f.type >= 64 && f.type <= 67) {
                    f.bitmap = in.word();
                    check(movie.images.contains(f.bitmap), "找不到 SWF 位图");
                    f.texture = Bits::matrix(in);
                } else
                    check(false, "暂不支持此 SWF 填充方式");
                movie.fills.append(f);
            }
            lineFirst = movie.lines.size();
            int lines = count();
            check(lines <= 65535 - lineFirst);
            for (int i = 0; i < lines; ++i) {
                int width = in.word();
                movie.lines.append(Line{qRound(width * 1.6), in.color(alpha)});
            }
            int sizes = in.byte();
            fillBits = sizes >> 4;
            lineBits = sizes & 15;
        };
        styles();
        Bits bits{in};
        int left = -1, right = -1, line = -1;
        QPoint pos;
        auto style = [&](int size, int start, int end) {
            int i = bits.get(size);
            check(i <= end - start);
            return i ? start + i - 1 : -1;
        };
        auto move = [&](QPoint step) {
            pos += step;
            check(pos.x() >= -100000000 && pos.x() <= 100000000 && pos.y() >= -100000000 &&
                  pos.y() <= 100000000);
        };
        for (;;) {
            if (!bits.get()) {
                int flags = bits.get(5);
                if (!flags)
                    break;
                if (flags & 1)
                    pos = bits.point(bits.get(5));
                if (flags & 2)
                    left = style(fillBits, fillFirst, movie.fills.size());
                if (flags & 4)
                    right = style(fillBits, fillFirst, movie.fills.size());
                if (flags & 8)
                    line = style(lineBits, lineFirst, movie.lines.size());
                if (flags & 16) {
                    bits.remain = 0;
                    styles();
                }
                continue;
            }
            movie.charge();
            Edge edge;
            edge.from = pos;
            edge.line = line;
            edge.left = left;
            edge.right = right;
            edge.quadratic = !bits.get();
            int n = 2 + bits.get(4);
            if (edge.quadratic) {
                move(bits.point(n));
                edge.control = pos;
                move(bits.point(n));
            } else if (bits.get())
                move(bits.point(n));
            else if (bits.get())
                move(QPoint(0, bits.signedValue(n)));
            else
                move(QPoint(bits.signedValue(n), 0));
            edge.to = pos;
            e.edges.append(edge);
        }
    }
    void font(Reader &in) {
        int id = in.word();
        Font f;
        f.flags = in.byte();
        f.language = in.byte();
        int n = in.byte();
        auto raw = QByteArray(in.take(n), n);
        if (raw.endsWith('\0'))
            raw.chop(1);
        f.name = version >= 6 ? QString::fromUtf8(raw) : decode(raw);
        check(in.word() == 0, "仅支持设备字体，不支持嵌入字形");
        movie.fonts[id] = f;
    }
    void edit(Reader &in) {
        auto &e = movie.create(in.word(), 37);
        e.bounds = Bits::rect(in);
        auto &v = e.field;
        v.flags = in.byte() << 8;
        v.flags |= in.byte();
        check(!(v.flags & 0x80), "不支持字体类");
        if (v.flags & 0x100) {
            v.font = in.word();
            check(movie.fonts.contains(v.font), "找不到 SWF 设备字体");
            v.height = in.word();
        }
        if (v.flags & 0x400)
            v.ink = in.color();
        if (v.flags & 0x200)
            v.limit = in.word();
        if (v.flags & 0x20) {
            v.align = in.byte();
            v.left = in.word();
            v.right = in.word();
            v.indent = in.word();
            v.leading = qint16(in.word());
        }
        string(in); // variable name, never evaluated
        if (v.flags & 0x8000)
            v.value = string(in);
    }
    void button(Reader &in, int type) {
        auto &e = movie.create(in.word(), type);
        if (type == 34) {
            in.byte();
            check(!in.word(), "不支持带脚本的按钮");
        }
        while (int flags = in.byte()) {
            check(!(flags & 0xf0), "不支持带滤镜的按钮");
            Item item;
            item.key = in.word();
            item.depth = in.word();
            item.transform.matrix = Bits::matrix(in);
            if (type == 34)
                Bits::colorTransform(in, item.transform, true);
            for (int i = 0; i < 4; ++i)
                if (flags & (1 << i)) {
                    movie.charge();
                    e.states[i].append(item);
                }
        }
        for (auto &state : e.states) {
            std::stable_sort(state.begin(), state.end(),
                             [](const Item &a, const Item &b) { return a.depth < b.depth; });
        }
        if (type == 7 && in.length)
            check(!in.byte() && !in.length, "不支持带脚本的按钮");
    }
    void place(Reader &in, int type, QMap<int, Item> &display) {
        int flags = type == 4 ? 6 : in.byte();
        check(!(flags & 128), "不支持带脚本的元件");
        int key = type == 4 ? in.word() : 0;
        int depth = in.word();
        check(depth > 0);
        if (type == 26 && (flags & 2))
            key = in.word();
        if (flags & 1)
            check(display.contains(depth));
        auto item = flags & 1 ? display.value(depth) : Item{};
        if (flags & 2)
            item.key = key;
        check(movie.elements.contains(item.key), "未定义的动画元件");
        item.depth = depth;
        if (flags & 4)
            item.transform.matrix = Bits::matrix(in);
        if ((flags & 8) || (type == 4 && in.length))
            Bits::colorTransform(in, item.transform, type != 4);
        if (flags & 16)
            in.word();
        if (flags & 32)
            movie.elements[item.key].name = string(in, 1024);
        if (flags & 64)
            item.clip = in.word();
        display[depth] = item;
    }
    void timeline(Reader &in, int id, int depth) {
        check(depth <= 32, "动画嵌套过深");
        int count = in.word();
        check(count > 0, "动画没有帧");
        QMap<int, Item> display;
        QVector<Frame> frames;
        bool mask = false;
        QColor background = id == root ? QColor(Qt::white) : QColor(13, 13, 13);
        for (;;) {
            int record = in.word(), type = record >> 6, size = record & 63;
            if (size == 63)
                size = in.number();
            Reader payload = in.part(size);
            if (type == 0) {
                payload.done();
                break;
            }
            switch (type) {
                case 1: {
                    check(frames.size() < count);
                    movie.charge(qMax(1, display.size()));
                    Frame next;
                    next.reserve(display.size());
                    for (const auto &item : std::as_const(display)) {
                        next.append(Layer{item.depth, item.clip, {item}});
                        if (item.clip)
                            mask = true;
                    }
                    frames.append(next);
                    break;
                }
                case 2:
                case 22:
                case 32:
                    shape(payload, type);
                    break;
                case 4:
                case 26:
                    place(payload, type, display);
                    break;
                case 5:
                case 28:
                    if (type == 5)
                        payload.word();
                    display.remove(payload.word());
                    break;
                case 7:
                case 34:
                    button(payload, type);
                    break;
                case 9:
                    background = payload.color(false);
                    break;
                case 20:
                case 21:
                case 35:
                case 36:
                    bitmap(payload, type);
                    break;
                case 37:
                    edit(payload);
                    break;
                case 39: {
                    int child = payload.word();
                    timeline(payload, child, depth + 1);
                    break;
                }
                case 48:
                    font(payload);
                    break;
                case 43:
                case 69:
                case 77: // frame labels, attributes, metadata
                    payload.take(payload.length);
                    break;
                case 12:
                case 59:
                case 82:
                    check(false, "暂不支持带脚本的 SWF");
                    break;
                default:
                    check(false, QString("尚未支持的 SWF 记录 %1").arg(type));
            }
            payload.done();
        }
        check(frames.size() == count);
        auto &sprite = movie.create(id, 39);
        sprite.fps = rate;
        sprite.frames = std::move(frames);
        sprite.background = background;
        sprite.mask = mask;
    }

public:
    Movie read(const QByteArray &src) {
        Reader file(src);
        QByteArray magic(file.take(3), 3);
        check(magic == "FWS" || magic == "CWS", "源数据必须是 FWS 或 CWS 格式的 SWF");
        version = file.byte();
        check(version >= 1 && version <= 50, "SWF 版本不支持");
        int total = file.number();
        check(total > 8 && total <= maxBytes, "SWF 长度错误");
        QByteArray data = magic == "CWS" ? inflate(src.mid(8), total - 8) : src.mid(8);
        check(data.size() == total - 8);
        Reader body(data);
        movie.stage = Bits::rect(body);
        check(!movie.stage.isEmpty());
        rate = qMax(1, int(body.word() >> 8));
        timeline(body, root, 0);
        body.done();
        movie.prepare();
        return std::move(movie);
    }
};
} // namespace e::rt::vec
