#include "../libs/extensions.hpp"
#include "../rt_array.hpp"
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <vector>

using namespace e::rt;
namespace {
using Vec = QVector3D;
using Color = QVector4D;
using UV = QVector2D;
using Matrix = QMatrix4x4;
constexpr int maxSide = 8192, maxPixels = 8 * 1024 * 1024, maxEntries = 65536, maxVertices = 262144;
constexpr int maxContexts = 32, maxImages = 16 * 1024 * 1024, maxActions = 262144;
constexpr float pi = 3.14159265358979323846f;
constexpr int frontFace = 1028, backFace = 1029, bothFaces = 1032;
constexpr int points = 6912, lines = 6913, filled = 6914;
constexpr int colorBit = 16384, depthBit = 256, accumBit = 512, stencilBit = 1024;
constexpr int tex1D = 3552, tex2D = 3553;
constexpr int light0 = 16384, plane0 = 12288;
constexpr int depthTest = 2929, stencilTest = 2960, alphaTest = 3008, scissorTest = 3089;
constexpr int blending = 3042, lighting = 2896, fogging = 2912, colorTracking = 2903, normalize = 2977;
constexpr int faceCulling = 2884, lineStipple = 2852, polygonStipple = 2882;
constexpr int ambient = 4608, diffuse = 4609, specular = 4610, emission = 5632, ambientDiffuse = 5634;
constexpr int keep = 7680, replaceValue = 7681;
constexpr int linear = 9729, nearest = 9728;
constexpr Color white(1, 1, 1, 1), black(0, 0, 0, 1);
bool validSize(int width, int height) {
    return width > 0 && height > 0 && width <= maxSide && height <= maxSide &&
           i64(width) * height <= maxPixels;
}
bool finiteColor(const Color &c) {
    return std::isfinite(c.x()) && std::isfinite(c.y()) && std::isfinite(c.z()) && std::isfinite(c.w());
}
float saturate(float v) {
    return qBound(0.f, v, 1.f);
}
Color bounded(Color a) {
    return {saturate(a.x()), saturate(a.y()), saturate(a.z()), saturate(a.w())};
}
Color unpack(QRgb c) {
    return Color(qRed(c), qGreen(c), qBlue(c), qAlpha(c)) / 255.f;
}
QRgb pack(Color a) {
    a = bounded(a) * 255.f;
    return qRgba(qRound(a.x()), qRound(a.y()), qRound(a.z()), qRound(a.w()));
}
QRgb rgbIndex(int i) {
    return qRgb(i & 255, (i >> 8) & 255, (i >> 16) & 255);
}
int colorNumber(QRgb c) {
    return qRed(c) | (qGreen(c) << 8) | (qBlue(c) << 16);
}
int safeInt(double x) {
    return std::isfinite(x) && x >= INT_MIN && x <= INT_MAX ? int(x) : 0;
}
template <class T> T get(const Array::Slot &s) {
    T v;
    std::memcpy(&v, &s, sizeof(v));
    return v;
}
Array *arrayOf(Object *p) {
    auto a = dynamic_cast<Array *>(p);
    return a && !a->managed ? a : nullptr;
}
int count(const Array *a) {
    return a ? int(a->data.size()) : 0;
}
bool writeArray(Object *p, const QVector<int> &items) {
    auto a = arrayOf(p);
    if (!a)
        return false;
    i32 size = items.size();
    a->resize(false, 1, &size);
    for (int i = 0; i < size; ++i)
        a->data[i].value = items.at(i);
    return true;
}
template <class T> Color vectorOf(const Array *a) {
    Color result;
    for (int i = 0; i < qMin(4, count(a)); ++i)
        result[i] = get<T>(a->data[i]);
    return result;
}

// A passive child presents only the last completed frame. Its opaque surface
// keeps a frame submission in a canvas paint event from recursively repainting
// the canvas. Other child controls keep their normal input and stacking order.
class Display final : public QWidget {
    QImage frame;

public:
    explicit Display(QWidget *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::NoFocus);
        setGeometry(parent->rect());
        parent->installEventFilter(this);
        lower();
        show();
    }
    bool eventFilter(QObject *target, QEvent *event) override {
        if (target == parentWidget() && event->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());
        return false;
    }
    void present(const QImage &image) {
        frame = image.convertToFormat(QImage::Format_RGB32);
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        if (frame.isNull())
            painter.fillRect(rect(), Qt::black);
        else
            painter.drawImage(rect(), frame);
    }
};

struct Device {
    int owner = 0, depthBits = 24, stencilBits = 8, cursorLevel = 0;
    bool doubleBuffer = false, hadCursor = false;
    std::unique_ptr<QCursor> savedCursor;
    QPointer<QWidget> widget;
    QPointer<Display> display;
    QSize extent;
    QImage image;
    QVector<float> depth;
    QByteArray stencil;
    QVector<Color> accumulation;
    bool valid() const { return !owner || !widget.isNull(); }
    QSize size() const { return widget ? widget->size() : extent; }
    void restoreCursor() {
        if (widget && cursorLevel < 0) {
            if (hadCursor && savedCursor)
                widget->setCursor(*savedCursor);
            else
                widget->unsetCursor();
        }
    }
    ~Device() {
        restoreCursor();
        delete display.data();
    }
    bool present() {
        if (!valid() || image.isNull())
            return false;
        if (widget) {
            if (!display)
                display = new Display(widget);
            display->present(image);
        }
        return true;
    }
    int width() const { return image.width(); }
    int height() const { return image.height(); }
    int offset(int x, int y) const { return (height() - 1 - y) * width() + x; }
    QRgb *pixels() { return reinterpret_cast<QRgb *>(image.bits()); }
};

struct Light {
    Color ambientColor = black, diffuseColor = black, reflection = black, source{0, 0, 1, 0};
    Vec spot{0, 0, -1};
    float exponent = 0, cutoff = 180, constant = 1, linearFactor = 0, quadratic = 0;
};
struct Material {
    Color ambientColor{.2f, .2f, .2f, 1}, diffuseColor{.8f, .8f, .8f, 1}, reflection = black, glow = black;
    float shininess = 0;
    void set(int field, const Color &value) {
        if (field == ambient || field == ambientDiffuse)
            ambientColor = value;
        if (field == diffuse || field == ambientDiffuse)
            diffuseColor = value;
        if (field == specular)
            reflection = value;
        if (field == emission)
            glow = value;
        if (field == 5633)
            shininess = value.x();
    }
};
struct Texture {
    int target = 0, wrapS = 10497, wrapT = 10497, mag = linear, minify = 9986;
    QMap<int, QImage> levels;
    int pixels() const {
        int sum = 0;
        for (auto &image : levels)
            sum += image.width() * image.height();
        return sum;
    }
    Color sample(UV uv, float footprint) const {
        auto first = levels.constFind(0);
        if (first == levels.cend() || !std::isfinite(uv.x()) || !std::isfinite(uv.y()))
            return white;
        auto level = first;
        auto filter = footprint > 1 ? minify : mag;
        if (filter >= 9984 && footprint > 1 && std::isfinite(footprint)) {
            int requested = qMin(16, qRound(std::log2(footprint)));
            level = levels.lowerBound(requested);
            if (level == levels.cend())
                --level;
        }
        auto &img = level.value();
        auto normalize = [](float t, int wrap) {
            return wrap == 10497 ? t - std::floor(t) : saturate(t);
        };
        auto index = [](int i, int n, int wrap) {
            return wrap == 10497 ? (i + n) % n : qBound(0, i, n - 1);
        };
        auto pixel = [&](int i, int j) {
            int x = index(i, img.width(), wrapS), y = index(j, img.height(), wrapT);
            return unpack(reinterpret_cast<const QRgb *>(img.constScanLine(img.height() - 1 - y))[x]);
        };
        float x = normalize(uv.x(), wrapS) * img.width(), y = normalize(uv.y(), wrapT) * img.height();
        if (filter == nearest || filter == 9984 || filter == 9986)
            return pixel(int(x), int(y));
        x -= .5f;
        y -= .5f;
        int i = int(std::floor(x)), j = int(std::floor(y));
        float u = x - i, v = y - j;
        return (pixel(i, j) * (1 - u) + pixel(i + 1, j) * u) * (1 - v) +
               (pixel(i, j + 1) * (1 - u) + pixel(i + 1, j + 1) * u) * v;
    }
};
struct TexGen {
    int mode = 9216;
    Color objectPlane, eyePlane;
};
struct Vertex {
    Color clip, eye, tint, reverse;
    UV uv;
    bool edge = true;
};
struct Sample {
    Vec pos;
    Color tint;
    UV uv;
    float invW = 1, distance = 0;
};
struct Grid {
    int nu = 1, nv = 1, cols = 0, rows = 0;
    double u0 = 0, u1 = 1, v0 = 0, v1 = 1, firstU = 0, lastU = 1, firstV = 0, lastV = 1;
    QVector<Vec> controls;
    Vec at(double u, double v) const;
};
struct Picker {
    QRect area;
    QVector<int> names, hits;
    bool active = false, hit = false;
    int records = 0;
    float low = 1, high = 0;
    void flush() {
        if (hit && hits.size() < maxVertices) {
            hits << names.size() << int(quint32(double(low) * UINT_MAX))
                 << int(quint32(double(high) * UINT_MAX));
            hits += names;
            ++records;
        }
        low = 1;
        high = 0;
        hit = false;
    }
};
struct Context;
using Action = std::function<void(Context &)>;
struct Sequence {
    std::vector<Action> steps;
    i64 storage = 0;
};
struct Context {
    std::shared_ptr<Device> device;
    QString error;
    Matrix transforms[3];
    QVector<Matrix> stacks[3];
    int target = 0;
    QRect viewport, scissor;
    QSet<int> enabled;
    QMap<int, int> hints;
    Color planes[6];
    int winding = 2305, polygon[2] = {filled, filled}, lineFactor = 1, linePattern = 65535;
    int linePhase = 0, shade = 7425;
    QByteArray pattern = QByteArray(128, char(255));
    float lineWidth = 1, pointSize = 1;
    int depthFunc = 513, alphaFunc = 519, stencilFunc = 519, stencilRef = 0, stencilMask = 255;
    int stencilOp[3] = {keep, keep, keep};
    int sourceFactor = 1, destinationFactor = 0;
    float reference = 0, clearDepth = 1;
    int clearStencil = 0;
    Color clearColor, clearAccum, tint = white;
    Vec normal{0, 0, 1};
    UV uv;
    bool edge = true;
    int mode = -1;
    QVector<Vertex> vertices;
    Light lights[8];
    Material surfaces[2];
    Color ambientLight{.2f, .2f, .2f, 1}, fogColor;
    bool localViewer = false, twoSided = false;
    int trackFace = bothFaces, trackMode = ambientDiffuse, fogMode = 2048;
    float density = 1, fogStart = 0, fogEnd = 1, indexFog = 0;
    int bound[2] = {}, nextTexture = 1, alignment = 4, textureMode = 8448;
    Texture defaults[2];
    QMap<int, Texture> textures;
    QSet<int> generated;
    TexGen coords[2] = {{9216, {1, 0, 0, 0}, {1, 0, 0, 0}}, {9216, {0, 1, 0, 0}, {0, 1, 0, 0}}};
    Color textureTint;
    Sample raster;
    bool rasterValid = true;
    float zoomX = 1, zoomY = 1;
    Grid grids[2];
    QMap<int, Sequence> lists;
    Sequence pending;
    int recording = 0, base = 0, nextList = 1, callDepth = 0, executions = 0;
    bool execute = false, failedRecording = false;
    Picker picker;
    explicit Context(std::shared_ptr<Device> d) : device(std::move(d)) {
        viewport = scissor = QRect(QPoint(0, 0), device->size());
        lights[0].diffuseColor = lights[0].reflection = white;
        raster.tint = white;
    }
    bool fail(const char *message = "无效数值") {
        if (error.isEmpty())
            error = QString::fromUtf8(message);
        return false;
    }
    bool invalid() { return fail("无效操作"); }
    bool outside() { return mode < 0 || invalid(); }
    bool on(int flag) const { return enabled.contains(flag); }
    Matrix &matrix() { return transforms[target]; }
    Texture &texture(int t) {
        int i = t == tex2D;
        return bound[i] ? textures[bound[i]] : defaults[i];
    }
    Color lightColor(Vec n, const Vec &eye, int face) const;
    Vertex makeVertex(Vec p) const;
    Sample sample(const Vertex &a, bool reverse = false) const;
    float distance(const Vertex &a, int plane) const;
    void fragment(int x, int y, float z, Color value, UV tex, float fog, float footprint = 0);
    void point(Sample a);
    void line(Sample a, Sample b);
    void triangle(Sample a, Sample b, Sample c);
    void segment(Vertex a, Vertex b);
    void polygonPath(QVector<Vertex> poly);
    void begin(int topology);
    void vertex(const Vec &p);
    void finish();
    void clear(int mask);
    bool replay(int id);
    bool allocateTextures(int n, QVector<int> &ids);
    void evaluate(bool surface, double u, double v);
};

