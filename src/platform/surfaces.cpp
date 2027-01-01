#include "../libs/extensions.hpp"
#include "../rt_array.hpp"
#include "pcm.hpp"
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include "gamepad.hpp"

using namespace e::rt;
namespace {
constexpr int maxSide = 16384, maxArea = 16 * 1024 * 1024;
constexpr int maxCoord = 1 << 24;
bool sizeAllowed(int width, int height) {
    return width > 0 && height > 0 && width <= maxSide && height <= maxSide &&
           i64(width) * height <= maxArea;
}
bool coordinate(int n) {
    return n >= -maxCoord && n <= maxCoord;
}
bool bounds(int x, int y, int right, int bottom) {
    return coordinate(x) && coordinate(y) && coordinate(right) && coordinate(bottom);
}
int clamped(i64 n) {
    return int(qBound<i64>(INT_MIN, n, INT_MAX));
}
int intValue(double n) {
    if (!std::isfinite(n))
        return 0;
    return int(qBound(double(INT_MIN), n, double(INT_MAX)));
}
int red(int color) {
    return color & 255;
}
int green(int color) {
    return (color >> 8) & 255;
}
int blue(int color) {
    return (color >> 16) & 255;
}
int rgb(int r, int g, int b) {
    return (r & 255) | ((g & 255) << 8) | ((b & 255) << 16);
}
QRgb packed(int color) {
    return qRgb(red(color), green(color), blue(color));
}
int unpacked(QRgb color) {
    return rgb(qRed(color), qGreen(color), qBlue(color));
}
QRgb mix(QRgb dst, QRgb src, int factor) {
    auto blend = [=](int a, int b) {
        return (a * (256 - factor) + b * factor + 128) >> 8;
    };
    return qRgb(blend(qRed(dst), qRed(src)), blend(qGreen(dst), qGreen(src)),
                blend(qBlue(dst), qBlue(src)));
}
QApplication *gui() {
    auto app = qobject_cast<QApplication *>(QCoreApplication::instance());
    return app && app->thread() == QThread::currentThread() ? app : nullptr;
}
QWidget *target(i32 handle) {
    if (!gui() || handle <= 0)
        return nullptr;
    auto w = qobject_cast<QWidget *>(controlFromHandle(handle));
    return w && projectControlHandle(w) == handle ? w : nullptr;
}
QString localPath(Object *file) {
    auto name = QDir::fromNativeSeparators(str(file));
    if (name.isEmpty() || name.contains(QChar::Null) || name.contains("://") || name.startsWith("//") ||
        name.startsWith(':') || name.contains('\\'))
        return {};
    QFileInfo info(name);
#ifdef Q_OS_WIN
    auto path = QDir::fromNativeSeparators(info.absoluteFilePath());
    if (path.size() < 3 || path.mid(1, 2) != ":/" || path.mid(2).contains(':'))
        return {};
#endif
    return info.isSymLink() ? QString{} : info.absoluteFilePath();
}
QByteArray readLocal(Object *name) {
    QFileInfo info(localPath(name));
    constexpr int limit = 64 * 1024 * 1024;
    if (!info.isFile() || info.size() < 1 || info.size() > limit)
        return {};
    QFile f(info.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    auto data = f.read(limit + 1);
    return data.size() <= limit ? data : QByteArray{};
}
QImage readImage(Object *name) {
    auto bytes = readLocal(name);
    QByteArray format;
    if (bytes.startsWith("BM"))
        format = "bmp";
    else if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
        format = "png";
    else if (bytes.startsWith("\xff\xd8\xff"))
        format = "jpeg";
    else
        return {};
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::ReadOnly))
        return {};
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    auto size = reader.size();
    if (!sizeAllowed(size.width(), size.height()))
        return {};
    auto image = reader.read();
    return image.size() == size ? image : QImage{};
}
Array *primitiveArray(Object *o) {
    auto a = dynamic_cast<Array *>(o);
    return a && !a->managed ? a : nullptr;
}
template <class T> struct Device final : NativeObject {
    std::shared_ptr<T> state;
    Device() : state(std::make_shared<T>()) {}
    explicit Device(std::shared_ptr<T> p) : state(std::move(p)) {}
    Device *clone() const override { return new Device(state); }
};
template <class T> std::shared_ptr<T> get(Object *o) {
    auto d = dynamic_cast<Device<T> *>(o);
    return d ? d->state : nullptr;
}

std::atomic<i64> allocatedPixels{0};
struct Image {
    QImage pixels;
    QByteArray alpha;
    QRgb key = qRgb(0, 0, 0);
    int locks = 0, storage = 2, depth = 32;
    std::optional<QFont> activeFont, selectedFont;
    Image() = default;
    Image(const Image &) = delete;
    ~Image() { allocatedPixels.fetch_sub(area()); }
    int width() const { return pixels.width(); }
    int height() const { return pixels.height(); }
    int area() const { return width() * height(); }
    bool valid() const { return !pixels.isNull(); }
    QRgb color(int value) const { return depth == 8 ? qRgb(value & 255, 0, 0) : packed(value); }
    QRgb *row(int y) { return reinterpret_cast<QRgb *>(pixels.scanLine(y)); }
    QRgb at(int x, int y) const { return reinterpret_cast<const QRgb *>(pixels.constScanLine(y))[x]; }
    bool reset(QImage source, int bits, int allocation = 2) {
        if (source.isNull() || locks || allocation < 0 || allocation > 2)
            return false;
        auto count = source.width() * source.height();
        i64 delta = i64(count) - area();
        if (allocatedPixels.fetch_add(delta) + delta > 64 * 1024 * 1024) {
            allocatedPixels.fetch_sub(delta);
            return false;
        }
        QImage loaded;
        if (bits == 8 && source.format() == QImage::Format_Indexed8) {
            loaded = QImage(source.size(), QImage::Format_RGB32);
            if (!loaded.isNull())
                for (int y = 0; y < loaded.height(); ++y) {
                    auto line = reinterpret_cast<QRgb *>(loaded.scanLine(y));
                    const uchar *data = source.constScanLine(y);
                    for (int x = 0; x < loaded.width(); ++x)
                        line[x] = qRgb(data[x], 0, 0);
                }
        } else
            loaded = source.convertToFormat(QImage::Format_RGB32);
        if (loaded.isNull()) {
            allocatedPixels.fetch_sub(delta);
            return false;
        }
        pixels = std::move(loaded);
        depth = bits;
        storage = allocation;
        alpha.clear();
        key = qRgb(0, 0, 0);
        return true;
    }
    bool create(int w, int h, int bits, int storage = 2) {
        if (!sizeAllowed(w, h))
            return false;
        QImage image(w, h, QImage::Format_RGB32);
        if (image.isNull())
            return false;
        image.fill(Qt::black);
        return reset(std::move(image), bits, storage);
    }
};
using Page = std::shared_ptr<Image>;
struct Layer {
    Page source;
    int x = 0, y = 0;
};
struct Effect {
    bool key = false;
    int flip = 0, mode = 0, factor = 256, width = 0, height = 0;
    double scale = 1, angle = 0;
};
// All copies, including sprite frames, use the same top-left coordinates.
// Source and target may refer to the same surface. Implicit sharing keeps a
// snapshot until the first destination pixel is modified.
bool blit(const Image &src, Image &dst, int x, int y, QRect source, Effect op = {}) {
    if (!src.valid() || !dst.valid() || !coordinate(x) || !coordinate(y) || op.mode < 0 || op.mode > 4 ||
        op.flip < 0 || op.flip > 2 || op.factor < 0 || op.factor > 256 || !std::isfinite(op.angle) ||
        !(op.scale > 0 && op.scale <= maxSide) || op.width < 0 || op.height < 0)
        return false;
    source = source.intersected(src.pixels.rect());
    if (source.isEmpty())
        return false;
    int width = op.width ? op.width : intValue(source.width() * op.scale + .5);
    int height = op.height ? op.height : intValue(source.height() * op.scale + .5);
    if (!sizeAllowed(width, height) || (op.mode == 3 && src.alpha.size() != src.area()))
        return false;
    QTransform transform;
    transform.translate(x + width * .5, y + height * .5);
    transform.rotate(std::fmod(op.angle, 360.));
    transform.scale(double(width) / source.width(), double(height) / source.height());
    transform.translate(-source.width() * .5, -source.height() * .5);
    QRect dest = transform.mapRect(QRectF(0, 0, source.width(), source.height()))
                     .toAlignedRect()
                     .intersected(dst.pixels.rect());
    if (dest.isEmpty())
        return true;
    auto inverse = transform.inverted();
    const QImage image = src.pixels;
    for (int row = dest.top(); row <= dest.bottom(); ++row) {
        auto pixels = dst.row(row);
        for (int col = dest.left(); col <= dest.right(); ++col) {
            auto p = inverse.map(QPointF(col + .5, row + .5));
            int i = int(std::floor(p.x())), j = int(std::floor(p.y()));
            if (i < 0 || j < 0 || i >= source.width() || j >= source.height())
                continue;
            int sx = op.flip == 1 ? source.right() - i : source.left() + i,
                sy = op.flip == 2 ? source.bottom() - j : source.top() + j;
            auto value = reinterpret_cast<const QRgb *>(image.constScanLine(sy))[sx];
            if (op.key && value == src.key)
                continue;
            auto &pixel = pixels[col];
            switch (op.mode) {
                case 1:
                    pixel = mix(value, pixel, op.factor);
                    break;
                case 2:
                    pixel = mix(qRgb(0, 0, 0), pixel, op.factor);
                    break;
                case 3: {
                    int a = uchar(src.alpha.at(sy * src.width() + sx));
                    pixel = mix(pixel, value, a + (a == 255));
                    break;
                }
                case 4:
                    pixel = mix(qRgb(0, 0, 0), value, op.factor);
                    break;
                default:
                    pixel = value;
                    break;
            }
        }
    }
    return true;
}
class Frame final : public QWidget {
    QImage image;
    bool stretch = false;

public:
    explicit Frame(QWidget *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::NoFocus);
        parent->installEventFilter(this);
        setGeometry(parent->rect());
        lower();
        show();
    }
    bool eventFilter(QObject *w, QEvent *e) override {
        if (w == parentWidget() && e->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());
        return false;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), Qt::black);
        if (image.isNull())
            return;
        if (stretch)
            p.drawImage(rect(), image);
        else
            p.drawImage(0, 0, image);
    }
    void present(QImage frame, bool scale, bool delayed) {
        image = std::move(frame);
        stretch = scale;
        if (delayed)
            update();
        else
            repaint();
    }
};

