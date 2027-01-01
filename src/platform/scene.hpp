#pragma once
#include "../rt_record.hpp"
#include "../libs/variant.hpp"
#include <QtGui>
#include <QtWidgets>
#include <array>
#include <memory>

namespace e::scene {
using namespace e::rt;

// The public API follows D3D's row-vector convention. Qt's matrix storage is
// column-major, so copying the contiguous values yields the transpose used
// with a Qt column vector. No graphics-driver objects enter the program ABI.
struct Device;
struct Resource;
struct Program;
struct Value final : NativeObject {
    int kind;
    std::array<float, 16> numbers{};
    std::shared_ptr<Device> device;
    std::shared_ptr<Resource> resource;
    explicit Value(int kind) : kind(kind) {}
    Value *clone() const override { return new Value(*this); }
    QVariant property(const QString &name) const override;
    bool setProperty(const QString &name, const QVariant &value) override;
    QMatrix4x4 matrix() const {
        QMatrix4x4 m;
        std::copy(numbers.begin(), numbers.end(), m.data());
        return m;
    }
    void setMatrix(const QMatrix4x4 &m) { std::copy_n(m.constData(), 16, numbers.begin()); }
    QVector3D vector() const { return {numbers[0], numbers[1], numbers[2]}; }
    void setVector(const QVector3D &v) {
        numbers[0] = v.x();
        numbers[1] = v.y();
        numbers[2] = v.z();
    }
};

constexpr int maxBytes = 128 * 1024 * 1024, maxSide = 8192, maxPixels = 16 * 1024 * 1024;
inline bool validSize(int width, int height) {
    return width > 0 && height > 0 && width <= maxSide && height <= maxSide &&
           i64(width) * height <= maxPixels;
}

// Only explicitly shaped plain records may cross the platform boundary.
// Numeric fields have no object ownership. Every managed subobject is
// independently type-checked before use, including nested colour records.
class Fields {
    Record *record = nullptr;

public:
    Fields(Object *object, int count, quint64 managed = 0) {
        auto r = dynamic_cast<Record *>(object);
        if (!r || r->destroy || r->methods || r->fields.size() != size_t(count) ||
            r->kinds.size() != size_t(count))
            return;
        for (int i = 0; i < count; ++i)
            if (r->kinds[size_t(i)] != int((managed >> i) & 1))
                return;
        record = r;
    }
    explicit operator bool() const { return record != nullptr; }
    template <class T = i32> T get(int index) const { return loadValue<T>(&record->fields[size_t(index)]); }
    template <class T = i32> void put(int index, T v) const {
        storeValue(&record->fields[size_t(index)], v);
    }
    Object *nested(int index) const { return record->fields[size_t(index)].object; }
    bool putBytes(int index, const QByteArray &data) const {
        if (!record || !record->kinds[size_t(index)])
            return false;
        auto *slot = &record->fields[size_t(index)].object;
        if (*slot && !dynamic_cast<Text *>(*slot))
            return false;
        return writeValue(slot, ir::Binary, data);
    }
    Value *vector(int index) const {
        auto *v = dynamic_cast<Value *>(nested(index));
        return v && v->kind == 2 ? v : nullptr;
    }
};
struct Surface {
    QImage pixels;
    QVector<float> depth;
    QByteArray stencil;
    int format = 21, usage = 0, pool = 0;
    bool locked = false;
};
using Image = std::shared_ptr<Surface>;
using Asset = std::shared_ptr<Resource>;
struct Material {
    QVector4D diffuse{1, 1, 1, 1}, specular, ambient, emissive;
    float power = 0;
};
inline bool sceneColor(Object *record, QVector4D &value, bool output) {
    Fields fields(record, 4);
    if (!fields)
        return false;
    for (int i = 0; i < 4; ++i) {
        if (output)
            fields.put<float>(i, value[i]);
        else
            value[i] = fields.get<float>(i);
    }
    return true;
}
inline bool sceneMaterial(Object *record, Material &m, bool output) {
    Fields fields(record, 5, 15);
    if (!fields || !sceneColor(fields.nested(0), m.diffuse, output) ||
        !sceneColor(fields.nested(1), m.specular, output) ||
        !sceneColor(fields.nested(2), m.ambient, output) ||
        !sceneColor(fields.nested(3), m.emissive, output))
        return false;
    if (output)
        fields.put(4, m.power);
    else
        m.power = fields.get<float>(4);
    return true;
}
struct Light {
    int type = 0;
    QVector4D diffuse, specular, ambient;
    QVector3D position, direction;
    float range = 0, falloff = 0, constant = 1, linear = 0, quadratic = 0, theta = 0, phi = 0;
};
struct Parameters {
    int width = 0, height = 0, format = 22, buffers = 1, multi = 0, quality = 0, swap = 1, window = 0;
    bool windowed = true, autoDepth = false;
    int depthFormat = 80, flags = 0, hz = 0, interval = 0;
};
struct State {
    QHash<int, QMatrix4x4> matrices;
    QHash<int, int> render, sampler, stages;
    QHash<int, Light> lights;
    QSet<int> enabled;
    Material material;
    QHash<int, QRgb> palette;
    int patchSegments = 0, paletteIndex = 0, vertexMode = 0, fvf = 0, stride = 0, offset = 0;
    Asset vertices, indices;
    QHash<int, Asset> textures;
    Asset vertexProgram, pixelProgram;
    QVector<QVector4D> vertexUniforms, pixelUniforms;
};
struct Resource {
    std::weak_ptr<Device> owner;
    int type = 0, usage = 0, pool = 0, format = 0, priority = 0, lod = 0, filter = 2, fvf = 0;
    QHash<QByteArray, QByteArray> metadata;
    QByteArray buffer, attributes;
    QVector<QVector<Image>> levels;
    QVector<QRect> dirty;
    std::weak_ptr<Resource> parent;
    std::shared_ptr<State> state;
    std::shared_ptr<const Program> program;
    Parameters parameters;
    Image page, front;
    Asset vertices, indices;
    int stride = 0, vertexCount = 0, faceCount = 0, options = 0;
    Image image(int level = 0, int slice = 0) const {
        if (level < 0 || level >= levels.size() || slice < 0 || slice >= levels.at(level).size())
            return {};
        return levels.at(level).at(slice);
    }
};
struct Device {
    Parameters parameters;
    Image front, back, target, depth;
    State state;
    std::shared_ptr<State> recording;
    std::unique_ptr<QCursor> cursor;
    QPoint cursorPosition;
    bool cursorShown = true, moveCursor = false;
    bool scene = false;
    QPointer<QWidget> display;
    ~Device();
};

inline bool outputBytes(Object **target, const QByteArray &data) {
    return target && writeValue(target, ir::Binary, data);
}
inline Asset asset(const Value *v) {
    return v ? v->resource : Asset{};
}
inline Image page(const Value *v) {
    auto r = asset(v);
    return r ? r->page : Image{};
}
inline bool attach(Value *out, const Asset &resource) {
    if (!out || !resource)
        return false;
    out->resource = resource;
    out->device = resource->owner.lock();
    return true;
}
inline bool attachPage(Value *out, const std::shared_ptr<Device> &owner, const Image &surface) {
    if (!out || !owner || !surface)
        return false;
    auto view = std::make_shared<Resource>();
    view->owner = owner;
    view->type = 1;
    view->format = surface->format;
    view->usage = surface->usage;
    view->pool = surface->pool;
    view->page = surface;
    return attach(out, view);
}
int pixelSize(int format);
bool transferPixels(const Image &surface, const QRect &area, uchar *data, bool write);
void generateMips(const Asset &asset);
Image makeSurface(int width, int height, int format, int usage, int pool);
bool rectangle(Object *record, const QSize &size, QRect &out);
bool imageInfo(Object *out, const Image &image, int type = 1);
bool createTexture(Value *device, int width, int height, int depth, int levels, int usage, int format,
                   int pool, Value *out);
bool createBuffer(Value *device, int length, int usage, int format, int fvf, int pool, Value *out);
int vertexSize(int fvf);
bool render(Device &device, int type, int base, int first, int count, int minimum = 0, int vertices = 0,
            bool indexed = false);
} // namespace e::scene