struct Engine {
    QMap<int, std::shared_ptr<Device>> devices;
    QMap<int, std::shared_ptr<Context>> contexts;
    int current = 0, next = 0x40000000;
    QString error;
    int id() {
        do {
            next = next == INT_MAX ? 0x40000000 : next + 1;
        } while (devices.contains(next) || contexts.contains(next));
        return next;
    }
    void collect() {
        for (auto it = contexts.begin(); it != contexts.end();) {
            if (!it.value()->device->valid() && !it.value()->picker.active) {
                if (it.key() == current)
                    current = 0;
                it = contexts.erase(it);
            } else
                ++it;
        }
        for (auto it = devices.begin(); it != devices.end();) {
            if (!it.value()->valid())
                it = devices.erase(it);
            else
                ++it;
        }
    }
    int add(std::shared_ptr<Device> d) {
        collect();
        if (devices.size() >= maxContexts)
            return 0;
        int key = id();
        devices[key] = std::move(d);
        return key;
    }
    std::shared_ptr<Device> find(int key) {
        auto d = devices.value(key);
        return d && d->valid() ? d : nullptr;
    }
    bool resize(Device &d) {
        QSize size = d.size();
        if (!validSize(size.width(), size.height()))
            return false;
        if (d.image.size() == size)
            return true;
        int n = size.width() * size.height();
        i64 total = n;
        for (auto &other : devices)
            if (other.get() != &d)
                total += i64(other->width()) * other->height();
        if (total > maxImages)
            return false;
        QImage image(size, QImage::Format_ARGB32);
        if (image.isNull())
            return false;
        image.fill(0);
        d.image = std::move(image);
        d.depth.fill(1, n);
        d.stencil.fill(0, n);
        d.accumulation.clear();
        return true;
    }
    bool roomForTexture(int delta) const {
        i64 n = delta;
        for (auto &c : contexts) {
            for (auto &t : c->textures)
                n += t.pixels();
            for (auto &t : c->defaults)
                n += t.pixels();
        }
        return n <= maxImages;
    }
    bool roomForList(const Context &context, int replacing, i64 bytes) const {
        for (auto &c : contexts)
            for (auto it = c->lists.cbegin(); it != c->lists.cend(); ++it)
                if (c.get() != &context || it.key() != replacing)
                    bytes += it->storage;
        return bytes <= 64 * 1024 * 1024;
    }
};
thread_local Engine engine;
Context *current() {
    auto i = engine.contexts.constFind(engine.current);
    if (i != engine.contexts.cend() && i.value()->device->valid())
        return i.value().get();
    if (engine.error.isEmpty())
        engine.error = "无效操作";
    return nullptr;
}
bool reject(const char *what = "无效数值") {
    if (auto c = current())
        c->fail(what);
    return false;
}
// Display lists capture value copies only. No caller-owned variable, pointer
// or temporary array survives an Easy Language command invocation.
template <class F> bool submit(F fn, bool inside = false, i64 extraBytes = 0) {
    auto c = current();
    if (!c)
        return false;
    if (c->recording && !c->callDepth) {
        auto &p = c->pending;
        i64 bytes = sizeof(F) + sizeof(Action) + extraBytes;
        if (c->failedRecording || p.steps.size() >= maxActions || p.storage + bytes > 32 * 1024 * 1024) {
            c->failedRecording = true;
            return c->fail("堆栈溢出");
        }
        p.steps.emplace_back([fn, inside](Context &context) {
            if (inside || context.outside())
                fn(context);
        });
        p.storage += bytes;
        if (!c->execute)
            return true;
    }
    if (!inside && !c->outside())
        return false;
    fn(*c);
    return true;
}
bool Context::replay(int id) {
    auto list = lists.constFind(id);
    if (list == lists.cend())
        return false;
    if (callDepth >= 32)
        return fail("堆栈溢出");
    if (callDepth == 0)
        executions = 0;
    ++callDepth;
    for (auto &action : list->steps) {
        if (++executions > maxActions) {
            fail("堆栈溢出");
            break;
        }
        action(*this);
    }
    --callDepth;
    return executions <= maxActions;
}
bool Context::allocateTextures(int n, QVector<int> &ids) {
    if (n < 1 || n > maxEntries - generated.size())
        return fail();
    for (int i = 0; i < n; ++i) {
        while (generated.contains(nextTexture) || textures.contains(nextTexture)) {
            if (nextTexture == INT_MAX)
                return fail();
            ++nextTexture;
        }
        generated.insert(nextTexture);
        ids.append(nextTexture);
    }
    return true;
}
bool faceMatches(int requested, int side) {
    return requested == bothFaces || requested == frontFace + side;
}
Color Context::lightColor(Vec n, const Vec &eye, int face) const {
    Material surface = surfaces[face];
    if (on(colorTracking) && faceMatches(trackFace, face))
        surface.set(trackMode, tint);
    Color out = surface.glow + surface.ambientColor * ambientLight;
    Vec toViewer = localViewer ? (-eye).normalized() : Vec(0, 0, 1);
    for (int i = 0; i < 8; ++i) {
        if (!on(light0 + i))
            continue;
        auto &light = lights[i];
        Vec direction = light.source.toVector3D();
        float factor = 1;
        if (light.source.w() != 0) {
            direction = direction / light.source.w() - eye;
            float d = direction.length();
            float weight = light.constant + d * (light.linearFactor + d * light.quadratic);
            factor = weight > 0 ? 1.f / weight : 1.f;
        }
        direction.normalize();
        if (light.cutoff != 180) {
            float cosine = Vec::dotProduct(-direction, light.spot);
            if (cosine < std::cos(light.cutoff * (pi / 180.f)))
                continue;
            factor *= std::pow(qMax(0.f, cosine), light.exponent);
        }
        float diffuseWeight = qMax(0.f, Vec::dotProduct(n, direction));
        Color contribution = surface.ambientColor * light.ambientColor +
                             surface.diffuseColor * light.diffuseColor * diffuseWeight;
        if (diffuseWeight > 0) {
            float spec = qMax(0.f, Vec::dotProduct(n, (direction + toViewer).normalized()));
            contribution += surface.reflection * light.reflection * std::pow(spec, surface.shininess);
        }
        out += contribution * factor;
    }
    out.setW(surface.diffuseColor.w());
    return bounded(out);
}
Vertex Context::makeVertex(Vec p) const {
    Vertex v;
    Color object(p, 1);
    v.eye = transforms[0] * object;
    v.clip = transforms[1] * v.eye;
    v.tint = v.reverse = tint;
    v.edge = edge;
    Vec n = normal, eye = v.eye.toVector3D();
    if (on(lighting) || on(3168) || on(3169)) {
        auto m = transforms[0].normalMatrix();
        for (int j = 0; j < 3; ++j)
            n[j] = m(j, 0) * normal.x() + m(j, 1) * normal.y() + m(j, 2) * normal.z();
        if (on(normalize))
            n.normalize();
        if (on(lighting)) {
            v.tint = lightColor(n, eye, 0);
            v.reverse = twoSided ? lightColor(-n, eye, 1) : v.tint;
        }
    }
    v.uv = uv;
    for (int i = 0; i < 2; ++i)
        if (on(3168 + i)) {
            auto &gen = coords[i];
            if (gen.mode == 9217)
                v.uv[i] = Color::dotProduct(object, gen.objectPlane);
            else if (gen.mode == 9216)
                v.uv[i] = Color::dotProduct(v.eye, gen.eyePlane);
            else {
                auto u = eye.normalized();
                auto reflection = u - 2.f * Vec::dotProduct(u, n) * n + Vec(0, 0, 1);
                v.uv[i] = .5f + .5f * reflection.normalized()[i];
            }
        }
    auto t = transforms[2] * Color(v.uv, 0, 1);
    if (t.w() != 0)
        v.uv = t.toVector2D() / t.w();
    return v;
}
Sample Context::sample(const Vertex &a, bool reverse) const {
    float inv = 1.f / a.clip.w();
    return {{float(viewport.x()) + (1 + a.clip.x() * inv) * viewport.width() * .5f,
             float(viewport.y()) + (1 + a.clip.y() * inv) * viewport.height() * .5f,
             (1 + a.clip.z() * inv) * .5f},
            reverse ? a.reverse : a.tint,
            a.uv,
            inv,
            std::abs(a.eye.z())};
}
float Context::distance(const Vertex &a, int plane) const {
    if (plane < 6)
        return a.clip.w() + ((plane & 1) ? -1.f : 1.f) * a.clip[plane / 2];
    return Color::dotProduct(a.eye, planes[plane - 6]);
}
Vertex interpolate(const Vertex &a, const Vertex &b, float t) {
    float s = 1 - t;
    return {s * a.clip + t * b.clip,       s * a.eye + t * b.eye, s * a.tint + t * b.tint,
            s * a.reverse + t * b.reverse, s * a.uv + t * b.uv,   a.edge};
}
bool compareValue(int test, float a, float b) {
    switch (test) {
        case 512:
            return false;
        case 513:
            return a < b;
        case 514:
            return a == b;
        case 515:
            return a <= b;
        case 516:
            return a > b;
        case 517:
            return a != b;
        case 518:
            return a >= b;
        default:
            return true;
    }
}
void stencilUpdate(char &value, int op, int ref) {
    int n = uchar(value);
    switch (op) {
        case 0:
            n = 0;
            break;
        case replaceValue:
            n = ref;
            break;
        case 7682:
            n = qMin(n + 1, 255);
            break;
        case 7683:
            n = qMax(n - 1, 0);
            break;
        case 5386:
            n = 255 - n;
            break;
        default:
            break;
    }
    value = char(n);
}
Color blendFactor(int f, Color source, Color destination) {
    switch (f) {
        case 0:
            return {};
        case 768:
            return source;
        case 769:
            return white - source;
        case 770:
            return white * source.w();
        case 771:
            return white * (1 - source.w());
        case 772:
            return white * destination.w();
        case 773:
            return white * (1 - destination.w());
        case 774:
            return destination;
        case 775:
            return white - destination;
        case 776: {
            float t = qMin(source.w(), 1 - destination.w());
            return {t, t, t, 1};
        }
        default:
            return white;
    }
}