using Palette = std::array<QRgb, 256>;
struct Screen {
    QPointer<QWidget> owner;
    QPointer<Frame> display;
    Page front = std::make_shared<Image>(), back = std::make_shared<Image>();
    Palette palette;
    bool full = false, wasFull = false, preferCache = false;
    int frames = 0, fps = 0;
    QElapsedTimer elapsed;
    qint64 lastSync = 0;
    Screen() {
        for (int i = 0; i < 256; ++i)
            palette[i] = qRgb(i, i, i);
    }
    ~Screen() { resetWindow(); }
    bool valid() const { return owner && front->valid() && back->valid() && gui(); }
    void resetWindow() {
        delete display.data();
        if (owner && full && !wasFull && owner->isFullScreen())
            owner->showNormal();
        owner.clear();
    }
    bool resize(int w, int h, int bits) {
        if (!sizeAllowed(w, h) || (bits != 8 && bits != 16 && bits != 24 && bits != 32))
            return false;
        auto a = std::make_shared<Image>(), b = std::make_shared<Image>();
        if (!a->create(w, h, bits) || !b->create(w, h, bits, preferCache ? 0 : 1))
            return false;
        front = std::move(a);
        back = std::move(b);
        return true;
    }
    QImage mapped(QImage image) const {
        if (front->depth != 8)
            return image;
        for (int y = 0; y < image.height(); ++y) {
            auto line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
                line[x] = palette[qRed(line[x])];
        }
        return image;
    }
    bool present(bool delayed, bool scale, bool showFps) {
        if (!valid() || front->locks || back->locks)
            return false;
        if (!display)
            display = new Frame(owner);
        front->pixels = back->pixels;
        if (!elapsed.isValid())
            elapsed.start();
        ++frames;
        if (elapsed.elapsed() >= 1000) {
            fps = qRound(1000. * frames / elapsed.restart());
            frames = 0;
            lastSync = 0;
        }
        auto image = mapped(front->pixels);
        if (showFps) {
            QPainter p(&image);
            p.setPen(Qt::white);
            p.drawText(4, 16, QString::number(fps) + " FPS");
        }
        display->present(std::move(image), scale || full, delayed);
        return true;
    }
    QScreen *monitor() const {
        if (valid())
            if (auto w = owner->window()->windowHandle())
                if (w->screen())
                    return w->screen();
        return gui() ? QGuiApplication::primaryScreen() : nullptr;
    }
};

