// Fixed-function, left-handed software rasterizer for scene_render.cpp.
// Clip in homogeneous coordinates before perspective division, then
// interpolate colour and texture attributes using reciprocal w.
namespace e::scene {
namespace {
using Layout = VertexLayout;
inline float number(quint32 bits) {
    float f;
    std::memcpy(&f, &bits, sizeof(float));
    return f;
}
float scalar(const char *p) {
    return number(qFromLittleEndian<quint32>(p));
}
QVector3D vertex3(const char *p) {
    return {scalar(p), scalar(p + 4), scalar(p + 8)};
}
QVector4D rgba(QRgb x) {
    return QVector4D(qRed(x), qGreen(x), qBlue(x), qAlpha(x)) / 255.f;
}
float unit(float x) {
    return std::isfinite(x) ? qBound(0.f, x, 1.f) : 0.f;
}
QVector4D saturate(QVector4D c) {
    return {unit(c.x()), unit(c.y()), unit(c.z()), unit(c.w())};
}
int channel(float x) {
    return int(unit(x) * 255.f + 0.5f);
}
QRgb packColor(QVector4D c) {
    return qRgba(channel(c.x()), channel(c.y()), channel(c.z()), channel(c.w()));
}
QVector4D constant(float f) {
    return {f, f, f, f};
}
bool compare(float a, float b, int function) {
    switch (function) {
        case 1:
            return false;
        case 2:
            return a < b;
        case 3:
            return a == b;
        case 4:
            return a <= b;
        case 5:
            return a > b;
        case 6:
            return a != b;
        case 7:
            return a >= b;
        case 8:
            return true;
        default:
            return false;
    }
}
QVector4D factor(int type, QVector4D src, QVector4D dst) {
    switch (type) {
        case 1:
            return {};
        case 3:
            return src;
        case 4:
            return constant(1) - src;
        case 5:
            return constant(src.w());
        case 6:
            return constant(1 - src.w());
        case 7:
            return constant(dst.w());
        case 8:
            return constant(1 - dst.w());
        case 9:
            return dst;
        case 10:
            return constant(1) - dst;
        case 11: {
            auto v = constant(qMin(src.w(), 1 - dst.w()));
            v.setW(1);
            return v;
        }
        default:
            return constant(1);
    }
}
struct Vertex {
    QVector4D p, color;
    QVector3D uvw;
    float fog = 0;
};
Vertex interpolate(const Vertex &a, const Vertex &b, float t) {
    return {a.p * (1 - t) + b.p * t, a.color * (1 - t) + b.color * t, a.uvw * (1 - t) + b.uvw * t,
            a.fog * (1 - t) + b.fog * t};
}
float distance(const Vertex &v, int side) {
    const auto &p = v.p;
    switch (side) {
        case 0:
            return p.w() + p.x();
        case 1:
            return p.w() - p.x();
        case 2:
            return p.w() + p.y();
        case 3:
            return p.w() - p.y();
        case 4:
            return p.z();
        default:
            return p.w() - p.z();
    }
}
bool finiteVertex(const Vertex &v) {
    for (int i = 0; i < 4; ++i)
        if (!std::isfinite(v.p[i]) || std::abs(v.p[i]) > 1.e24f || !std::isfinite(v.color[i]))
            return false;
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(v.uvw[i]))
            return false;
    return std::isfinite(v.fog);
}
struct Raster {
    const State &s;
    Surface &surface;
    Surface *depth;
    QMatrix4x4 world, view, project;
    int w, h;
    qint64 work = 128 * 1024 * 1024;
    Asset texture;
    int level;
    explicit Raster(Device &d)
        : s(d.state), surface(*d.target), depth(d.depth.get()), world(s.matrices.value(256)),
          view(s.matrices.value(2)), project(s.matrices.value(3)), w(surface.pixels.width()),
          h(surface.pixels.height()), texture(s.textures.value(0)), level(texture ? texture->lod : 0) {}
    QVector4D lighting(const QVector3D &pos, QVector3D normal, QVector4D color) const {
        if (!s.render.value(137))
            return color;
        const auto &mat = s.material;
        auto diffuse = s.render.value(141) && s.render.value(145, 1) == 1 ? color : mat.diffuse;
        auto output = mat.emissive + mat.ambient * rgba(QRgb(s.render.value(139)));
        normal = world.mapVector(normal).normalized();
        for (int i : s.enabled) {
            const auto &l = s.lights.value(i);
            auto ray = -l.direction.normalized();
            float atten = 1;
            if (l.type != 3) {
                auto toLight = l.position - pos;
                float range = toLight.length();
                if (range <= 0 || (l.range > 0 && range > l.range))
                    continue;
                ray = toLight / range;
                float denominator = l.constant + range * (l.linear + range * l.quadratic);
                if (denominator > 0)
                    atten = 1 / denominator;
                if (l.type == 2) {
                    float dot = QVector3D::dotProduct(-ray, l.direction.normalized());
                    float outer = std::cos(l.phi / 2), inner = std::cos(l.theta / 2);
                    if (dot < outer)
                        continue;
                    if (inner > outer)
                        atten *= std::pow(unit((dot - outer) / (inner - outer)), qMax(l.falloff, 0.f));
                }
            }
            float n = qMax(0.f, QVector3D::dotProduct(normal, ray));
            output += atten * (n * diffuse * l.diffuse + mat.ambient * l.ambient);
            if (n > 0 && s.render.value(29) && mat.power > 0) {
                auto towardEye = view.inverted().map(QVector3D()) - pos;
                auto halfway = (towardEye.normalized() + ray).normalized();
                output += atten * std::pow(unit(QVector3D::dotProduct(halfway, normal)), mat.power) *
                          mat.specular * l.specular;
            }
        }
        output.setW(diffuse.w());
        return saturate(output);
    }
    Vertex vertex(const char *bytes, const Layout &layout) const {
        Vertex result;
        auto pos = vertex3(bytes);
        result.color =
            layout.diffuse < 0 ? constant(1) : rgba(qFromLittleEndian<quint32>(bytes + layout.diffuse));
        if (s.vertexProgram) {
            Program::Data inputs;
            inputs.position = QVector4D(pos, 1);
            inputs.color = result.color;
            inputs.uv.setW(1);
            int k = 0;
            inputs.ordered[size_t(k++)] = inputs.position;
            if (layout.normal >= 0) {
                inputs.normal = QVector4D(vertex3(bytes + layout.normal), 0);
                inputs.ordered[size_t(k++)] = inputs.normal;
            }
            if (layout.point >= 0) {
                inputs.size = QVector4D(scalar(bytes + layout.point), 0, 0, 1);
                inputs.ordered[size_t(k++)] = inputs.size;
            }
            if (layout.diffuse >= 0)
                inputs.ordered[size_t(k++)] = inputs.color;
            if (layout.specular >= 0) {
                inputs.specular = rgba(qFromLittleEndian<quint32>(bytes + layout.specular));
                inputs.ordered[size_t(k++)] = inputs.specular;
            }
            for (int i = 0; i < layout.count; ++i) {
                QVector4D coord(0, 0, 0, 1);
                for (int j = 0; j < layout.components[size_t(i)]; ++j)
                    coord[j] = scalar(bytes + layout.offsets[size_t(i)] + 4 * j);
                if (!i)
                    inputs.uv = coord;
                inputs.ordered[size_t(k++)] = coord;
            }
            if (!s.vertexProgram->program->evaluate(s.vertexUniforms, inputs,
                                                    [](const QVector3D &) { return QVector4D(); })) {
                result.fog = std::numeric_limits<float>::quiet_NaN();
                return result;
            }
            result.p = inputs.position;
            result.color = inputs.color;
            result.fog = inputs.position.z();
            result.uvw = inputs.uv.toVector3D();
            return result;
        }
        if (layout.transformed) {
            float rhw = scalar(bytes + 12);
            if (!(rhw > 0) || !std::isfinite(rhw)) {
                result.fog = std::numeric_limits<float>::quiet_NaN();
                return result;
            }
            result.p = QVector4D(2 * pos.x() / w - 1, 1 - 2 * pos.y() / h, pos.z(), 1) / rhw;
            result.fog = pos.z();
        } else {
            auto translated = world * QVector4D(pos, 1);
            auto camera = view * translated;
            result.p = project * camera;
            result.fog = camera.z();
            if (layout.normal >= 0)
                result.color =
                    lighting(translated.toVector3D(), vertex3(bytes + layout.normal), result.color);
        }
        if (layout.specular >= 0 && s.render.value(29)) {
            auto specular = rgba(qFromLittleEndian<quint32>(bytes + layout.specular));
            specular.setW(0);
            result.color += specular;
        }
        if (layout.tex >= 0)
            for (int j = 0; j < qMin(3, layout.dimensions); ++j)
                result.uvw[j] = scalar(bytes + layout.tex + 4 * j);
        if (s.stages.value(24))
            result.uvw = (s.matrices.value(16) * QVector4D(result.uvw, 1)).toVector3D();
        return result;
    }
    bool screen(Vertex &v) const {
        if (!(v.p.w() > 1.e-16f))
            return false;
        float inverse = 1 / v.p.w();
        v.p = {unit(v.p.x() * inverse * 0.5f + 0.5f) * w, unit(0.5f - v.p.y() * inverse * 0.5f) * h,
               unit(v.p.z() * inverse), inverse};
        return true;
    }
    static float address(float value, int mode, bool &outside) {
        if (!std::isfinite(value)) {
            outside = true;
            return 0;
        }
        switch (mode) {
            case 1:
                return value - std::floor(value);
            case 2: {
                float t = std::fmod(std::abs(value), 2.f);
                return t > 1 ? 2 - t : t;
            }
            case 4:
                if (value < 0 || value > 1)
                    outside = true;
                break;
            case 5:
                value = std::abs(value);
                break;
        }
        return unit(value);
    }
    QVector4D sample(QVector3D uvw) const {
        bool outside = false;
        int face = 0;
        if (texture->type == 5) {
            const float x = uvw.x(), y = uvw.y(), z = uvw.z(), ax = std::abs(x), ay = std::abs(y),
                        az = std::abs(z);
            float major = qMax(ax, qMax(ay, az));
            if (!(major > 0))
                return {};
            if (ax == major) {
                face = x < 0 ? 1 : 0;
                uvw = {x < 0 ? z : -z, -y, 0};
            } else if (ay == major) {
                face = y < 0 ? 3 : 2;
                uvw = {x, y < 0 ? -z : z, 0};
            } else {
                face = z < 0 ? 5 : 4;
                uvw = {z < 0 ? -x : x, -y, 0};
            }
            uvw = uvw / major * 0.5f + QVector3D(0.5f, 0.5f, 0);
        } else if (texture->type == 4) {
            int total = texture->levels.at(level).size();
            float z = address(uvw.z(), s.sampler.value(3, 1), outside);
            face = qMin(total - 1, int(z * total));
        }
        float u = address(uvw.x(), s.sampler.value(1, 1), outside);
        float v = address(uvw.y(), s.sampler.value(2, 1), outside);
        if (outside)
            return rgba(QRgb(s.sampler.value(4)));
        const auto &image = texture->levels.at(level).at(face)->pixels;
        int width = image.width(), height = image.height();
        auto pixel = [&](int x, int y) {
            if (s.sampler.value(1, 1) == 1)
                x = (x + width) % width;
            if (s.sampler.value(2, 1) == 1)
                y = (y + height) % height;
            return rgba(image.pixel(qBound(0, x, width - 1), qBound(0, y, height - 1)));
        };
        if (s.sampler.value(5, 1) != 2 && s.sampler.value(6, 1) != 2)
            return pixel(qMin(width - 1, int(u * width)), qMin(height - 1, int(v * height)));
        float fx = u * width - 0.5f, fy = v * height - 0.5f;
        int x = int(std::floor(fx)), y = int(std::floor(fy));
        fx -= x;
        fy -= y;
        return (pixel(x, y) * (1 - fx) + pixel(x + 1, y) * fx) * (1 - fy) +
               (pixel(x, y + 1) * (1 - fx) + pixel(x + 1, y + 1) * fx) * fy;
    }
    QVector4D textureColor(QVector4D color, const QVector3D &coords) const {
        const auto tex = sample(coords), factorColor = rgba(QRgb(s.render.value(60, -1)));
        auto arg = [&](int mask) {
            auto c = color;
            switch (mask & 15) {
                case 2:
                    c = tex;
                    break;
                case 3:
                    c = factorColor;
                    break;
                case 6:
                    c = rgba(QRgb(s.stages.value(32)));
                    break;
            }
            if (mask & 16)
                c = constant(1) - c;
            if (mask & 32)
                c = constant(c.w());
            return c;
        };
        auto stage = [&](int key, int op) {
            auto a = arg(s.stages.value(key + 1, 2)), b = arg(s.stages.value(key + 2, 1));
            switch (op) {
                case 1:
                    return color;
                case 2:
                    return a;
                case 3:
                    return b;
                case 5:
                    return a * b * 2;
                case 6:
                    return a * b * 4;
                case 7:
                    return a + b;
                case 8:
                    return a + b - constant(0.5f);
                case 9:
                    return (a + b - constant(0.5f)) * 2;
                case 10:
                    return a - b;
                case 11:
                    return a + b - a * b;
                case 12:
                case 13:
                case 14:
                case 16: {
                    float f = op == 13 ? tex.w() : op == 14 ? factorColor.w() : color.w();
                    return a * f + b * (1 - f);
                }
                case 15:
                    return a + b * (1 - tex.w());
                default:
                    return a * b;
            }
        };
        auto result = stage(1, s.stages.value(1, 4));
        result.setW(stage(4, s.stages.value(4, 2)).w());
        return saturate(result);
    }
    void pixel(int x, int y, const Vertex &v) {
        if (x < 0 || x >= w || y < 0 || y >= h)
            return;
        float z = v.p.z();
        int index = y * w + x;
        if (depth && s.render.value(7) && !compare(z, depth->depth.at(index), s.render.value(23, 4)))
            return;
        auto color = v.color;
        if (s.pixelProgram) {
            Program::Data inputs;
            inputs.color = color;
            inputs.uv = QVector4D(v.uvw, 1);
            if (!s.pixelProgram->program->evaluate(s.pixelUniforms, inputs,
                                                   [&](const QVector3D &coords) { return sample(coords); }))
                return;
            color = saturate(inputs.color);
        } else if (texture)
            color = textureColor(v.color, v.uvw);
        if (s.render.value(15) &&
            !compare(channel(color.w()), s.render.value(24) & 255, s.render.value(25, 8)))
            return;
        if (s.render.value(28)) {
            float start = number(s.render.value(36)), end = number(s.render.value(37, 0x3f800000));
            float density = number(s.render.value(38, 0x3f800000));
            int mode = s.render.value(35, s.render.value(140));
            float k = 1;
            if (mode == 1)
                k = std::exp(-v.fog * density);
            else if (mode == 2)
                k = std::exp(-v.fog * density * v.fog * density);
            else if (mode == 3 && end != start)
                k = (end - v.fog) / (end - start);
            auto fog = rgba(QRgb(s.render.value(34)));
            fog.setW(color.w());
            color = color * unit(k) + fog * (1 - unit(k));
        }
        auto *dest = reinterpret_cast<QRgb *>(surface.pixels.scanLine(y)) + x;
        if (s.render.value(27)) {
            auto back = rgba(*dest);
            color = color * factor(s.render.value(19, 2), color, back) +
                    back * factor(s.render.value(20, 1), color, back);
        }
        if (depth && s.render.value(7) && s.render.value(14))
            depth->depth[index] = z;
        *dest = packColor(color);
    }
    bool point(Vertex v) {
        for (int i = 0; i < 6; ++i)
            if (distance(v, i) < 0)
                return true;
        if (screen(v))
            pixel(int(v.p.x()), int(v.p.y()), v);
        return --work > 0;
    }
    bool line(Vertex a, Vertex b, bool projected = false) {
        if (!projected) {
            for (int i = 0; i < 6; ++i) {
                float u = distance(a, i), v = distance(b, i);
                if (u < 0 && v < 0)
                    return true;
                if ((u < 0) != (v < 0)) {
                    auto hit = interpolate(a, b, u / (u - v));
                    if (u < 0)
                        a = hit;
                    else
                        b = hit;
                }
            }
            if (!screen(a) || !screen(b))
                return true;
        }
        auto step = b.p - a.p;
        int count = qMax(1, int(std::ceil(qMax(std::abs(step.x()), std::abs(step.y())))));
        if ((work -= count + 1) < 0)
            return false;
        for (int i = 0; i <= count; ++i) {
            float t = float(i) / count;
            auto p = a.p + step * t;
            if (p.w() <= 0)
                continue;
            auto sample = interpolate(a, b, t * b.p.w() / p.w());
            sample.p = p;
            pixel(int(p.x()), int(p.y()), sample);
        }
        return true;
    }
    bool fillTriangle(Vertex a, Vertex b, Vertex c) {
        if (!screen(a) || !screen(b) || !screen(c))
            return true;
        auto edge = [](const Vertex &a, const Vertex &b, float x, float y) {
            return (b.p.x() - a.p.x()) * (y - a.p.y()) - (b.p.y() - a.p.y()) * (x - a.p.x());
        };
        float area = edge(a, b, c.p.x(), c.p.y());
        int cull = s.render.value(22, 3);
        if (std::abs(area) < 1.e-7f || (area > 0 && cull == 2) || (area < 0 && cull == 3))
            return true;
        if (area < 0) {
            std::swap(b, c);
            area = -area;
        }
        int mode = s.render.value(8, 3);
        if (mode == 2)
            return line(a, b, true) && line(b, c, true) && line(c, a, true);
        if (mode == 0 || mode == 1) {
            for (auto &v : {a, b, c})
                pixel(int(v.p.x()), int(v.p.y()), v);
            return (work -= 3) > 0;
        }
        int x0 = int(std::floor(std::min({a.p.x(), b.p.x(), c.p.x()})));
        int y0 = int(std::floor(std::min({a.p.y(), b.p.y(), c.p.y()})));
        int x1 = int(std::ceil(std::max({a.p.x(), b.p.x(), c.p.x()})));
        int y1 = int(std::ceil(std::max({a.p.y(), b.p.y(), c.p.y()})));
        if ((work -= i64(x1 - x0) * (y1 - y0)) < 0)
            return false;
        // Opposite orientations of an edge must never both draw its seam.
        auto inclusive = [](const Vertex &a, const Vertex &b) {
            return a.p.y() > b.p.y() || (a.p.y() == b.p.y() && a.p.x() < b.p.x());
        };
        bool ea = inclusive(b, c), eb = inclusive(c, a), ec = inclusive(a, b);
        bool flat = s.render.value(9, 2) == 1;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                float u = edge(b, c, x + 0.5f, y + 0.5f), v = edge(c, a, x + 0.5f, y + 0.5f),
                      t = edge(a, b, x + 0.5f, y + 0.5f);
                if (u < 0 || (u == 0 && !ea) || v < 0 || (v == 0 && !eb) || t < 0 || (t == 0 && !ec))
                    continue;
                Vertex sample;
                sample.p.setZ((a.p.z() * u + b.p.z() * v + c.p.z() * t) / area);
                u *= a.p.w();
                v *= b.p.w();
                t *= c.p.w();
                float divisor = u + v + t;
                if (divisor <= 0 || !std::isfinite(divisor))
                    continue;
                sample.color = flat ? a.color : (a.color * u + b.color * v + c.color * t) / divisor;
                sample.uvw = (a.uvw * u + b.uvw * v + c.uvw * t) / divisor;
                sample.fog = (a.fog * u + b.fog * v + c.fog * t) / divisor;
                pixel(x, y, sample);
            }
        return true;
    }
    // PN triangles use one cubic patch for each triangle. Adjacent faces
    // sharing positions and normals generate the same boundary curve.
    bool patch(const Vertex &a, const Vertex &b, const Vertex &c, const char *p, const char *q,
               const char *r, const Layout &l, int segments) {
        QVector3D base[] = {vertex3(p), vertex3(q), vertex3(r)};
        QVector3D normal[] = {vertex3(p + l.normal).normalized(), vertex3(q + l.normal).normalized(),
                              vertex3(r + l.normal).normalized()};
        auto control = [&](int i, int j) {
            auto delta = base[j] - base[i];
            return base[i] + (delta - normal[i] * QVector3D::dotProduct(delta, normal[i])) / 3;
        };
        auto ab = control(0, 1), ba = control(1, 0), ac = control(0, 2), ca = control(2, 0),
             bc = control(1, 2), cb = control(2, 1);
        auto center = (ab + ba + ac + ca + bc + cb) * 0.25f - (base[0] + base[1] + base[2]) / 6;
        std::array<Vertex, 17> old{}, row{};
        for (int i = 0; i <= segments; ++i) {
            for (int j = 0; j <= segments - i; ++j) {
                float y = float(i) / segments, z = float(j) / segments,
                      x = float(segments - i - j) / segments;
                auto point = base[0] * (x * x * x) + base[1] * (y * y * y) + base[2] * (z * z * z) +
                             center * (6 * x * y * z) +
                             3 * (ab * (x * x * y) + ba * (y * y * x) + ac * (x * x * z) +
                                  ca * (z * z * x) + bc * (y * y * z) + cb * (z * z * y));
                auto camera = view * world * QVector4D(point, 1);
                auto &v = row[size_t(j)];
                v.p = project * camera;
                v.fog = camera.z();
                v.uvw = a.uvw * x + b.uvw * y + c.uvw * z;
                v.color = a.color * x + b.color * y + c.color * z;
                if (!finiteVertex(v))
                    return false;
            }
            if (i)
                for (int j = 0; j <= segments - i; ++j) {
                    size_t k = size_t(j);
                    if (!triangle(old[k], row[k], old[k + 1]))
                        return false;
                    if (j < segments - i && !triangle(row[k], row[k + 1], old[k + 1]))
                        return false;
                }
            old.swap(row);
        }
        return true;
    }
    bool triangle(const Vertex &x, const Vertex &y, const Vertex &z) {
        std::array<Vertex, 16> polygon{x, y, z}, scratch;
        int n = 3;
        for (int side = 0; side < 6 && n > 2; ++side) {
            int k = 0;
            for (int i = 0; i < n; ++i) {
                const auto &a = polygon[size_t(i)], &b = polygon[size_t((i + 1) % n)];
                float da = distance(a, side), db = distance(b, side);
                if (da >= 0) {
                    if (k >= int(scratch.size()))
                        return false;
                    scratch[size_t(k++)] = a;
                }
                if ((da < 0) != (db < 0)) {
                    if (k >= int(scratch.size()))
                        return false;
                    scratch[size_t(k++)] = interpolate(a, b, da / (da - db));
                }
            }
            std::copy_n(scratch.begin(), k, polygon.begin());
            n = k;
        }
        for (int i = 2; i < n; ++i)
            if (!fillTriangle(polygon[0], polygon[size_t(i - 1)], polygon[size_t(i)]))
                return false;
        return true;
    }
};
} // namespace
int vertexSize(int fvf) {
    return Layout(fvf).bytes;
}
bool render(Device &d, int type, int base, int first, int count, int minimum, int vertices, bool indexed) {
    if (!d.scene || !d.target || d.target->locked || count < 0 || count > 1000000 || first < 0 ||
        type < 1 || type > 6 || minimum < 0 || vertices < 0 || (indexed && !vertices))
        return false;
    const auto &s = d.state;
    if (d.depth && (d.depth->locked || d.depth->pixels.size() != d.target->pixels.size() ||
                    d.depth->depth.size() != d.target->pixels.width() * d.target->pixels.height()))
        return false;
    if (s.pixelProgram && s.pixelProgram->program->readsTexture && !s.textures.value(0))
        return false;
    if (s.textures.size() > 1 || (!s.textures.isEmpty() && !s.textures.contains(0)))
        return false;
    if (auto tex = s.textures.value(0)) {
        if (!tex->image(tex->lod))
            return false;
        for (auto &image : tex->levels.at(tex->lod))
            if (image == d.target || image->locked)
                return false;
    }
    if (!s.vertices || s.stride <= 0 || s.offset < 0 || s.offset > s.vertices->buffer.size())
        return false;
    auto &data = s.vertices->buffer;
    Layout layout(s.fvf ? s.fvf : s.vertices->fvf);
    if (!layout.bytes || s.stride < layout.bytes || (s.vertexProgram && layout.transformed))
        return false;
    if (!count)
        return true;
    int n = type == 1   ? count
            : type == 2 ? count * 2
            : type == 3 ? count + 1
            : type == 4 ? count * 3
                        : count + 2;
    bool curved = type >= 4 && s.patchSegments > 1 && layout.normal >= 0;
    if (curved && (s.vertexProgram || s.patchSegments > 16 ||
                   qint64(count) * s.patchSegments * s.patchSegments > 1000000))
        return false;
    if (qint64(n) * (sizeof(Vertex) + (curved ? sizeof(int) : 0)) > maxBytes)
        return false;
    QVector<int> offsets;
    if (curved)
        offsets.reserve(n);
    int step = indexed && s.indices && s.indices->format == 102 ? 4 : 2;
    if (indexed && (!s.indices || (i64(first) + n) * step > s.indices->buffer.size()))
        return false;
    QVector<Vertex> points;
    points.reserve(n);
    Raster raster(d);
    if (s.vertexProgram && i64(n) * s.vertexProgram->program->operations.size() > 64000000)
        return false;
    if (s.pixelProgram)
        raster.work =
            qMin(raster.work, qint64(128000000) / qMax(1, s.pixelProgram->program->operations.size()));
    for (int i = 0; i < n; ++i) {
        i64 index = i64(first) + i;
        if (indexed) {
            auto *p = s.indices->buffer.constData() + index * step;
            index = step == 4 ? qFromLittleEndian<quint32>(p) : qFromLittleEndian<quint16>(p);
            if (index < minimum || index >= i64(minimum) + vertices)
                return false;
        }
        index += base;
        if (index < 0 || index > (data.size() - s.offset) / s.stride)
            return false;
        i64 offset = i64(s.offset) + index * s.stride;
        if (offset + layout.bytes > data.size())
            return false;
        auto v = raster.vertex(data.constData() + offset, layout);
        if (!finiteVertex(v))
            return false;
        points.append(v);
        if (curved)
            offsets.append(int(offset));
    }
    auto triangle = [&](int a, int b, int c) {
        if (!curved)
            return raster.triangle(points[a], points[b], points[c]);
        return raster.patch(points[a], points[b], points[c], data.constData() + offsets[a],
                            data.constData() + offsets[b], data.constData() + offsets[c], layout,
                            s.patchSegments);
    };
    for (int i = 0; i < count; ++i) {
        bool ok = false;
        switch (type) {
            case 1:
                ok = raster.point(points[i]);
                break;
            case 2:
                ok = raster.line(points[2 * i], points[2 * i + 1]);
                break;
            case 3:
                ok = raster.line(points[i], points[i + 1]);
                break;
            case 4:
                ok = triangle(3 * i, 3 * i + 1, 3 * i + 2);
                break;
            case 5:
                ok = triangle(i + (i & 1), i + 1 - (i & 1), i + 2);
                break;
            case 6:
                ok = triangle(0, i + 1, i + 2);
                break;
        }
        if (!ok)
            return false;
    }
    return true;
}
} // namespace e::scene