void Context::fragment(int x, int y, float z, Color value, UV tex, float fog, float footprint) {
    Device &d = *device;
    if (x < 0 || y < 0 || x >= d.width() || y >= d.height() || !std::isfinite(z))
        return;
    if (on(scissorTest) && !scissor.contains(x, y))
        return;
    z = saturate(z);
    if (picker.active) {
        if (picker.area.contains(x, y) && !picker.names.isEmpty()) {
            picker.hit = true;
            picker.low = qMin(picker.low, z);
            picker.high = qMax(picker.high, z);
        }
        return;
    }
    if (on(tex2D) || on(tex1D)) {
        auto &image = texture(on(tex2D) ? tex2D : tex1D);
        Color t = image.sample(tex, footprint);
        if (textureMode == 8449) {
            float alpha = value.w();
            value = value * (1 - t.w()) + t * t.w();
            value.setW(alpha);
        } else if (textureMode == blending) {
            float alpha = value.w() * t.w();
            value = value * (white - t) + textureTint * t;
            value.setW(alpha);
        } else if (textureMode == replaceValue)
            value = t;
        else
            value *= t;
    }
    if (on(fogging)) {
        float factor = 1;
        if (fogMode == linear)
            factor = fogEnd == fogStart ? 0 : (fogEnd - fog) / (fogEnd - fogStart);
        else if (fogMode == 2048)
            factor = std::exp(-density * fog);
        else
            factor = std::exp(-density * density * fog * fog);
        float alpha = value.w();
        value = fogColor + (value - fogColor) * saturate(factor);
        value.setW(alpha);
    }
    value = bounded(value);
    if (on(alphaTest) && !compareValue(alphaFunc, value.w(), reference))
        return;
    int offset = d.offset(x, y);
    bool stencil = d.stencilBits && on(stencilTest);
    if (stencil &&
        !compareValue(stencilFunc, stencilRef & stencilMask, uchar(d.stencil.at(offset)) & stencilMask)) {
        stencilUpdate(d.stencil.data()[offset], stencilOp[0], stencilRef);
        return;
    }
    if (d.depthBits && on(depthTest)) {
        if (!compareValue(depthFunc, z, d.depth.at(offset))) {
            if (stencil)
                stencilUpdate(d.stencil.data()[offset], stencilOp[1], stencilRef);
            return;
        }
        d.depth[offset] = z;
    }
    if (stencil)
        stencilUpdate(d.stencil.data()[offset], stencilOp[2], stencilRef);
    QRgb &pixel = d.pixels()[offset];
    if (on(blending)) {
        Color current = unpack(pixel);
        value = value * blendFactor(sourceFactor, value, current) +
                current * blendFactor(destinationFactor, value, current);
    }
    pixel = pack(value);
}
void Context::point(Sample a) {
    float r = pointSize * .5f;
    int width = qMax(1, qRound(pointSize));
    int x = int(std::floor(a.pos.x() - width * .5f + .5f)),
        y = int(std::floor(a.pos.y() - width * .5f + .5f));
    for (int j = 0; j < width; ++j)
        for (int i = 0; i < width; ++i) {
            auto color = a.tint;
            if (on(2832)) {
                float dx = i + .5f - r, dy = j + .5f - r;
                float alpha = saturate(r + .5f - std::sqrt(dx * dx + dy * dy));
                if (alpha <= 0)
                    continue;
                color.setW(color.w() * alpha);
            }
            fragment(x + i, y + j, a.pos.z(), color, a.uv, a.distance);
        }
}
void Context::line(Sample a, Sample b) {
    Vec delta = b.pos - a.pos;
    bool horizontal = std::abs(delta.x()) >= std::abs(delta.y());
    int n = qMax(1, int(std::ceil(horizontal ? std::abs(delta.x()) : std::abs(delta.y()))));
    int width = qMax(1, qRound(lineWidth));
    for (int j = 0; j < n; ++j) {
        int bit = linePhase / lineFactor;
        linePhase = (linePhase + 1) % (16 * lineFactor);
        if (on(lineStipple) && !(linePattern & (1 << bit)))
            continue;
        float t = float(j) / n;
        Vec p = a.pos + t * delta;
        float u = t * b.invW / ((1 - t) * a.invW + t * b.invW);
        Color color = shade == 7424 ? b.tint : (1 - u) * a.tint + u * b.tint;
        UV tex = (1 - u) * a.uv + u * b.uv;
        int x = int(std::floor(p.x())), y = int(std::floor(p.y()));
        bool smooth = on(2848);
        float mid = horizontal ? p.y() : p.x();
        for (int k = -width / 2 - int(smooth); k < (width + 1) / 2 + int(smooth); ++k) {
            Color sampleColor = color;
            if (smooth) {
                float dist = std::abs(std::floor(mid) + k + .5f - mid);
                float alpha = saturate(lineWidth * .5f + .5f - dist);
                if (alpha <= 0)
                    continue;
                sampleColor.setW(color.w() * alpha);
            }
            fragment(x + (horizontal ? 0 : k), y + (horizontal ? k : 0), p.z(), sampleColor, tex,
                     (1 - u) * a.distance + u * b.distance);
        }
    }
}
float edgeFunction(const Vec &a, const Vec &b, float x, float y) {
    return (b.x() - a.x()) * (y - a.y()) - (b.y() - a.y()) * (x - a.x());
}
bool inclusive(const Vec &a, const Vec &b) {
    return a.y() < b.y() || (a.y() == b.y() && a.x() > b.x());
}
void Context::triangle(Sample a, Sample b, Sample c) {
    float area = edgeFunction(a.pos, b.pos, c.pos.x(), c.pos.y());
    if (area == 0 || !std::isfinite(area))
        return;
    if (area < 0) {
        std::swap(a, b);
        area = -area;
    }
    QRect region(QPoint(), device->image.size());
    if (on(scissorTest))
        region = region.intersected(scissor);
    if (picker.active)
        region = region.intersected(picker.area);
    if (region.isEmpty())
        return;
    int left = qMax(region.left(), int(std::floor(std::min({a.pos.x(), b.pos.x(), c.pos.x()}))));
    int right = qMin(region.right(), int(std::ceil(std::max({a.pos.x(), b.pos.x(), c.pos.x()}))));
    int bottom = qMax(region.top(), int(std::floor(std::min({a.pos.y(), b.pos.y(), c.pos.y()}))));
    int top = qMin(region.bottom(), int(std::ceil(std::max({a.pos.y(), b.pos.y(), c.pos.y()}))));
    bool ab = inclusive(a.pos, b.pos), bc = inclusive(b.pos, c.pos), ca = inclusive(c.pos, a.pos);
    bool mask = on(polygonStipple);
    float footprint = 0;
    if (on(tex2D) || on(tex1D)) {
        auto &levels = texture(on(tex2D) ? tex2D : tex1D).levels;
        auto it = levels.constFind(0);
        if (it != levels.cend()) {
            UV s(it->width(), it->height());
            auto v = (b.uv - a.uv) * s, w = (c.uv - a.uv) * s;
            auto x = b.pos - a.pos, y = c.pos - a.pos;
            footprint = qMax((v * y.y() - w * x.y()).length(), (w * x.x() - v * y.x()).length()) / area;
        }
    }
    for (int y = bottom; y <= top; ++y)
        for (int x = left; x <= right; ++x) {
            float u = edgeFunction(b.pos, c.pos, x + .5f, y + .5f);
            if (u < 0 || (u == 0 && !bc))
                continue;
            float v = edgeFunction(c.pos, a.pos, x + .5f, y + .5f);
            if (v < 0 || (v == 0 && !ca))
                continue;
            float w = edgeFunction(a.pos, b.pos, x + .5f, y + .5f);
            if (w < 0 || (w == 0 && !ab))
                continue;
            if (mask && !(pattern.at((y & 31) * 4 + ((x & 31) / 8)) & (1 << (x & 7))))
                continue;
            float z = (u * a.pos.z() + v * b.pos.z() + w * c.pos.z()) / area;
            u *= a.invW;
            v *= b.invW;
            w *= c.invW;
            float divisor = u + v + w;
            if (divisor <= 0)
                continue;
            u /= divisor;
            v /= divisor;
            w /= divisor;
            fragment(x, y, z, u * a.tint + v * b.tint + w * c.tint, u * a.uv + v * b.uv + w * c.uv,
                     u * a.distance + v * b.distance + w * c.distance, footprint);
        }
}
void Context::segment(Vertex a, Vertex b) {
    for (int i = 0; i < 12; ++i) {
        if (i >= 6 && !on(plane0 + i - 6))
            continue;
        float da = distance(a, i), db = distance(b, i);
        if (da < 0 && db < 0)
            return;
        if (da < 0)
            a = interpolate(a, b, da / (da - db));
        else if (db < 0)
            b = interpolate(a, b, da / (da - db));
    }
    if (a.clip.w() > 1e-12f && b.clip.w() > 1e-12f)
        line(sample(a), sample(b));
}
void Context::polygonPath(QVector<Vertex> poly) {
    if (poly.size() < 3)
        return;
    const Vertex provoking = poly.last();
    // Homogeneous clipping occurs before division by w. Attribute values are
    // clipped at the same edge parameter and corrected for w during shading.
    for (int i = 0; i < 12; ++i) {
        if (i >= 6 && !on(plane0 + i - 6))
            continue;
        bool inside = true;
        for (const auto &v : poly)
            if (distance(v, i) < 0) {
                inside = false;
                break;
            }
        if (inside)
            continue;
        QVector<Vertex> out;
        Vertex prev = poly.last();
        float d = distance(prev, i);
        for (const auto &v : poly) {
            float next = distance(v, i);
            if ((d < 0) != (next < 0))
                out.append(interpolate(prev, v, d / (d - next)));
            if (next >= 0)
                out.append(v);
            if (out.size() > maxVertices) {
                fail();
                return;
            }
            d = next;
            prev = v;
        }
        if (out.size() < 3)
            return;
        poly.swap(out);
    }
    for (auto &v : poly)
        if (v.clip.w() <= 1e-12f)
            return;
    auto a = sample(poly[0]), b = sample(poly[1]), c = sample(poly[2]);
    auto area = edgeFunction(a.pos, b.pos, c.pos.x(), c.pos.y());
    bool reverse = winding == 2305 ? area < 0 : area > 0;
    if (reverse && on(faceCulling))
        return;
    auto getSample = [&](int i) {
        Sample s = sample(poly.at(i), reverse);
        if (shade == 7424)
            s.tint = reverse ? provoking.reverse : provoking.tint;
        return s;
    };
    int style = polygon[reverse];
    if (style == filled) {
        auto root = getSample(0);
        auto previous = getSample(1);
        for (int i = 2; i < poly.size(); ++i) {
            auto p = getSample(i);
            triangle(root, previous, p);
            previous = p;
        }
    } else {
        for (int i = 0; i < poly.size(); ++i) {
            if (!poly.at(i).edge)
                continue;
            if (style == points)
                point(getSample(i));
            else
                line(getSample(i), getSample((i + 1) % poly.size()));
        }
    }
}

void Context::begin(int topology) {
    if (mode != -1) {
        invalid();
        return;
    }
    if (topology < 0 || topology > 9) {
        fail("无效整数");
        return;
    }
    if (!engine.resize(*device)) {
        fail();
        return;
    }
    vertices.clear();
    mode = topology;
    linePhase = 0;
}
void Context::vertex(const Vec &p) {
    if (mode == -1) {
        invalid();
        return;
    }
    if (vertices.size() >= maxVertices) {
        fail();
        return;
    }
    auto v = makeVertex(p);
    if (!finiteColor(v.clip) || !finiteColor(v.eye) || v.clip.lengthSquared() > 1e32f) {
        fail();
        return;
    }
    vertices.append(v);
}
void Context::finish() {
    if (mode < 0) {
        invalid();
        return;
    }
    auto &v = vertices;
    int n = v.size();
    switch (mode) {
        case 0:
            for (auto &item : v) {
                bool keepPoint = item.clip.w() > 1e-12f;
                for (int i = 0; i < 12 && keepPoint; ++i)
                    if (i < 6 || on(plane0 + i - 6))
                        keepPoint = distance(item, i) >= 0;
                if (keepPoint)
                    point(sample(item));
            }
            break;
        case 1:
            for (int i = 1; i < n; i += 2) {
                linePhase = 0;
                segment(v[i - 1], v[i]);
            }
            break;
        case 2:
        case 3:
            for (int i = 1; i < n; ++i)
                segment(v[i - 1], v[i]);
            if (mode == 2 && n > 1)
                segment(v[n - 1], v[0]);
            break;
        case 4:
            for (int i = 2; i < n; i += 3)
                polygonPath({v[i - 2], v[i - 1], v[i]});
            break;
        case 5:
            for (int i = 2; i < n; ++i)
                polygonPath({v[i - 2 + (i & 1)], v[i - 1 - (i & 1)], v[i]});
            break;
        case 6:
            for (int i = 2; i < n; ++i)
                polygonPath({v[0], v[i - 1], v[i]});
            break;
        case 7:
            for (int i = 3; i < n; i += 4)
                polygonPath({v[i - 3], v[i - 2], v[i - 1], v[i]});
            break;
        case 8:
            for (int i = 3; i < n; i += 2)
                polygonPath({v[i - 3], v[i - 2], v[i], v[i - 1]});
            break;
        case 9:
            polygonPath(v);
            break;
    }
    v.clear();
    mode = -1;
}
void Context::clear(int mask) {
    if (mask & ~(depthBit | colorBit | accumBit | stencilBit)) {
        fail();
        return;
    }
    Device &d = *device;
    if (!engine.resize(d)) {
        fail();
        return;
    }
    if (picker.active)
        return;
    if ((mask & accumBit) && d.accumulation.isEmpty())
        d.accumulation.resize(d.width() * d.height());
    QRect region(QPoint(), d.image.size());
    if (on(scissorTest))
        region = region.intersected(scissor);
    auto color = pack(clearColor);
    for (int y = region.top(); y <= region.bottom(); ++y) {
        int offset = d.offset(region.left(), y);
        if (mask & colorBit)
            std::fill_n(d.pixels() + offset, region.width(), color);
        if (mask & depthBit)
            std::fill_n(d.depth.data() + offset, region.width(), clearDepth);
        if (mask & stencilBit)
            std::fill_n(d.stencil.data() + offset, region.width(), char(clearStencil));
        if (mask & accumBit)
            std::fill_n(d.accumulation.data() + offset, region.width(), clearAccum);
    }
}
bool nonzeroVector(double x, double y, double z) {
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && (x != 0 || y != 0 || z != 0);
}
bool validRegion(int x, int y, int w, int h) {
    return x >= -maxSide * 4 && y >= -maxSide * 4 && x <= maxSide * 4 && y <= maxSide * 4 && w >= 0 &&
           h >= 0 && w <= maxSide * 4 && h <= maxSide * 4;
}
bool validFace(int face) {
    return face == frontFace || face == backFace || face == bothFaces;
}
bool validCapability(int cap) {
    if ((cap >= plane0 && cap < plane0 + 6) || (cap >= light0 && cap < light0 + 8))
        return true;
    switch (cap) {
        case alphaTest:
        case blending:
        case colorTracking:
        case depthTest:
        case fogging:
        case lighting:
        case lineStipple:
        case normalize:
        case faceCulling:
        case polygonStipple:
        case scissorTest:
        case stencilTest:
        case tex1D:
        case tex2D:
        case 3168:
        case 3169:
        case 2848:
        case 2832:
        case 3479:
        case 3511:
        case 3456:
            return true;
        default:
            return false;
    }
}
bool validComparison(int v) {
    return v >= 512 && v <= 519;
}
bool validBlend(int v) {
    return v == 0 || v == 1 || (v >= 768 && v <= 776);
}
bool validStencilOp(int v) {
    return v == 0 || v == 5386 || (v >= 7680 && v <= 7683);
}
bool validTexture(int t) {
    return t == tex1D || t == tex2D;
}
bool validTarget(int mode) {
    return mode >= 5888 && mode <= 5890;
}
bool noActivePicker() {
    auto it = engine.contexts.constFind(engine.current);
    if (it == engine.contexts.cend())
        return true;
    return !it.value()->picker.active || it.value()->invalid();
}
} // namespace