bool channels(int r, int g, int b) {
    return r >= 0 && r < 256 && g >= 0 && g < 256 && b >= 0 && b < 256;
}
bool paletteFade(Screen &s, int wait, const Palette &target) {
    if (!s.valid() || s.front->depth != 8 || wait < 0 || wait > 1000)
        return false;
    Palette previous = s.palette;
    int frames = wait ? 64 : 1;
    for (int i = 1; i <= frames; ++i) {
        for (int j = 0; j < 256; ++j)
            s.palette[j] = mix(previous[j], target[j], i * 256 / frames);
        if (!s.present(false, true, false))
            return false;
        if (wait && i < frames)
            QThread::msleep(wait);
    }
    return true;
}
int wrap(i64 n, int side) {
    return int((n % side + side) % side);
}
} // namespace
extern "C" {
Object *e_surface_new_screen() {
    return new Device<Screen>();
}
Object *e_surface_new_page() {
    return new Device<Image>();
}
Object *e_surface_new_layer() {
    return new Device<Layer>();
}
i32 e_surface_screen_setup(Object *o, i32 handle, i32 w, i32 h, i32 bits, i32 full) {
    auto screen = get<Screen>(o);
    auto owner = target(handle);
    if (!screen || !owner || (full && !owner->isWindow()) || !screen->resize(w, h, bits))
        return 0;
    screen->resetWindow();
    screen->owner = owner;
    screen->full = full;
    screen->wasFull = owner->isFullScreen();
    if (full && !screen->wasFull)
        owner->showFullScreen();
    return 1;
}
i32 e_surface_screen_file(Object *o, Object *path, i32 palette) {
    auto s = get<Screen>(o);
    if (!s || !s->valid())
        return 0;
    auto image = readImage(path);
    if (image.isNull())
        return 0;
    if (palette) {
        auto table = image.colorTable();
        if (table.isEmpty())
            return 0;
        for (int i = 0; i < qMin(table.size(), 256); ++i)
            s->palette[i] = table.at(i);
        return 1;
    }
    Image source;
    return source.reset(image, s->back->depth) && blit(source, *s->back, 0, 0, source.pixels.rect());
}
i32 e_surface_screen_present(Object *o, i32 delayed, i32 scale, i32 showFps) {
    auto s = get<Screen>(o);
    return s && s->present(delayed, scale, showFps);
}
i32 e_surface_screen_entry(Object *o, i32 index, i32 r, i32 g, i32 b) {
    auto s = get<Screen>(o);
    if (!s || !s->valid() || index < 0 || index >= 256 || !channels(r, g, b))
        return 0;
    s->palette[index] = qRgb(r, g, b);
    return 1;
}
i32 e_surface_screen_channel(Object *o, i32 index, i32 channel) {
    auto s = get<Screen>(o);
    if (!s || index < 0 || index >= 256)
        return 0;
    auto color = s->palette[index];
    switch (channel) {
        case 0:
            return qRed(color);
        case 1:
            return qGreen(color);
        case 2:
            return qBlue(color);
        default:
            return 0;
    }
}
i32 e_surface_screen_palette(Object *o, i32 gray, i32 r, i32 g, i32 b) {
    auto s = get<Screen>(o);
    if (!s || !s->valid() || !channels(r, g, b))
        return 0;
    for (auto &v : s->palette) {
        int intensity = qGray(v);
        v = gray ? qRgb(intensity, intensity, intensity) : qRgb(r, g, b);
    }
    return 1;
}
i32 e_surface_screen_fade_palette(Object *o, i32 wait, Object *colors) {
    auto s = get<Screen>(o);
    auto p = primitiveArray(colors);
    if (!s || !p || p->data.size() < 256)
        return 0;
    Palette table;
    for (int i = 0; i < 256; ++i)
        table[i] = packed(i32(p->data[i].value));
    return paletteFade(*s, wait, table);
}
i32 e_surface_screen_info(Object *o, i32 index) {
    auto s = get<Screen>(o);
    if (!s)
        return 0;
    if (index == 4)
        return s->monitor() != nullptr;
    if (!s->valid())
        return 0;
    switch (index) {
        case 0:
            return s->back->width();
        case 1:
            return s->back->height();
        case 2:
            return s->back->depth;
        case 3:
            return s->full;
        default:
            return 0;
    }
}
Object *e_surface_screen_page(Object *o, i32 front) {
    auto s = get<Screen>(o);
    return s && s->valid() ? new Device<Image>(front ? s->front : s->back) : new Device<Image>();
}
i32 e_surface_screen_mode(Object *o, i32 index, i32 *w, i32 *h, i32 *bits) {
    auto s = get<Screen>(o);
    auto screen = s ? s->monitor() : nullptr;
    if (!screen || index != 1 || !w || !h || !bits)
        return 0;
    *w = screen->size().width();
    *h = screen->size().height();
    *bits = screen->depth();
    return 1;
}
i32 e_surface_screen_supports(Object *o, i32 w, i32 h, i32 bits) {
    auto s = get<Screen>(o);
    auto screen = s ? s->monitor() : nullptr;
    return screen && screen->size() == QSize(w, h) && screen->depth() == bits;
}
i32 e_surface_screen_wait(Object *o) {
    auto s = get<Screen>(o);
    auto screen = s ? s->monitor() : nullptr;
    if (!screen || !s->valid())
        return 0;
    double rate = screen->refreshRate();
    int period = qBound(1, qRound(1000. / (rate > 1 ? rate : 60.)), 100);
    if (!s->elapsed.isValid())
        s->elapsed.start();
    i64 delay = s->lastSync + period - s->elapsed.elapsed();
    if (delay > 0)
        QThread::msleep(unsigned(delay));
    s->lastSync = s->elapsed.elapsed();
    return 1;
}
void e_surface_screen_cache(Object *o, i32 prefer) {
    auto s = get<Screen>(o);
    if (s)
        s->preferCache = prefer;
}
i32 e_surface_screen_resize(Object *o, i32 w, i32 h, i32 bits) {
    auto s = get<Screen>(o);
    return s && s->valid() && s->resize(w, h, bits);
}
i32 e_surface_screen_fade(Object *o, i32 wait, i32 black) {
    auto s = get<Screen>(o);
    if (!s || !s->valid() || wait < 0 || wait > 1000)
        return 0;
    if (!s->display)
        s->display = new Frame(s->owner);
    auto first = s->mapped(s->front->pixels), last = s->mapped(s->back->pixels);
    if (black)
        last.fill(Qt::black);
    int frames = wait ? 32 : 1;
    for (int i = 1; i <= frames; ++i) {
        auto frame = first.copy();
        if (frame.isNull())
            return 0;
        QPainter p(&frame);
        p.setOpacity(double(i) / frames);
        p.drawImage(0, 0, last);
        p.end();
        s->display->present(std::move(frame), true, false);
        if (wait && i < frames)
            QThread::msleep(wait);
    }
    if (black)
        s->front->pixels.fill(Qt::black);
    else
        s->front->pixels = s->back->pixels;
    return 1;
}
i32 e_surface_layer_file(Object *o, Object *screen, Object *name, i32 storage) {
    auto layer = get<Layer>(o);
    auto s = get<Screen>(screen);
    if (!layer || !s || !s->valid())
        return 0;
    auto source = std::make_shared<Image>();
    if (!source->reset(readImage(name), s->back->depth, storage))
        return 0;
    *layer = {source, 0, 0};
    return 1;
}
i32 e_surface_layer_use(Object *o, Object *page) {
    auto layer = get<Layer>(o);
    auto source = get<Image>(page);
    if (!layer || !source || !source->valid())
        return 0;
    *layer = {source, 0, 0};
    return 1;
}
i32 e_surface_layer_move(Object *o, i32 x, i32 y, i32 absolute) {
    auto layer = get<Layer>(o);
    if (!layer || !layer->source || !layer->source->valid())
        return 0;
    layer->x = wrap(i64(x) + (absolute ? 0 : layer->x), layer->source->width());
    layer->y = wrap(i64(y) + (absolute ? 0 : layer->y), layer->source->height());
    return 1;
}
i32 e_surface_layer_draw(Object *o, Object *page, i32 x, i32 y, i32 keyed) {
    auto layer = get<Layer>(o);
    auto dst = get<Image>(page);
    if (!layer || !layer->source || !layer->source->valid() || !dst || !dst->valid())
        return 0;
    const QImage source = layer->source->pixels;
    for (int j = 0; j < dst->height(); ++j) {
        int sy = wrap(i64(j) - layer->y - y, source.height());
        auto row = reinterpret_cast<const QRgb *>(source.constScanLine(sy));
        auto target = dst->row(j);
        int sx = wrap(-i64(layer->x) - x, source.width());
        for (int i = 0; i < dst->width(); ++i) {
            if (!keyed || row[sx] != layer->source->key)
                target[i] = row[sx];
            if (++sx == source.width())
                sx = 0;
        }
    }
    return 1;
}
i32 e_surface_page_new(Object *o, Object *screen, i32 w, i32 h, i32 storage) {
    auto s = get<Screen>(screen);
    auto dst = get<Image>(o);
    return dst && s && s->valid() && dst->create(w, h, s->back->depth, storage);
}
i32 e_surface_page_load(Object *o, Object *screen, Object *name, i32 storage) {
    auto s = get<Screen>(screen);
    auto dst = get<Image>(o);
    return dst && s && s->valid() && dst->reset(readImage(name), s->back->depth, storage);
}
i32 e_surface_page_reload(Object *o, Object *name) {
    auto dst = get<Image>(o);
    return dst && dst->valid() && dst->reset(readImage(name), dst->depth, dst->storage);
}
i32 e_surface_page_put(Object *o, i32 x, i32 y, i32 color, i32 alpha) {
    auto dst = get<Image>(o);
    if (!dst || !dst->pixels.rect().contains(x, y) || alpha < 0 || alpha > 256)
        return 0;
    auto &p = dst->row(y)[x];
    p = mix(p, dst->color(color), alpha);
    return 1;
}
i32 e_surface_page_get(Object *o, i32 x, i32 y) {
    auto src = get<Image>(o);
    return src && src->pixels.rect().contains(x, y) ? unpacked(src->at(x, y)) : -1;
}
i32 e_surface_page_line(Object *o, i32 x, i32 y, i32 right, i32 bottom, i32 color, i32 invert) {
    auto dst = get<Image>(o);
    if (!dst || !dst->valid() || !bounds(x, y, right, bottom))
        return 0;
    QPainter p(&dst->pixels);
    if (invert)
        p.setCompositionMode(QPainter::RasterOp_SourceXorDestination);
    p.setPen(QColor(dst->color(color)));
    p.drawLine(x, y, right, bottom);
    return p.isActive();
}
i32 e_surface_page_rect(Object *o, i32 x, i32 y, i32 right, i32 bottom, i32 radius, i32 color, i32 fill) {
    auto dst = get<Image>(o);
    if (!dst || !dst->valid() || !bounds(x, y, right, bottom) || radius < 0 || right <= x || bottom <= y)
        return 0;
    QPainter p(&dst->pixels);
    QColor value(dst->color(color));
    if (fill)
        p.fillRect(QRect(x, y, right - x, bottom - y), value);
    else {
        p.setPen(value);
        p.drawRoundedRect(QRect(x, y, right - x - 1, bottom - y - 1), radius, radius);
    }
    return p.isActive();
}
i32 e_surface_page_circle(Object *o, i32 x, i32 y, i32 radius, i32 color, i32 fill) {
    auto dst = get<Image>(o);
    if (!dst || !dst->valid() || !coordinate(x) || !coordinate(y) || radius < 0 || radius > maxSide)
        return 0;
    QPainter p(&dst->pixels);
    QColor value(dst->color(color));
    p.setPen(value);
    if (fill)
        p.setBrush(value);
    if (!radius)
        p.drawPoint(x, y);
    else
        p.drawEllipse(QPoint(x, y), radius, radius);
    return p.isActive();
}
i32 e_surface_page_fill(Object *o, i32 color) {
    auto dst = get<Image>(o);
    if (!dst || !dst->valid())
        return 0;
    dst->pixels.fill(dst->color(color));
    return 1;
}
i32 e_surface_page_text(Object *o, Object *value, i32 color, i32 left, i32 top, i32 right, i32 bottom,
                        i32 wrap) {
    auto dst = get<Image>(o);
    if (!dst || !dst->valid() || !gui() || !bounds(left, top, right, bottom))
        return 0;
    QPainter p(&dst->pixels);
    if (dst->activeFont)
        p.setFont(*dst->activeFont);
    p.setPen(QColor(dst->color(color)));
    auto label = str(value);
    if (wrap)
        p.drawText(QRect(left, top, right - left, bottom - top),
                   Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, label);
    else
        p.drawText(left, top + p.fontMetrics().ascent(), label);
    return p.isActive();
}

i32 e_surface_page_save(Object *o, Object *path) {
    auto src = get<Image>(o);
    auto filename = localPath(path);
    if (!src || !src->valid() || filename.isEmpty())
        return 0;
    QSaveFile file(filename);
    return file.open(QIODevice::WriteOnly) && src->pixels.save(&file, "BMP") && file.commit();
}
i32 e_surface_blit(Object *o, Object *page, i32 x, i32 y, i32 left, i32 top, i32 right, i32 bottom,
                   i32 keyed, i32 flip, i32 mode, i32 factor, i32 width, i32 height, double scale,
                   double angle) {
    auto src = get<Image>(o), dst = get<Image>(page);
    if (!src || !dst || !bounds(left, top, right, bottom) || left >= right || top >= bottom)
        return 0;
    return blit(*src, *dst, x, y, QRect(left, top, right - left, bottom - top),
                {keyed != 0, flip, mode, factor, width, height, scale, angle});
}
i32 e_surface_page_set_key(Object *o, i32 color, i32 corner) {
    auto src = get<Image>(o);
    if (!src || !src->valid())
        return 0;
    src->key = corner ? src->at(0, 0) : src->color(color);
    return 1;
}
i32 e_surface_page_key(Object *o) {
    auto src = get<Image>(o);
    return src ? unpacked(src->key) : 0;
}
i32 e_surface_page_font(Object *o, Object *name, i32 width, i32 height, i32 weight) {
    auto dst = get<Image>(o);
    if (!dst || !gui() || width < 0 || width > 4096 || !height || height < -4096 || height > 4096 ||
        weight < 0 || weight > 1000)
        return 0;
    QFont font(str(name));
    font.setPixelSize(std::abs(height));
    font.setWeight(weight ? qBound(0, QFont::Normal + (weight - 400) * QFont::Normal / 600, 99)
                          : QFont::Normal);
    if (width)
        font.setStretch(qBound(1, 100 * width / qMax(1, QFontMetrics(font).averageCharWidth()), 4000));
    dst->selectedFont = font;
    return 1;
}
i32 e_surface_page_apply_font(Object *o) {
    auto dst = get<Image>(o);
    if (!dst || !dst->selectedFont)
        return 0;
    dst->activeFont = dst->selectedFont;
    return 1;
}
i32 e_surface_page_lock(Object *o, i32 lock) {
    auto p = get<Image>(o);
    if (!p || !p->valid() || (lock ? p->locks == INT_MAX : p->locks == 0))
        return 0;
    p->locks += lock ? 1 : -1;
    if (lock)
        p->pixels.detach();
    return 1;
}
i32 e_surface_page_size(Object *o, i32 height) {
    auto src = get<Image>(o);
    return src ? (height ? src->height() : src->width()) : 0;
}
Object *e_surface_page_mask(Object *o) {
    auto p = get<Image>(o);
    auto result = new Array(false);
    int n = p ? p->alpha.size() : 0;
    result->resize(false, 1, &n);
    for (int i = 0; i < n; ++i)
        result->data[i].value = uchar(p->alpha[i]);
    return result;
}
i32 e_surface_page_set_mask(Object *o, Object *data) {
    auto p = get<Image>(o);
    auto values = primitiveArray(data);
    if (!p || !p->valid() || !values || int(values->data.size()) != p->area())
        return 0;
    p->alpha.resize(p->area());
    for (int i = 0; i < p->area(); ++i)
        p->alpha[i] = char(values->data[i].value);
    return 1;
}
} // extern "C"

