#include "../rt_array.hpp"
#include <QtEndian>
#include <cmath>
#include <memory>

using namespace e::rt;
namespace {
constexpr int maxFileSize = 128 * 1024 * 1024;
constexpr quint32 rgbMask = 0xffffff;

quint16 word(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint16>(data.constData() + offset);
}
quint32 dword(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint32>(data.constData() + offset);
}
void setWord(QByteArray &data, int offset, quint16 value) {
    qToLittleEndian(value, data.data() + offset);
}
void setDword(QByteArray &data, int offset, quint32 value) {
    qToLittleEndian(value, data.data() + offset);
}
// The language uses COLORREF (low byte red). BMP stores B, G, R.
quint32 swapRB(quint32 color) {
    return (color & 0xff) << 16 | (color & 0xff00) | ((color >> 16) & 0xff);
}
quint32 paletteColor(int depth, int index) {
    static constexpr quint32 classic[] = {0x000000, 0x800000, 0x008000, 0x808000, 0x000080, 0x800080,
                                          0x008080, 0xc0c0c0, 0x808080, 0xff0000, 0x00ff00, 0xffff00,
                                          0x0000ff, 0xff00ff, 0x00ffff, 0xffffff};
    if (depth == 1)
        return index ? rgbMask : 0;
    if (depth == 4)
        return swapRB(classic[index]);
    return quint32(((index >> 5) * 255 + 3) / 7) | quint32((((index >> 2) & 7) * 255 + 3) / 7) << 8 |
           quint32((index & 3) * 85) << 16;
}

struct Channel {
    quint32 mask = 0, range = 0;
    int shift = 0;
    bool init(quint32 bits) {
        if (!bits)
            return false;
        mask = bits;
        shift = 0;
        while (!(bits & 1)) {
            ++shift;
            bits >>= 1;
        }
        range = bits;
        return !(range & (range + 1));
    }
    quint32 unpack(quint32 raw) const {
        return quint32((quint64((raw & mask) >> shift) * 255 + range / 2) / range);
    }
    quint32 pack(quint32 component) const {
        return quint32((quint64(component & 255) * range + 127) / 255) << shift;
    }
};

// Keep the file representation as the backing store. Unchanged bitmaps
// retain their palette order, reserved bytes, row padding and orientation.
struct Dib {
    std::shared_ptr<QFile> mapping;
    QByteArray data;
    int width = 0, height = 0, depth = 0, stride = 0, offset = 0, header = 40, paletteSize = 0;
    Channel red, green, blue;
    bool empty() const { return data.isEmpty(); }
    int rows() const { return std::abs(height); }
    int length() const { return stride * rows(); }
    int paletteOffset() const { return 14 + header; }
    int entrySize() const { return header == 12 ? 3 : 4; }