extern "C" {
i32 e_graphics_offscreen(i32 width, i32 height) {
    if (!validSize(width, height))
        return 0;
    auto d = std::make_shared<Device>();
    d->extent = QSize(width, height);
    return engine.add(std::move(d));
}
i32 e_graphics_pixel(i32 x, i32 y) {
    auto c = current();
    if (!c || !c->outside() || x < 0 || y < 0 || x >= c->device->width() || y >= c->device->height())
        return -1;
    return colorNumber(c->device->pixels()[c->device->offset(x, y)]);
}
i32 e_graphics_device_open(i32 owner) {
    if (!qApp || qApp->thread() != QThread::currentThread() || owner <= 0)
        return 0;
    auto w = qobject_cast<QWidget *>(controlFromHandle(owner));
    if (!w || projectControlHandle(w) != owner)
        return 0;
    auto d = std::make_shared<Device>();
    d->owner = owner;
    d->widget = w;
    return engine.add(std::move(d));
}
i32 e_graphics_device_valid(i32 id) {
    return bool(engine.find(id));
}
i32 e_graphics_device_configure(i32 id, i32 twice, i32 depth, i32 stencil) {
    auto d = engine.find(id);
    if (!d || depth < 0 || depth > 32 || stencil < 0 || stencil > 8)
        return 0;
    d->doubleBuffer = twice;
    d->depthBits = depth;
    d->stencilBits = stencil;
    return 1;
}
i32 e_graphics_device_release(i32 owner, i32 id) {
    auto d = engine.find(id);
    if (!d || d->owner != owner)
        return 0;
    for (auto &c : engine.contexts)
        if (c->device == d)
            return 0;
    return engine.devices.remove(id) > 0;
}
i32 e_graphics_context_new(i32 id) {
    engine.collect();
    auto d = engine.find(id);
    if (!d || engine.contexts.size() >= maxContexts || !engine.resize(*d))
        return 0;
    int key = engine.id();
    engine.contexts.insert(key, std::make_shared<Context>(std::move(d)));
    return key;
}
i32 e_graphics_context_use(i32 id, i32 context) {
    if (!noActivePicker())
        return 0;
    if (!id && !context) {
        engine.current = 0;
        return 1;
    }
    auto c = engine.contexts.value(context);
    if (!c || c->device != engine.find(id) || !engine.resize(*c->device))
        return 0;
    engine.current = context;
    return 1;
}
i32 e_graphics_context_delete(i32 context) {
    if (engine.current == context || !noActivePicker())
        return 0;
    return engine.contexts.remove(context) > 0;
}
i32 e_graphics_cursor(i32 visible) {
    auto c = current();
    if (!c)
        return 0;
    auto &d = *c->device;
    if (visible) {
        if (d.cursorLevel == -1)
            d.restoreCursor();
        if (d.cursorLevel < INT_MAX)
            ++d.cursorLevel;
    } else {
        if (d.widget && !d.cursorLevel) {
            d.hadCursor = d.widget->testAttribute(Qt::WA_SetCursor);
            if (d.hadCursor)
                d.savedCursor = std::make_unique<QCursor>(d.widget->cursor());
            d.widget->setCursor(Qt::BlankCursor);
        }
        if (d.cursorLevel > INT_MIN)
            --d.cursorLevel;
    }
    return d.cursorLevel;
}
i32 e_graphics_present(i32 id) {
    auto c = current();
    return c && c->outside() && c->device == engine.find(id) && !c->picker.active && c->device->present();
}
void e_graphics_flush(i32) {
    if (auto c = current(); c && c->outside() && !c->device->doubleBuffer && !c->picker.active)
        c->device->present();
}
Object *e_graphics_error() {
    auto c = engine.contexts.value(engine.current);
    QString &error = c ? c->error : engine.error;
    auto result = text(error);
    error.clear();
    return result;
}
void e_graphics_identity() {
    submit([](Context &c) { c.matrix().setToIdentity(); });
}
void e_graphics_matrix_target(i32 target) {
    if (!validTarget(target)) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) { c.target = target - 5888; });
}
void e_graphics_transform(i32 scale, double x, double y, double z) {
    submit([=](Context &c) {
        if (scale)
            c.matrix().scale(x, y, z);
        else
            c.matrix().translate(x, y, z);
    });
}
void e_graphics_rotate(double angle, double x, double y, double z) {
    if (!nonzeroVector(x, y, z))
        return;
    submit([=](Context &c) { c.matrix().rotate(angle, x, y, z); });
}
void e_graphics_frustum(i32 perspective, double l, double r, double b, double t, double n, double f) {
    if (l == r || b == t || n == f || (perspective && (n <= 0 || f <= 0))) {
        reject();
        return;
    }
    submit([=](Context &c) {
        if (perspective)
            c.matrix().frustum(l, r, b, t, n, f);
        else
            c.matrix().ortho(l, r, b, t, n, f);
    });
}
void e_graphics_look_at(double x, double y, double z, double cx, double cy, double cz, double ux, double uy,
                        double uz) {
    if (!nonzeroVector(ux, uy, uz) || !nonzeroVector(cx - x, cy - y, cz - z)) {
        reject();
        return;
    }
    submit([=](Context &c) { c.matrix().lookAt(Vec(x, y, z), Vec(cx, cy, cz), Vec(ux, uy, uz)); });
}
void e_graphics_region(i32 clip, i32 x, i32 y, i32 width, i32 height) {
    if (!validRegion(x, y, width, height)) {
        reject();
        return;
    }
    submit([=](Context &c) { (clip ? c.scissor : c.viewport) = QRect(x, y, width, height); });
}
void e_graphics_matrix_stack(i32 push) {
    submit([=](Context &c) {
        auto &stack = c.stacks[c.target];
        if (push) {
            if (stack.size() == 63) {
                c.fail("堆栈溢出");
                return;
            }
            stack.append(c.matrix());
        } else {
            if (stack.isEmpty()) {
                c.fail("堆栈下溢");
                return;
            }
            c.matrix() = stack.takeLast();
        }
    });
}
void e_graphics_matrix(i32 multiply, Object *values) {
    auto a = arrayOf(values);
    if (count(a) < 16) {
        reject();
        return;
    }
    Matrix m;
    for (int i = 0; i < 16; ++i)
        m(i % 4, i / 4) = get<double>(a->data[i]);
    submit([=](Context &c) {
        if (multiply)
            c.matrix() *= m;
        else
            c.matrix() = m;
    });
}
i32 e_graphics_project(i32 inverse, double x, double y, double z, double *ox, double *oy, double *oz) {
    auto c = current();
    if (!c || !c->outside() || !ox || !oy || !oz || c->viewport.isEmpty())
        return 0;
    auto view = c->viewport;
    auto m = c->transforms[1] * c->transforms[0];
    int h = c->device->height();
    if (inverse) {
        bool ok = false;
        m = m.inverted(&ok);
        if (!ok)
            return 0;
        x = (x - view.x()) * 2 / view.width() - 1;
        y = (h - y - view.y()) * 2 / view.height() - 1;
        z = z * 2 - 1;
    }
    auto p = m * Color(x, y, z, 1);
    if (!finiteColor(p) || qFuzzyIsNull(p.w()))
        return 0;
    p /= p.w();
    *ox = inverse ? p.x() : view.x() + (p.x() + 1) * view.width() * .5;
    *oy = inverse ? p.y() : h - (view.y() + (p.y() + 1) * view.height() * .5);
    *oz = inverse ? p.z() : (p.z() + 1) * .5;
    return 1;
}