namespace {
enum SpriteProperty {
    X,
    Y,
    SpeedX,
    SpeedY,
    Current,
    Frames,
    Delay,
    State,
    Type,
    Angle,
    Scale,
    Shadow,
    OffsetX,
    OffsetY,
    Transparency,
    StretchX,
    StretchY,
    Properties
};
struct Sprite {
    Image sheet;
    std::weak_ptr<Sprite> links[2];
    std::array<double, Properties> values{};
    int width = 0, height = 0, columns = 0;
    bool hit = false;
    Sprite() {
        values[Scale] = 1;
        values[Shadow] = 128;
    }
    int value(int property) const { return intValue(values[property]); }
    QRect frame() const {
        int index = value(Current);
        if (!columns || index < 0 || index >= value(Frames))
            return {};
        return {(index % columns) * width, (index / columns) * height, width, height};
    }
    QRect area() const {
        if (frame().isEmpty() || !coordinate(value(X)) || !coordinate(value(Y)))
            return {};
        return {value(X), value(Y), width, height};
    }
    bool opaque(int x, int y) const {
        const auto cell = frame();
        return sheet.at(cell.left() + x - value(X), cell.top() + y - value(Y)) != sheet.key;
    }
    bool intersects(const Sprite &other, bool pixels) const {
        auto r = area().intersected(other.area());
        if (r.isEmpty())
            return false;
        if (!pixels)
            return true;
        for (int y = r.top(); y <= r.bottom(); ++y)
            for (int x = r.left(); x <= r.right(); ++x)
                if (opaque(x, y) && other.opaque(x, y))
                    return true;
        return false;
    }
};
} // namespace
extern "C" {
Object *e_surface_new_sprite() {
    return new Device<Sprite>();
}
i32 e_surface_sprite_new(Object *o, Object *screen, Object *file, i32 width, i32 height, i32 frames,
                         i32 storage) {
    auto sprite = get<Sprite>(o);
    auto s = get<Screen>(screen);
    if (!sprite || !s || !s->valid() || !sizeAllowed(width, height) || frames <= 0)
        return 0;
    auto image = readImage(file);
    int columns = image.width() / width, rows = image.height() / height;
    if (i64(rows) * columns < frames || !sprite->sheet.reset(image, s->back->depth, storage))
        return 0;
    sprite->sheet.key = sprite->sheet.at(0, 0);
    sprite->width = width;
    sprite->height = height;
    sprite->columns = columns;
    sprite->values[Current] = 0;
    sprite->values[Frames] = frames;
    sprite->values[StretchX] = width;
    sprite->values[StretchY] = height;
    sprite->hit = false;
    return 1;
}
void e_surface_sprite_set(Object *o, i32 index, double value) {
    auto sprite = get<Sprite>(o);
    if (!sprite || index < 0 || index >= Properties || index == Frames || !std::isfinite(value))
        return;
    if (index == Current && sprite->value(Frames) > 0)
        value = wrap(intValue(value), sprite->value(Frames));
    if (index == Shadow || index == Transparency)
        value = qBound(0., value, 256.);
    if (index == StretchX || index == StretchY)
        value = qBound(0., value, double(maxSide));
    if (index == Scale && !(value > 0 && value <= maxSide))
        return;
    sprite->values[index] = value;
}
double e_surface_sprite_get(Object *o, i32 index) {
    auto sprite = get<Sprite>(o);
    return sprite && index >= 0 && index < Properties ? sprite->values[index] : 0;
}
void e_surface_sprite_link(Object *o, Object *other, i32 previous) {
    auto sprite = get<Sprite>(o);
    auto sibling = get<Sprite>(other);
    if (sprite && sibling != sprite)
        sprite->links[!!previous] = sibling;
}
Object *e_surface_sprite_linked(Object *o, i32 previous) {
    auto sprite = get<Sprite>(o);
    auto link = sprite ? sprite->links[!!previous].lock() : nullptr;
    return link ? new Device<Sprite>(link) : new Device<Sprite>();
}
i32 e_surface_sprite_hit(Object *o, Object *other, i32 pixels) {
    auto a = get<Sprite>(o), b = get<Sprite>(other);
    if (!a || !b)
        return 0;
    bool hit = a->intersects(*b, pixels);
    a->hit = b->hit = hit;
    return hit;
}
i32 e_surface_sprite_state(Object *o) {
    auto sprite = get<Sprite>(o);
    return sprite && sprite->hit;
}
i32 e_surface_sprite_draw(Object *o, Object *page, i32 worldX, i32 worldY, i32 mode) {
    auto s = get<Sprite>(o);
    auto dst = get<Image>(page);
    if (!s || !dst || !s->sheet.valid())
        return 0;
    int x = clamped(i64(s->value(X)) - worldX), y = clamped(i64(s->value(Y)) - worldY);
    Effect effect;
    switch (mode) {
        case 0:
            break;
        case 1:
            effect.key = true;
            break;
        case 2:
        case 3:
            effect.key = mode == 3;
            effect.mode = 1;
            effect.factor = s->value(Transparency);
            break;
        case 4:
        case 5:
            effect.key = mode == 5;
            effect.mode = 1;
            effect.factor = 128;
            break;
        case 6:
        case 7:
            effect.key = mode == 7;
            effect.scale = s->values[Scale];
            break;
        case 8:
        case 9:
            effect.key = mode == 9;
            effect.mode = 2;
            effect.factor = s->value(Shadow);
            x = clamped(i64(x) + s->value(OffsetX));
            y = clamped(i64(y) + s->value(OffsetY));
            break;
        case 10:
        case 11:
            effect.key = mode == 11;
            effect.flip = 1;
            break;
        case 12:
        case 13:
            effect.key = mode == 13;
            effect.flip = 2;
            break;
        case 14:
        case 15:
            effect.key = mode == 15;
            effect.width = s->value(StretchX);
            effect.height = s->value(StretchY);
            break;
        case 16:
        case 17:
            effect.key = mode == 17;
            effect.angle = s->values[Angle];
            effect.scale = s->values[Scale];
            break;
        default:
            return 0;
    }
    return blit(s->sheet, *dst, x, y, s->frame(), effect);
}
} // extern "C"

