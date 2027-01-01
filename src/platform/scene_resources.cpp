#include "scene.hpp"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace e::scene {
int pixelSize(int format) {
    switch (format) {
        case 20:
            return 3;
        case 21:
        case 22:
        case 32:
        case 33:
            return 4;
        case 23:
        case 24:
        case 25:
        case 26:
        case 29:
        case 30:
        case 51:
        case 81:
            return 2;
        case 27:
        case 28:
        case 50:
            return 1;
        default:
            return 0;
    }
}
namespace {
int expand(int value, int bits) {
    int mask = (1 << bits) - 1;
    return ((value & mask) * 255 + mask / 2) / mask;
}
QRgb decodePixel(const uchar *p, int format) {
    if (format == 20)
        return qRgb(p[2], p[1], p[0]);
    if (format == 21 || format == 22)
        return qRgba(p[2], p[1], p[0], format == 21 ? p[3] : 255);
    if (format == 32 || format == 33)
        return qRgba(p[0], p[1], p[2], format == 32 ? p[3] : 255);
    if (format == 28)
        return qRgba(255, 255, 255, p[0]);
    if (format == 27 || format == 29)
        return qRgba(expand(p[0] >> 5, 3), expand(p[0] >> 2, 3), expand(p[0], 2),
                     format == 29 ? p[1] : 255);
    if (format == 50 || format == 51)
        return qRgba(p[0], p[0], p[0], format == 51 ? p[1] : 255);
    int word = qFromLittleEndian<quint16>(p);
    if (format == 81)
        return qRgb(p[1], p[1], p[1]);
    if (format == 23)
        return qRgb(expand(word >> 11, 5), expand(word >> 5, 6), expand(word, 5));
    if (format == 24 || format == 25)
        return qRgba(expand(word >> 10, 5), expand(word >> 5, 5), expand(word, 5),
                     format == 24 || word & 32768 ? 255 : 0);
    return qRgba(expand(word >> 8, 4), expand(word >> 4, 4), expand(word, 4),
                 format == 30 ? 255 : expand(word >> 12, 4));
}
void encodePixel(uchar *p, int format, QRgb color) {
    int r = qRed(color), g = qGreen(color), b = qBlue(color), a = qAlpha(color);
    if (format == 20 || format == 21 || format == 22) {
        p[0] = uchar(b);
        p[1] = uchar(g);
        p[2] = uchar(r);
        if (format != 20)
            p[3] = uchar(format == 21 ? a : 255);
    } else if (format == 32 || format == 33) {
        p[0] = uchar(r);
        p[1] = uchar(g);
        p[2] = uchar(b);
        p[3] = uchar(format == 32 ? a : 255);
    } else if (format == 28) {
        *p = uchar(a);
    } else if (format == 27 || format == 29) {
        p[0] = uchar((r & 224) | ((g & 224) >> 3) | (b >> 6));
        if (format == 29)
            p[1] = uchar(a);
    } else if (format == 50 || format == 51) {
        p[0] = uchar(qGray(color));
        if (format == 51)
            p[1] = uchar(a);
    } else {
        quint16 x = 0;
        if (format == 81)
            x = quint16(257 * qGray(color));
        else if (format == 23)
            x = quint16((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
        else if (format == 24 || format == 25)
            x = quint16((format == 24 || a >= 128 ? 32768 : 0) | (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3));
        else
            x = quint16((format == 30 ? 15 : a >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | (b >> 4));
        qToLittleEndian(x, p);
    }
}
} // namespace
Image makeSurface(int w, int h, int format, int usage, int pool) {
    if (!format)
        format = 21;
    if (!validSize(w, h) || (!pixelSize(format) && !(usage & 2)) || pool < 0 || pool > 3)
        return {};
    auto result = std::make_shared<Surface>();
    result->pixels = QImage(w, h, QImage::Format_ARGB32);
    if (result->pixels.isNull())
        return {};
    result->pixels.fill(format == 22 || format == 20 || format == 23 ? Qt::black : Qt::transparent);
    result->format = format;
    result->usage = usage;
    result->pool = pool;
    if (usage & 2) {
        result->depth.fill(1.f, w * h);
        result->stencil.fill(0, w * h);
    }
    return result;
}
bool rectangle(Object *record, const QSize &size, QRect &out) {
    out = QRect(QPoint(0, 0), size);
    if (!record)
        return !out.isEmpty();
    Fields fields(record, 4);
    if (!fields)
        return false;
    int x = fields.get(0), y = fields.get(1), right = fields.get(2), bottom = fields.get(3);
    if (!x && !y && !right && !bottom)
        return !out.isEmpty();
    if (x < 0 || y < 0 || x >= right || y >= bottom || right > size.width() || bottom > size.height())
        return false;
    out = QRect(x, y, right - x, bottom - y);
    return true;
}
bool imageInfo(Object *out, const Image &image, int type) {
    Fields fields(out, 8);
    if (!fields || !image)
        return false;
    fields.put(0, image->format);
    fields.put(1, type);
    fields.put(2, image->usage);
    fields.put(3, image->pool);
    fields.put(4, 0);
    fields.put(5, 0);
    fields.put(6, image->pixels.width());
    fields.put(7, image->pixels.height());
    return true;
}
bool createTexture(Value *device, int w, int h, int depth, int levels, int usage, int format, int pool,
                   Value *out) {
    if (levels == -1)
        levels = 0;
    if (!device || !device->device || !out || !validSize(w, h) || depth < 1 || depth > 2048 || levels < 0 ||
        pool < 0 || pool > 3 || (usage & 2))
        return false;
    int type = out->kind == 15 ? 3 : out->kind == 17 ? 4 : out->kind == 18 ? 5 : 0;
    if (!type || (type != 4 && depth != 1) || (type == 5 && w != h))
        return false;
    if (!format)
        format = 21;
    if (!pixelSize(format))
        return false;
    int maximum = 1;
    for (int side = qMax(depth, qMax(w, h)); side > 1; side /= 2)
        ++maximum;
    if (!levels)
        levels = maximum;
    if (levels > maximum)
        return false;
    auto r = std::make_shared<Resource>();
    r->owner = device->device;
    r->type = type;
    r->format = format;
    r->usage = usage;
    r->pool = pool;
    i64 bytes = 0;
    for (int i = 0; i < levels; ++i) {
        int count = type == 5 ? 6 : depth;
        bytes += i64(w) * h * count * 4;
        if (bytes > maxBytes)
            return false;
        QVector<Image> level;
        for (int z = 0; z < count; ++z) {
            auto surface = makeSurface(w, h, format, usage, pool);
            if (!surface)
                return false;
            level.append(surface);
        }
        r->levels.append(level);
        w = qMax(1, w / 2);
        h = qMax(1, h / 2);
        depth = qMax(1, depth / 2);
    }
    return attach(out, r);
}
bool createBuffer(Value *device, int length, int usage, int format, int fvf, int pool, Value *out) {
    if (!device || !device->device || !out || length <= 0 || length > maxBytes || pool < 0 || pool > 3)
        return false;
    auto r = std::make_shared<Resource>();
    r->owner = device->device;
    r->type = out->kind == 19 ? 6 : out->kind == 24 ? 7 : 0;
    if (!r->type || (r->type == 7 && format != 101 && format != 102))
        return false;
    r->format = format;
    r->fvf = fvf;
    r->usage = usage;
    r->pool = pool;
    r->buffer.fill(0, length);
    return attach(out, r);
}
bool transferPixels(const Image &surface, const QRect &area, uchar *data, bool write) {
    if (!surface || !data || surface->locked || !surface->pixels.rect().contains(area))
        return false;
    int bpp = pixelSize(surface->format);
    if (!bpp)
        return false;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(surface->pixels.scanLine(y));
        for (int x = area.left(); x <= area.right(); ++x, data += bpp) {
            if (write)
                line[x] = decodePixel(data, surface->format);
            else
                encodePixel(data, surface->format, line[x]);
        }
    }
    return true;
}
void generateMips(const Asset &asset) {
    if (!asset || asset->levels.size() < 2)
        return;
    auto mode = asset->filter == 1 ? Qt::FastTransformation : Qt::SmoothTransformation;
    for (int l = 1; l < asset->levels.size(); ++l) {
        const auto &before = asset->levels.at(l - 1), &after = asset->levels.at(l);
        for (int z = 0; z < after.size(); ++z) {
            auto &target = after.at(z)->pixels;
            int source = asset->type == 4 ? 2 * z : z;
            auto first = before.at(source)->pixels.scaled(target.size(), Qt::IgnoreAspectRatio, mode);
            if (first.isNull())
                return;
            if (asset->type == 4 && source + 1 < before.size() && asset->filter != 1) {
                auto second =
                    before.at(source + 1)->pixels.scaled(target.size(), Qt::IgnoreAspectRatio, mode);
                if (second.isNull())
                    return;
                for (int y = 0; y < first.height(); ++y) {
                    auto *a = reinterpret_cast<QRgb *>(first.scanLine(y));
                    const auto *b = reinterpret_cast<const QRgb *>(second.constScanLine(y));
                    for (int x = 0; x < first.width(); ++x)
                        a[x] = ((a[x] >> 1) & 0x7f7f7f7f) + ((b[x] >> 1) & 0x7f7f7f7f) +
                               (a[x] & b[x] & 0x01010101);
                }
            }
            target = first.convertToFormat(QImage::Format_ARGB32);
        }
    }
    asset->dirty.clear();
}
namespace {
QByteArray identifier(Object *id) {
    Fields fields(id, 4);
    if (!fields)
        return {};
    QByteArray result(16, 0);
    for (int i = 0; i < 4; ++i)
        qToLittleEndian<i32>(fields.get(i), result.data() + 4 * i);
    return result;
}
int byteCount(Object *size) {
    auto raw = bytes(size);
    if (raw.size() == 4)
        return qFromLittleEndian<i32>(raw.constData());
    if (raw.size() == 2)
        return qFromLittleEndian<quint16>(raw.constData());
    if (raw.size() == 1)
        return uchar(raw.at(0));
    if (raw.size() == 8) {
        auto value = qFromLittleEndian<qint64>(raw.constData());
        if (value >= 0 && value <= maxBytes)
            return int(value);
    }
    return -1;
}
bool bufferInfo(Value *buffer, Object *output, bool vertex) {
    auto r = asset(buffer);
    Fields fields(output, vertex ? 6 : 5);
    if (!r || !fields)
        return false;
    fields.put(0, r->format);
    fields.put(1, r->type);
    fields.put(2, r->usage);
    fields.put(3, r->pool);
    fields.put(4, r->buffer.size());
    if (vertex)
        fields.put(5, r->fvf);
    return true;
}
bool levelInfo(const Asset &volume, int level, Object *output) {
    Fields fields(output, 7);
    if (!fields || !volume)
        return false;
    auto image = volume->image(level);
    if (!image)
        return false;
    fields.put(0, image->format);
    fields.put(1, 2);
    fields.put(2, image->usage);
    fields.put(3, image->pool);
    fields.put(4, image->pixels.width());
    fields.put(5, image->pixels.height());
    fields.put(6, volume->levels.at(level).size());
    return true;
}
bool volumeArea(const Asset &r, int level, Object *box, QRect &area, int &front, int &end) {
    Fields f(box, 6);
    if (!r || !f || !r->image(level))
        return false;
    auto size = r->image(level)->pixels.size();
    int left = f.get(0), top = f.get(1), right = f.get(2), bottom = f.get(3);
    front = f.get(4);
    end = f.get(5);
    int depth = r->levels.at(level).size();
    if (!left && !top && !right && !bottom && !front && !end) {
        area = QRect(QPoint(), size);
        end = depth;
        return true;
    }
    if (left < 0 || top < 0 || left >= right || top >= bottom || right > size.width() ||
        bottom > size.height() || front < 0 || front >= end || end > depth)
        return false;
    area = QRect(left, top, right - left, bottom - top);
    return true;
}
bool transfer(const Asset &r, int level, int slice, Object *region, Object *input, Object **output,
              bool volume = false) {
    if (!r || !r->image(level, slice))
        return false;
    auto first = r->image(level, slice);
    int front = slice, end = slice + 1;
    QRect area;
    if (volume) {
        if (!volumeArea(r, level, region, area, front, end))
            return false;
    } else if (!rectangle(region, first->pixels.size(), area))
        return false;
    i64 stride = i64(area.width()) * area.height() * pixelSize(first->format);
    if (stride <= 0 || stride * (end - front) > maxBytes)
        return false;
    for (int z = front; z < end; ++z)
        if (r->image(level, z)->locked)
            return false;
    int size = int(stride * (end - front));
    auto data = output ? QByteArray(size, Qt::Uninitialized) : bytes(input);
    if (data.size() != size)
        return false;
    for (int z = front; z < end; ++z) {
        auto *part = reinterpret_cast<uchar *>(data.data() + stride * (z - front));
        if (!transferPixels(r->image(level, z), area, part, !output))
            return false;
    }
    if (output)
        return outputBytes(output, data);
    if (!level && (r->usage & 1024))
        generateMips(r);
    return true;
}
bool dirty(const Asset &r, int face, Object *region, bool volume = false) {
    if (!r || !r->image(0, face))
        return false;
    QRect area;
    int front = 0, end = 0;
    if (volume ? !volumeArea(r, 0, region, area, front, end)
               : !rectangle(region, r->image(0, face)->pixels.size(), area))
        return false;
    if (r->dirty.size() >= 1024)
        r->dirty = {r->image()->pixels.rect()};
    else
        r->dirty.append(area);
    return true;
}
} // namespace
} // namespace e::scene

using namespace e::scene;
extern "C" {
i32 e_scene_drop_metadata(Value *v, Object *guid) {
    auto r = asset(v);
    auto key = identifier(guid);
    return r && !key.isEmpty() && r->metadata.remove(key) > 0;
}
i32 e_scene_set_metadata(Value *v, Object *guid, Object *input, i32 reserved) {
    auto r = asset(v);
    auto key = identifier(guid), data = bytes(input);
    if (!r || key.isEmpty() || reserved || data.size() > maxBytes)
        return false;
    qint64 size = data.size();
    for (auto it = r->metadata.cbegin(); it != r->metadata.cend(); ++it)
        if (it.key() != key)
            size += it.value().size();
    if (size > maxBytes)
        return false;
    r->metadata.insert(key, data);
    return true;
}
i32 e_scene_get_metadata(Value *v, Object *guid, Object **output) {
    auto r = asset(v);
    auto key = identifier(guid);
    return r && !key.isEmpty() && r->metadata.contains(key) && outputBytes(output, r->metadata.value(key));
}
i32 e_scene_get_device(Value *v, Value *out) {
    if (!v || !v->device || !out)
        return false;
    out->device = v->device;
    return true;
}
i32 e_scene_levels(Value *v) {
    auto r = asset(v);
    return r ? r->levels.size() : 0;
}
i32 e_scene_priority(Value *v) {
    auto r = asset(v);
    return r ? r->priority : 0;
}
i32 e_scene_type(Value *v) {
    auto r = asset(v);
    return r ? r->type : 0;
}
i32 e_scene_set_priority(Value *v, i32 priority) {
    auto r = asset(v);
    if (!r || r->pool != 1)
        return 0;
    int old = r->priority;
    r->priority = priority;
    return old;
}
void e_scene_preload(Value *v) {
    // CPU-backed storage is resident. Resolve pending dirty areas now.
    auto r = asset(v);
    if (r && !r->dirty.isEmpty())
        generateMips(r);
}
void e_scene_mips(Value *v) {
    generateMips(asset(v));
}
i32 e_scene_filter(Value *v) {
    auto r = asset(v);
    return r ? r->filter : 0;
}
i32 e_scene_lod(Value *v) {
    auto r = asset(v);
    return r ? r->lod : 0;
}
i32 e_scene_set_filter(Value *v, i32 filter) {
    auto r = asset(v);
    if (!r || (filter != 1 && filter != 2))
        return false;
    r->filter = filter;
    return true;
}
i32 e_scene_set_lod(Value *v, i32 level) {
    auto r = asset(v);
    if (!r || r->pool != 1 || r->levels.isEmpty())
        return 0;
    int before = r->lod;
    r->lod = qBound(0, level, r->levels.size() - 1);
    return before;
}
i32 e_scene_cube_dirty(Value *v, i32 face, Object *area) {
    return dirty(asset(v), face, area);
}
i32 e_scene_dirty(Value *v, Object *area) {
    return dirty(asset(v), 0, area);
}
i32 e_scene_volume_dirty(Value *v, Object *area) {
    return dirty(asset(v), 0, area, true);
}
i32 e_scene_cube_page(Value *v, i32 face, i32 level, Value *out) {
    auto r = asset(v);
    return r && attachPage(out, v->device, r->image(level, face));
}
i32 e_scene_level_page(Value *v, i32 level, Value *out) {
    return e_scene_cube_page(v, 0, level, out);
}
i32 e_scene_texture_info(Value *v, i32 level, Object *info) {
    auto r = asset(v);
    return r && imageInfo(info, r->image(level));
}
i32 e_scene_cube_write(Value *v, i32 face, i32 level, Object *region, Object *data) {
    return transfer(asset(v), level, face, region, data, nullptr);
}
i32 e_scene_cube_read(Value *v, i32 face, i32 level, Object *region, Object **data) {
    return data && transfer(asset(v), level, face, region, nullptr, data);
}
i32 e_scene_texture_write(Value *v, i32 level, Object *region, Object *data) {
    return transfer(asset(v), level, 0, region, data, nullptr);
}
i32 e_scene_texture_read(Value *v, i32 level, Object *region, Object **data) {
    return data && transfer(asset(v), level, 0, region, nullptr, data);
}
i32 e_scene_volume_write(Value *v, i32 level, Object *region, Object *data) {
    return transfer(asset(v), level, 0, region, data, nullptr, true);
}
i32 e_scene_volume_read(Value *v, i32 level, Object *region, Object **data) {
    return data && transfer(asset(v), level, 0, region, nullptr, data, true);
}
i32 e_scene_box_write(Value *v, Object *region, Object *data) {
    return e_scene_volume_write(v, 0, region, data);
}
i32 e_scene_box_read(Value *v, Object *region, Object **data) {
    return e_scene_volume_read(v, 0, region, data);
}
i32 e_scene_volume_view(Value *v, i32 level, Value *out) {
    auto r = asset(v);
    if (!r || !r->image(level))
        return false;
    auto view = std::make_shared<Resource>();
    view->parent = r;
    view->owner = r->owner;
    view->type = 2;
    view->format = r->format;
    view->usage = r->usage;
    view->pool = r->pool;
    view->levels.append(r->levels.at(level));
    return attach(out, view);
}
i32 e_scene_volume_parent(Value *v, Value *out) {
    auto r = asset(v);
    return r && attach(out, r->parent.lock());
}
i32 e_scene_volume_level_info(Value *v, i32 level, Object *out) {
    return levelInfo(asset(v), level, out);
}
i32 e_scene_volume_info(Value *v, Object *out) {
    return levelInfo(asset(v), 0, out);
}
i32 e_scene_vertex_info(Value *v, Object *info) {
    return bufferInfo(v, info, true);
}
i32 e_scene_index_info(Value *v, Object *info) {
    return bufferInfo(v, info, false);
}
i32 e_scene_buffer_write(Value *v, i32 offset, Object *data) {
    auto r = asset(v);
    auto value = bytes(data);
    if (!r || offset < 0 || value.isEmpty() || offset > r->buffer.size() - value.size())
        return false;
    std::memcpy(r->buffer.data() + offset, value.constData(), size_t(value.size()));
    return true;
}
i32 e_scene_index_write(Value *v, i32 offset, Object *size, Object *data) {
    int count = byteCount(size);
    if (count != bytes(data).size() &&
        !(count == 0 && offset == 0 && asset(v) && bytes(data).size() == v->resource->buffer.size()))
        return false;
    return e_scene_buffer_write(v, offset, data);
}
i32 e_scene_buffer_read(Value *v, i32 offset, Object *size, Object **out) {
    int count = byteCount(size);
    auto r = asset(v);
    if (!r || offset < 0 || count <= 0 || offset > r->buffer.size() - count)
        return false;
    return outputBytes(out, r->buffer.mid(offset, count));
}
} // extern "C"