void e_graphics_begin(i32 mode) {
    submit([=](Context &c) { c.begin(mode); });
}
void e_graphics_end() {
    submit([](Context &c) { c.finish(); }, true);
}
void e_graphics_vertex(double x, double y, double z) {
    submit([=](Context &c) { c.vertex({float(x), float(y), float(z)}); }, true);
}
void e_graphics_front(i32 direction) {
    if (direction != 2304 && direction != 2305) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) { c.winding = direction; });
}
void e_graphics_plane(i32 index, Object *values) {
    auto a = arrayOf(values);
    if (index < plane0 || index >= plane0 + 6 || count(a) < 4) {
        reject();
        return;
    }
    auto equation = vectorOf<double>(a);
    submit([=](Context &c) {
        bool ok = false;
        auto inv = c.transforms[0].inverted(&ok);
        if (!ok) {
            c.invalid();
            return;
        }
        auto value = inv.transposed() * equation;
        if (!finiteColor(value)) {
            c.fail();
            return;
        }
        c.planes[index - plane0] = value;
    });
}
void e_graphics_polygon(i32 face, i32 style) {
    if (!validFace(face) || style < points || style > filled) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) {
        for (int i = 0; i < 2; ++i)
            if (faceMatches(face, i))
                c.polygon[i] = style;
    });
}
void e_graphics_line_mask(i32 repeat, i32 pattern) {
    submit([=](Context &c) {
        c.lineFactor = qBound(1, int(repeat), 256);
        c.linePattern = pattern & 65535;
    });
}
void e_graphics_fill_mask(Object *values) {
    auto a = arrayOf(values);
    if (count(a) < 128) {
        reject();
        return;
    }
    QByteArray data(128, 0);
    for (int i = 0; i < 128; ++i)
        data[i] = char(a->data[i].value);
    submit([=](Context &c) { c.pattern = data; }, false, 128);
}
void e_graphics_edge(i32 edge) {
    submit([=](Context &c) { c.edge = edge; }, true);
}
void e_graphics_hint(i32 target, i32 value) {
    if (target < 3152 || target > 3156 || value < 4352 || value > 4354) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) { c.hints[target] = value; });
}
void e_graphics_alpha(i32 function, double reference) {
    if (!validComparison(function)) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) {
        c.alphaFunc = function;
        c.reference = saturate(reference);
    });
}
void e_graphics_blend(i32 src, i32 dst) {
    if (!validBlend(src) || !validBlend(dst) || dst == 776) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) {
        c.sourceFactor = src;
        c.destinationFactor = dst;
    });
}
void e_graphics_depth(i32 function) {
    if (!validComparison(function)) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) { c.depthFunc = function; });
}
void e_graphics_stencil(i32 function, i32 reference, i32 mask) {
    if (!validComparison(function)) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) {
        c.stencilFunc = function;
        c.stencilRef = qBound(0, int(reference), 255);
        c.stencilMask = mask & 255;
    });
}
void e_graphics_stencil_op(i32 fail, i32 hidden, i32 accepted) {
    if (!validStencilOp(fail) || !validStencilOp(hidden) || !validStencilOp(accepted)) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) {
        c.stencilOp[0] = fail;
        c.stencilOp[1] = hidden;
        c.stencilOp[2] = accepted;
    });
}
void e_graphics_accumulate(i32 op, double input) {
    if (op < 256 || op > 260) {
        reject("无效整数");
        return;
    }
    float f = input;
    submit([=](Context &c) {
        auto &d = *c.device;
        if (c.picker.active)
            return;
        if (d.accumulation.isEmpty())
            d.accumulation.resize(d.width() * d.height());
        QRect region(QPoint(), d.image.size());
        if (c.on(scissorTest))
            region = region.intersected(c.scissor);
        for (int y = region.top(); y <= region.bottom(); ++y)
            for (int x = region.left(); x <= region.right(); ++x) {
                int index = d.offset(x, y);
                Color &sum = d.accumulation[index];
                auto &pixel = d.pixels()[index];
                switch (op) {
                    case 256:
                        sum += unpack(pixel) * f;
                        break;
                    case 257:
                        sum = unpack(pixel) * f;
                        break;
                    case 258:
                        pixel = pack(sum * f);
                        break;
                    case 259:
                        sum *= f;
                        break;
                    case 260:
                        sum += white * f;
                        break;
                }
            }
    });
}
void e_graphics_clear(i32 mask) {
    submit([=](Context &c) { c.clear(mask); });
}
void e_graphics_background(i32 accum, double r, double g, double b, double a) {
    Color color(r, g, b, a);
    submit([=](Context &c) {
        if (accum)
            c.clearAccum = color;
        else
            c.clearColor = bounded(color);
    });
}
void e_graphics_clear_depth(double z) {
    submit([=](Context &c) { c.clearDepth = saturate(z); });
}
void e_graphics_clear_stencil(i32 value) {
    submit([=](Context &c) { c.clearStencil = value & 255; });
}
void e_graphics_index(i32 clear, double number) {
    auto color = unpack(rgbIndex(safeInt(number)));
    submit([=](Context &c) { (clear ? c.clearColor : c.tint) = color; }, !clear);
}
void e_graphics_color(double r, double g, double b, double a) {
    Color color = bounded({float(r), float(g), float(b), float(a)});
    submit([=](Context &c) { c.tint = color; }, true);
}
void e_graphics_enable(i32 target, i32 enabled) {
    if (!validCapability(target)) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) {
        if (enabled)
            c.enabled.insert(target);
        else
            c.enabled.remove(target);
    });
}
void e_graphics_light(i32 light, i32 field, Object *values) {
    auto a = arrayOf(values);
    if (count(a) < 1 || (light && (light < light0 || light >= light0 + 8))) {
        reject();
        return;
    }
    auto v = vectorOf<float>(a);
    if (!finiteColor(v)) {
        reject();
        return;
    }
    if ((field == 2899 || (field >= ambient && field <= 4611)) && count(a) < 4) {
        reject();
        return;
    }
    if (field == 4612 && count(a) < 3) {
        reject();
        return;
    }
    submit([=](Context &c) {
        if (!light) {
            if (field == 2897)
                c.localViewer = v.x() != 0;
            else if (field == 2898)
                c.twoSided = v.x() != 0;
            else if (field == 2899)
                c.ambientLight = v;
            else
                c.fail("无效整数");
            return;
        }
        Light &l = c.lights[light - light0];
        switch (field) {
            case ambient:
                l.ambientColor = v;
                break;
            case diffuse:
                l.diffuseColor = v;
                break;
            case specular:
                l.reflection = v;
                break;
            case 4611:
                l.source = c.transforms[0] * v;
                break;
            case 4612:
                l.spot = (c.transforms[0].inverted().transposed() * Color(v.toVector3D(), 0))
                             .toVector3D()
                             .normalized();
                break;
            case 4613:
                if (v.x() < 0 || v.x() > 128)
                    c.fail();
                else
                    l.exponent = v.x();
                break;
            case 4614:
                if ((v.x() < 0 || v.x() > 90) && v.x() != 180)
                    c.fail();
                else
                    l.cutoff = v.x();
                break;
            case 4615:
                if (v.x() < 0)
                    c.fail();
                else
                    l.constant = v.x();
                break;
            case 4616:
                if (v.x() < 0)
                    c.fail();
                else
                    l.linearFactor = v.x();
                break;
            case 4617:
                if (v.x() < 0)
                    c.fail();
                else
                    l.quadratic = v.x();
                break;
            default:
                c.fail("无效整数");
                break;
        }
    });
}
void e_graphics_material(i32 face, i32 field, Object *values) {
    auto a = arrayOf(values);
    if (!validFace(face) || count(a) < (field == 5633 ? 1 : field == 5635 ? 3 : 4)) {
        reject();
        return;
    }
    auto value = vectorOf<float>(a);
    if (field == 5633 && (value.x() < 0 || value.x() > 128)) {
        reject();
        return;
    }
    if (!finiteColor(value) ||
        (field != ambient && field != diffuse && field != specular && (field < emission || field > 5635))) {
        reject("无效整数");
        return;
    }
    submit(
        [=](Context &c) {
            for (int i = 0; i < 2; ++i)
                if (faceMatches(face, i)) {
                    if (field == 5635) {
                        auto &m = c.surfaces[i];
                        m.ambientColor = unpack(rgbIndex(safeInt(value.x())));
                        m.diffuseColor = unpack(rgbIndex(safeInt(value.y())));
                        m.reflection = unpack(rgbIndex(safeInt(value.z())));
                    } else
                        c.surfaces[i].set(field, value);
                }
        },
        true);
}
void e_graphics_tracking(i32 face, i32 field) {
    if (!validFace(face) || (field != ambient && field != diffuse && field != specular &&
                             field != ambientDiffuse && field != emission)) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) {
        c.trackFace = face;
        c.trackMode = field;
    });
}
void e_graphics_fog(i32 field, Object *values) {
    auto a = arrayOf(values);
    if (count(a) < (field == 2918 ? 4 : 1)) {
        reject();
        return;
    }
    auto v = vectorOf<float>(a);
    if (!finiteColor(v)) {
        reject();
        return;
    }
    submit([=](Context &c) {
        switch (field) {
            case 2913:
                c.indexFog = v.x();
                c.fogColor = unpack(rgbIndex(safeInt(v.x())));
                break;
            case 2914:
                if (v.x() < 0)
                    c.fail();
                else
                    c.density = v.x();
                break;
            case 2915:
                c.fogStart = v.x();
                break;
            case 2916:
                c.fogEnd = v.x();
                break;
            case 2917:
                if (v.x() == linear || v.x() == 2048 || v.x() == 2049)
                    c.fogMode = int(v.x());
                else
                    c.fail();
                break;
            case 2918:
                c.fogColor = bounded(v);
                break;
            default:
                c.fail("无效整数");
                break;
        }
    });
}
void e_graphics_normal(double x, double y, double z) {
    submit([=](Context &c) { c.normal = Vec(x, y, z); }, true);
}
void e_graphics_shading(i32 mode) {
    if (mode != 7424 && mode != 7425) {
        reject("无效整数");
        return;
    }
    submit([=](Context &c) { c.shade = mode; });
}
i32 e_graphics_diameter(i32 point, double size) {
    if (!(size > 0 && size <= 128))
        return reject();
    return submit([=](Context &c) { (point ? c.pointSize : c.lineWidth) = size; });
}
} // extern "C"