namespace {
int inputCode(const QKeyEvent &e) {
    int key = e.key();
    if (e.modifiers().testFlag(Qt::KeypadModifier)) {
        if (key >= Qt::Key_0 && key <= Qt::Key_9)
            return 162 + key - Qt::Key_0;
        switch (key) {
            case Qt::Key_Slash:
                return 156;
            case Qt::Key_Asterisk:
                return 157;
            case Qt::Key_Minus:
                return 158;
            case Qt::Key_Plus:
                return 159;
            case Qt::Key_Enter:
                return 160;
            case Qt::Key_Period:
                return 161;
            default:
                break;
        }
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12)
        return 138 + key - Qt::Key_F1;
    switch (key) {
        case Qt::Key_Backspace:
            return 8;
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            return 9;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            return 13;
        case Qt::Key_Escape:
            return 27;
        case Qt::Key_Shift:
            return e.nativeVirtualKey() == 0xa1 ? 129 : 128;
        case Qt::Key_Control:
            return e.nativeVirtualKey() == 0xa3 ? 131 : 130;
        case Qt::Key_Alt:
        case Qt::Key_AltGr:
            return key == Qt::Key_AltGr || e.nativeVirtualKey() == 0xa5 ? 133 : 132;
        case Qt::Key_Left:
            return 134;
        case Qt::Key_Right:
            return 135;
        case Qt::Key_Up:
            return 136;
        case Qt::Key_Down:
            return 137;
        case Qt::Key_Insert:
            return 150;
        case Qt::Key_Delete:
            return 151;
        case Qt::Key_Home:
            return 152;
        case Qt::Key_End:
            return 153;
        case Qt::Key_PageUp:
            return 154;
        case Qt::Key_PageDown:
            return 155;
        case Qt::Key_NumLock:
            return 172;
        case Qt::Key_CapsLock:
            return 173;
        case Qt::Key_ScrollLock:
            return 174;
        case Qt::Key_Print:
            return 175;
        case Qt::Key_Pause:
            return 176;
        default:
            return key >= 32 && key < 127 ? key : 0;
    }
}
QString inputLabel(int key) {
    if (key == 32)
        return "Space";
    if (key > 32 && key < 127)
        return QString(QChar(key));
    if (key >= 138 && key <= 149)
        return "F" + QString::number(key - 137);
    if (key >= 162 && key <= 171)
        return "Num " + QString::number(key - 162);
    if (key >= 260 && key <= 272)
        return "控制器" + QString::number(key - 260);
    static const QMap<int, QString> labels{
        {8, "Backspace"},    {9, "Tab"},           {13, "Enter"},         {27, "Esc"},
        {127, "Delete"},     {128, "Left Shift"},  {129, "Right Shift"},  {130, "Left Ctrl"},
        {131, "Right Ctrl"}, {132, "Left Alt"},    {133, "Right Alt"},    {134, "Left"},
        {135, "Right"},      {136, "Up"},          {137, "Down"},         {150, "Insert"},
        {151, "Del"},        {152, "Home"},        {153, "End"},          {154, "Page Up"},
        {155, "Page Down"},  {156, "Num /"},       {157, "Num *"},        {158, "Num -"},
        {159, "Num +"},      {160, "Num Enter"},   {161, "Num ."},        {172, "Num Lock"},
        {173, "Caps Lock"},  {174, "Scroll Lock"}, {175, "Print Screen"}, {176, "Pause"},
        {256, "鼠标左键"},   {257, "鼠标右键"},    {258, "鼠标中键"},     {259, "鼠标键4"}};
    return labels.value(key);
}
struct Axis {
    QPoint lo, hi, limited, free, delta, previous;
    double sensitivity = 1;
    QPoint constrain(QPoint p) const {
        return {qBound(lo.x(), p.x(), hi.x()), qBound(lo.y(), p.y(), hi.y())};
    }
    void move(double x, double y) {
        int dx = intValue(x * sensitivity), dy = intValue(y * sensitivity);
        free = {clamped(i64(free.x()) + dx), clamped(i64(free.y()) + dy)};
        limited = constrain({clamped(i64(limited.x()) + dx), clamped(i64(limited.y()) + dy)});
    }
    bool refresh() {
        delta = {clamped(i64(free.x()) - previous.x()), clamped(i64(free.y()) - previous.y())};
        previous = free;
        return !delta.isNull();
    }
};
// Install filters only on the selected widget and its own children. Leaving
// the window clears pending state. No system hooks, cursor warping or global
// keyboard queries are needed even for the two priority modes.
class Input final : public QObject, public NativeObject {
    struct Watched {
        QPointer<QWidget> widget;
        bool tracking;
    };
    QVector<Watched> watched;
    QMetaObject::Connection disconnectOwner;
    std::array<uchar, 273> down{}, states{};
    int wheel[2] = {};
    QPoint previous;
    bool busy = false;
    inline static QPointer<Input> exclusive;
    QTimer feedback;
    quint16 lowMotor = 0, highMotor = 0;
    bool stopFeedback() {
        if (!feedback.isActive())
            return false;
        feedback.stop();
        lowMotor = highMotor = 0;
        return pad->rumble(0, 0);
    }
    void releaseController() {
        stopFeedback();
        if (exclusive == this)
            exclusive.clear();
        if (pad)
            pad->close();
    }
    bool activeController() const {
        return pad && controller && owner && owner->isVisible() && owner->isActiveWindow() &&
               (!exclusive || exclusive == this);
    }
    void watch(QWidget *widget) {
        if (!widget || !owner || widget->window() != owner->window())
            return;
        for (auto &item : watched)
            if (item.widget == widget)
                return;
        watched.append({widget, widget->hasMouseTracking()});
        widget->installEventFilter(this);
        widget->setMouseTracking(true);
        for (auto child : widget->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly))
            watch(child);
    }
    void reset() {
        down.fill(0);
        states.fill(0);
        wheel[0] = wheel[1] = scroll[0] = scroll[1] = 0;
        previous = {};
        for (auto &a : axes) {
            a.previous = a.free;
            a.delta = {};
        }
    }
    void detach() {
        releaseController();
        QObject::disconnect(disconnectOwner);
        clock.stop();
        for (auto &item : watched)
            if (item.widget) {
                item.widget->removeEventFilter(this);
                item.widget->setMouseTracking(item.tracking);
            }
        watched.clear();
        owner.clear();
        reset();
    }
    bool eventFilter(QObject *target, QEvent *event) override {
        auto widget = qobject_cast<QWidget *>(target);
        if (!widget || !owner || (widget != owner && !owner->isAncestorOf(widget)) ||
            widget->window() != owner->window())
            return false;
        switch (event->type()) {
            case QEvent::ChildPolished: {
                auto child = static_cast<QChildEvent *>(event)->child();
                watch(qobject_cast<QWidget *>(child));
                break;
            }
            case QEvent::WindowDeactivate:
            case QEvent::Hide:
                if (widget == owner) {
                    stopFeedback();
                    reset();
                }
                break;
            case QEvent::MouseMove:
                if (mouse) {
                    auto e = static_cast<QMouseEvent *>(event);
                    auto p = widget == owner ? e->pos() : widget->mapTo(owner, e->pos());
                    axes[0].move(double(p.x()) - previous.x(), double(p.y()) - previous.y());
                    previous = p;
                    return consumeMouse;
                }
                break;
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonDblClick:
            case QEvent::MouseButtonRelease:
                if (mouse) {
                    auto button = static_cast<QMouseEvent *>(event)->button();
                    int key = button == Qt::LeftButton     ? 256
                              : button == Qt::RightButton  ? 257
                              : button == Qt::MiddleButton ? 258
                              : button == Qt::BackButton   ? 259
                                                           : 0;
                    if (key)
                        down[key] = event->type() != QEvent::MouseButtonRelease;
                    return consumeMouse;
                }
                break;
            case QEvent::Wheel:
                if (mouse) {
                    int amount = static_cast<QWheelEvent *>(event)->angleDelta().y();
                    auto &value = wheel[amount < 0];
                    value = clamped(i64(value) + std::abs(i64(amount)));
                    return consumeMouse;
                }
                break;
            case QEvent::KeyPress:
            case QEvent::KeyRelease:
                if (keyboard) {
                    auto &key = *static_cast<QKeyEvent *>(event);
                    int code = inputCode(key);
                    if (code && !key.isAutoRepeat()) {
                        bool press = event->type() == QEvent::KeyPress;
                        down[code] = press;
                        if (code >= 65 && code <= 90)
                            down[code + 32] = press;
                        if (code == 151)
                            down[127] = press;
                    }
                    return consumeKeys;
                }
                break;
            default:
                break;
        }
        return false;
    }
    void readController() {
        PadState state;
        if (!activeController() || !poll(state)) {
            stopFeedback();
            std::fill(down.begin() + 260, down.end(), 0);
            return;
        }
        auto axis = [this](double x) {
            return std::abs(x) < deadZone / 100. ? 0. : x * 10;
        };
        axes[1].move(axis(state.stick.x()) + state.dpad.x(), axis(state.stick.y()) + state.dpad.y());
        std::copy(state.buttons.begin(), state.buttons.end(), down.begin() + 260);
    }

public:
    std::unique_ptr<Gamepad> pad;
    bool poll(PadState &state) {
        if (pad && pad->poll(state))
            return true;
        stopFeedback();
        return false;
    }
    bool rumble(int low, int high) {
        if (exclusive != this || low < 0 || low > 10000 || high < 0 || high > 10000)
            return false;
        if (!low && !high)
            return stopFeedback();
        PadState state;
        if (!activeController() || !poll(state))
            return false;
        auto motor = [](int level) {
            return quint16((level * 65535 + 5000) / 10000);
        };
        if (!pad->rumble(motor(low), motor(high))) {
            stopFeedback();
            return false;
        }
        lowMotor = motor(low);
        highMotor = motor(high);
        feedback.start(450);
        return true;
    }
    QPointer<QWidget> owner;
    QTimer clock;
    Axis axes[2];
    int scroll[2] = {};
    bool mouse = true, keyboard = true, controller = false, consumeMouse = false, consumeKeys = false;
    int deadZone = 12;
    bool configuring = false;
    bool claimController(bool enable) {
        if (!owner)
            return false;
        if (!enable) {
            releaseController();
            return true;
        }
        if (!controller || (exclusive && exclusive != this))
            return false;
        exclusive = this;
        return true;
    }
    explicit Input(std::unique_ptr<Gamepad> device = systemGamepad()) : pad(std::move(device)) {
        QObject::connect(&clock, &QTimer::timeout, this, [this] { refresh(); });
        QObject::connect(&feedback, &QTimer::timeout, this, [this] {
            if (!activeController() || exclusive != this || !pad->sustain(lowMotor, highMotor))
                stopFeedback();
        });
    }
    ~Input() override { detach(); }
    Input *clone() const override {
        auto copy = new Input();
        if (owner && gui())
            copy->attach(owner);
        copy->axes[0] = axes[0];
        copy->axes[1] = axes[1];
        copy->deadZone = deadZone;
        copy->enable(mouse, keyboard, controller);
        return copy;
    }
    bool attach(QWidget *w) {
        if (!w || w->thread() != thread())
            return false;
        detach();
        owner = w;
        disconnectOwner = QObject::connect(w, &QObject::destroyed, this, [this] {
            releaseController();
            clock.stop();
            owner.clear();
            watched.clear();
            reset();
        });
        axes[0].hi = axes[1].hi = {qMax(0, w->width() - 1), qMax(0, w->height() - 1)};
        watch(w);
        return true;
    }
    void enable(bool m, bool k, bool joystick) {
        mouse = m;
        keyboard = k;
        controller = joystick;
        if (!controller)
            releaseController();
        reset();
    }
    int key(int k) const { return owner && k > 0 && k < int(states.size()) ? states[k] : 0; }
    bool refresh() {
        if (!owner || busy)
            return false;
        busy = true;
        retain(this);
        readController();
        for (int n = 0; n < 2; ++n) {
            auto &a = axes[n];
            if (a.refresh())
                notify(n ? "控制器位置改变" : "鼠标位置改变",
                       {a.limited.x(), a.limited.y(), a.free.x(), a.free.y(), a.delta.x(), a.delta.y()});
            scroll[n] = wheel[n];
            wheel[n] = 0;
            if (scroll[n])
                notify("鼠标被滚动", {n, scroll[n]});
        }
        for (int i = 1; i < int(states.size()); ++i) {
            bool pressed = states[i] >= 2;
            states[i] = down[i] ? (pressed ? 3 : 2) : (pressed ? 1 : 0);
            if (states[i] != 1 && states[i] != 2)
                continue;
            if ((i >= 97 && i <= 122) || i == 127)
                continue;
            notify(i >= 260   ? "控制器按钮改变"
                   : i >= 256 ? "鼠标按键被改变"
                              : "键盘按键状态被改变",
                   {i, int(states[i])});
        }
        busy = false;
        release(this);
        return true;
    }
};
Input *input(Object *o) {
    auto i = dynamic_cast<Input *>(o);
    return i && i->thread() == QThread::currentThread() ? i : nullptr;
}
} // namespace

