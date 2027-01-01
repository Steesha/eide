#include "scene.hpp"
#include "../libs/extensions.hpp"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <limits>

#include "scene_layout.hpp"
#include "scene_shader.hpp"
#include "scene_raster.hpp"

namespace e::scene {
namespace {
bool uiThread() {
    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    return app && app->thread() == QThread::currentThread();
}
QWidget *window(int number) {
    if (number <= 0 || !uiThread())
        return nullptr;
    auto *w = qobject_cast<QWidget *>(controlFromHandle(number));
    return w && projectControlHandle(w) == number ? w : nullptr;
}
class Frame final : public QWidget {
    QImage image;

public:
    explicit Frame(QWidget *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setGeometry(parent->rect());
        parent->installEventFilter(this);
        lower();
        show();
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == parentWidget() && event->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());
        return QWidget::eventFilter(object, event);
    }
    void showImage(const QImage &value) {
        image = value;
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::black);
        painter.drawImage(rect(), image);
    }
};
bool readParameters(Object *record, int handle, Parameters &p) {
    Fields f(record, 14);
    if (!f)
        return false;
    p.width = f.get(0);
    p.height = f.get(1);
    p.format = f.get(2);
    p.buffers = f.get(3);
    p.multi = f.get(4);
    p.quality = f.get(5);
    p.swap = f.get(6);
    p.window = f.get(7);
    if (!p.window)
        p.window = handle;
    p.windowed = f.get<quint8>(8) != 0;
    p.autoDepth = f.get<quint8>(9) != 0;
    p.depthFormat = f.get(10);
    p.flags = f.get(11);
    p.hz = f.get(12);
    p.interval = f.get(13);
    if (p.window) {
        auto *w = window(p.window);
        if (!w || !p.windowed)
            return false;
        if (!p.width)
            p.width = w->width();
        if (!p.height)
            p.height = w->height();
    }
    if (!p.format)
        p.format = 22;
    if (!p.depthFormat)
        p.depthFormat = 80;
    if (!p.buffers)
        p.buffers = 1;
    if (!p.swap)
        p.swap = 1;
    return validSize(p.width, p.height) && pixelSize(p.format) && p.buffers == 1 && !p.multi &&
           !p.quality && p.swap >= 1 && p.swap <= 3;
}
bool writeParameters(Object *record, const Parameters &p) {
    Fields f(record, 14);
    if (!f)
        return false;
    f.put(0, p.width);
    f.put(1, p.height);
    f.put(2, p.format);
    f.put(3, p.buffers);
    f.put(4, p.multi);
    f.put(5, p.quality);
    f.put(6, p.swap);
    f.put(7, p.window);
    f.put<quint8>(8, p.windowed);
    f.put<quint8>(9, p.autoDepth);
    f.put(10, p.depthFormat);
    f.put(11, p.flags);
    f.put(12, p.hz);
    f.put(13, p.interval);
    return true;
}
bool mode(Object *out, const Parameters &p) {
    Fields f(out, 4);
    if (!f)
        return false;
    f.put(0, p.width);
    f.put(1, p.height);
    f.put(2, p.hz);
    f.put(3, p.format);
    return true;
}
bool depthFormat(int format) {
    switch (format) {
        case 70:
        case 71:
        case 73:
        case 75:
        case 77:
        case 79:
        case 80:
        case 82:
        case 83:
            return true;
        default:
            return false;
    }
}
bool setup(Value *v, const Parameters &p, int behavior) {
    auto d = std::make_shared<Device>();
    d->parameters = p;
    d->front = makeSurface(p.width, p.height, p.format, 1, 0);
    d->back = makeSurface(p.width, p.height, p.format, 1, 0);
    if (!d->front || !d->back)
        return false;
    if (p.autoDepth) {
        if (!depthFormat(p.depthFormat))
            return false;
        d->depth = makeSurface(p.width, p.height, p.depthFormat, 2, 0);
        if (!d->depth)
            return false;
    }
    d->target = d->back;
    d->state.vertexMode = behavior & 64 ? 64 : 32;
    d->state.render = {{7, p.autoDepth ? 1 : 0},
                       {8, 3},
                       {9, 2},
                       {14, 1},
                       {19, 2},
                       {20, 1},
                       {22, 3},
                       {23, 4},
                       {25, 8},
                       {60, -1},
                       {136, 1},
                       {137, 1},
                       {141, 1}};
    v->device = std::move(d);
    return true;
}
bool present(Device &d, const Parameters &p, const Image &src, const Image &dst, Object *source,
             Object *target, int overrideWindow) {
    if (d.scene || !src || !dst || src->locked || dst->locked)
        return false;
    QRect from, to;
    if (!rectangle(source, src->pixels.size(), from) || !rectangle(target, dst->pixels.size(), to))
        return false;
    auto handle = overrideWindow ? overrideWindow : p.window;
    auto *w = window(handle);
    if (handle && !w)
        return false;
    QPainter painter(&dst->pixels);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.drawImage(to, src->pixels, from);
    painter.end();
    if (w) {
        auto *f = static_cast<Frame *>(d.display.data());
        if (!f || f->parentWidget() != w) {
            if (f)
                f->deleteLater();
            f = new Frame(w);
            d.display = f;
        }
        f->showImage(dst->pixels);
        if (d.moveCursor && w->isActiveWindow() && w->rect().contains(d.cursorPosition)) {
            QCursor::setPos(w->mapToGlobal(d.cursorPosition));
            d.moveCursor = false;
        }
    }
    return true;
}
bool fill(const Image &surface, QRgb color, Object *bounds) {
    QRect area;
    if (!surface || surface->locked || !rectangle(bounds, surface->pixels.size(), area))
        return false;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        auto *dst = reinterpret_cast<QRgb *>(surface->pixels.scanLine(y));
        std::fill_n(dst + area.x(), area.width(), color);
    }
    return true;
}
bool blit(const Image &src, const Image &dst, Object *srcBox, Object *dstBox, bool scale, bool smooth,
          int x = 0, int y = 0) {
    if (!src || !dst || src->locked || dst->locked)
        return false;
    QRect a, b;
    if (!rectangle(srcBox, src->pixels.size(), a) || !rectangle(dstBox, dst->pixels.size(), b))
        return false;
    if (!scale) {
        if (x < 0 || y < 0 || x > b.width() - a.width() || y > b.height() - a.height())
            return false;
        b = QRect(QPoint(x, y), a.size());
    }
    auto copy = src->pixels;
    QPainter paint(&dst->pixels);
    paint.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
    paint.setCompositionMode(QPainter::CompositionMode_Source);
    paint.drawImage(b, copy, a);
    return true;
}
bool light(Object *record, Light &v, bool output) {
    Fields fields(record, 13, 62);
    if (!fields || !fields.vector(4) || !fields.vector(5) ||
        !sceneColor(fields.nested(1), v.diffuse, output) ||
        !sceneColor(fields.nested(2), v.specular, output) ||
        !sceneColor(fields.nested(3), v.ambient, output))
        return false;
    if (output) {
        fields.put(0, v.type);
        fields.vector(4)->setVector(v.position);
        fields.vector(5)->setVector(v.direction);
    } else {
        v.type = fields.get(0);
        if (v.type < 1 || v.type > 3)
            return false;
        v.position = fields.vector(4)->vector();
        v.direction = fields.vector(5)->vector();
    }
    float *parts[] = {&v.range, &v.falloff, &v.constant, &v.linear, &v.quadratic, &v.theta, &v.phi};
    for (int i = 0; i < 7; ++i) {
        if (output)
            fields.put(i + 6, *parts[i]);
        else
            *parts[i] = fields.get<float>(i + 6);
    }
    return true;
}
bool validTransform(int slot) {
    return slot == 2 || slot == 3 || (slot >= 16 && slot < 24) || (slot >= 256 && slot < 512);
}
bool colourLock(const Image &surface, int flags, Object *record, QRect &area) {
    return surface && !surface->locked && pixelSize(surface->format) &&
           !(flags & ~(0x10 | 0x1000 | 0x2000 | 0x4000 | 0x8000)) &&
           rectangle(record, surface->pixels.size(), area);
}
int adapterCount() {
    return uiThread() ? qMax(1, QGuiApplication::screens().size()) : 1;
}
bool screenMode(Value *device, int adapter, int format, Object *out) {
    if (adapter < 0 || adapter >= adapterCount() || (format && !pixelSize(format)))
        return false;
    Parameters p;
    if (device && device->device)
        p = device->device->parameters;
    if (uiThread())
        if (auto *screen = QGuiApplication::screens().value(adapter)) {
            p.width = screen->size().width();
            p.height = screen->size().height();
            p.hz = qRound(screen->refreshRate());
        }
    if (!validSize(p.width, p.height))
        return false;
    if (format)
        p.format = format;
    return mode(out, p);
}
} // namespace
} // namespace e::scene