namespace {
QByteArray localFile(QString path, int limit = 64 * 1024 * 1024) {
    path = QDir::fromNativeSeparators(path);
    if (path.isEmpty() || path.contains(QChar::Null) || path.contains("://") || path.startsWith("//") ||
        path.startsWith(':') || path.contains('\\'))
        return {};
    QFileInfo info(path);
#ifdef Q_OS_WIN
    auto absolute = QDir::fromNativeSeparators(info.absoluteFilePath());
    if (absolute.size() < 3 || absolute.mid(1, 2) != ":/" || absolute.mid(2).contains(':'))
        return {};
#endif
    if (!info.isFile() || info.isSymLink() || info.size() < 1 || info.size() > limit)
        return {};
    QFile f(info.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    auto data = f.read(limit + 1);
    return data.size() <= limit ? data : QByteArray{};
}
QImage bitmapImage(const QByteArray &data) {
    if (!data.startsWith("BM"))
        return {};
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "bmp");
    reader.setAutoDetectImageFormat(false);
    QSize size = reader.size();
    if (!validSize(size.width(), size.height()))
        return {};
    auto img = reader.read();
    if (img.size() != size)
        return {};
    return img.convertToFormat(QImage::Format_ARGB32);
}
QImage targaImage(const QByteArray &data) {
    if (data.size() < 18)
        return {};
    auto p = reinterpret_cast<const uchar *>(data.constData());
    int type = p[2], w = qFromLittleEndian<quint16>(p + 12), h = qFromLittleEndian<quint16>(p + 14);
    int stride = p[16] / 8;
    if (p[1] || (type != 2 && type != 10) || (p[16] != 24 && p[16] != 32) || !validSize(w, h))
        return {};
    int at = 18 + p[0], n = w * h;
    QImage image(w, h, QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    for (int i = 0; i < n;) {
        int packet = 0;
        if (type == 10) {
            if (at >= data.size())
                return {};
            packet = p[at++];
        }
        int length = (packet & 127) + 1;
        if (length > n - i || at + stride * ((packet & 128) ? 1 : length) > data.size())
            return {};
        for (int j = 0; j < length; ++j, ++i) {
            auto b = p + at;
            int x = i % w, y = i / w;
            if (p[17] & 16)
                x = w - 1 - x;
            if (!(p[17] & 32))
                y = h - 1 - y;
            reinterpret_cast<QRgb *>(image.scanLine(y))[x] =
                qRgba(b[2], b[1], b[0], stride == 4 ? b[3] : 255);
            if (!(packet & 128) || j == length - 1)
                at += stride;
        }
    }
    return image;
}
QImage rawImage(const QByteArray &data, int components, int w, int h, int format, int alignment) {
    if (components < 1 || components > 4 || !validSize(w, h) || (w & (w - 1)) || (h & (h - 1)))
        return {};
    int stride = 1;
    switch (format) {
        case 6400:
        case 6403:
        case 6404:
        case 6405:
        case 6406:
        case 6409:
            break;
        case 6407:
            stride = 3;
            break;
        case 6408:
            stride = 4;
            break;
        case 6410:
            stride = 2;
            break;
        default:
            return {};
    }
    int pitch = (w * stride + alignment - 1) & ~(alignment - 1);
    if (data.size() < w * stride * h)
        return {};
    if (data.size() < (h - 1) * pitch + w * stride)
        pitch = w * stride;
    QImage out(w, h, QImage::Format_ARGB32);
    if (out.isNull())
        return {};
    for (int y = 0; y < h; ++y) {
        auto p = reinterpret_cast<const uchar *>(data.constData()) + y * pitch;
        auto dst = reinterpret_cast<QRgb *>(out.scanLine(h - 1 - y));
        for (int x = 0; x < w; ++x, p += stride) {
            int r = 0, g = 0, b = 0, a = 255;
            switch (format) {
                case 6403:
                    r = p[0];
                    break;
                case 6404:
                    g = p[0];
                    break;
                case 6405:
                    b = p[0];
                    break;
                case 6406:
                    a = p[0];
                    break;
                case 6407:
                case 6408:
                    r = p[0];
                    g = p[1];
                    b = p[2];
                    if (stride == 4)
                        a = p[3];
                    break;
                default:
                    r = g = b = p[0];
                    if (stride == 2)
                        a = p[1];
                    break;
            }
            if (components < 3)
                g = b = r;
            if (components == 1 || components == 3)
                a = 255;
            dst[x] = qRgba(r, g, b, a);
        }
    }
    return out;
}
bool upload(int target, int level, QImage image) {
    if (image.isNull() || level < 0 || level > 13 || !validTexture(target))
        return reject();
    if (!engine.roomForTexture(image.width() * image.height())) {
        auto c = current();
        if (!c)
            return false;
        auto previous = c->texture(target).levels.value(level);
        if (!engine.roomForTexture(image.width() * image.height() - previous.width() * previous.height()))
            return c->fail();
    }
    return submit(
        [=](Context &c) {
            auto &t = c.texture(target);
            auto old = t.levels.value(level);
            if (!engine.roomForTexture(image.width() * image.height() - old.width() * old.height())) {
                c.fail();
                return;
            }
            t.levels[level] = image;
        },
        false, image.sizeInBytes());
}
} // namespace

extern "C" {
void e_graphics_bind_texture(i32 target, i32 id) {
    if (!validTexture(target) || id < 0) {
        reject();
        return;
    }
    submit([=](Context &c) {
        if (id) {
            if (!c.textures.contains(id) && c.textures.size() >= maxEntries) {
                c.fail();
                return;
            }
            auto &t = c.textures[id];
            if (t.target && t.target != target) {
                c.invalid();
                return;
            }
            t.target = target;
        }
        c.bound[target == tex2D] = id;
    });
}
void e_graphics_texture_option(i32 target, i32 field, Object *values) {
    auto a = arrayOf(values);
    if ((target && !validTexture(target)) || count(a) < (field == 8705 ? 4 : 1)) {
        reject();
        return;
    }
    auto v = vectorOf<float>(a);
    int i = safeInt(v.x());
    submit([=](Context &c) {
        if (!target) {
            if (field == 8705)
                c.textureTint = bounded(v);
            else if ((field == 8704 || field == 9472) &&
                     (i == 8448 || i == 8449 || i == blending || i == replaceValue))
                c.textureMode = i;
            else
                c.fail("无效整数");
            return;
        }
        auto &t = c.texture(target);
        if (field == 10240 && (i == linear || i == nearest))
            t.mag = i;
        else if (field == 10241 && (i == linear || i == nearest || (i >= 9984 && i <= 9987)))
            t.minify = i;
        else if ((field == 10242 || field == 10243) && (i == 10496 || i == 10497))
            (field == 10242 ? t.wrapS : t.wrapT) = i;
        else
            c.fail("无效整数");
    });
}
i32 e_graphics_texture_image(i32 target, i32 level, i32 components, i32 w, i32 h, i32 format,
                             Object *data) {
    auto c = current();
    if (!c || !c->outside() || !validTexture(target) || (target == tex1D && h != 1))
        return 0;
    return upload(target, level, rawImage(bytes(data), components, w, h, format, c->alignment));
}
void e_graphics_texcoord(double u, double v) {
    submit([=](Context &c) { c.uv = UV(u, v); }, true);
}
void e_graphics_generate_textures(i32 n, Object *out) {
    auto c = current();
    if (!c || !c->outside())
        return;
    auto a = arrayOf(out);
    n = qMin(n, count(a));
    QVector<int> ids;
    if (!c->allocateTextures(n, ids))
        return;
    for (int i = 0; i < n; ++i)
        a->data[i].value = ids.at(i);
}
void e_graphics_texgen(i32 component, i32 field, Object *values) {
    auto a = arrayOf(values);
    if ((component != 8192 && component != 8193) || count(a) < (field == 9472 ? 1 : 4)) {
        reject();
        return;
    }
    auto v = vectorOf<double>(a);
    if (!finiteColor(v)) {
        reject();
        return;
    }
    submit([=](Context &c) {
        auto &g = c.coords[component - 8192];
        if (field == 9472 && (v.x() == 9216 || v.x() == 9217 || v.x() == 9218))
            g.mode = int(v.x());
        else if (field == 9473)
            g.objectPlane = v;
        else if (field == 9474)
            g.eyePlane = c.transforms[0].inverted().transposed() * v;
        else
            c.fail("无效整数");
    });
}
i32 e_graphics_texture_file(Object *path, i32 tga, i32 background, i32 transparent, i32 *width,
                            i32 *height) {
    if (width)
        *width = 0;
    if (height)
        *height = 0;
    auto c = current();
    if (!c || !c->outside())
        return 0;
    auto data = localFile(str(path));
    auto image = tga ? targaImage(data) : bitmapImage(data);
    if (image.isNull())
        return 0;
    if (transparent) {
        for (int y = 0; y < image.height(); ++y) {
            auto row = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if (colorNumber(row[x]) == (background & 0xffffff))
                    row[x] &= 0xffffff;
        }
    }
    if (!upload(tex2D, 0, image))
        return 0;
    if (width)
        *width = image.width();
    if (height)
        *height = image.height();
    return 1;
}
i32 e_graphics_texture_valid(i32 id) {
    auto c = current();
    return c && id > 0 && c->textures.contains(id);
}
i32 e_graphics_delete_textures(i32 n, Object *data) {
    auto c = current();
    if (!c || !c->outside())
        return 0;
    auto a = arrayOf(data);
    n = qMin(n, count(a));
    int removed = 0;
    for (int i = 0; i < n; ++i) {
        int id = get<i32>(a->data[i]);
        if (id <= 0)
            continue;
        bool known = c->generated.remove(id);
        if (c->textures.remove(id) || known)
            ++removed;
        for (auto &binding : c->bound)
            if (binding == id)
                binding = 0;
    }
    return removed;
}
void e_graphics_list_begin(i32 id, i32 mode) {
    auto c = current();
    if (!c || !c->outside())
        return;
    if (c->recording || c->picker.active) {
        c->invalid();
        return;
    }
    if (id <= 0 || (mode != 4864 && mode != 4865) ||
        (c->lists.size() >= maxEntries && !c->lists.contains(id))) {
        c->fail();
        return;
    }
    c->recording = id;
    c->execute = mode == 4865;
    c->failedRecording = false;
    c->pending = {};
}
void e_graphics_list_end() {
    auto c = current();
    if (!c)
        return;
    if (!c->recording) {
        c->invalid();
        return;
    }
    if (!c->failedRecording && engine.roomForList(*c, c->recording, c->pending.storage))
        c->lists[c->recording] = std::move(c->pending);
    else
        c->fail("堆栈溢出");
    c->pending = {};
    c->recording = 0;
    c->execute = false;
}
i32 e_graphics_list_alloc(i32 length) {
    auto c = current();
    if (!c || !c->outside() || length <= 0 || length > maxEntries)
        return 0;
    int next = c->nextList;
    for (auto it = c->lists.lowerBound(next); it != c->lists.cend() && it.key() < i64(next) + length;
         ++it) {
        if (it.key() == INT_MAX)
            return 0;
        next = it.key() + 1;
    }
    if (i64(next) + length > INT_MAX)
        return 0;
    c->nextList = next + length;
    return next;
}
i32 e_graphics_list(i32 id, i32 execute) {
    auto c = current();
    if (!c || id <= 0)
        return 0;
    if (!execute)
        return c->lists.contains(id);
    if (!c->recording)
        return c->replay(id);
    return submit([=](Context &context) { context.replay(id); }, true);
}
i32 e_graphics_list_delete(i32 first, i32 n) {
    auto c = current();
    if (!c || !c->outside() || n <= 0 || first < 0)
        return 0;
    auto it = c->lists.lowerBound(first);
    while (it != c->lists.end() && it.key() < i64(first) + n)
        it = c->lists.erase(it);
    return 1;
}
i32 e_graphics_list_base(i32 base) {
    if (base < 0)
        return reject();
    return submit([=](Context &c) { c.base = base; });
}
void e_graphics_lists(Object *data) {
    auto a = arrayOf(data);
    if (count(a) > maxEntries) {
        reject();
        return;
    }
    QVector<int> ids;
    for (int i = 0; i < count(a); ++i)
        ids << get<i32>(a->data[i]);
    submit(
        [=](Context &c) {
            for (int id : ids) {
                i64 index = i64(c.base) + id;
                if (index > 0 && index <= INT_MAX)
                    c.replay(int(index));
                if (c.executions > maxActions)
                    break;
            }
        },
        true, ids.size() * sizeof(int));
}

void e_graphics_raster_pos(double x, double y) {
    submit([=](Context &c) {
        auto v = c.makeVertex(Vec(x, y, 0));
        c.rasterValid = finiteColor(v.clip) && v.clip.w() > 1e-12f;
        for (int i = 0; i < 12 && c.rasterValid; ++i)
            if (i < 6 || c.on(plane0 + i - 6))
                c.rasterValid = c.distance(v, i) >= 0;
        if (c.rasterValid)
            c.raster = c.sample(v);
    });
}
void e_graphics_bitmap(i32 width, i32 height, double left, double bottom, double dx, double dy,
                       Object *data) {
    auto c = current();
    if (!c || !c->outside())
        return;
    if (!validSize(width, height) || !std::isfinite(left + bottom + dx + dy)) {
        c->fail();
        return;
    }
    int stride = (width + 7) / 8;
    int pitch = (stride + c->alignment - 1) & ~(c->alignment - 1);
    auto bitmap = bytes(data);
    if (bitmap.size() < stride * height) {
        c->fail();
        return;
    }
    if (bitmap.size() < (height - 1) * pitch + stride)
        pitch = stride;
    bitmap.truncate(pitch * height);
    submit(
        [=](Context &context) {
            if (!context.rasterValid)
                return;
            auto &p = context.raster;
            double sx = p.pos.x() - left, sy = p.pos.y() - bottom;
            if (sx >= -width && sx < context.device->width() && sy >= -height &&
                sy < context.device->height()) {
                int x = int(std::floor(sx)), y = int(std::floor(sy));
                for (int j = 0; j < height; ++j)
                    for (int i = 0; i < width; ++i)
                        if (bitmap.at(j * pitch + i / 8) & (128 >> (i & 7)))
                            context.fragment(x + i, y + j, p.pos.z(), p.tint, p.uv, p.distance);
            }
            p.pos += Vec(dx, dy, 0);
        },
        false, bitmap.size());
}
i32 e_graphics_copy(i32 x, i32 y, i32 width, i32 height, i32 type) {
    auto c = current();
    if (!c || !c->outside())
        return 0;
    if (!validSize(width, height) || type < 6144 || type > 6146)
        return c->fail();
    return submit([=](Context &context) {
        if (!context.rasterValid || context.zoomX == 0 || context.zoomY == 0 || context.picker.active)
            return;
        auto &d = *context.device;
        auto &r = context.raster;
        // Read from a snapshot, including for overlapping source and destination.
        QImage image;
        QVector<float> depth;
        QByteArray stencil;
        if (type == 6144)
            image = d.image;
        if (type == 6145)
            depth = d.depth;
        if (type == 6146)
            stencil = d.stencil;
        for (int j = 0; j < d.height(); ++j) {
            double v = (j + .5 - r.pos.y()) / context.zoomY;
            if (!(v >= 0 && v < height && y + v >= 0 && y + v < d.height()))
                continue;
            for (int i = 0; i < d.width(); ++i) {
                double u = (i + .5 - r.pos.x()) / context.zoomX;
                if (!(u >= 0 && u < width && x + u >= 0 && x + u < d.width()))
                    continue;
                int at = d.offset(x + int(u), y + int(v));
                if (type == 6144)
                    context.fragment(i, j, r.pos.z(),
                                     unpack(reinterpret_cast<const QRgb *>(image.constBits())[at]), r.uv,
                                     r.distance);
                else if (type == 6145)
                    context.fragment(i, j, depth.at(at), r.tint, r.uv, r.distance);
                else if (!context.on(scissorTest) || context.scissor.contains(i, j))
                    d.stencil[d.offset(i, j)] = stencil.at(at);
            }
        }
    });
}
void e_graphics_alignment(i32 bytesPerRow) {
    auto c = current();
    if (!c || !c->outside())
        return;
    if (bytesPerRow != 1 && bytesPerRow != 2 && bytesPerRow != 4 && bytesPerRow != 8) {
        c->fail();
        return;
    }
    c->alignment = bytesPerRow;
}
i32 e_graphics_zoom(double x, double y) {
    if (!std::isfinite(x + y) || std::abs(x) > maxSide || std::abs(y) > maxSide)
        return reject();
    return submit([=](Context &c) {
        c.zoomX = x;
        c.zoomY = y;
    });
}
i32 e_graphics_pick_stack(i32 action, i32 name) {
    auto c = current();
    if (!c || !c->outside() || !c->picker.active)
        return 0;
    auto &p = c->picker;
    p.flush();
    switch (action) {
        case 0:
            p.names.clear();
            return 64;
        case 1:
            if (p.names.size() >= 64)
                return c->fail("堆栈溢出");
            p.names << name;
            return 1;
        case 2:
            if (p.names.isEmpty())
                return c->fail("堆栈下溢");
            p.names.removeLast();
            return 1;
        case 3:
            if (p.names.isEmpty())
                return 0;
            p.names.last() = name;
            return 1;
        default:
            return c->fail();
    }
}
i32 e_graphics_pick(i32 x, i32 y, i32 width, i32 height, void (*draw)(), Object *result) {
    auto c = engine.contexts.value(engine.current);
    if (!c || c->picker.active || c->recording || !c->outside() || !draw || !arrayOf(result))
        return 0;
    writeArray(result, {});
    if (!validRegion(x, y, width, height) || !width || !height)
        return 0;
    auto &p = c->picker;
    p = {};
    p.active = true;
    p.area = QRect(x - width / 2, c->device->height() - y - height / 2, width, height);
    draw();
    if (c->mode >= 0) {
        c->mode = -1;
        c->vertices.clear();
        c->invalid();
    }
    p.flush();
    p.active = false;
    int n = p.records;
    writeArray(result, p.hits);
    p = {};
    return n;
}
} // extern "C"

namespace {
struct Geometry {
    Context &c;
    int front, back;
    Vec normal;
    UV uv;
    explicit Geometry(Context &context, bool wire)
        : c(context), front(c.polygon[0]), back(c.polygon[1]), normal(c.normal), uv(c.uv) {
        if (wire)
            c.polygon[0] = c.polygon[1] = lines;
    }
    ~Geometry() {
        c.polygon[0] = front;
        c.polygon[1] = back;
        c.normal = normal;
        c.uv = uv;
    }
    void sample(Vec p, Vec n, float u, float v) {
        c.uv = {u, v};
        c.normal = n;
        c.vertex(p);
    }
    template <class F> void strips(int nu, int nv, F vertex) {
        for (int j = 0; j < nv; ++j) {
            c.begin(8);
            for (int i = 0; i <= nu; ++i) {
                float u = float(i) / nu;
                vertex(u, float(j + 1) / nv);
                vertex(u, float(j) / nv);
            }
            c.finish();
        }
    }
    void disk(float radius, float height, int sides, bool top) {
        if (radius <= 0)
            return;
        Vec n(0, 0, top ? 1 : -1);
        c.begin(9);
        for (int i = 0; i < sides; ++i) {
            float angle = (top ? 2 : -2) * pi * float(i) / sides;
            float x = std::cos(angle), y = std::sin(angle);
            sample({radius * x, radius * y, height}, n, (1 + x) * .5f, (1 + y) * .5f);
        }
        c.finish();
    }
};
bool tessellation(int u, int v) {
    return u >= 3 && v >= 1 && u <= 1024 && v <= 1024 && i64(u) * v <= 65536;
}
QVector<Vec> polyhedron(int faces, float edge) {
    QVector<Vec> p;
    float phi = .5f * (1 + std::sqrt(5.f));
    if (faces == 6 || faces == 12 || faces == 4) {
        float size = faces == 6 ? edge * .5f : faces == 4 ? 1 / std::sqrt(3.f) : 1;
        for (int x : {-1, 1})
            for (int y : {-1, 1})
                for (int z : {-1, 1})
                    if (faces != 4 || x * y * z > 0)
                        p.append(size * Vec(x, y, z));
    }
    if (faces == 8)
        for (int i = 0; i < 3; ++i)
            for (int sign : {-1, 1}) {
                Vec axis;
                axis[i] = sign;
                p.append(axis);
            }
    if (faces == 12 || faces == 20) {
        for (int x : {-1, 1})
            for (int y : {-1, 1}) {
                Vec a(0, faces == 12 ? x / phi : x, phi * y);
                if (faces == 20)
                    a.normalize();
                p << a << Vec(a.y(), a.z(), 0) << Vec(a.z(), 0, a.y());
            }
    }
    return p;
}
// Coplanar supporting vertices form a single polygon for each face. The
// wireframe therefore has no triangulation diagonals on cubes or pentagons.
QVector<QVector<Vec>> hull(QVector<Vec> p) {
    QVector<QVector<Vec>> result;
    QSet<unsigned> unique;
    for (int i = 0; i < p.size(); ++i)
        for (int j = i + 1; j < p.size(); ++j)
            for (int k = j + 1; k < p.size(); ++k) {
                auto normal = Vec::normal(p[j] - p[i], p[k] - p[i]);
                if (normal.isNull())
                    continue;
                if (Vec::dotProduct(normal, p[i]) < 0)
                    normal = -normal;
                unsigned mask = 0;
                Vec center;
                QVector<Vec> polygon;
                for (int n = 0; n < p.size(); ++n) {
                    float d = Vec::dotProduct(normal, p[n] - p[i]);
                    if (d > 1e-5f) {
                        mask = 0;
                        break;
                    }
                    if (d >= -1e-5f) {
                        polygon << p[n];
                        center += p[n];
                        mask |= 1u << n;
                    }
                }
                if (!mask || unique.contains(mask) || polygon.size() < 3)
                    continue;
                unique.insert(mask);
                center /= float(polygon.size());
                Vec u = (polygon[0] - center).normalized();
                Vec v = Vec::crossProduct(normal, u);
                auto angle = [&](Vec x) {
                    return std::atan2(Vec::dotProduct(v, x - center), Vec::dotProduct(u, x - center));
                };
                std::sort(polygon.begin(), polygon.end(),
                          [&](Vec a, Vec b) { return angle(a) < angle(b); });
                result << polygon;
            }
    return result;
}
const QVector<QVector<Vec>> &unitHull(int faces) {
    static const auto tetra = hull(polyhedron(4, 1)), cube = hull(polyhedron(6, 1)),
                      octa = hull(polyhedron(8, 1)), dodeca = hull(polyhedron(12, 1)),
                      icosa = hull(polyhedron(20, 1));
    switch (faces) {
        case 4:
            return tetra;
        case 6:
            return cube;
        case 8:
            return octa;
        case 12:
            return dodeca;
        default:
            return icosa;
    }
}
Vec bezier(const Vec *source, int n, float t) {
    std::array<Vec, 32> row;
    std::copy_n(source, n, row.begin());
    for (int k = n - 1; k > 0; --k)
        for (int i = 0; i < k; ++i)
            row[i] = (1 - t) * row[i] + t * row[i + 1];
    return row[0];
}
Vec Grid::at(double u, double v) const {
    std::array<Vec, 32> stack;
    for (int i = 0; i < rows; ++i)
        stack[i] = bezier(controls.constData() + i * cols, cols, (u - u0) / (u1 - u0));
    return bezier(stack.data(), rows, (v - v0) / (v1 - v0));
}
void Context::evaluate(bool surface, double u, double v) {
    auto &g = grids[surface];
    if (!on(surface ? 3511 : 3479) || g.controls.isEmpty())
        return;
    auto saved = normal;
    auto p = g.at(u, v);
    if (surface && on(3456)) {
        auto du = g.at(u + (g.u1 - g.u0) * .001, v) - p;
        auto dv = g.at(u, v + (g.v1 - g.v0) * .001) - p;
        normal = Vec::normal(du, dv);
    }
    vertex(p);
    normal = saved;
}
} // namespace
extern "C" {
void e_graphics_sphere(i32 wire, double radius, i32 slices, i32 stacks) {
    if (!tessellation(slices, stacks) || !(radius > 0) || stacks < 2) {
        reject();
        return;
    }
    submit([=](Context &c) {
        Geometry g(c, wire);
        g.strips(slices, stacks, [&](float u, float v) {
            float longitude = 2 * pi * u, latitude = pi * (v - .5f);
            float r = std::cos(latitude);
            Vec n(r * std::cos(longitude), r * std::sin(longitude), std::sin(latitude));
            g.sample(n * radius, n, u, v);
        });
    });
}
void e_graphics_torus(i32 wire, double inner, double outer, i32 sides, i32 rings) {
    if (!tessellation(rings, sides) || sides < 3 || !(inner > 0 && outer > 0)) {
        reject();
        return;
    }
    submit([=](Context &c) {
        Geometry g(c, wire);
        g.strips(rings, sides, [&](float u, float v) {
            Vec axis(std::cos(2 * pi * u), std::sin(2 * pi * u), 0);
            Vec n = axis * std::cos(2 * pi * v) + Vec(0, 0, std::sin(2 * pi * v));
            g.sample(axis * outer + n * inner, n, u, v);
        });
    });
}
void e_graphics_revolve(i32 wire, double bottom, double top, double height, i32 slices, i32 stacks) {
    if (!tessellation(slices, stacks) || !(bottom >= 0 && top >= 0 && bottom + top > 0 && height > 0)) {
        reject();
        return;
    }
    submit([=](Context &c) {
        Geometry g(c, wire);
        g.strips(slices, stacks, [&](float u, float v) {
            float x = std::cos(2 * pi * u), y = std::sin(2 * pi * u);
            float radius = bottom + (top - bottom) * v;
            Vec n(x, y, (bottom - top) / height);
            g.sample(Vec(x * radius, y * radius, v * height), n.normalized(), u, v);
        });
        g.disk(bottom, 0, slices, false);
        g.disk(top, height, slices, true);
    });
}
void e_graphics_solid(i32 wire, i32 faces, double scale) {
    if (!(scale > 0) || (faces != 4 && faces != 6 && faces != 8 && faces != 12 && faces != 20)) {
        reject();
        return;
    }
    submit([=](Context &c) {
        Geometry g(c, wire);
        for (const auto &poly : unitHull(faces)) {
            c.begin(9);
            c.normal = Vec::normal(poly[1] - poly[0], poly[2] - poly[0]);
            for (auto &p : poly)
                c.vertex(p * scale);
            c.finish();
        }
    });
}
i32 e_graphics_control_net(i32 surface, double u0, double u1, i32 cols, double v0, double v1,
                           Object *data) {
    auto a = arrayOf(data);
    int n = count(a) / 3;
    if (cols < 1 || cols > 32 || n < cols || n / cols > 32 || u0 == u1 || v0 == v1)
        return reject();
    int rows = surface ? n / cols : 1;
    QVector<Vec> cp;
    cp.reserve(rows * cols);
    for (int i = 0; i < rows * cols; ++i) {
        const auto &d = a->data;
        cp.append(Vec(get<double>(d[i * 3]), get<double>(d[i * 3 + 1]), get<double>(d[i * 3 + 2])));
    }
    bool ok = submit(
        [=](Context &c) {
            auto &g = c.grids[!!surface];
            g.cols = cols;
            g.rows = rows;
            g.u0 = u0;
            g.u1 = u1;
            g.v0 = v0;
            g.v1 = v1;
            g.controls = cp;
        },
        false, cp.size() * sizeof(Vec));
    return ok ? cp.size() : 0;
}
void e_graphics_evaluate(i32 surface, double u, double v) {
    submit([=](Context &c) { c.evaluate(surface, u, v); }, true);
}
void e_graphics_grid(i32 surface, i32 nu, double firstU, double lastU, i32 nv, double firstV,
                     double lastV) {
    if (nu < 1 || nv < 1 || nu > maxEntries || nv > maxEntries) {
        reject();
        return;
    }
    submit([=](Context &c) {
        auto &g = c.grids[!!surface];
        g.nu = nu;
        g.nv = nv;
        g.firstU = firstU;
        g.firstV = firstV;
        g.lastU = lastU;
        g.lastV = lastV;
    });
}
void e_graphics_mesh(i32 surface, i32 mode, i32 left, i32 right, i32 bottom, i32 top) {
    if (left < 0 || bottom < 0 || right < left || top < bottom || right > maxEntries || top > maxEntries ||
        i64(right - left + 1) * (top - bottom + 1) > maxEntries || mode < points ||
        mode > (surface ? filled : lines)) {
        reject();
        return;
    }
    submit([=](Context &c) {
        auto &g = c.grids[!!surface];
        auto emitPoint = [&](int i, int j) {
            double u = g.firstU + (g.lastU - g.firstU) * (double(i) / g.nu);
            double v = g.firstV + (g.lastV - g.firstV) * (double(j) / g.nv);
            c.evaluate(surface, u, v);
        };
        if (mode == filled) {
            for (int j = bottom; j < top; ++j) {
                c.begin(8);
                for (int i = left; i <= right; ++i) {
                    emitPoint(i, j + 1);
                    emitPoint(i, j);
                }
                c.finish();
            }
        } else {
            for (int j = bottom; j <= top; ++j) {
                c.begin(mode == points ? 0 : 3);
                for (int i = left; i <= right; ++i)
                    emitPoint(i, j);
                c.finish();
            }
            if (surface && mode == lines)
                for (int i = left; i <= right; ++i) {
                    c.begin(3);
                    for (int j = bottom; j <= top; ++j)
                        emitPoint(i, j);
                    c.finish();
                }
        }
    });
}
} // extern "C"

namespace {
struct Face {
    int a = 0, b = 0, c = 0;
    QByteArray material;
};
struct Mesh {
    QVector<Vec> vertices;
    QVector<UV> uv;
    QVector<Face> faces;
};
struct Surface {
    QByteArray name;
    QString image;
    Color tint = white;
    int texture = 0;
};
struct Model {
    QVector<Mesh> meshes;
    QMap<QByteArray, Surface> surfaces;
    i64 size = 0;
    void draw(Context &c) const {
        auto saved = c.tint;
        auto enabled = c.on(tex2D);
        int previous = c.bound[1];
        Geometry g(c, false);
        for (auto &mesh : meshes) {
            if (mesh.faces.isEmpty())
                continue;
            c.begin(4);
            int texture = previous;
            for (auto &face : mesh.faces) {
                auto it = surfaces.constFind(face.material);
                int next = it == surfaces.cend() ? 0 : it->texture;
                if (texture != next) {
                    c.finish();
                    texture = next;
                    if (texture && c.textures.contains(texture))
                        c.enabled.insert(tex2D);
                    else
                        c.enabled.remove(tex2D);
                    c.bound[1] = c.textures.contains(texture) ? texture : 0;
                    c.begin(4);
                }
                c.tint = it == surfaces.cend() ? saved : it->tint;
                c.normal = Vec::normal(mesh.vertices[face.b] - mesh.vertices[face.a],
                                       mesh.vertices[face.c] - mesh.vertices[face.a]);
                for (int i : {face.a, face.b, face.c}) {
                    if (i < mesh.uv.size())
                        c.uv = mesh.uv.at(i);
                    c.vertex(mesh.vertices.at(i));
                }
            }
            c.finish();
        }
        c.tint = saved;
        c.bound[1] = previous;
        if (enabled)
            c.enabled.insert(tex2D);
        else
            c.enabled.remove(tex2D);
    }
};
// 3DS chunks carry their own length including the six-byte header. A child
// never reads past its parent, and material files are local sibling BMPs.
struct MeshReader {
    const QByteArray &bytes;
    Model &out;
    int vertices = 0, faces = 0, uv = 0, chunks = 0;
    int word(int offset) const { return qFromLittleEndian<quint16>(bytes.constData() + offset); }
    unsigned dword(int offset) const { return qFromLittleEndian<quint32>(bytes.constData() + offset); }
    float real(int offset) const {
        auto bits = dword(offset);
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }
    bool name(int &pos, int end, QByteArray &value) {
        int start = pos;
        while (pos < end && bytes.at(pos) && pos - start < 256)
            ++pos;
        if (pos == end || bytes.at(pos))
            return false;
        value = bytes.mid(start, pos - start);
        ++pos;
        return true;
    }
    bool parse(int start, int end, int parent = 0, int level = 0, Mesh *mesh = nullptr,
               Surface *surface = nullptr) {
        if (level > 12)
            return false;
        while (start < end) {
            if (end - start < 6 || ++chunks > maxEntries)
                return false;
            int tag = word(start);
            auto size = dword(start + 2);
            if (size < 6 || size > unsigned(end - start))
                return false;
            int at = start + 6, last = start + int(size);
            int available = last - at;
            if (parent == 0 && (tag != 0x4d4d || last != end))
                return false;
            if (tag == 0x4d4d || tag == 0x3d3d || tag == 0x4100 || tag == 0xa020 || tag == 0xa200) {
                if (!parse(at, last, tag, level + 1, mesh, surface))
                    return false;
            } else if (tag == 0x4000 && parent == 0x3d3d) {
                QByteArray label;
                Mesh object;
                if (!name(at, last, label) || !parse(at, last, tag, level + 1, &object, nullptr))
                    return false;
                for (auto &face : object.faces)
                    if (std::max({face.a, face.b, face.c}) >= object.vertices.size())
                        return false;
                if (!object.faces.isEmpty())
                    out.meshes.append(std::move(object));
            } else if (tag == 0xafff && parent == 0x3d3d) {
                Surface material;
                if (out.surfaces.size() >= 4096 || !parse(at, last, tag, level + 1, nullptr, &material))
                    return false;
                out.surfaces.insert(material.name, material);
            } else if (surface && tag == 0xa000) {
                if (!name(at, last, surface->name))
                    return false;
            } else if (surface && tag == 0xa300) {
                QByteArray file;
                if (!name(at, last, file))
                    return false;
                auto path = decode(file);
                if (path.endsWith(".bmp", Qt::CaseInsensitive) && !path.contains('/') &&
                    !path.contains('\\') && !path.contains(':'))
                    surface->image = path;
            } else if (surface && parent == 0xa020 && (tag == 0x11 || tag == 0x12)) {
                if (available < 3)
                    return false;
                auto p = reinterpret_cast<const uchar *>(bytes.constData() + at);
                surface->tint = unpack(qRgb(p[0], p[1], p[2]));
            } else if (surface && parent == 0xa020 && (tag == 0x10 || tag == 0x13)) {
                if (available < 12)
                    return false;
                surface->tint = bounded({real(at), real(at + 4), real(at + 8), 1});
            } else if (mesh && parent == 0x4100 && (tag == 0x4110 || tag == 0x4140 || tag == 0x4120)) {
                if (available < 2)
                    return false;
                int n = word(at);
                at += 2;
                if (tag == 0x4110) {
                    if ((vertices += n) > maxVertices || last - at < 12 * n)
                        return false;
                    for (int i = 0; i < n; ++i, at += 12) {
                        Vec p(real(at), real(at + 4), real(at + 8));
                        if (!(p.lengthSquared() < 1e30f))
                            return false;
                        mesh->vertices << p;
                    }
                } else if (tag == 0x4140) {
                    if ((uv += n) > maxVertices || last - at < 8 * n)
                        return false;
                    for (int i = 0; i < n; ++i, at += 8)
                        mesh->uv << UV(real(at), real(at + 4));
                } else {
                    if ((faces += n) > maxVertices || last - at < 8 * n || !mesh->faces.isEmpty())
                        return false;
                    for (int i = 0; i < n; ++i, at += 8)
                        mesh->faces.append({word(at), word(at + 2), word(at + 4), {}});
                    if (!parse(at, last, tag, level + 1, mesh, nullptr))
                        return false;
                }
            } else if (mesh && parent == 0x4120 && tag == 0x4130) {
                QByteArray material;
                if (!name(at, last, material) || last - at < 2)
                    return false;
                int n = word(at);
                at += 2;
                if (last - at < 2 * n)
                    return false;
                for (int i = 0; i < n; ++i, at += 2) {
                    int face = word(at);
                    if (face >= mesh->faces.size())
                        return false;
                    mesh->faces[face].material = material;
                }
            }
            start = last;
        }
        if (level == 0)
            out.size = i64(vertices) * sizeof(Vec) + i64(faces) * sizeof(Face) + i64(uv) * sizeof(UV) +
                       i64(out.surfaces.size()) * 512 + i64(bytes.size());
        return true;
    }
};
} // namespace
extern "C" i32 e_graphics_mesh_file(Object *file, i32 list, Object *textures) {
    auto c = current();
    if (!arrayOf(textures))
        return 0;
    writeArray(textures, {});
    if (!c || !c->outside() || list < 1 || c->recording || c->picker.active ||
        (c->lists.size() >= maxEntries && !c->lists.contains(list)))
        return 0;
    auto path = str(file);
    auto bytes = localFile(path, 32 * 1024 * 1024);
    auto model = std::make_shared<Model>();
    MeshReader reader{bytes, *model};
    if (!reader.parse(0, bytes.size()) || model->meshes.isEmpty() ||
        !engine.roomForList(*c, list, model->size))
        return 0;
    QMap<QString, QImage> images;
    QDir dir = QFileInfo(path).absoluteDir();
    int pixels = 0;
    for (auto &material : model->surfaces) {
        auto name = material.image;
        if (name.isEmpty() || images.contains(name))
            continue;
        auto image = bitmapImage(localFile(dir.filePath(name)));
        if (image.isNull() && name.endsWith(".BMP")) {
            name.chop(4);
            image = bitmapImage(localFile(dir.filePath(name + ".bmp")));
        }
        if (image.isNull())
            continue;
        pixels += image.width() * image.height();
        if (!engine.roomForTexture(pixels))
            return 0;
        images[material.image] = image;
    }
    QVector<int> ids;
    if (!images.isEmpty() &&
        (c->textures.size() + images.size() > maxEntries || !c->allocateTextures(images.size(), ids)))
        return 0;
    QMap<QString, int> mapping;
    int n = 0;
    for (auto it = images.cbegin(); it != images.cend(); ++it) {
        int id = ids.at(n++);
        auto &t = c->textures[id];
        t.target = tex2D;
        t.levels[0] = it.value();
        mapping[it.key()] = id;
    }
    for (auto &material : model->surfaces)
        material.texture = mapping.value(material.image);
    Sequence sequence;
    sequence.storage = model->size;
    sequence.steps.emplace_back([model](Context &context) {
        if (context.outside())
            model->draw(context);
    });
    c->lists[list] = std::move(sequence);
    return writeArray(textures, ids);
}

namespace {
struct Glyph {
    struct Edge {
        QPointF a, b;
        double at(double y) const { return a.x() + (y - a.y()) * (b.x() - a.x()) / (b.y() - a.y()); }
    };
    QList<QPolygonF> outlines;
    QVector<Vec> caps;
    float thickness = 0, advance = 0;
    bool fill = false;
    i64 bytes = 0;

