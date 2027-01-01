#include "scene.hpp"
#include "scene_layout.hpp"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>

namespace e::scene {
namespace {
constexpr int maxFaces = 1000000, maxVertices = 1000000, maxHits = 262144;
bool shapedArray(const Array *array, bool managed, bool records) {
    return array && array->managed == managed && bool(array->make) == records && array->dims.size() == 1 &&
           array->dims[0] >= 0 && size_t(array->dims[0]) == array->data.size();
}
bool recordArray(const Array *array, int fields, quint64 managed = 0) {
    if (!shapedArray(array, true, true))
        return false;
    Object *sample = array->make();
    bool valid = bool(Fields(sample, fields, managed));
    release(sample);
    return valid;
}
bool integerOutput(Array *out, const QVector<i32> &data) {
    if (!shapedArray(out, false, false))
        return false;
    i32 count = data.size();
    out->resize(false, 1, &count);
    for (int i = 0; i < count; ++i)
        storeValue(&out->data[size_t(i)], data.at(i));
    return true;
}
bool validAdjacency(const Array *neighbors, int faces, bool optional = true) {
    if (!neighbors)
        return optional;
    if (!shapedArray(neighbors, false, false))
        return false;
    if (neighbors->data.empty())
        return optional;
    if (neighbors->data.size() != size_t(3 * faces))
        return false;
    for (const auto &value : neighbors->data) {
        int index = loadValue<i32>(&value);
        if (index < -1 || index >= faces)
            return false;
    }
    return true;
}

using Element = std::array<quint8, 6>;
constexpr Element endElement{255, 0, 17, 0, 0, 0};
QVector<Element> elements(int fvf) {
    VertexLayout l(fvf);
    QVector<Element> result;
    if (!l.bytes)
        return result;
    auto add = [&](int offset, int type, int usage, int index = 0) {
        if (offset >= 0)
            result.append(Element{0, quint8(offset), quint8(type), 0, quint8(usage), quint8(index)});
    };
    add(0, l.transformed ? 3 : 2, l.transformed ? 9 : 0);
    add(l.normal, 2, 3);
    add(l.point, 0, 4);
    add(l.diffuse, 4, 10);
    add(l.specular, 4, 10, 1);
    for (int j = 0; j < l.count; ++j)
        add(l.offsets[size_t(j)], l.components[size_t(j)] - 1, 5, j);
    return result;
}
bool readElement(Object *object, Element &out) {
    Fields fields(object, 6);
    if (!fields)
        return false;
    for (int i = 0; i < 6; ++i)
        out[size_t(i)] = fields.get<quint8>(i);
    return true;
}
int declarationFormat(const Array *list) {
    if (!recordArray(list, 6) || list->data.empty() || list->data.size() > 14)
        return 0;
    QVector<Element> parts;
    quint32 fvf = 0;
    int count = 0;
    for (size_t i = 0; i < list->data.size(); ++i) {
        Element e{};
        if (!readElement(list->data[i].object, e))
            return 0;
        if (e == endElement && i + 1 == list->data.size())
            break;
        switch (e[4]) {
            case 0:
                fvf |= 2;
                break;
            case 9:
                fvf |= 4;
                break;
            case 3:
                fvf |= 16;
                break;
            case 4:
                fvf |= 32;
                break;
            case 5: {
                constexpr quint32 dimensions[] = {3, 0, 1, 2};
                if (e[5] != count || count >= 8 || e[2] > 3)
                    return 0;
                fvf |= dimensions[e[2]] << (16 + 2 * count);
                ++count;
                break;
            }
            case 10:
                fvf |= e[5] ? 128 : 64;
                break;
            default:
                return 0;
        }
        parts.append(e);
    }
    fvf |= quint32(count) << 8;
    return elements(i32(fvf)) == parts ? i32(fvf) : 0;
}
bool declarationOut(int fvf, Array *output) {
    if (!recordArray(output, 6))
        return false;
    auto decl = elements(fvf);
    if (decl.isEmpty())
        return false;
    decl.append(endElement);
    i32 count = decl.size();
    output->resize(false, 1, &count);
    for (int i = 0; i < count; ++i) {
        Fields f(output->data[size_t(i)].object, 6);
        if (!f)
            return false;
        for (int k = 0; k < 6; ++k)
            f.put<quint8>(k, decl.at(i)[size_t(k)]);
    }
    return true;
}
bool declaration(Value *device, int format, Value *output) {
    if (!device || !device->device || !output || output->kind != 23 || !VertexLayout(format).bytes)
        return false;
    auto r = std::make_shared<Resource>();
    r->type = 9;
    r->owner = device->device;
    r->fvf = format;
    return attach(output, r);
}
int indexSize(const Asset &indices) {
    return indices->format == 102 ? 4 : 2;
}
quint32 indexAt(const Asset &indices, int n) {
    auto *p = indices->buffer.constData() + n * indexSize(indices);
    return indices->format == 102 ? qFromLittleEndian<quint32>(p) : qFromLittleEndian<quint16>(p);
}
void writeIndex(const Asset &indices, int n, int i) {
    auto *p = indices->buffer.data() + n * indexSize(indices);
    if (indices->format == 102)
        qToLittleEndian<quint32>(i, p);
    else
        qToLittleEndian<quint16>(i, p);
}
i32 groupId(const Asset &mesh, int face) {
    return qFromLittleEndian<i32>(mesh->attributes.constData() + face * 4);
}
bool validIndices(const Asset &mesh) {
    if (!mesh || mesh->type != 8 || !mesh->indices || !mesh->vertices ||
        mesh->vertices->buffer.size() != mesh->stride * mesh->vertexCount ||
        mesh->indices->buffer.size() != indexSize(mesh->indices) * mesh->faceCount * 3 ||
        mesh->attributes.size() != mesh->faceCount * 4)
        return false;
    for (int i = 0; i < mesh->faceCount * 3; ++i)
        if (indexAt(mesh->indices, i) >= quint32(mesh->vertexCount))
            return false;
    return true;
}
float readFloat(const char *p) {
    quint32 bits = qFromLittleEndian<quint32>(p);
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}
void writeFloat(char *p, float value) {
    quint32 bits;
    std::memcpy(&bits, &value, 4);
    qToLittleEndian(bits, p);
}
const char *meshVertex(const Asset &mesh, int i) {
    return mesh->vertices->buffer.constData() + mesh->stride * i;
}
QVector3D vectorAt(const Asset &mesh, int i, int offset = 0) {
    auto *p = meshVertex(mesh, i) + offset;
    return {readFloat(p), readFloat(p + 4), readFloat(p + 8)};
}
void writeVector(const Asset &mesh, int i, int offset, const QVector3D &v) {
    auto *p = mesh->vertices->buffer.data() + i * mesh->stride + offset;
    for (int k = 0; k < 3; ++k)
        writeFloat(p + 4 * k, v[k]);
}
bool finiteVector(const QVector3D &v) {
    for (int k = 0; k < 3; ++k)
        if (!std::isfinite(v[k]) || qAbs(v[k]) > 1.e16f)
            return false;
    return true;
}
Asset makeMesh(Value *device, int faces, int count, int flags, int format) {
    VertexLayout layout(format);
    bool wide = flags & 1;
    if (!device || !device->device || faces <= 0 || count <= 0 || faces > maxFaces || count > maxVertices ||
        (!wide && count > 65536) || !layout.bytes || layout.transformed ||
        i64(count) * layout.bytes + i64(faces) * (wide ? 16 : 10) > maxBytes)
        return {};
    Value vertices(19), indices(24);
    auto make = [&](Value &value, int size, int usage, int pool, int type, int fvf) {
        return createBuffer(device, size, usage, type, fvf, pool, &value);
    };
    if (!make(vertices, count * layout.bytes,
              (flags & 64 ? 8 : 0) | (flags & 128 ? 512 : 0) | (flags & 32768 ? 16 : 0),
              flags & 16   ? 2
              : flags & 32 ? 1
                           : 0,
              100, format) ||
        !make(indices, faces * (wide ? 12 : 6),
              (flags & 1024 ? 8 : 0) | (flags & 2048 ? 512 : 0) | (flags & 65536 ? 16 : 0),
              flags & 256   ? 2
              : flags & 512 ? 1
                            : 0,
              wide ? 102 : 101, 0))
        return {};
    auto mesh = std::make_shared<Resource>();
    mesh->owner = device->device;
    mesh->type = 8;
    mesh->stride = layout.bytes;
    mesh->fvf = format;
    mesh->vertexCount = count;
    mesh->faceCount = faces;
    mesh->options = flags;
    mesh->vertices = vertices.resource;
    mesh->indices = indices.resource;
    mesh->attributes.fill(0, faces * 4);
    return mesh;
}
bool cloneMesh(const Asset &source, int flags, int format, Value *device, Value *out) {
    if (!validIndices(source))
        return false;
    auto mesh = makeMesh(device, source->faceCount, source->vertexCount, flags, format);
    if (!mesh)
        return false;
    mesh->attributes = source->attributes;
    for (int i = 0; i < mesh->faceCount * 3; ++i)
        writeIndex(mesh->indices, i, int(indexAt(source->indices, i)));
    if (format == source->fvf) {
        if ((flags & 4096) && source->owner.lock() == device->device)
            mesh->vertices = source->vertices;
        else
            mesh->vertices->buffer = source->vertices->buffer;
    } else {
        auto src = elements(source->fvf), dst = elements(format);
        for (auto &to : dst)
            for (auto &from : src)
                if (from[4] == to[4] && from[5] == to[5]) {
                    int size = to[4] == 10 ? 4 : 4 * (1 + qMin(from[2], to[2]));
                    for (int i = 0; i < mesh->vertexCount; ++i)
                        std::memcpy(mesh->vertices->buffer.data() + i * mesh->stride + to[1],
                                    meshVertex(source, i) + from[1], size_t(size));
                }
    }
    return attach(out, mesh);
}
bool writeData(const Asset &mesh, int which, Object *input) {
    if (!mesh || mesh->type != 8)
        return false;
    auto &buffer = which == 0   ? mesh->attributes
                   : which == 1 ? mesh->vertices->buffer
                                : mesh->indices->buffer;
    auto data = bytes(input);
    if (data.size() > buffer.size())
        return false;
    if (!data.isEmpty())
        std::memcpy(buffer.data(), data.constData(), size_t(data.size()));
    return true;
}
bool readData(const Asset &mesh, int which, int size, Object **output) {
    if (!mesh || mesh->type != 8 || !output || size < 0)
        return false;
    auto &buffer = which == 0   ? mesh->attributes
                   : which == 1 ? mesh->vertices->buffer
                                : mesh->indices->buffer;
    if (size > buffer.size())
        return false;
    return outputBytes(output, size ? buffer.left(size) : buffer);
}
using Triangle = std::array<int, 3>;
Triangle triangleAt(const Asset &mesh, int face) {
    Triangle t{};
    for (int i = 0; i < 3; ++i)
        t[size_t(i)] = int(indexAt(mesh->indices, face * 3 + i));
    return t;
}
QVector<i32> adjacency(const Asset &mesh) {
    QVector<i32> result(mesh->faceCount * 3, -1);
    QHash<quint64, int> edges;
    auto key = [](int a, int b) {
        return quint64(quint32(a)) << 32 | quint32(b);
    };
    for (int f = 0; f < mesh->faceCount; ++f) {
        auto t = triangleAt(mesh, f);
        for (int j = 0; j < 3; ++j) {
            int a = t[size_t(j)], b = t[size_t((j + 1) % 3)], current = f * 3 + j;
            if (a == b)
                continue;
            auto found = edges.find(key(b, a));
            if (found == edges.end()) {
                edges.insert(key(a, b), current);
                continue;
            }
            if (*found / 3 == f)
                continue;
            result[*found] = f;
            result[current] = *found / 3;
            edges.erase(found);
        }
    }
    return result;
}
struct Sets {
    QVector<int> parent;
    explicit Sets(int count) : parent(count) { std::iota(parent.begin(), parent.end(), 0); }
    int root(int n) {
        while (parent[n] != n) {
            parent[n] = parent[parent[n]];
            n = parent[n];
        }
        return n;
    }
    void join(int a, int b) {
        a = root(a);
        b = root(b);
        if (a != b)
            parent[qMax(a, b)] = qMin(a, b);
    }
};
bool cleanMesh(Value *source, Array *neighbors, Value *out, Array *result) {
    auto mesh = asset(source);
    if (!validIndices(mesh) || !validAdjacency(neighbors, mesh->faceCount, false) ||
        !shapedArray(result, false, false))
        return false;
    // Each connected fan of incident faces must have its own vertex. Joining
    // corners across the declared edges splits bow ties without welding seams.
    Sets corners(mesh->faceCount * 3);
    for (int i = 0; i < mesh->faceCount * 3; ++i) {
        int face = loadValue<i32>(&neighbors->data[size_t(i)]);
        if (face < 0 || face == i / 3)
            continue;
        auto t = triangleAt(mesh, face);
        for (int j : {i, (i / 3) * 3 + (i + 1) % 3}) {
            int id = int(indexAt(mesh->indices, j));
            for (int k = 0; k < 3; ++k)
                if (t[size_t(k)] == id)
                    corners.join(j, face * 3 + k);
        }
    }
    QVector<int> original;
    QVector<i32> mapping(corners.parent.size(), -1);
    for (int i = 0; i < mapping.size(); ++i) {
        int root = corners.root(i);
        if (mapping.at(root) < 0) {
            if (original.size() >= maxVertices)
                return false;
            mapping[root] = original.size();
            original.append(int(indexAt(mesh->indices, i)));
        }
        mapping[i] = mapping.at(root);
    }
    auto clean = makeMesh(source, mesh->faceCount, original.size(), mesh->options, mesh->fvf);
    if (!clean)
        return false;
    for (int i = 0; i < original.size(); ++i)
        std::memcpy(clean->vertices->buffer.data() + i * clean->stride, meshVertex(mesh, original.at(i)),
                    size_t(clean->stride));
    for (int i = 0; i < mapping.size(); ++i)
        writeIndex(clean->indices, i, mapping.at(i));
    clean->attributes = mesh->attributes;
    return integerOutput(result, adjacency(clean)) && attach(out, clean);
}
bool computeVectors(const Asset &mesh, Array *neighbors, int src = -1, int tangent = -1, int binormal = -1,
                    int wrap = 0) {
    if (!validIndices(mesh) || !validAdjacency(neighbors, mesh->faceCount))
        return false;
    VertexLayout layout(mesh->fvf);
    auto valid = [&](int n, int dimensions) {
        return n >= 0 && n < layout.count && layout.components[size_t(n)] >= dimensions;
    };
    if (src < 0) {
        if (layout.normal < 0)
            return false;
    } else if (!valid(src, 2) || (tangent != -1 && !valid(tangent, 3)) ||
               (binormal != -1 && !valid(binormal, 3)) || tangent == binormal || wrap < 0 || wrap > 1)
        return false;
    Sets shared(mesh->vertexCount);
    if (neighbors && !neighbors->data.empty())
        for (int i = 0; i < 3 * mesh->faceCount; ++i) {
            int neighbor = loadValue<i32>(&neighbors->data[size_t(i)]);
            if (neighbor < 0)
                continue;
            for (auto a : triangleAt(mesh, i / 3))
                for (auto b : triangleAt(mesh, neighbor))
                    if (a != b && vectorAt(mesh, a) == vectorAt(mesh, b))
                        shared.join(a, b);
        }
    QVector<QVector3D> u(mesh->vertexCount), v(src >= 0 ? mesh->vertexCount : 0);
    for (int i = 0; i < mesh->faceCount; ++i) {
        auto t = triangleAt(mesh, i);
        QVector3D p[3];
        for (int j = 0; j < 3; ++j) {
            p[j] = vectorAt(mesh, t[size_t(j)]);
            if (!finiteVector(p[j]))
                return false;
        }
        auto a = p[1] - p[0], b = p[2] - p[0];
        if (src < 0) {
            auto n = QVector3D::crossProduct(a, b).normalized();
            for (int x : t)
                u[shared.root(x)] += n;
        } else {
            auto uv = [&](int k) {
                auto *p = meshVertex(mesh, t[size_t(k)]) + layout.offsets[size_t(src)];
                return QVector2D(readFloat(p), readFloat(p + 4));
            };
            auto first = uv(0), r = uv(1) - first, s = uv(2) - first;
            for (int j = 0; j < 2; ++j) {
                if (!std::isfinite(r[j]) || !std::isfinite(s[j]))
                    return false;
                if (wrap) {
                    if (std::abs(r[j]) < 1)
                        r[j] -= std::round(r[j]);
                    if (std::abs(s[j]) < 1)
                        s[j] -= std::round(s[j]);
                }
            }
            auto det = r.x() * s.y() - s.x() * r.y();
            if (!std::isfinite(det) || qAbs(det) < 1.e-12f)
                continue;
            auto x = (s.y() * a - r.y() * b) / det, y = (r.x() * b - s.x() * a) / det;
            if (!finiteVector(x) || !finiteVector(y))
                return false;
            for (int k : t) {
                u[shared.root(k)] += x;
                v[shared.root(k)] += y;
            }
        }
    }
    for (int i = 0; i < mesh->vertexCount; ++i) {
        int index = shared.root(i);
        if (src < 0)
            writeVector(mesh, i, layout.normal, u[index].normalized());
        else {
            if (tangent >= 0)
                writeVector(mesh, i, layout.offsets[size_t(tangent)], u[index].normalized());
            if (binormal >= 0)
                writeVector(mesh, i, layout.offsets[size_t(binormal)], v[index].normalized());
        }
    }
    return true;
}
struct Hit {
    int face = -1;
    float u = 0, v = 0, distance = 0;
};
bool intersect(const Asset &mesh, QVector3D origin, QVector3D direction, i32 *face, float *u, float *v,
               float *distance, Array *all) {
    if (!validIndices(mesh) || !face || !finiteVector(origin) || !finiteVector(direction) ||
        direction.isNull() || (all && !recordArray(all, 4)))
        return false;
    direction.normalize();
    Hit nearest;
    QVector<Hit> hits;
    for (int i = 0; i < mesh->faceCount; ++i) {
        auto t = triangleAt(mesh, i);
        auto p = vectorAt(mesh, t[0]), q = vectorAt(mesh, t[1]), r = vectorAt(mesh, t[2]);
        if (!finiteVector(p) || !finiteVector(q) || !finiteVector(r))
            return false;
        auto a = q - p, b = r - p, c = QVector3D::crossProduct(direction, b);
        auto det = QVector3D::dotProduct(a, c);
        if (qAbs(det) < 1.e-9f)
            continue;
        auto delta = origin - p;
        float x = QVector3D::dotProduct(delta, c) / det;
        if (!(x >= 0 && x <= 1))
            continue;
        auto d = QVector3D::crossProduct(delta, a);
        float y = QVector3D::dotProduct(direction, d) / det;
        if (!(y >= 0 && x + y <= 1))
            continue;
        float z = QVector3D::dotProduct(b, d) / det;
        if (!(z >= 0) || !std::isfinite(z))
            continue;
        Hit hit{i, x, y, z};
        if (nearest.face < 0 || z < nearest.distance)
            nearest = hit;
        if (all) {
            if (hits.size() >= maxHits)
                return false;
            hits.append(hit);
        }
    }
    if (all) {
        std::stable_sort(hits.begin(), hits.end(),
                         [](const Hit &a, const Hit &b) { return a.distance < b.distance; });
        i32 count = hits.size();
        all->resize(false, 1, &count);
        for (int i = 0; i < count; ++i) {
            Fields f(all->data[size_t(i)].object, 4);
            if (!f)
                return false;
            auto &hit = hits.at(i);
            f.put(0, hit.face);
            f.put(1, hit.u);
            f.put(2, hit.v);
            f.put(3, hit.distance);
        }
    }
    *face = nearest.face;
    if (u)
        *u = nearest.u;
    if (v)
        *v = nearest.v;
    if (distance)
        *distance = nearest.distance;
    return nearest.face >= 0;
}
bool drawGroup(const Asset &mesh, int group) {
    if (!validIndices(mesh))
        return false;
    auto device = mesh->owner.lock();
    if (!device || !device->scene)
        return false;
    auto selected = std::make_shared<Resource>();
    selected->format = mesh->indices->format;
    int width = 3 * indexSize(mesh->indices);
    for (int i = 0; i < mesh->faceCount; ++i)
        if (groupId(mesh, i) == group)
            selected->buffer.append(mesh->indices->buffer.constData() + i * width, width);
    if (selected->buffer.isEmpty())
        return false;
    auto &s = device->state;
    State saved = s;
    s.vertices = mesh->vertices;
    s.indices = selected;
    s.offset = 0;
    s.stride = mesh->stride;
    s.fvf = mesh->fvf;
    bool ok = render(*device, 4, 0, 0, selected->buffer.size() / width, 0, mesh->vertexCount, true);
    s = std::move(saved);
    return ok;
}
bool strips(Value *source, int group, int flags, Value *out, i32 *count, Array *lengths = nullptr,
            i32 *total = nullptr) {
    auto mesh = asset(source);
    if (!validIndices(mesh) || !count || !out ||
        (lengths && (!total || !shapedArray(lengths, false, false))))
        return false;
    QVector<i32> result, runs;
    int start = 0;
    for (int i = 0; i < mesh->faceCount; ++i)
        if (groupId(mesh, i) == group) {
            auto t = triangleAt(mesh, i);
            if (!result.isEmpty()) {
                int n = result.size();
                bool odd = (n - start) % 2;
                int a = result.at(n - 2 + odd), b = result.at(n - 1 - odd), extra = -1;
                for (int j = 0; j < 3; ++j)
                    if (a == t[size_t(j)] && b == t[size_t((j + 1) % 3)])
                        extra = t[size_t((j + 2) % 3)];
                if (extra >= 0) {
                    result.append(extra);
                    continue;
                }
                if (lengths) {
                    runs.append(n - start - 2);
                    start = n;
                } else {
                    // Duplicate endpoints to bridge independent strips without
                    // introducing a visible triangle or changing winding.
                    int last = result.last();
                    result.append(last);
                    result.append(t[0]);
                    if (n % 2)
                        result.append(t[0]);
                }
            }
            for (int x : t)
                result.append(x);
        }
    if (result.isEmpty())
        return false;
    bool wide = (flags & 1) || mesh->vertexCount > 65536;
    Value buffer(24);
    if (!createBuffer(source, result.size() * (wide ? 4 : 2),
                      (flags & 1024 ? 8 : 0) | (flags & 2048 ? 512 : 0), wide ? 102 : 101, 0,
                      flags & 256   ? 2
                      : flags & 512 ? 1
                                    : 0,
                      &buffer))
        return false;
    for (int i = 0; i < result.size(); ++i)
        writeIndex(buffer.resource, i, result.at(i));
    if (lengths) {
        runs.append(result.size() - start - 2);
        if (!integerOutput(lengths, runs))
            return false;
        *total = runs.size();
    }
    *count = result.size();
    return attach(out, buffer.resource);
}
#include "scene_model_io.hpp"
} // namespace
} // namespace e::scene