    bool dimensions(int w, int h, int bits) {
        if (w <= 0 || h == 0 || i64(w) * std::abs(i64(h)) > 32000000)
            return false;
        if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32)
            return false;
        width = w;
        height = h;
        depth = bits;
        stride = ((width * depth + 31) / 32) * 4;
        return length() <= maxFileSize - offset;
    }
    void updateHeader() {
        setDword(data, 2, data.size());
        setDword(data, 10, offset);
        setDword(data, 14, header);
        if (header == 12) {
            setWord(data, 18, width);
            setWord(data, 20, height);
        } else {
            setDword(data, 18, width);
            setDword(data, 22, height);
            setWord(data, 26, 1);
            setWord(data, 28, depth);
            setDword(data, 34, length());
        }
    }
    bool masks(quint32 r, quint32 g, quint32 b) {
        if ((r & g) || (r & b) || (b & g) || (depth == 16 && (r | g | b) > 65535))
            return false;
        return red.init(r) && green.init(g) && blue.init(b);
    }
    bool load(QByteArray source) {
        if (source.size() < 26 || source.size() > maxFileSize || !source.startsWith("BM"))
            return false;
        if (dword(source, 10) > quint32(source.size()))
            return false;
        offset = int(dword(source, 10));
        header = int(dword(source, 14));
        if (header != 12 && header != 40 && header != 52 && header != 56 && header != 108 && header != 124)
            return false;
        if (offset < 14 + header)
            return false;
        quint32 compression = 0, used = 0;
        if (header == 12) {
            if (word(source, 22) != 1 || !dimensions(word(source, 18), word(source, 20), word(source, 24)))
                return false;
        } else {
            if (word(source, 26) != 1 ||
                !dimensions(i32(dword(source, 18)), i32(dword(source, 22)), word(source, 28)))
                return false;
            compression = dword(source, 30);
            used = dword(source, 46);
        }
        if (depth < 16) {
            if (used > quint32(1 << depth))
                return false;
            paletteSize = used ? int(used) : 1 << depth;
            if (paletteOffset() + paletteSize * entrySize() > offset)
                return false;
        }
        if (compression == 1 || compression == 2) {
            if (depth != (compression == 1 ? 8 : 4) || height < 0)
                return false;
            data = source.left(offset);
            data.append(length(), '\0');
            setDword(data, 30, 0);
            updateHeader();
            return decompress(source);
        }
        if (compression == 3 || compression == 6) {
            if ((depth != 16 && depth != 32) || offset < (compression == 3 ? 66 : 70) ||
                !masks(dword(source, 54), dword(source, 58), dword(source, 62)))
                return false;
        } else if (compression != 0)
            return false;
        else if (depth == 16)
            masks(0x7c00, 0x03e0, 0x001f);
        else if (depth == 32)
            masks(0xff0000, 0xff00, 0xff);
        if (length() > source.size() - offset)
            return false;
        data = std::move(source);
        return true;
    }
    bool create(int w, int h, int bits) {
        if (!dimensions(w, h, bits))
            return false;
        paletteSize = depth < 16 ? 1 << depth : 0;
        offset = 54 + 4 * paletteSize;
        if (length() > maxFileSize - offset)
            return false;
        data = QByteArray(offset + length(), '\0');
        data[0] = 'B';
        data[1] = 'M';
        updateHeader();
        if (depth == 16)
            masks(0x7c00, 0x03e0, 0x001f);
        if (depth == 32)
            masks(0xff0000, 0xff00, 0xff);
        for (int i = 0; i < paletteSize; ++i)
            setColor(i, paletteColor(depth, i));
        return true;
    }
    bool contains(int x, int y) const { return x >= 0 && y >= 0 && x < width && y < rows(); }
    int rowOffset(int y) const { return offset + stride * (height > 0 ? height - 1 - y : y); }
    quint32 raw(int x, int y) const {
        auto row = reinterpret_cast<const uchar *>(data.constData() + rowOffset(y));
        switch (depth) {
            case 1:
                return (row[x / 8] >> (7 - x % 8)) & 1;
            case 4:
                return (row[x / 2] >> ((1 - x % 2) * 4)) & 15;
            case 8:
                return row[x];
            case 16:
                return qFromLittleEndian<quint16>(row + 2 * x);
            case 24:
                return row[3 * x] | (row[3 * x + 1] << 8) | (row[3 * x + 2] << 16);
            default:
                return qFromLittleEndian<quint32>(row + 4 * x);
        }
    }
    void put(int x, int y, quint32 value) {
        auto row = reinterpret_cast<uchar *>(data.data() + rowOffset(y));
        switch (depth) {
            case 1:
            case 4: {
                int slot = x * depth / 8, shift = 8 - depth - (x * depth) % 8;
                int mask = (1 << depth) - 1;
                row[slot] = uchar((row[slot] & ~(mask << shift)) | ((value & mask) << shift));
                break;
            }
            case 8:
                row[x] = uchar(value);
                break;
            case 16:
                qToLittleEndian<quint16>(quint16(value), row + 2 * x);
                break;
            case 24:
                row[3 * x] = uchar(value);
                row[3 * x + 1] = uchar(value >> 8);
                row[3 * x + 2] = uchar(value >> 16);
                break;
            default:
                qToLittleEndian<quint32>(value, row + 4 * x);
                break;
        }
    }
    bool decompress(const QByteArray &stream) {
        int pos = offset, x = 0, y = 0;
        while (pos <= stream.size() - 2) {
            int count = uchar(stream[pos++]), code = uchar(stream[pos++]);
            if (count == 0) {
                if (code == 0) {
                    x = 0;
                    ++y;
                    continue;
                }
                if (code == 1)
                    return true;
                if (code == 2) {
                    if (pos > stream.size() - 2)
                        return false;
                    x += uchar(stream[pos++]);
                    y += uchar(stream[pos++]);
                    if (x > width || y >= height)
                        return false;
                    continue;
                }
            }
            int pixels = count ? count : code;
            int literal = count ? 0 : ((pixels * depth + 15) / 16) * 2;
            if (literal > stream.size() - pos || pixels > width - x || y >= height)
                return false;
            for (int i = 0; i < pixels; ++i) {
                int value = count ? code : uchar(stream[pos + i * depth / 8]);
                if (depth == 4)
                    value = (value >> ((1 - i % 2) * 4)) & 15;
                put(x++, height - y - 1, value);
            }
            pos += literal;
        }
        return false;
    }
    quint32 color(int index) const {
        if (index >= paletteSize)
            return 0;
        auto p = reinterpret_cast<const uchar *>(data.constData() + paletteOffset() + index * entrySize());
        return p[2] | (p[1] << 8) | (p[0] << 16);
    }
    void setColor(int index, quint32 value) {
        auto p = reinterpret_cast<uchar *>(data.data() + paletteOffset() + index * entrySize());
        p[0] = uchar(value >> 16);
        p[1] = uchar(value >> 8);
        p[2] = uchar(value);
    }
    quint32 pixel(int x, int y) const {
        quint32 value = raw(x, y);
        if (paletteSize)
            return color(int(value));
        if (depth == 24)
            return swapRB(value);
        return red.unpack(value) | green.unpack(value) << 8 | blue.unpack(value) << 16;
    }
    quint32 encode(quint32 value) const {
        if (!paletteSize) {
            if (depth == 24)
                return swapRB(value);
            return red.pack(value) | green.pack(value >> 8) | blue.pack(value >> 16);
        }
        int closest = 0, distance = 3 * 255 * 255 + 1;
        for (int i = 0; i < paletteSize; ++i) {
            auto candidate = color(i);
            int r = int(value & 255) - int(candidate & 255);
            int g = int((value >> 8) & 255) - int((candidate >> 8) & 255);
            int b = int((value >> 16) & 255) - int((candidate >> 16) & 255);
            int d = r * r + g * g + b * b;
            if (d < distance) {
                closest = i;
                distance = d;
            }
            if (!d)
                break;
        }
        return quint32(closest);
    }
    void setPixel(int x, int y, quint32 value) {
        auto next = encode(value);
        if (depth == 32 || depth == 16)
            next |= raw(x, y) & ~(red.mask | green.mask | blue.mask);
        put(x, y, next);
    }
    bool compatible(const Dib &other) const {
        if (depth != other.depth || paletteSize != other.paletteSize || red.mask != other.red.mask ||
            green.mask != other.green.mask || blue.mask != other.blue.mask)
            return false;
        for (int i = 0; i < paletteSize; ++i)
            if (color(i) != other.color(i))
                return false;
        return true;
    }
    Dib convert(int bits) const {
        if (bits == depth)
            return *this;
        Dib out;
        if (!out.create(width, height, bits))
            return {};
        if (header != 12) {
            setDword(out.data, 38, dword(data, 38));
            setDword(out.data, 42, dword(data, 42));
        }
        bool keepIndices = paletteSize && paletteSize <= out.paletteSize;
        if (keepIndices)
            for (int i = 0; i < paletteSize; ++i)
                out.setColor(i, color(i));
        // Preserve exact colors when the image fits in a smaller palette.
        // Otherwise quantize against the default palette for that depth.
        QHash<quint32, int> colors;
        if (!keepIndices && out.paletteSize > 2) {
            for (int y = 0; y < rows() && colors.size() <= out.paletteSize; ++y)
                for (int x = 0; x < width && colors.size() <= out.paletteSize; ++x) {
                    auto c = pixel(x, y);
                    if (!colors.contains(c))
                        colors.insert(c, colors.size());
                }
            if (colors.size() > out.paletteSize)
                colors.clear();
            for (auto it = colors.cbegin(); it != colors.cend(); ++it)
                out.setColor(it.value(), it.key());
        }
        for (int y = 0; y < rows(); ++y)
            for (int x = 0; x < width; ++x) {
                if (keepIndices) {
                    out.put(x, y, raw(x, y));
                    continue;
                }
                auto c = pixel(x, y);
                if (!colors.isEmpty())
                    out.put(x, y, colors.value(c));
                else if (bits == 8) {
                    auto r = ((c & 255) * 7 + 127) / 255, g = (((c >> 8) & 255) * 7 + 127) / 255,
                         b = (((c >> 16) & 255) * 3 + 127) / 255;
                    out.put(x, y, (r << 5) | (g << 2) | b);
                } else
                    out.put(x, y, out.encode(c));
            }
        return out;
    }
    Dib resized(int w, int h, bool swapDpi) const {
        if (header == 12 && (w > 65535 || h > 65535))
            return {};
        Dib out = *this;
        if (!out.dimensions(w, height < 0 ? -h : h, depth))
            return {};
        int delta = out.length() - length();
        if (data.size() + delta > maxFileSize)
            return {};
        out.data = QByteArray(data.constData(), offset);
        out.mapping.reset();
        out.data.append(out.length(), '\0');
        out.data.append(data.mid(offset + length()));
        out.updateHeader();
        if (swapDpi && header != 12) {
            setDword(out.data, 38, dword(data, 42));
            setDword(out.data, 42, dword(data, 38));
        }
        // A V5 color profile may appear after the pixel array. Its offset is
        // relative to the start of the DIB header rather than the file.
        if (header == 124) {
            auto profile = dword(data, 126);
            if (i64(profile) + 14 >= offset + length() && profile < quint32(data.size()))
                setDword(out.data, 126, profile + delta);
        }
        return out;
    }
    Dib mirror(bool horizontal, bool vertical) const {
        Dib out = *this;
        if (!horizontal && !vertical)
            return out;
        for (int y = 0; y < rows(); ++y)
            for (int x = 0; x < width; ++x)
                out.put(horizontal ? width - 1 - x : x, vertical ? rows() - 1 - y : y, raw(x, y));
        return out;
    }
    Dib quarterTurn(bool clockwise) const {
        auto out = resized(rows(), width, true);
        if (out.empty())
            return {};
        for (int y = 0; y < rows(); ++y)
            for (int x = 0; x < width; ++x)
                out.put(clockwise ? rows() - 1 - y : y, clockwise ? x : width - 1 - x, raw(x, y));
        return out;
    }
    Dib rotate(float degrees, quint32 background) const {
        if (!std::isfinite(degrees))
            return {};
        auto angle = std::remainder(double(degrees), 360.);
        if (angle == 0)
            return *this;
        if (std::abs(angle) == 90)
            return quarterTurn(angle > 0);
        if (std::abs(angle) == 180)
            return mirror(true, true);
        auto radians = angle * std::acos(-1.) / 180.;
        auto cs = std::cos(radians), sn = std::sin(radians);
        int w = int(std::ceil(std::abs(width * cs) + std::abs(rows() * sn)));
        int h = int(std::ceil(std::abs(width * sn) + std::abs(rows() * cs)));
        auto out = resized(w, h, false);
        if (out.empty())
            return {};
        auto fill = encode(background);
        // Inverse mapping through pixel centers avoids holes near diagonals.
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double u = x - (w - 1) * .5, v = y - (h - 1) * .5;
                int a = int(std::floor(u * cs + v * sn + width * .5));
                int b = int(std::floor(-u * sn + v * cs + rows() * .5));
                out.put(x, y, contains(a, b) ? raw(a, b) : fill);
            }
        return out;
    }
};