    bool create(QFont font, const QString &text, double quality, double depth, bool solid) {
        int resolution = quality > 0 ? int(qBound(16., 1. / quality, 256.)) : 256;
        font.setPixelSize(resolution);
        QPainterPath path;
        path.addText(0, 0, font, text);
        advance = QFontMetricsF(font).horizontalAdvance(text) / resolution;
        thickness = depth;
        fill = solid;
        outlines = path.toSubpathPolygons();
        QVector<double> ys;
        QVector<Edge> edges;
        for (auto &polygon : outlines) {
            if (polygon.size() < 2)
                continue;
            if (polygon.first() != polygon.last())
                polygon << polygon.first();
            bytes += polygon.size() * sizeof(QPointF);
            for (auto &p : polygon) {
                p = QPointF(p.x() / resolution, -p.y() / resolution);
                ys << p.y();
            }
            for (int i = 1; i < polygon.size(); ++i)
                if (polygon[i - 1].y() != polygon[i].y())
                    edges.append({polygon[i - 1], polygon[i]});
        }
        if (!fill)
            return true;
        if (ys.size() > 8192)
            return false;
        // Form trapezoids between adjacent scan levels. Perimeter winding
        // keeps counters in glyphs such as O and 田 open on both end caps.
        std::sort(ys.begin(), ys.end());
        ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
        QVector<std::pair<double, int>> events;
        for (int i = 1; i < ys.size(); ++i) {
            double a = ys[i - 1], b = ys[i], mid = (a + b) * .5;
            events.clear();
            for (int j = 0; j < edges.size(); ++j) {
                auto &e = edges[j];
                if ((e.a.y() < mid) != (e.b.y() < mid))
                    events.append({e.at(mid), j});
            }
            std::sort(events.begin(), events.end());
            int winding = 0, left = 0;
            for (auto &event : events) {
                auto &edge = edges[event.second];
                if (!winding)
                    left = event.second;
                winding += edge.b.y() > edge.a.y() ? 1 : -1;
                if (winding)
                    continue;
                auto &start = edges[left];
                caps << Vec(start.at(a), a, 0) << Vec(edge.at(a), a, 0) << Vec(edge.at(b), b, 0)
                     << Vec(start.at(b), b, 0);
                if (caps.size() > maxEntries)
                    return false;
            }
        }
        bytes += caps.size() * sizeof(Vec);
        return true;
    }
    void draw(Context &c) const {
        if (!c.outside())
            return;
        Geometry g(c, !fill);
        Vec offset(0, 0, -thickness);
        if (fill && !caps.isEmpty()) {
            c.begin(7);
            c.normal = Vec(0, 0, 1);
            for (auto p : caps)
                c.vertex(p);
            if (thickness > 0) {
                c.normal = Vec(0, 0, -1);
                for (auto it = caps.crbegin(); it != caps.crend(); ++it)
                    c.vertex(*it + offset);
            }
            c.finish();
        }
        for (const auto &poly : outlines) {
            if (poly.size() < 2)
                continue;
            if (!fill) {
                c.begin(3);
                for (auto &p : poly)
                    c.vertex(Vec(p));
                c.finish();
            }
            if (thickness <= 0)
                continue;
            c.begin(7);
            for (int i = 1; i < poly.size(); ++i) {
                Vec a(poly[i - 1]), b(poly[i]);
                c.normal = Vec::normal(offset, b - a);
                c.vertex(a);
                c.vertex(a + offset);
                c.vertex(b + offset);
                c.vertex(b);
            }
            c.finish();
        }
        c.matrix().translate(advance, 0, 0);
    }
};
} // namespace

extern "C" i32 e_graphics_glyphs(i32 device, i32 first, i32 count, i32 list, double quality, double depth,
                                 i32 solid) {
    auto app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
    auto c = current();
    if (!app || app->thread() != QThread::currentThread() || !c || !c->outside() || c->recording ||
        c->device != engine.find(device) || first < 0 || count <= 0 || count > 1024 || list <= 0 ||
        i64(first) + count > 65536 || i64(list) + count > INT_MAX || (first > 255 && count > 1) ||
        !(quality >= 0 && std::isfinite(quality)) || !(depth >= 0 && depth <= maxSide))
        return 0;
    QFont font = c->device->widget ? c->device->widget->font() : QGuiApplication::font();
    QMap<int, Sequence> series;
    i64 storage = 0;
    for (int i = 0; i < count; ++i) {
        int code = first + i;
        QByteArray bytes;
        if (code > 255)
            bytes += char(code >> 8);
        bytes += char(code);
        auto glyph = std::make_shared<Glyph>();
        if (!glyph->create(font, decode(bytes), quality, depth, solid))
            return 0;
        auto &seq = series[list + i];
        seq.storage = glyph->bytes + sizeof(Glyph) + sizeof(Action) + 128;
        storage += seq.storage;
        if (storage > 32 * 1024 * 1024)
            return 0;
        seq.steps.emplace_back([glyph](Context &context) { glyph->draw(context); });
    }
    if (c->lists.size() + series.size() > maxEntries || !engine.roomForList(*c, 0, storage))
        return 0;
    for (auto it = series.begin(); it != series.end(); ++it)
        c->lists[it.key()] = std::move(it.value());
    return 1;
}
