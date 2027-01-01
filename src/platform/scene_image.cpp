#include "scene.hpp"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace e::scene {
namespace {
#include "scene_dds.hpp"

bool decodeTga(const QByteArray &data, ImageSource &result) {
    if (data.size() < 18)
        return false;
    const auto *p = reinterpret_cast<const uchar *>(data.constData());
    int kind = p[2] & 7;
    int w = qFromLittleEndian<quint16>(p + 12), h = qFromLittleEndian<quint16>(p + 14);
    bool rle = (p[2] & 8) != 0;
    if (!validSize(w, h) || kind < 1 || kind > 3 || p[2] >= 16 || p[1] != (kind == 1) || (p[17] & 0xc0))
        return false;
    int cursor = 18 + p[0];
    int origin = qFromLittleEndian<quint16>(p + 3), size = qFromLittleEndian<quint16>(p + 5);
    auto readColor = [&](int bits, QRgb &out) -> bool {
        if (bits != 15 && bits != 16 && bits != 24 && bits != 32)
            return false;
        int n = (bits + 7) / 8;
        if (cursor > data.size() - n)
            return false;
        auto *c = p + cursor;
        cursor += n;
        if (n == 2) {
            quint16 x = qFromLittleEndian<quint16>(c);
            auto channel = [](int i) {
                return (i & 31) * 255 / 31;
            };
            out = qRgba(channel(x >> 10), channel(x >> 5), channel(x),
                        bits == 15 || !(p[17] & 15) || (x & 32768) ? 255 : 0);
        } else
            out = qRgba(c[2], c[1], c[0], n == 4 ? c[3] : 255);
        return true;
    };
    QVector<QRgb> palette;
    if (kind == 1) {
        if (!size || size + origin > 65536 || (p[16] != 8 && p[16] != 16))
            return false;
        palette.resize(size);
        for (auto &v : palette)
            if (!readColor(p[7], v))
                return false;
        result.firstPaletteEntry = palette.front();
    } else if (kind == 3 && p[16] != 8 && p[16] != 16)
        return false;
    auto readPixel = [&](QRgb &out) {
        if (kind == 2)
            return readColor(p[16], out);
        int n = p[16] / 8;
        if (cursor > data.size() - n)
            return false;
        auto *c = p + cursor;
        cursor += n;
        if (kind == 3)
            out = qRgba(c[0], c[0], c[0], n == 2 ? c[1] : 255);
        else {
            int index = (n == 2 ? qFromLittleEndian<quint16>(c) : *c) - origin;
            if (index < 0 || index >= size)
                return false;
            out = palette.at(index);
        }
        return true;
    };
    QImage image(w, h, QImage::Format_ARGB32);
    if (image.isNull())
        return false;
    for (int i = 0; i < w * h;) {
        int n = 1;
        bool repeat = false;
        if (rle) {
            if (cursor >= data.size())
                return false;
            n = 1 + (p[cursor] & 127);
            repeat = p[cursor++] & 128;
            if (n > w * h - i)
                return false;
        }
        QRgb color{};
        for (int j = 0; j < n; ++j, ++i) {
            if ((!repeat || !j) && !readPixel(color))
                return false;
            int y = (p[17] & 32) ? i / w : h - 1 - i / w;
            int x = (p[17] & 16) ? w - 1 - i % w : i % w;
            reinterpret_cast<QRgb *>(image.scanLine(y))[x] = color;
        }
    }
    result.file = 2;
    result.format = kind == 3 ? (p[16] == 16 ? 51 : 50) : p[16] == 24 ? 20 : 21;
    result.levels = {{image}};
    return true;
}

bool decodeImage(Object *input, ImageSource &out) {
    QByteArray data = bytes(input);
    if (data.size() < 3 || data.size() > maxBytes)
        return false;
    if (data.startsWith("DDS "))
        return decodeDDS(data, out);
    QByteArray format;
    if (data.startsWith("BM")) {
        format = "BMP";
        out.file = 0;
    } else if (data.startsWith("\xff\xd8\xff")) {
        format = "JPG";
        out.file = 1;
    } else if (data.startsWith("\x89PNG\r\n\x1a\n")) {
        format = "PNG";
        out.file = 3;
    } else if (data[0] == 'P' && data[1] >= '1' && data[1] <= '6') {
        format = (data[1] == '1' || data[1] == '4')   ? "PBM"
                 : (data[1] == '2' || data[1] == '5') ? "PGM"
                                                      : "PPM";
        out.file = 5;
    } else if (data.size() >= 40 && qFromLittleEndian<quint32>(data.constData()) == 40) {
        auto bits = qFromLittleEndian<quint16>(data.constData() + 14);
        auto flags = qFromLittleEndian<quint32>(data.constData() + 16);
        auto entries = qFromLittleEndian<quint32>(data.constData() + 32);
        if (!entries && bits <= 8)
            entries = 1u << bits;
        if (entries > 256)
            return false;
        quint32 offset = 54 + entries * 4 + (flags == 3 ? 12 : 0);
        if (offset > quint32(data.size() + 14))
            return false;
        QByteArray header(14, 0);
        header[0] = 'B';
        header[1] = 'M';
        qToLittleEndian<quint32>(data.size() + 14, header.data() + 2);
        qToLittleEndian<quint32>(offset, header.data() + 10);
        data.prepend(header);
        format = "BMP";
        out.file = 6;
    } else
        return decodeTga(data, out);
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::ReadOnly))
        return false;
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    QSize size = reader.size();
    if (!validSize(size.width(), size.height()))
        return false;
    QImage decoded = reader.read();
    if (decoded.isNull() || decoded.size() != size)
        return false;
    if (decoded.colorCount())
        out.firstPaletteEntry = decoded.color(0);
    out.format = decoded.hasAlphaChannel() ? 21 : 20;
    auto image = decoded.convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return false;
    out.levels = {{image}};
    return true;
}
bool encodeImage(const QString &name, int format, const ImageSource &source) {
    if (name.isEmpty() || name.contains(QChar(0)) || source.levels.isEmpty() ||
        source.levels.first().isEmpty() || source.first().isNull() || format < 0 || format > 6)
        return false;
    QSaveFile output(name);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    auto &image = source.first();
    if (format == 4) {
        if (!encodeDDS(output, source))
            return false;
    } else if (source.type == 5 || source.depth() > 1)
        return false;
    else if (format == 2) {
        QByteArray header(18, 0);
        header[2] = 2;
        header[16] = 32;
        header[17] = 40;
        qToLittleEndian<quint16>(image.width(), header.data() + 12);
        qToLittleEndian<quint16>(image.height(), header.data() + 14);
        if (output.write(header) != 18)
            return false;
        QByteArray row(image.width() * 4, Qt::Uninitialized);
        for (int y = 0; y < image.height(); ++y) {
            auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x)
                qToLittleEndian<quint32>(pixels[x], row.data() + 4 * x);
            if (output.write(row) != row.size())
                return false;
        }
    } else if (format == 6) {
        QByteArray bmp;
        QBuffer encoded(&bmp);
        if (!encoded.open(QIODevice::WriteOnly) || !image.save(&encoded, "BMP") || bmp.size() <= 14 ||
            output.write(bmp.constData() + 14, bmp.size() - 14) != bmp.size() - 14)
            return false;
    } else {
        constexpr const char *formats[] = {"BMP", "JPG", "", "PNG", "", "PPM"};
        if (!image.save(&output, formats[format]))
            return false;
    }
    return output.commit();
}
bool checkTexture(Value *device, int kind, i32 *w, i32 *h, i32 *d, i32 *levels, int usage, i32 *format,
                  int pool) {
    if (!device || !device->device || !w || !h || !d || !levels || !format || pool < 0 || pool > 3 ||
        usage < 0 || usage > (kind == 4 ? 0 : 1))
        return false;
    int width = *w, height = *h, depth = *d;
    if (width == -1)
        width = height > 0 ? height : 1;
    if (height == -1)
        height = width;
    if (depth == -1)
        depth = 1;
    if (!validSize(width, height) || depth < 1 || depth > 2048 || *levels < -1)
        return false;
    int n = levelCount(width, height, depth);
    if (*levels > 0)
        n = qMin(n, *levels);
    i64 size = 0;
    for (int i = 0; i < n; ++i)
        size += i64(qMax(1, width >> i)) * qMax(1, height >> i) * (kind == 5 ? 6 : qMax(1, depth >> i)) * 4;
    if (size > maxBytes)
        return false;
    *w = width;
    *h = height;
    *d = depth;
    *levels = n;
    if (!pixelSize(*format))
        *format = 21;
    return true;
}
bool filtered(int value, Qt::TransformationMode &mode) {
    if (value == -1 || value == 0) {
        mode = Qt::SmoothTransformation;
        return true;
    }
    if ((value & ~0x3f0007) || (value & 7) < 1 || (value & 7) > 5)
        return false;
    mode = (value & 7) > 2 ? Qt::SmoothTransformation : Qt::FastTransformation;
    return true;
}
QImage converted(QImage image, const QSize &target, QRgb key, Qt::TransformationMode mode) {
    if (key)
        for (int y = 0; y < image.height(); ++y) {
            auto *p = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if ((p[x] & 0xffffff) == (key & 0xffffff))
                    p[x] = 0;
        }
    if (target != image.size())
        image = image.scaled(target, Qt::IgnoreAspectRatio, mode);
    return image.convertToFormat(QImage::Format_ARGB32);
}
bool normalizePixels(const Image &image, const QRect &area) {
    if (image->format == 21 || image->format == 32)
        return true;
    auto stride = pixelSize(image->format) * area.width();
    if (stride <= 0)
        return false;
    QByteArray row(stride, Qt::Uninitialized);
    auto *buffer = reinterpret_cast<uchar *>(row.data());
    for (int y = area.top(); y <= area.bottom(); ++y) {
        QRect line(area.left(), y, area.width(), 1);
        if (!transferPixels(image, line, buffer, false) || !transferPixels(image, line, buffer, true))
            return false;
    }
    return true;
}
bool loadTexture(Value *device, Object *source, int w, int h, int d, int levels, int usage, int format,
                 int pool, int filter, int mipFilter, int key, Object *info, Object *palette, Value *out) {
    if (!out || !device || !device->device || w < -1 || h < -1 || d < -1 || levels < -1)
        return false;
    ImageSource input;
    Qt::TransformationMode mode, mip;
    if (!filtered(filter, mode) || !filtered(mipFilter, mip) || !decodeImage(source, input))
        return false;
    if ((input.type == 5) != (out->kind == 18) || (input.type == 4 && out->kind != 17))
        return false;
    if (w <= 0)
        w = input.first().width();
    if (h <= 0)
        h = input.first().height();
    if (d <= 0)
        d = input.depth();
    if (format == 0 || format == -1)
        format = key || !pixelSize(input.format) ? 21 : input.format;
    Value pending(out->kind);
    if (!createTexture(device, w, h, d, qMax(0, levels), usage, format, pool, &pending))
        return false;
    auto r = pending.resource;
    r->filter = mip == Qt::FastTransformation ? 1 : 2;
    auto copyLevel = [&](int i) {
        auto &dst = r->levels.at(i);
        const auto &src = input.levels.at(i);
        for (int z = 0; z < dst.size(); ++z) {
            auto &target = dst.at(z);
            int slice = int(i64(z) * src.size() / dst.size());
            auto image = converted(src.at(slice), target->pixels.size(), QRgb(key), i ? mip : mode);
            if (image.isNull())
                return false;
            target->pixels = image;
            if (!normalizePixels(target, image.rect()))
                return false;
        }
        return true;
    };
    if (!copyLevel(0))
        return false;
    if (input.levels.size() < r->levels.size())
        generateMips(r);
    for (int i = 1; i < qMin(input.levels.size(), r->levels.size()); ++i)
        if (!copyLevel(i))
            return false;
    if (!input.describe(info, palette))
        return false;
    return attach(out, r);
}
bool normalMap(const Asset &target, const Asset &source, int flags, int channel, float amplitude) {
    if (!target || !source || target == source || source->type != 3 || target->type != 3 ||
        source->owner.lock() != target->owner.lock() || !source->image() || !target->image() ||
        source->image()->pixels.size() != target->image()->pixels.size() || !std::isfinite(amplitude) ||
        (flags & ~27) || (channel != 1 && channel != 2 && channel != 4 && channel != 8 && channel != 16))
        return false;
    for (int i = 0; i < target->levels.size(); ++i)
        if (target->image(i)->locked || (source->image(i) && source->image(i)->locked))
            return false;
    for (int i = 0; i < target->levels.size(); ++i) {
        auto dst = target->image(i);
        int w = dst->pixels.width(), h = dst->pixels.height();
        auto image = source->image(qMin(i, source->levels.size() - 1))->pixels;
        if (image.size() != dst->pixels.size())
            image = image.scaled(w, h, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (image.isNull())
            return false;
        auto height = [&](int x, int y) -> double {
            x = flags & 1 ? qBound(0, x, w - 1) : (x + w) % w;
            y = flags & 2 ? qBound(0, y, h - 1) : (y + h) % h;
            auto p = image.pixel(x, y);
            int value = channel == 1   ? qRed(p)
                        : channel == 2 ? qGreen(p)
                        : channel == 4 ? qBlue(p)
                        : channel == 8 ? qAlpha(p)
                                       : qGray(p);
            return value / 255.;
        };
        double scale = (flags & 8 ? 0.5 : -0.5) * amplitude;
        for (int y = 0; y < h; ++y) {
            auto *row = reinterpret_cast<QRgb *>(dst->pixels.scanLine(y));
            for (int x = 0; x < w; ++x) {
                double dx = (height(x + 1, y) - height(x - 1, y)) * scale,
                       dy = (height(x, y + 1) - height(x, y - 1)) * scale;
                double length = std::sqrt(1 + dx * dx + dy * dy);
                auto component = [&](double v) {
                    return qRound(127.5 * (v / length + 1));
                };
                row[x] = qRgba(component(dx), component(dy), component(1),
                               flags & 16 ? qRound(255 / length) : 255);
            }
        }
        if (!normalizePixels(dst, dst->pixels.rect()))
            return false;
    }
    return true;
}
} // namespace
} // namespace e::scene