struct Bitmap : NativeObject {
    Dib image;
    QString message;
    Bitmap *clone() const override { return new Bitmap(*this); }
    bool fail(const QString &reason) {
        message = reason;
        return false;
    }
    bool success() {
        message.clear();
        return true;
    }
    bool ready() { return image.empty() ? fail("位图尚未创建或载入") : success(); }
    bool indexed() { return ready() && (image.paletteSize || fail("此位图没有颜色表")); }
    bool point(int x, int y) { return ready() && (image.contains(x, y) || fail("像素坐标超出位图范围")); }
    bool load(QByteArray bytes, std::shared_ptr<QFile> file = {}) {
        Dib next;
        if (!next.load(std::move(bytes)))
            return fail("BMP 数据无效、尺寸过大或压缩格式不支持");
        next.mapping = std::move(file);
        image = std::move(next);
        return success();
    }
    bool file(const QString &name, bool mapped) {
        auto f = std::make_shared<QFile>(name);
        if (!f->open(QIODevice::ReadOnly))
            return fail(f->errorString());
        auto size = f->size();
        if (size < 26 || size > maxFileSize)
            return fail("位图文件大小无效");
        if (!mapped)
            return load(f->read(size));
        auto buffer = f->map(0, size, QFileDevice::MapPrivateOption);
        if (!buffer)
            return fail(f->errorString());
        return load(QByteArray::fromRawData(reinterpret_cast<const char *>(buffer), int(size)), f);
    }
    Bitmap *result(Dib next) {
        auto object = new Bitmap;
        if (next.empty()) {
            if (message.isEmpty())
                fail("位图转换失败，请检查位深度和尺寸");
            object->message = message;
        } else
            object->image = std::move(next);
        return object;
    }
    i32 resolution(int at) {
        if (!ready())
            return -1;
        return image.header == 12 ? 0 : i32(dword(image.data, at));
    }
    bool setResolution(int at, i32 value) {
        if (!ready())
            return false;
        if (image.header == 12)
            return fail("该位图使用的文件头没有分辨率字段");
        setDword(image.data, at, value);
        return true;
    }
};
} // namespace

