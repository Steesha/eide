#include "animation_internal.hpp"
#include "../wire.hpp"
#include <cmath>

namespace e::rt::animation {
namespace {
using namespace wire;
// The wire format uses old 32-bit object identifiers as keys. Never cast
// those numbers to addresses, even when a layout was produced on Windows.
struct Asset {
    Frames images;
    Bytes data;
    int references = 0;
};
struct Pool {
    QVector<Asset> objects;
    QHash<const Frame *, int> imageKeys;
    QHash<Bytes, int> blobKeys;
    int image(const Frames &images) {
        if (images.isEmpty())
            return 0;
        auto &key = imageKeys[images.constData()];
        if (!key) {
            objects.append(Asset{images, {}, 0});
            key = objects.size();
        }
        ++objects[key - 1].references;
        return key;
    }
    int raw(const Bytes &data) {
        if (data.isEmpty())
            return 0;
        auto &key = blobKeys[data];
        if (!key) {
            objects.append(Asset{{}, data, 0});
            key = objects.size();
        }
        ++objects[key - 1].references;
        return key;
    }
};
void encode(Bytes &data, const Frames &images) {
    auto size = images.first().image.size();
    data += dword(1) + dword(size.width()) + dword(size.height()) + dword(images.size());
    for (auto &frame : images) {
        auto img = frame.image;
        if (img.size() != size)
            img = img.scaled(size);
        int key = frame.transparent;
        if (key == defaultColor && img.hasAlphaChannel()) {
            for (int y = 0; y < img.height() && key == defaultColor; ++y) {
                auto row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
                for (int x = 0; x < img.width(); ++x)
                    if (!qAlpha(row[x])) {
                        key = 0xff00ff;
                        break;
                    }
            }
        }
        auto transparent = rgbOf(key).rgb() & 0xffffff;
        data += dword(key) + dword(frame.delay);
        int pos = data.size();
        auto total = qint64(img.width()) * img.height() * 4;
        require(pos + total <= 512 * 1024 * 1024, "动画布局过大");
        data.resize(pos + int(total));
        for (int y = 0; y < img.height(); ++y) {
            auto row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                auto v = row[x];
                qToLittleEndian<quint32>(qAlpha(v) ? v & 0xffffff : transparent, data.data() + pos);
                pos += 4;
            }
        }
    }
}
Frames decodeFrames(Reader &r) {
    require(r.u32() == 1, "未知动画图像版本");
    auto w = r.u32(), h = r.u32(), n = r.u32();
    require(w && h && n && w <= 32768 && h <= 32768 && n <= 4096 && quint64(w) * h * n <= 32000000,
            "动画图像尺寸无效");
    r.check(quint64(n) * (8 + 4 * w * h));
    Frames result;
    for (Id i = 0; i < n; ++i) {
        int key = qint32(r.u32()), delay = qint32(r.u32());
        auto target = rgbOf(key).rgb() & 0xffffff;
        auto image = checkedImage(QSize(w, h), QImage::Format_ARGB32);
        require(!image.isNull(), "无法分配动画图像");
        for (Id y = 0; y < h; ++y) {
            auto row = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (Id x = 0; x < w; ++x) {
                auto rgb = r.u32() & 0xffffff;
                row[x] = key != defaultColor && rgb == target ? rgb : rgb | 0xff000000u;
            }
        }
        result.append(Frame{image, key, qMax(0, delay)});
    }
    return result;
}
} // namespace
QByteArray Scene::save() const {
    using namespace wire;
    auto &b = background;
    try {
        Bytes result;
        auto ints = [&](std::initializer_list<int> data) {
            for (int v : data)
                result += dword(v);
        };
        ints({2, b.border, b.bg, b.mode, b.style, b.raster, b.penWidth, b.pen, b.brushStyle, b.brush, b.fg,
              b.textBg});
        result += blob(b.fontData) + blob(b.background);
        ints({1, nextId, order.size()});
        Pool pool;
        for (auto &item : order) {
            auto &s = *item;
            ints({1, s.id, s.type});
            result += real(s.position.x()) + real(s.position.y());
            auto original = pool.image(s.source);
            ints({s.visible,
                  s.fg,
                  pool.raw(s.fontData),
                  pool.image(s.rendered),
                  original,
                  s.next != 0,
                  s.interval,
                  s.extra,
                  s.tint,
                  s.tintAmount,
                  s.light,
                  s.opacity,
                  s.scaleX,
                  s.scaleY,
                  s.layer,
                  s.angle,
                  s.follow,
                  s.flip,
                  pool.raw(s.destroySound),
                  s.destroySound.size(),
                  s.collide,
                  pool.raw(s.hitSound),
                  s.hitSound.size()});
            result += wire::string(s.text) + wire::string(s.tag);
        }
        result += dword(pool.objects.size());
        int key = 0;
        for (auto &asset : pool.objects) {
            ints({!asset.data.isEmpty(), ++key, asset.data.size(), asset.references});
            if (asset.data.isEmpty())
                encode(result, asset.images);
            else
                result += asset.data;
        }
        return result;
    } catch (const Error &) {
        return {};
    }
}
bool Scene::restore(const QByteArray &wireData, QFont fallback) {
    using namespace wire;
    try {
        Reader r(wireData);
        Scene parsed;
        auto &b = parsed.background;
        b.paper = background.paper;
        auto integer = [&] {
            return qint32(r.u32());
        };
        int version = integer();
        require(version == 1 || version == 2, "未知动画框布局版本");
        r.skip(4);
        b.border = background.border;
        b.bg = integer();
        b.mode = integer();
        if (version >= 2) {
            b.style = integer();
            b.raster = integer();
            b.penWidth = integer();
            b.pen = integer();
            b.brushStyle = integer();
            b.brush = integer();
            b.fg = integer();
            b.textBg = integer();
            b.fontData = r.blob();
        }
        b.font = logFont(b.fontData, fallback);
        b.background = r.blob();
        b.picture = decodeImage(b.background);
        require(r.u32() == 1, "未知动画布局版本");
        parsed.nextId = integer();
        int count = integer();
        require(count >= 0 && count <= 100000 && count <= r.left() / 128, "动画物体数目无效");
        struct Keys {
            Id font, image, original, death, hit;
        };
        QVector<Keys> links;
        for (int i = 0; i < count; ++i) {
            require(r.u32() == 1, "未知动画物体布局版本");
            auto s = Item::create();
            s->id = integer();
            s->type = integer();
            require(s->id > 0 && !parsed.byId.contains(s->id), "无效物体标识值");
            s->position.rx() = r.f64();
            s->position.ry() = r.f64();
            require(std::isfinite(s->position.x()) && std::isfinite(s->position.y()), "无效坐标");
            s->visible = integer() != 0;
            s->fg = integer();
            Keys keys{r.u32(), r.u32(), r.u32(), 0, 0};
            s->next = integer() != 0;
            s->interval = integer();
            s->extra = integer();
            s->tint = integer();
            s->tintAmount = integer();
            s->light = integer();
            s->opacity = integer();
            s->scaleX = integer();
            s->scaleY = integer();
            s->layer = integer();
            s->angle = normalized(integer());
            s->follow = integer() != 0;
            s->flip = integer();
            keys.death = r.u32();
            r.skip(4);
            s->collide = integer() != 0;
            keys.hit = r.u32();
            r.skip(4);
            s->text = r.text();
            s->tag = r.text();
            links << keys;
            parsed.byId.insert(s->id, s);
            parsed.order << s;
        }
        QHash<Id, Asset> assets;
        int resources = integer();
        require(resources >= 0 && resources <= r.left() / 16, "动画资源数目无效");
        for (int i = 0; i < resources; ++i) {
            int type = integer();
            auto key = r.u32(), size = r.u32();
            r.skip(4);
            require(key != 0 && !assets.contains(key) && (type == 0 || type == 1), "动画资源编号无效");
            if (type == 0)
                assets[key].images = decodeFrames(r);
            else
                assets[key].data = r.take(size);
        }
        require(!r.left(), "动画布局尾部无效");
        for (int i = 0; i < count; ++i) {
            auto &s = *parsed.order[i];
            auto &k = links[i];
            for (auto id : {k.image, k.original, k.font, k.hit, k.death})
                require(!id || assets.contains(id), "动画布局资源缺失");
            s.fontData = assets.value(k.font).data;
            s.source = assets.value(k.original).images;
            s.rendered = assets.value(k.image).images;
            s.hitSound = assets.value(k.hit).data;
            s.destroySound = assets.value(k.death).data;
        }
        *this = std::move(parsed);
        return true;
    } catch (const Error &) {
        return false;
    }
}
} // namespace e::rt::animation