Object *e::rt::makeWindowInput(QWidget *widget, std::unique_ptr<Gamepad> pad) {
    auto device = std::make_unique<Input>(std::move(pad));
    if (widget && !device->attach(widget))
        return nullptr;
    return device.release();
}

extern "C" {
Object *e_surface_new_input() {
    return makeWindowInput(nullptr, systemGamepad());
}
i32 e_surface_input_attach(Object *o, i32 id) {
    auto i = input(o);
    return i && i->attach(target(id));
}
i32 e_surface_input_update(Object *o) {
    auto i = input(o);
    return i && i->refresh();
}
i32 e_surface_input_bounds(Object *o, i32 joystick, i32 xmin, i32 ymin, i32 xmax, i32 ymax) {
    auto i = input(o);
    if (!i || xmin > xmax || ymin > ymax)
        return 0;
    auto &a = i->axes[!!joystick];
    a.lo = {xmin, ymin};
    a.hi = {xmax, ymax};
    a.limited = a.constrain(a.limited);
    return 1;
}
i32 e_surface_input_scale(Object *o, i32 joystick, double factor) {
    auto i = input(o);
    if (!i || !(factor > 0 && factor <= 1000))
        return 0;
    i->axes[!!joystick].sensitivity = factor;
    return 1;
}
float e_surface_input_factor(Object *o, i32 joystick) {
    auto i = input(o);
    return i ? float(i->axes[!!joystick].sensitivity) : 0;
}
i32 e_surface_input_set(Object *o, i32 joystick, i32 unbounded, i32 x, i32 y) {
    auto i = input(o);
    if (!i)
        return 0;
    auto &a = i->axes[!!joystick];
    if (unbounded)
        a.free = {x, y};
    else
        a.limited = a.constrain({x, y});
    return 1;
}
i32 e_surface_input_get(Object *o, i32 joystick, i32 type, i32 *x, i32 *y) {
    auto i = input(o);
    if (!i || !x || !y || type < 0 || type > 2)
        return 0;
    auto &a = i->axes[!!joystick];
    auto pos = type == 0 ? a.limited : type == 1 ? a.free : a.delta;
    *x = pos.x();
    *y = pos.y();
    return 1;
}
i32 e_surface_input_scroll(Object *o, i32 direction, i32 *distance) {
    auto i = input(o);
    if (!i || !distance || direction < 0 || direction > 1)
        return 0;
    *distance = i->scroll[direction];
    return 1;
}
i32 e_surface_input_enable(Object *o, i32 mouse, i32 keyboard, i32 controller) {
    auto i = input(o);
    if (!i || !i->owner)
        return 0;
    i->enable(mouse, keyboard, controller);
    return 1;
}
i32 e_surface_input_interval(Object *o, i32 milliseconds) {
    auto i = input(o);
    if (!i || milliseconds < 0 || !i->owner)
        return 0;
    if (milliseconds)
        i->clock.start(milliseconds);
    else
        i->clock.stop();
    return 1;
}
i32 e_surface_input_priority(Object *o, i32 keyboard, i32 priority) {
    auto i = input(o);
    if (!i || !i->owner)
        return 0;
    (keyboard ? i->consumeKeys : i->consumeMouse) = priority;
    return 1;
}
i32 e_surface_input_exclusive(Object *o, i32 exclusive) {
    auto i = input(o);
    return i && gui() && i->claimController(exclusive);
}
i32 e_surface_input_rumble(Object *o, i32 low, i32 high) {
    auto i = input(o);
    return i && gui() && i->rumble(low, high);
}
i32 e_surface_input_panel(Object *o, i32 handle, i32 joystick) {
    auto i = input(o);
    if (!i || !gui() || i->configuring)
        return 0;
    auto parent = handle ? target(handle) : i->owner.data();
    if (handle && !parent)
        return 0;
    // A modal event loop can release the receiver or destroy the parent.
    std::unique_ptr<Object, decltype(&release)> hold(retain(o), release);
    QScopedValueRollback<bool> configuring(i->configuring, true);
    QPointer<QDialog> panel = new QDialog(parent ? parent->window() : nullptr);
    panel->setWindowTitle(joystick ? "控制器控制面板" : "鼠标控制面板");
    panel->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto layout = new QVBoxLayout(panel);
    auto form = new QFormLayout;
    auto factor = new QDoubleSpinBox;
    auto &axis = i->axes[!!joystick];
    factor->setObjectName("sensitivity");
    factor->setDecimals(4);
    factor->setRange(.0001, 1000.);
    factor->setSingleStep(.1);
    factor->setValue(axis.sensitivity);
    const auto initial = factor->value();
    form->addRow("灵敏度(&S)", factor);
    QSpinBox *deadZone = nullptr;
    if (joystick) {
        auto status = new QLabel;
        status->setTextFormat(Qt::PlainText);
        status->setObjectName("controllerStatus");
        layout->addWidget(status);
        auto monitor = new QTimer(panel);
        auto refresh = [status, i] {
            if (!i->pad) {
                status->setText(qEnvironmentVariableIsSet("ECC_DISABLE_GAMEPAD")
                                    ? "控制器输入已关闭"
                                    : "当前运行库未启用手柄支持");
                return;
            }
            PadState state;
            if (!i->poll(state)) {
                status->setText("尚未连接控制器");
                return;
            }
            status->setText(state.name.isEmpty() ? "已连接控制器" : "已连接  " + state.name);
        };
        refresh();
        QObject::connect(monitor, &QTimer::timeout, panel, refresh);
        monitor->start(500);
        deadZone = new QSpinBox;
        deadZone->setObjectName("deadZone");
        deadZone->setRange(0, 95);
        deadZone->setSuffix("%");
        deadZone->setValue(i->deadZone);
        deadZone->setToolTip("忽略摇杆靠近中心时的小幅偏移");
        form->addRow("摇杆死区(&D)", deadZone);
    }
    layout->addLayout(form);
    layout->addWidget(new QLabel("设置只作用于当前输入设备实例。"));
    auto actions = new QDialogButtonBox;
    auto reset = actions->addButton("恢复默认值(&R)", QDialogButtonBox::ResetRole);
    actions->addButton("确定", QDialogButtonBox::AcceptRole)->setDefault(true);
    actions->addButton("取消", QDialogButtonBox::RejectRole);
    layout->addWidget(actions);
    QObject::connect(reset, &QPushButton::clicked, panel, [=] {
        factor->setValue(1);
        if (deadZone)
            deadZone->setValue(12);
    });
    QObject::connect(actions, &QDialogButtonBox::accepted, panel, &QDialog::accept);
    QObject::connect(actions, &QDialogButtonBox::rejected, panel, &QDialog::reject);
    const bool accepted = panel->exec() == QDialog::Accepted && panel;
    if (accepted) {
        if (factor->value() != initial)
            axis.sensitivity = factor->value();
        if (deadZone)
            i->deadZone = deadZone->value();
    }
    delete panel.data();
    return accepted;
}
i32 e_surface_input_key(Object *o, i32 code) {
    auto i = input(o);
    return i ? i->key(code) : 0;
}
i32 e_surface_input_buttons(Object *o, i32 joystick) {
    auto i = input(o);
    if (!i || !i->owner || !gui())
        return 0;
    if (!joystick)
        return 4;
    PadState state;
    return i->poll(state) ? int(state.buttons.size()) : 0;
}
i32 e_surface_input_name(i32 key, Object **out) {
    auto name = inputLabel(key);
    replace(out, name);
    return !name.isEmpty();
}
} // extern "C"