using namespace e::scene;
extern "C" {
i32 e_scene_new_decl(Value *device, Object *record, Value *out) {
    Element first{};
    if (!readElement(record, first))
        return false;
    if (first == Element{0, 0, 2, 0, 0, 0})
        return declaration(device, 2, out);
    if (first == Element{0, 0, 3, 0, 9, 0})
        return declaration(device, 4, out);
    return false;
}
i32 e_scene_set_decl(Value *device, Value *object) {
    auto r = asset(object);
    if (!r || !device->device || r->type != 9 || device->device != r->owner.lock())
        return false;
    device->device->state.fvf = r->fvf;
    return true;
}
i32 e_scene_get_decl(Value *device, Value *out) {
    return device->device && declaration(device, device->device->state.fvf, out);
}
i32 e_scene_decl_parts(Value *object, Array *parts) {
    return object->resource && declarationOut(object->resource->fvf, parts);
}
i32 e_scene_clean(Value *source, Array *neighbors, Value *out, Array *result) {
    return cleanMesh(source, neighbors, out, result);
}
i32 e_scene_normals(Value *model, Array *neighbors) {
    return computeVectors(asset(model), neighbors);
}
i32 e_scene_tangent(Value *model, i32 level, i32 tangent, i32 binormal, i32 wrap, Array *neighbors) {
    return level >= 0 && computeVectors(asset(model), neighbors, level, tangent, binormal, wrap);
}
i32 e_scene_single_strip(Value *v, i32 group, i32 flags, Value *out, i32 *count) {
    return strips(v, group, flags, out, count);
}
i32 e_scene_strips(Value *v, i32 group, i32 flags, Value *out, i32 *count, Array *lengths, i32 *total) {
    return lengths && strips(v, group, flags, out, count, lengths, total);
}
i32 e_scene_mesh_decl(i32 faces, i32 count, i32 flags, Array *parts, Value *device, Value *out) {
    return attach(out, makeMesh(device, faces, count, flags, declarationFormat(parts)));
}
i32 e_scene_mesh(i32 faces, i32 count, i32 flags, i32 format, Value *device, Value *out) {
    return attach(out, makeMesh(device, faces, count, flags, format));
}
i32 e_scene_hit(Value *model, Value *point, Value *direction, i32 *face, float *u, float *v, float *dist,
                Array *hits) {
    return point && direction &&
           intersect(asset(model), point->vector(), direction->vector(), face, u, v, dist, hits);
}
i32 e_scene_clone_decl(Value *model, i32 flags, Array *parts, Value *device, Value *out) {
    return cloneMesh(asset(model), flags, declarationFormat(parts), device, out);
}
i32 e_scene_clone(Value *model, i32 flags, i32 format, Value *device, Value *out) {
    return cloneMesh(asset(model), flags, format, device, out);
}
i32 e_scene_subset(Value *model, i32 group) {
    return drawGroup(asset(model), group);
}
i32 e_scene_mesh_fvf(Value *v) {
    return v->resource ? v->resource->fvf : 0;
}
i32 e_scene_mesh_indices(Value *v, Value *out) {
    return v->resource && attach(out, v->resource->indices);
}
i32 e_scene_mesh_stride(Value *v) {
    return v->resource ? v->resource->stride : 0;
}
i32 e_scene_mesh_faces(Value *v) {
    return v->resource ? v->resource->faceCount : 0;
}
i32 e_scene_mesh_count(Value *v) {
    return v->resource ? v->resource->vertexCount : 0;
}
i32 e_scene_mesh_flags(Value *v) {
    return v->resource ? v->resource->options : 0;
}
i32 e_scene_mesh_vertices(Value *v, Value *out) {
    return v->resource && attach(out, v->resource->vertices);
}
i32 e_scene_write_attributes(Value *v, Object *data) {
    return writeData(asset(v), 0, data);
}
i32 e_scene_read_attributes(Value *v, i32 n, Object **out) {
    return readData(asset(v), 0, n, out);
}
i32 e_scene_write_vertices(Value *v, Object *data) {
    return writeData(asset(v), 1, data);
}
i32 e_scene_read_vertices(Value *v, i32 n, Object **out) {
    return readData(asset(v), 1, n, out);
}
i32 e_scene_write_indices(Value *v, Object *data) {
    return writeData(asset(v), 2, data);
}
i32 e_scene_read_indices(Value *v, i32 n, Object **out) {
    return readData(asset(v), 2, n, out);
}
i32 e_scene_load_mesh(Object *path, i32 flags, Value *device, Array *neighbors, Array *materials,
                      Array *names, Value *out) {
    return loadMesh(path, flags, device, neighbors, materials, names, out);
}
i32 e_scene_save_mesh(Object *path, Value *v, Array *neighbors, Array *materials, i32 count, i32 format,
                      Array *names) {
    return saveMesh(path, v, neighbors, materials, count, format, names);
}
} // extern "C"