using namespace e::scene;
extern "C" {
i32 e_scene_check_cube(Value *device, i32 *side, i32 *n, i32 usage, i32 *format, i32 pool) {
    i32 depth = 1;
    return checkTexture(device, 5, side, side, &depth, n, usage, format, pool);
}
i32 e_scene_check_texture(Value *device, i32 *w, i32 *h, i32 *n, i32 usage, i32 *format, i32 pool) {
    i32 depth = 1;
    return checkTexture(device, 3, w, h, &depth, n, usage, format, pool);
}
i32 e_scene_check_volume(Value *device, i32 *w, i32 *h, i32 *d, i32 *n, i32 usage, i32 *format, i32 pool) {
    return checkTexture(device, 4, w, h, d, n, usage, format, pool);
}
i32 e_scene_normal_map(Value *dest, Value *source, Object *entry, i32 flags, i32 channel, float scale) {
    return Fields(entry, 4) && normalMap(asset(dest), asset(source), flags, channel, scale);
}
i32 e_scene_decode_cube(Value *device, Object *data, i32 side, i32 levels, i32 usage, i32 format, i32 pool,
                        i32 filter, i32 mip, i32 key, Object *info, Object *palette, Value *out) {
    return loadTexture(device, data, side, side, 1, levels, usage, format, pool, filter, mip, key, info,
                       palette, out);
}
i32 e_scene_decode_texture(Value *device, Object *data, i32 w, i32 h, i32 levels, i32 usage, i32 format,
                           i32 pool, i32 filter, i32 mip, i32 key, Object *info, Object *palette,
                           Value *out) {
    return loadTexture(device, data, w, h, 1, levels, usage, format, pool, filter, mip, key, info, palette,
                       out);
}
i32 e_scene_decode_volume(Value *device, Object *data, i32 w, i32 h, i32 depth, i32 levels, i32 usage,
                          i32 format, i32 pool, i32 filter, i32 mip, i32 key, Object *info, Object *palette,
                          Value *out) {
    return loadTexture(device, data, w, h, depth, levels, usage, format, pool, filter, mip, key, info,
                       palette, out);
}
i32 e_scene_image_info(Object *data, Object *info) {
    ImageSource input;
    return decodeImage(data, input) && input.describe(info);
}
i32 e_scene_decode_surface(Value *surface, Object *palette, Object *to, Object *data, Object *from,
                           int filter, i32 key, Object *info) {
    ImageSource input;
    auto target = page(surface);
    QRect dest, src;
    Qt::TransformationMode mode;
    if (!target || target->locked || !pixelSize(target->format) || !filtered(filter, mode) ||
        !rectangle(to, target->pixels.size(), dest) || !decodeImage(data, input) ||
        !rectangle(from, input.first().size(), src) || !Fields(palette, 4) || !Fields(info, 7))
        return false;
    auto image = converted(input.first().copy(src), dest.size(), QRgb(key), mode);
    if (image.isNull())
        return false;
    for (int y = 0; y < dest.height(); ++y)
        std::memcpy(target->pixels.scanLine(dest.top() + y) + dest.left() * 4, image.constScanLine(y),
                    size_t(dest.width()) * 4);
    return normalizePixels(target, dest) && input.describe(info);
}
i32 e_scene_save_surface(Object *path, i32 format, Value *surface, Object *rect) {
    auto image = page(surface);
    QRect area;
    if (!image || image->locked || !pixelSize(image->format) ||
        !rectangle(rect, image->pixels.size(), area))
        return false;
    ImageSource source;
    source.levels = {{image->pixels.copy(area)}};
    return encodeImage(str(path), format, source);
}
i32 e_scene_save_texture(Object *path, i32 format, Value *texture) {
    auto r = asset(texture);
    if (!r || r->type < 3 || r->type > 5)
        return false;
    ImageSource source;
    source.type = r->type;
    for (const auto &level : r->levels) {
        QVector<QImage> images;
        for (const auto &image : level) {
            if (!image || image->locked || !pixelSize(image->format))
                return false;
            images.append(image->pixels);
        }
        source.levels.append(images);
    }
    return encodeImage(str(path), format, source);
}
void e_scene_save_volume(Object *path, i32 format, Value *volume, Object *box) {
    auto r = asset(volume);
    Fields f(box, 6);
    if (!r || !f || !r->image())
        return;
    int left = f.get(0), top = f.get(1), right = f.get(2), bottom = f.get(3), front = f.get(4),
        end = f.get(5);
    auto image = r->image()->pixels;
    if (!left && !top && !right && !bottom && !front && !end) {
        right = image.width();
        bottom = image.height();
        end = r->levels.first().size();
    }
    if (left < 0 || top < 0 || left >= right || top >= bottom || right > image.width() ||
        bottom > image.height() || front < 0 || front >= end || end > r->levels.first().size())
        return;
    ImageSource source;
    source.type = 4;
    QVector<QImage> images;
    for (int i = front; i < end; ++i) {
        auto slice = r->image(0, i);
        if (slice->locked)
            return;
        auto region = slice->pixels.copy(left, top, right - left, bottom - top);
        if (region.isNull())
            return;
        images.append(region);
    }
    source.levels.append(images);
    encodeImage(str(path), format, source);
}
} // extern "C"