namespace {
using pcm::AudioClip;
using pcm::Mix;
using Vec = QVector3D;
struct Wave;
struct Sound final : QObject {
    QPointer<QWidget> owner;
    QMetaObject::Connection disconnectOwner;
    bool spatial = false, background = true;
    double doppler = 1, rolloff = 1, distance = 1;
    Vec position, forward{0, 0, 1}, up{0, 1, 0};
    int volumes[2] = {100, 100};
    std::vector<std::weak_ptr<Wave>> streams;
    void update();
    bool eventFilter(QObject *w, QEvent *event) override {
        if (w == owner &&
            (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate ||
             event->type() == QEvent::Show || event->type() == QEvent::Hide))
            update();
        return false;
    }
};
double gain(int volume) {
    return volume <= -10000 ? 0. : std::pow(10., volume / 2000.);
}
#ifdef ECC_HAS_AUDIO
struct Voice final : pcm::Stream {
    using Stream::Stream;
    Vec source;
    bool spatial = false;
};
#endif
struct Wave {
    std::shared_ptr<Sound> sound;
    std::shared_ptr<AudioClip> clip;
    int capacity = 1, volume = 0, pan = 0, frequency = 0, mode = 0;
    bool spatial = false;
    Vec direction{0, 1, 0}, velocity;
    int inner = 360, outer = 360, outside = 0;
    double nearDistance = 1, farDistance = 1e9;
#ifdef ECC_HAS_AUDIO
    std::vector<std::unique_ptr<Voice>> voices;
#endif
    Mix parameters(Vec source, bool usePosition) const {
        double level = gain(volume), rate = frequency ? frequency : clip->rate;
        double left = gain(-qMax(0, pan)), right = gain(qMin(0, pan));
        if (usePosition && mode != 2 && spatial && sound->spatial) {
            auto delta = mode == 1 ? source : source - sound->position;
            double d = delta.length() * sound->distance;
            auto toSource = delta.normalized();
            auto side = Vec::crossProduct(sound->up, sound->forward).normalized();
            float balance = qBound(-1.f, Vec::dotProduct(side, toSource), 1.f);
            if (balance > 0)
                left *= std::sqrt(1 - balance);
            else
                right *= std::sqrt(1 + balance);
            double distance = qBound(nearDistance, d, farDistance);
            level *= nearDistance / (nearDistance + sound->rolloff * (distance - nearDistance));
            double radial = Vec::dotProduct(velocity, toSource) * sound->distance;
            rate *= qBound(.25, 343. / qMax(1., 343. + sound->doppler * radial), 4.);
            if (outer < 360 && !direction.isNull() && !toSource.isNull()) {
                double cosine = Vec::dotProduct(direction.normalized(), -toSource);
                double angle = std::acos(qBound(-1., cosine, 1.)) * 360. / 3.141592653589793;
                double t = angle <= inner ? 0 : angle >= outer ? 1 : (angle - inner) / (outer - inner);
                level *= gain(intValue(t * outside));
            }
        }
        return {left * level * sound->volumes[0] / 100., right * level * sound->volumes[1] / 100., rate};
    }
    void update() {
#ifdef ECC_HAS_AUDIO
        if (!sound || !sound->owner) {
            voices.clear();
            return;
        }
        for (auto &voice : voices)
            voice->setMix(parameters(voice->source, voice->spatial),
                          sound->background || sound->owner->isActiveWindow());
#endif
    }
    bool playing() const {
#ifdef ECC_HAS_AUDIO
        for (auto &voice : voices)
            if (voice->playing())
                return true;
#endif
        return false;
    }
    void stop() {
#ifdef ECC_HAS_AUDIO
        voices.clear();
#endif
    }
};
void Sound::update() {
    for (auto it = streams.begin(); it != streams.end();) {
        auto wave = it->lock();
        if (!wave || wave->sound.get() != this)
            it = streams.erase(it);
        else {
            wave->update();
            ++it;
        }
    }
}
bool validAudioSetting(int volume, int pan, int rate) {
    return volume >= -10000 && volume <= 0 && pan >= -10000 && pan <= 10000 &&
           (!rate || (rate >= 100 && rate <= 100000));
}
} // namespace
extern "C" {
Object *e_surface_new_audio() {
    return new Device<Sound>();
}
Object *e_surface_new_wave() {
    return new Device<Wave>();
}
i32 e_surface_sound_new(Object *o, i32 window, i32 exclusive) {
    auto s = get<Sound>(o);
    auto w = target(window);
    if (!s || !w || exclusive || s->thread() != QThread::currentThread())
        return 0;
    if (s->owner)
        s->owner->removeEventFilter(s.get());
    QObject::disconnect(s->disconnectOwner);
    s->owner = w;
    w->installEventFilter(s.get());
    s->disconnectOwner = QObject::connect(w, &QObject::destroyed, s.get(), [p = s.get()] {
        p->owner.clear();
        p->update();
    });
    s->update();
    return 1;
}
i32 e_surface_sound_enable(Object *o) {
    auto s = get<Sound>(o);
    if (!s || !s->owner)
        return 0;
    s->spatial = true;
    s->update();
    return 1;
}
i32 e_surface_sound_ready(Object *o) {
#ifdef ECC_HAS_AUDIO
    auto s = get<Sound>(o);
    return gui() && s && s->owner && !QAudioDeviceInfo::defaultOutputDevice().isNull();
#else
    Q_UNUSED(o)
    return 0;
#endif
}
i32 e_surface_sound_background(Object *o, i32 allow) {
    auto s = get<Sound>(o);
    if (!s || !s->owner)
        return 0;
    s->background = allow;
    s->update();
    return 1;
}
i32 e_surface_sound_factors(Object *o, double doppler, double rolloff, double distance) {
    auto s = get<Sound>(o);
    if (!s || !s->owner ||
        !(doppler >= 0 && doppler <= 10 && rolloff >= 0 && rolloff <= 10 && distance >= 1 &&
          distance <= 1e9))
        return 0;
    s->doppler = doppler;
    s->rolloff = rolloff;
    s->distance = distance;
    s->update();
    return 1;
}
i32 e_surface_sound_listener(Object *o, double x, double y, double z, double fx, double fy, double fz,
                             double ux, double uy, double uz, i32 orient) {
    auto s = get<Sound>(o);
    if (!s || !s->owner || !std::isfinite(x + y + z + fx + fy + fz + ux + uy + uz))
        return 0;
    if (orient) {
        Vec forward(fx, fy, fz), up(ux, uy, uz);
        if (Vec::crossProduct(forward, up).isNull())
            return 0;
        s->forward = forward.normalized();
        s->up = up.normalized();
    }
    s->position = {float(x), float(y), float(z)};
    s->update();
    return 1;
}
i32 e_surface_sound_volume(Object *o, i32 right, i32 left) {
    auto s = get<Sound>(o);
    if (!s || !s->owner || left < 0 || left > 100 || right < 0 || right > 100)
        return 0;
    s->volumes[0] = left;
    s->volumes[1] = right;
    s->update();
    return 1;
}
i32 e_surface_sound_channel(Object *o, i32 side) {
    auto s = get<Sound>(o);
    return s && side >= 0 && side < 2 ? s->volumes[side] : 0;
}

i32 e_surface_wave_load(Object *o, Object *space, Object *name, i32 count) {
    auto w = get<Wave>(o);
    auto s = get<Sound>(space);
    if (!w || !s || !s->owner || count < 1 || count > 32)
        return 0;
    auto clip = std::make_shared<AudioClip>();
    if (!clip->parse(readLocal(name)))
        return 0;
    w->stop();
    if (w->sound != s) {
        w->sound = s;
        s->update();
        s->streams.push_back(w);
    }
    w->clip = std::move(clip);
    w->capacity = count;
    w->pan = w->volume = w->frequency = 0;
    return 1;
}
i32 e_surface_wave_play(Object *o, i32 kind, i32 loop, i32 pan, i32 volume, i32 frequency, i32 x, i32 y,
                        i32 z) {
    auto w = get<Wave>(o);
    if (!w || !w->clip || !w->sound || !w->sound->owner || !gui() || kind < 0 || kind > 2 ||
        (kind == 1 && !validAudioSetting(volume, pan, frequency)) ||
        (kind == 2 && (!w->spatial || !w->sound->spatial)))
        return 0;
#ifdef ECC_HAS_AUDIO
    if (kind == 1) {
        w->volume = volume;
        w->pan = pan;
        w->frequency = frequency;
    }
    auto &voices = w->voices;
    voices.erase(std::remove_if(voices.begin(), voices.end(), [](auto &v) { return !v->playing(); }),
                 voices.end());
    if (int(voices.size()) >= w->capacity)
        voices.erase(voices.begin());
    auto voice = std::make_unique<Voice>(w->clip);
    voice->source = Vec(x, y, z);
    voice->spatial = kind == 2;
    voice->setMix(w->parameters(voice->source, voice->spatial), true);
    if (!voice->start(loop == 1))
        return 0;
    voices.push_back(std::move(voice));
    w->update();
    return 1;
#else
    Q_UNUSED(loop)
    Q_UNUSED(x)
    Q_UNUSED(y)
    Q_UNUSED(z)
    return 0;
#endif
}
i32 e_surface_wave_stop(Object *o) {
    auto w = get<Wave>(o);
    if (!w || !w->clip)
        return 0;
    w->stop();
    return 1;
}
void e_surface_wave_set(Object *o, i32 field, i32 value) {
    auto w = get<Wave>(o);
    if (!w)
        return;
    if (field == 0 && validAudioSetting(value, 0, 0))
        w->volume = value;
    else if (field == 1 && validAudioSetting(0, value, 0))
        w->pan = value;
    else if (field == 2 && validAudioSetting(0, 0, value))
        w->frequency = value;
    else
        return;
    w->update();
}
i32 e_surface_wave_get(Object *o, i32 field) {
    auto w = get<Wave>(o);
    if (!w)
        return 0;
    if (field == 0)
        return w->volume;
    if (field == 1)
        return w->pan;
    if (field == 2)
        return !w->frequency && w->clip ? w->clip->rate : w->frequency;
    return 0;
}
i32 e_surface_wave_playing(Object *o) {
    auto w = get<Wave>(o);
    return w && w->playing();
}
i32 e_surface_wave_cone(Object *o, double x, double y, double z, i32 inner, i32 outer, i32 outside) {
    auto w = get<Wave>(o);
    if (!w || !std::isfinite(x + y + z) || inner < 0 || outer < inner || outer > 360 || outside < -10000 ||
        outside > 0)
        return 0;
    w->direction = Vec(x, y, z);
    w->inner = inner;
    w->outer = outer;
    w->outside = outside;
    w->update();
    return 1;
}
i32 e_surface_wave_properties(Object *o, i32 mode, double low, double high, double x, double y, double z) {
    auto w = get<Wave>(o);
    if (!w || mode < 0 || mode > 2 || !(low > 0 && high >= low) || !std::isfinite(low + high + x + y + z))
        return 0;
    w->mode = mode;
    w->nearDistance = low;
    w->farDistance = high;
    w->velocity = Vec(x, y, z);
    w->update();
    return 1;
}
i32 e_surface_wave_enable(Object *o) {
    auto w = get<Wave>(o);
    if (!w)
        return 0;
    w->spatial = true;
    w->update();
    return 1;
}
} // extern "C"