using namespace e::scene;
extern "C" {
i32 e_scene_create(Value *v, Object *params, i32 handle, i32 kind, i32 behavior) {
    Parameters p;
    return v && kind >= 0 && kind <= 2 && readParameters(params, handle, p) && setup(v, p, behavior);
}
i32 e_scene_reset(Value *v, Object *params, i32 provided) {
    if (!v || !v->device || v->device->scene)
        return false;
    auto p = v->device->parameters;
    return (!provided || readParameters(params, p.window, p)) && setup(v, p, v->device->state.vertexMode);
}
i32 e_scene_set_light(Value *v, i32 index, Object *record) {
    Light value;
    if (!v->device || index < 0 || index >= 256 || !light(record, value, false))
        return false;
    v->device->state.lights.insert(index, value);
    return true;
}
i32 e_scene_get_light(Value *v, i32 index, Object *record) {
    if (!v->device || !v->device->state.lights.contains(index))
        return false;
    return light(record, v->device->state.lights[index], true);
}
i32 e_scene_enable_light(Value *v, i32 index, i32 enabled) {
    if (!v->device || index < 0 || index >= 256)
        return false;
    auto &state = v->device->state;
    if (enabled) {
        if (!state.lights.contains(index)) {
            Light l;
            l.type = 3;
            l.diffuse = {1, 1, 1, 1};
            l.direction = {0, 0, 1};
            state.lights.insert(index, l);
        }
        state.enabled.insert(index);
    } else
        state.enabled.remove(index);
    return true;
}
i32 e_scene_light_enabled(Value *v, i32 index) {
    return v->device && v->device->state.enabled.contains(index);
}
i32 e_scene_get_material(Value *v, Object *out) {
    return v->device && sceneMaterial(out, v->device->state.material, true);
}
i32 e_scene_set_material(Value *v, Object *record) {
    Material m;
    if (!v->device || !sceneMaterial(record, m, false))
        return false;
    v->device->state.material = m;
    return true;
}
i32 e_scene_clear(Value *v, i32 flags, i32 argb, float depth, i32 stencil, Object *record) {
    auto d = v->device;
    if (!d || !flags || (flags & ~7) || !d->target)
        return false;
    QRect area;
    if (!rectangle(record, d->target->pixels.size(), area))
        return false;
    if ((flags & 6) && (!d->depth || d->depth->locked || !d->depth->pixels.rect().contains(area)))
        return false;
    if ((flags & 2) && !(depth >= 0 && depth <= 1))
        return false;
    if ((flags & 1) && !fill(d->target, QRgb(argb), record))
        return false;
    if (flags & 6)
        for (int y = area.top(); y <= area.bottom(); ++y) {
            int at = y * d->depth->pixels.width() + area.x();
            if (flags & 2)
                std::fill_n(d->depth->depth.data() + at, area.width(), depth);
            if (flags & 4)
                std::memset(d->depth->stencil.data() + at, stencil, area.width());
        }
    return true;
}
i32 e_scene_begin(Value *v) {
    if (!v->device || v->device->scene || !v->device->target || v->device->target->locked)
        return false;
    v->device->scene = true;
    return true;
}
i32 e_scene_end(Value *v) {
    if (!v->device || !v->device->scene)
        return false;
    v->device->scene = false;
    return true;
}
i32 e_scene_present(Value *v, Object *from, Object *to, i32 handle) {
    auto d = v->device;
    return d && present(*d, d->parameters, d->back, d->front, from, to, handle);
}
i32 e_scene_new_vertices(Value *v, i32 length, i32 usage, i32 fvf, i32 pool, Value *out) {
    return createBuffer(v, length, usage, 100, fvf, pool, out);
}
i32 e_scene_new_indices(Value *v, i32 length, i32 usage, i32 pool, Value *out) {
    return !(length & 1) && createBuffer(v, length, usage, 101, 0, pool, out);
}
i32 e_scene_new_texture(Value *v, i32 w, i32 h, i32 levels, i32 usage, i32 format, i32 pool, Value *out) {
    return createTexture(v, w, h, 1, levels, usage, format, pool, out);
}
i32 e_scene_new_cube(Value *v, i32 side, i32 levels, i32 usage, i32 format, i32 pool, Value *out) {
    return createTexture(v, side, side, 1, levels, usage, format, pool, out);
}
i32 e_scene_new_volume(Value *v, i32 w, i32 h, i32 depth, i32 levels, i32 usage, i32 format, i32 pool,
                       Value *out) {
    return createTexture(v, w, h, depth, levels, usage, format, pool, out);
}
i32 e_scene_draw(Value *v, i32 primitive, i32 first, i32 count) {
    return v->device && render(*v->device, primitive, 0, first, count);
}
i32 e_scene_draw_indexed(Value *v, i32 primitive, i32 base, i32 min, i32 vertices, i32 first, i32 count) {
    return v->device && render(*v->device, primitive, base, first, count, min, vertices, true);
}
i32 e_scene_stream(Value *v, i32 channel, Value *buffer, i32 offset, i32 stride) {
    auto r = asset(buffer);
    if (!v->device || channel != 0 || !r || r->owner.lock() != v->device || r->type != 6)
        return false;
    if (!stride && offset > 0) {
        stride = offset;
        offset = 0;
    }
    if (offset < 0 || stride <= 0 || stride > 65535 || offset > r->buffer.size() - stride)
        return false;
    auto &s = v->device->state;
    s.vertices = r;
    s.offset = offset;
    s.stride = stride;
    return true;
}
i32 e_scene_set_indices(Value *v, Value *indices) {
    auto r = asset(indices);
    if (!v->device || !r || r->owner.lock() != v->device || r->type != 7)
        return false;
    v->device->state.indices = r;
    return true;
}
i32 e_scene_set_fvf(Value *v, i32 format) {
    if (!v->device || !vertexSize(format))
        return false;
    v->device->state.fvf = format;
    return true;
}
i32 e_scene_fvf(Value *v) {
    return v->device ? v->device->state.fvf : 0;
}
i32 e_scene_set_render(Value *v, i32 key, i32 value) {
    if (!v->device || key < 1 || key > 255)
        return false;
    v->device->state.render.insert(key, value);
    return true;
}
i32 e_scene_get_render(Value *v, i32 key) {
    return v->device ? v->device->state.render.value(key) : 0;
}
i32 e_scene_set_transform(Value *v, i32 key, Value *m) {
    if (!v->device || !validTransform(key) || !m)
        return false;
    v->device->state.matrices.insert(key, m->matrix());
    return true;
}
i32 e_scene_get_transform(Value *v, i32 key, Value *out) {
    if (!v->device || !validTransform(key) || !out)
        return false;
    out->setMatrix(v->device->state.matrices.value(key));
    return true;
}
i32 e_scene_multiply(Value *v, i32 key, Value *m) {
    if (!v->device || !validTransform(key) || !m)
        return false;
    auto &matrices = v->device->state.matrices;
    matrices.insert(key, matrices.value(key) * m->matrix());
    return true;
}
i32 e_scene_set_palette(Value *v, i32 index) {
    if (!v->device || index < 0 || index > 65535)
        return false;
    v->device->state.paletteIndex = index;
    return true;
}
i32 e_scene_palette_entry(Value *v, i32 index, Object *record) {
    Fields f(record, 4);
    if (!v->device || !f || index < 0 || index > 65535)
        return false;
    v->device->state.palette[index] = qRgba(f.get(0), f.get(1), f.get(2), f.get(3));
    return true;
}
i32 e_scene_set_texture(Value *v, i32 stage, Object *texture) {
    auto *wrapper = dynamic_cast<Value *>(texture);
    if (!v->device || stage < 0 || stage >= 8 || !wrapper || wrapper->kind < 15 || wrapper->kind > 18)
        return false;
    auto r = wrapper->resource;
    if (r && (r->type < 3 || r->type > 5 || r->owner.lock() != v->device))
        return false;
    if (r)
        v->device->state.textures[stage] = r;
    else
        v->device->state.textures.remove(stage);
    return true;
}
i32 e_scene_get_texture(Value *v, i32 stage, Value *out) {
    return v->device && attach(out, v->device->state.textures.value(stage));
}
i32 e_scene_set_sampler(Value *v, i32 stage, i32 type, i32 state) {
    if (!v->device || stage < 0 || stage >= 8 || type < 1 || type > 13)
        return false;
    v->device->state.sampler[stage * 32 + type] = state;
    return true;
}
i32 e_scene_set_stage(Value *v, i32 stage, i32 type, i32 state) {
    if (!v->device || stage < 0 || stage >= 8 || type < 1 || type > 32)
        return false;
    v->device->state.stages[stage * 64 + type] = state;
    return true;
}
i32 e_scene_processing(Value *v) {
    return v->device ? v->device->state.vertexMode : 0;
}
i32 e_scene_set_processing(Value *v, i32 mode) {
    if (!v->device || (mode != 32 && mode != 64))
        return false;
    v->device->state.vertexMode = mode;
    return true;
}
i32 e_scene_set_depth(Value *v, Value *surface, i32 provided) {
    auto d = v->device;
    auto depth = provided ? page(surface) : Image{};
    if (!d || (provided && (!depth || !(depth->usage & 2) || !d->target ||
                            depth->pixels.size() != d->target->pixels.size() || surface->device != d)))
        return false;
    d->depth = depth;
    return true;
}
i32 e_scene_depth(Value *v, Value *out) {
    return v->device && attachPage(out, v->device, v->device->depth);
}
i32 e_scene_set_target(Value *v, i32 slot, Value *surface) {
    auto target = page(surface);
    if (!v->device || slot != 0 || !target || surface->device != v->device || !(target->usage & 1) ||
        target->locked)
        return false;
    v->device->target = target;
    return true;
}
i32 e_scene_target(Value *v, i32 slot, Value *out) {
    return v->device && !slot && attachPage(out, v->device, v->device->target);
}
i32 e_scene_back(Value *v, i32 chain, i32 index, Value *out) {
    return v->device && !chain && !index && attachPage(out, v->device, v->device->back);
}
i32 e_scene_copy_front(Value *v, i32 chain, Value *out) {
    return v->device && !chain && blit(v->device->front, page(out), nullptr, nullptr, false, false);
}
i32 e_scene_mode(Value *v, i32 chain, Object *out) {
    return v->device && !chain && mode(out, v->device->parameters);
}
i32 e_scene_viewport(Value *v, Object *out) {
    Fields f(out, 6);
    if (!v->device || !v->device->target || !f)
        return false;
    auto size = v->device->target->pixels.size();
    f.put(0, 0);
    f.put(1, 0);
    f.put(2, size.width());
    f.put(3, size.height());
    f.put(4, 0.f);
    f.put(5, 1.f);
    return true;
}
i32 e_scene_caps(Value *v, Object *out) {
    Fields f(out, 26);
    if (!f || !v->device)
        return false;
    for (int i = 0; i < 26; ++i)
        f.put(i, 0);
    f.put(0, 2);
    f.put(13, maxSide);
    f.put(14, maxSide);
    f.put(15, 2048);
    f.put(18, 1);
    f.put(22, 1000000);
    return true;
}
void e_scene_move_cursor(Value *v, i32 x, i32 y, i32 flags) {
    if (!v->device || (flags & ~1))
        return;
    auto *target = window(v->device->parameters.window);
    if (!target || !target->rect().contains(x, y))
        return;
    v->device->cursorPosition = QPoint(x, y);
    v->device->moveCursor = !flags;
    if (flags && target->isActiveWindow())
        QCursor::setPos(target->mapToGlobal(QPoint(x, y)));
}
i32 e_scene_patches(Value *v, float segments) {
    if (!v->device || !std::isfinite(segments) || segments > 16)
        return false;
    v->device->state.patchSegments = segments < 1 ? 0 : int(std::ceil(segments));
    return true;
}
i32 e_scene_set_cursor(Value *v, i32 x, i32 y, Value *image) {
    if (!v->device)
        return false;
    auto *target = window(v->device->parameters.window);
    auto surface = page(image);
    if (!target || !surface || !surface->pixels.rect().contains(x, y) || surface->pixels.width() > 256 ||
        surface->pixels.height() > 256)
        return false;
    v->device->cursor = std::make_unique<QCursor>(QPixmap::fromImage(surface->pixels), x, y);
    if (v->device->cursorShown)
        target->setCursor(*v->device->cursor);
    return true;
}
i32 e_scene_cursor(Value *v, i32 visible) {
    if (!v->device)
        return false;
    auto *w = window(v->device->parameters.window);
    if (!w)
        return false;
    v->device->cursorShown = visible != 0;
    if (!visible)
        w->setCursor(Qt::BlankCursor);
    else if (v->device->cursor)
        w->setCursor(*v->device->cursor);
    else
        w->unsetCursor();
    return true;
}
i32 e_scene_stretch(Value *v, Value *source, Object *from, Value *dest, Object *to, i32 filter) {
    return v->device && source && dest && source->device == v->device && dest->device == v->device &&
           filter >= 0 && filter <= 2 && blit(page(source), page(dest), from, to, true, filter == 2);
}
i32 e_scene_blit(Value *v, Value *source, Object *from, Value *dest, i32 x, i32 y) {
    return v->device && source && dest && source->device == v->device && dest->device == v->device &&
           blit(page(source), page(dest), from, nullptr, false, false, x, y);
}
i32 e_scene_fill(Value *v, Value *target, i32 color, Object *bounds) {
    return v->device && target && target->device == v->device && fill(page(target), QRgb(color), bounds);
}
i32 e_scene_offscreen(Value *v, i32 w, i32 h, i32 format, i32 pool, Value *out) {
    return v->device && attachPage(out, v->device, makeSurface(w, h, format, 0, pool));
}
i32 e_scene_render_target(Value *v, i32 w, i32 h, i32 format, i32 multi, i32 quality, i32, Value *out) {
    return v->device && !multi && !quality && attachPage(out, v->device, makeSurface(w, h, format, 1, 0));
}
i32 e_scene_surface_valid(Value *v, i32 flags, Object *record) {
    QRect area;
    return colourLock(page(v), flags, record, area);
}
i32 e_scene_surface_lock(Value *v, i32 flags, Object *record, Object *out) {
    Fields f(out, 2, 2);
    auto img = page(v);
    QRect area;
    if (!f || !colourLock(img, flags, record, area))
        return false;
    int pitch = pixelSize(img->format) * area.width();
    QByteArray data(pitch * area.height(), Qt::Uninitialized);
    if (!transferPixels(img, area, reinterpret_cast<uchar *>(data.data()), false) || !f.putBytes(1, data))
        return false;
    f.put(0, pitch);
    img->locked = true;
    return true;
}
i32 e_scene_surface_unlock(Value *v) {
    auto img = page(v);
    if (!img || !img->locked)
        return false;
    img->locked = false;
    return true;
}
i32 e_scene_cooperative(Value *v) {
    if (!v->device)
        return 1;
    int handle = v->device->parameters.window;
    return handle && !window(handle) ? 2 : 0;
}
i32 e_scene_validate(Value *v) {
    if (!v->device || !v->device->target || v->device->target->locked)
        return -1;
    return v->device->state.textures.size() > 1 ? -1 : 1;
}
i32 e_scene_adapters(Value *) {
    return adapterCount();
}
i32 e_scene_current_mode(Value *v, i32 index, Object *out) {
    return screenMode(v, index, 0, out);
}
i32 e_scene_enum_mode(Value *v, i32 index, i32 format, Object *out) {
    return screenMode(v, index, format, out);
}
i32 e_scene_check_device(Value *, i32 index, i32 kind, i32 display, i32 back, i32 windowed) {
    return index >= 0 && index < adapterCount() && kind >= 1 && kind <= 2 && windowed &&
           (!display || pixelSize(display)) && (!back || pixelSize(back));
}
i32 e_scene_check_format(Value *, i32 index, i32 kind, i32 display, i32 usage, i32 type, i32 format) {
    if (index < 0 || index >= adapterCount() || kind < 1 || kind > 2 || (display && !pixelSize(display)))
        return false;
    if (type == 6)
        return format == 100;
    if (type == 7)
        return format == 101 || format == 102;
    return type >= 1 && type <= 5 && ((usage & 2) ? depthFormat(format) : bool(pixelSize(format)));
}
i32 e_scene_state(Value *v, i32 type, Value *out) {
    if (!v->device || type < 1 || type > 3 || !out)
        return false;
    auto r = std::make_shared<Resource>();
    r->owner = v->device;
    r->type = type;
    r->state = std::make_shared<State>(v->device->state);
    return attach(out, r);
}
i32 e_scene_start_state(Value *v) {
    if (!v->device || v->device->recording)
        return false;
    v->device->recording = std::make_shared<State>(v->device->state);
    return true;
}
i32 e_scene_end_state(Value *v, Value *out) {
    if (!v->device || !v->device->recording || !e_scene_state(v, 1, out))
        return false;
    v->device->state = *v->device->recording;
    v->device->recording.reset();
    return true;
}
i32 e_scene_apply_state(Value *v) {
    auto r = asset(v);
    if (!v->device || !r || !r->state)
        return false;
    auto &dest = v->device->state;
    const auto &state = *r->state;
    if (r->type == 1)
        dest = state;
    if (r->type == 2) {
        dest.pixelProgram = state.pixelProgram;
        dest.pixelUniforms = state.pixelUniforms;
        dest.render = state.render;
        dest.sampler = state.sampler;
        dest.stages = state.stages;
        dest.textures = state.textures;
        dest.palette = state.palette;
        dest.paletteIndex = state.paletteIndex;
    }
    if (r->type == 3) {
        dest.matrices = state.matrices;
        dest.lights = state.lights;
        dest.enabled = state.enabled;
        dest.vertexProgram = state.vertexProgram;
        dest.vertexUniforms = state.vertexUniforms;
        dest.patchSegments = state.patchSegments;
        dest.material = state.material;
        dest.vertexMode = state.vertexMode;
        dest.fvf = state.fvf;
        dest.stride = state.stride;
        dest.offset = state.offset;
        dest.vertices = state.vertices;
        dest.indices = state.indices;
    }
    return true;
}
i32 e_scene_capture_state(Value *v) {
    auto r = asset(v);
    if (!v->device || !r || !r->state)
        return false;
    *r->state = v->device->state;
    return true;
}
i32 e_scene_new_chain(Value *v, Object *params, Value *out) {
    if (!v->device)
        return false;
    auto r = std::make_shared<Resource>();
    if (!readParameters(params, v->device->parameters.window, r->parameters))
        return false;
    auto &p = r->parameters;
    r->owner = v->device;
    r->page = makeSurface(p.width, p.height, p.format, 1, 0);
    r->front = makeSurface(p.width, p.height, p.format, 1, 0);
    return r->page && r->front && attach(out, r);
}
i32 e_scene_chain_back(Value *v, i32 index, Value *out) {
    return v->device && !index && attachPage(out, v->device, page(v));
}
i32 e_scene_chain_front(Value *v, Value *target) {
    auto r = asset(v);
    return r && blit(r->front, page(target), nullptr, nullptr, false, false);
}
i32 e_scene_chain_mode(Value *v, Object *out) {
    return v->resource && mode(out, v->resource->parameters);
}
i32 e_scene_chain_parameters(Value *v, Object *out) {
    return v->resource && writeParameters(out, v->resource->parameters);
}
i32 e_scene_chain_present(Value *v, Object *from, Object *to, i32 handle) {
    auto r = asset(v);
    return v->device && r && present(*v->device, r->parameters, r->page, r->front, from, to, handle);
}
} // extern "C"