extern "C" {
Object *e_bmp_new() {
    return new Bitmap;
}
void e_bmp_reset(Bitmap *b, const Bitmap *source) {
    b->image = source ? source->image : Dib{};
    b->message = source ? source->message : QString{};
}
Object *e_bmp_error(Bitmap *b) {
    return text(b->message);
}
i32 e_bmp_file(Bitmap *b, Object *path, i32 map) {
    return b->file(str(path), map != 0);
}
i32 e_bmp_load(Bitmap *b, Object *input) {
    return b->load(bytes(input));
}
Object *e_bmp_data(Bitmap *b) {
    if (!b->ready())
        return new Text({});
    const auto &data = b->image.data;
    // The returned byte string may outlive the mapped file and its bitmap.
    return new Text(b->image.mapping ? QByteArray(data.constData(), data.size()) : data);
}
i32 e_bmp_width(Bitmap *b) {
    return b->ready() ? b->image.width : -1;
}
i32 e_bmp_height(Bitmap *b) {
    return b->ready() ? b->image.height : -1;
}
qint16 e_bmp_depth(Bitmap *b) {
    return b->ready() ? qint16(b->image.depth) : -1;
}
i32 e_bmp_create(Bitmap *b, i32 width, i32 height, qint16 depth, i32 value, i32 initialize) {
    Dib next;
    if (!next.create(width, height, depth))
        return b->fail("位图尺寸或位深度无效");
    if (initialize) {
        auto fill = next.encode(value);
        if (fill)
            for (int y = 0; y < next.rows(); ++y)
                for (int x = 0; x < next.width; ++x)
                    next.put(x, y, fill);
    }
    b->image = std::move(next);
    return b->success();
}
Object *e_bmp_palette(Bitmap *b) {
    auto array = new Array(false);
    i32 count = b->indexed() ? b->image.paletteSize : 0;
    array->resize(false, 1, &count);
    for (int i = 0; i < count; ++i)
        array->data[i].value = b->image.color(i);
    return array;
}
Object *e_bmp_bits(Bitmap *b) {
    auto &image = b->image;
    return new Text(b->ready() ? image.data.mid(image.offset, image.length()) : QByteArray{});
}
i32 e_bmp_pixel(Bitmap *b, i32 x, i32 y) {
    return b->point(x, y) ? i32(b->image.pixel(x, y)) : -1;
}
i32 e_bmp_index(Bitmap *b, i32 x, i32 y) {
    return b->indexed() && b->point(x, y) ? i32(b->image.raw(x, y)) : -1;
}
i32 e_bmp_indexed(Bitmap *b) {
    return b->ready() && b->image.paletteSize != 0;
}
i32 e_bmp_empty(Bitmap *b) {
    b->success();
    return b->image.empty();
}
i32 e_bmp_set_pixel(Bitmap *b, i32 x, i32 y, i32 value) {
    if (!b->point(x, y))
        return false;
    b->image.setPixel(x, y, value);
    return true;
}
i32 e_bmp_set_index(Bitmap *b, i32 x, i32 y, i32 value) {
    if (!b->indexed() || !b->point(x, y))
        return false;
    if (value < 0 || value >= b->image.paletteSize)
        return b->fail("颜色索引超出颜色表范围");
    b->image.put(x, y, quint32(value));
    return true;
}
i32 e_bmp_set_palette(Bitmap *b, Array *array) {
    if (!b->indexed())
        return false;
    if (!array || array->data.size() != size_t(b->image.paletteSize))
        return b->fail("颜色表成员数不符");
    for (int i = 0; i < b->image.paletteSize; ++i)
        b->image.setColor(i, quint32(array->data[i].value));
    return true;
}
i32 e_bmp_set_bits(Bitmap *b, Object *input) {
    if (!b->ready())
        return false;
    auto data = bytes(input);
    if (data.size() != b->image.length())
        return b->fail("像素点阵字节数不符");
    b->image.data.replace(b->image.offset, data.size(), data);
    return true;
}
Object *e_bmp_convert(Bitmap *b, qint16 depth) {
    return b->result(b->ready() ? b->image.convert(depth) : Dib{});
}
i32 e_bmp_copy(Bitmap *b, i32 x, i32 y, i32 w, i32 h, Bitmap *destination, i32 dx, i32 dy, i32 transparent,
               i32 hasTransparent) {
    if (!b->ready())
        return false;
    auto &target = destination->image;
    if (target.empty())
        return b->fail("目的位图为空");
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x > b->image.width - w || y > b->image.rows() - h || dx < 0 ||
        dy < 0 || dx > target.width - w || dy > target.rows() - h)
        return b->fail("复制区域超出位图范围");
    // A cheap copy-on-write snapshot also handles overlapping self-copies.
    const Dib source = b->image;
    bool raw = source.compatible(target);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            if (hasTransparent && source.pixel(x + i, y + j) == (quint32(transparent) & rgbMask))
                continue;
            if (raw)
                target.put(dx + i, dy + j, source.raw(x + i, y + j));
            else
                target.setPixel(dx + i, dy + j, source.pixel(x + i, y + j));
        }
    return destination->success();
}
Object *e_bmp_rotate90(Bitmap *b, i32 clockwise) {
    return b->result(b->ready() ? b->image.quarterTurn(clockwise) : Dib{});
}
Object *e_bmp_mirror(Bitmap *b, i32 horizontal, i32 vertical) {
    return b->result(b->ready() ? b->image.mirror(horizontal, vertical) : Dib{});
}
Object *e_bmp_rotate(Bitmap *b, float degrees, i32 background) {
    return b->result(b->ready() ? b->image.rotate(degrees, background) : Dib{});
}
i32 e_bmp_resolution(Bitmap *b, i32 horizontal) {
    return b->resolution(horizontal ? 38 : 42);
}
i32 e_bmp_set_resolution(Bitmap *b, i32 horizontal, i32 value) {
    return b->setResolution(horizontal ? 38 : 42, value);
}
} // extern "C"
