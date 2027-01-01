// A bounded straight-line vector evaluator for the common D3D9 assembly
// profiles. No driver, dynamic code, external tools, branching or indirect
// addressing is used. Unknown instructions reject the whole program.
namespace e::scene {
struct Program {
    enum Bank {
        Temp = 0,
        Input = 1,
        Uniform = 2,
        Texture = 3,
        Position = 4,
        Color = 5,
        Coord = 6,
        Output = 8,
        Sampler = 10
    };
    enum Use { Auto, Pos, Normal, Diffuse, Specular, UV, Size };
    struct Operand {
        int bank = Temp, index = 0, swizzle = 0xe4, mask = 15, modifier = 0;
    };
    struct Operation {
        int code = 0, count = 0;
        bool saturate = false;
        Operand dest;
        std::array<Operand, 3> args{};
    };
    struct Data {
        QVector4D position, normal, color, specular, uv, size;
        std::array<QVector4D, 16> ordered{};
    };
    bool pixel = false, readsTexture = false;
    int major = 0, minor = 0;
    std::array<int, 16> inputs{};
    QHash<int, QVector4D> constants;
    QVector<Operation> operations;
    int outputMask = 0;
    bool profile(int a, int b, bool ps) {
        if (ps != pixel || !((a == 1 && b >= 1 && b <= (ps ? 4 : 1)) || (a == 2 && b == 0)))
            return false;
        major = a;
        minor = b;
        return true;
    }
    static int sources(int code, bool ps, bool early) {
        switch (code) {
            case 1:
            case 6:
            case 7:
            case 14:
            case 15:
            case 16:
            case 19:
            case 35:
            case 36:
            case 78:
            case 79:
                return 1;
            case 2:
            case 3:
            case 5:
            case 8:
            case 9:
            case 10:
            case 11:
            case 12:
            case 13:
            case 17:
            case 20:
            case 21:
            case 22:
            case 23:
            case 24:
            case 32:
            case 33:
                return 2;
            case 4:
            case 18:
            case 80:
            case 88:
            case 90:
                return 3;
            case 65:
                return ps ? 0 : -1;
            case 66:
                return ps ? (early ? 0 : 2) : -1;
            default:
                return -1;
        }
    }
    bool operand(const Operand &o, bool dest) const {
        if (o.index < 0 || !o.mask || o.mask > 15 || (dest && o.modifier) ||
            (!dest && o.modifier != 0 && o.modifier != 1 && o.modifier != 6 && o.modifier != 11 &&
             o.modifier != 12))
            return false;
        switch (o.bank) {
            case Temp:
                return o.index < 32;
            case Input:
                return !dest && o.index < 16 && (!pixel || o.index < 2);
            case Uniform:
                return !dest && o.index < 256;
            case Texture:
                return pixel && !o.index;
            case Position:
                return dest && !pixel && !o.index;
            case Color:
                return dest && !pixel && !o.index;
            case Coord:
                return dest && !pixel && !o.index;
            case Output:
                return dest && pixel && major == 2 && !o.index;
            case Sampler:
                return !dest && pixel && !o.index;
            default:
                return false;
        }
    }
    bool declare(int use, int index, const Operand &reg) {
        if (pixel)
            return operand(reg, false) && (reg.bank == Texture || reg.bank == Input || reg.bank == Sampler);
        if (reg.bank != Input || reg.index < 0 || reg.index >= 16 || index < 0 || index > 1)
            return false;
        int meaning = use == 0    ? Pos
                      : use == 3  ? Normal
                      : use == 4  ? Size
                      : use == 5  ? UV
                      : use == 10 ? (index ? Specular : Diffuse)
                                  : Auto;
        if (!meaning || (index && use != 10))
            return false;
        inputs[size_t(reg.index)] = meaning;
        return true;
    }
    bool define(const Operand &o, const QVector4D &v) {
        if (o.bank != Uniform || !operand(o, false) || o.modifier || constants.contains(o.index))
            return false;
        for (int i = 0; i < 4; ++i)
            if (!std::isfinite(v[i]))
                return false;
        constants.insert(o.index, v);
        return true;
    }
    bool add(const Operation &op) {
        if (!major || operations.size() >= 128 || op.count < 0 || op.count > 3 || !operand(op.dest, true))
            return false;
        for (int j = 0; j < op.count; ++j) {
            const auto &a = op.args[size_t(j)];
            if (!operand(a, false) || (a.bank == Sampler && !(op.code == 66 && j == 1)))
                return false;
        }
        if (op.code >= 20 && op.code <= 24) {
            auto &m = op.args[1];
            int rows = op.code == 20 || op.code == 22 ? 4 : op.code == 24 ? 2 : 3;
            if (m.bank != Uniform || m.index + rows > 256 || m.modifier || m.swizzle != 0xe4)
                return false;
        }
        if (op.code == 66) {
            if ((!op.count && op.dest.bank != Texture) || (op.count == 2 && op.args[1].bank != Sampler))
                return false;
            readsTexture = true;
        }
        if (op.code == 65) {
            if (op.dest.bank != Temp && op.dest.bank != Texture)
                return false;
        } else if ((!pixel && op.dest.bank == Position) ||
                   (pixel &&
                    (major == 1 ? op.dest.bank == Temp && !op.dest.index : op.dest.bank == Output)))
            outputMask |= op.dest.mask;
        operations.append(op);
        return true;
    }
    static int decimal(const QByteArray &s) {
        if (s.isEmpty() || s.size() > 3)
            return -1;
        int v = 0;
        for (char c : s) {
            if (c < '0' || c > '9')
                return -1;
            v = v * 10 + c - '0';
        }
        return v;
    }
    static bool argument(QByteArray s, bool dest, Operand &o) {
        s = s.trimmed();
        if (!dest) {
            if (s.startsWith('-')) {
                o.modifier = 1;
                s.remove(0, 1);
            }
            if (s.startsWith("abs(") && s.endsWith(')')) {
                o.modifier = o.modifier ? 12 : 11;
                s = s.mid(4, s.size() - 5);
            } else if (s.startsWith("1-") && !o.modifier) {
                o.modifier = 6;
                s.remove(0, 2);
            }
        }
        int dot = s.indexOf('.');
        if (dot >= 0) {
            auto chars = s.mid(dot + 1);
            s.truncate(dot);
            if (chars.isEmpty() || chars.size() > 4)
                return false;
            o.swizzle = 0;
            o.mask = dest ? 0 : 15;
            for (int i = 0; i < 4; ++i) {
                auto c = chars.at(qMin(i, chars.size() - 1));
                int j = QByteArray("xyzw").indexOf(c);
                if (j < 0)
                    j = QByteArray("rgba").indexOf(c);
                if (j < 0)
                    return false;
                if (dest && i < chars.size()) {
                    if (o.mask & (1 << j))
                        return false;
                    o.mask |= 1 << j;
                }
                o.swizzle |= j << (i * 2);
            }
        }
        if (s == "opos")
            o.bank = Position;
        else if (s == "od0")
            o.bank = Color;
        else if (s == "ot0")
            o.bank = Coord;
        else if (s == "oc0")
            o.bank = Output;
        else {
            if (s.size() < 2)
                return false;
            o.index = decimal(s.mid(1));
            if (o.index < 0)
                return false;
            switch (s.at(0)) {
                case 'r':
                    o.bank = Temp;
                    break;
                case 'v':
                    o.bank = Input;
                    break;
                case 'c':
                    o.bank = Uniform;
                    break;
                case 't':
                    o.bank = Texture;
                    break;
                case 's':
                    o.bank = Sampler;
                    break;
                default:
                    return false;
            }
        }
        return true;
    }
    bool parseText(QByteArray bytes) {
        static const QHash<QByteArray, int> codes{
            {"mov", 1},    {"add", 2},   {"sub", 3},   {"mad", 4},   {"mul", 5},      {"rcp", 6},
            {"rsq", 7},    {"dp3", 8},   {"dp4", 9},   {"min", 10},  {"max", 11},     {"slt", 12},
            {"sge", 13},   {"exp", 14},  {"log", 15},  {"lit", 16},  {"dst", 17},     {"lrp", 18},
            {"frc", 19},   {"m4x4", 20}, {"m4x3", 21}, {"m3x4", 22}, {"m3x3", 23},    {"m3x2", 24},
            {"pow", 32},   {"crs", 33},  {"abs", 35},  {"nrm", 36},  {"texkill", 65}, {"tex", 66},
            {"texld", 66}, {"expp", 78}, {"logp", 79}, {"cnd", 80},  {"cmp", 88},     {"dp2add", 90}};
        if (bytes.startsWith("\xef\xbb\xbf"))
            bytes.remove(0, 3);
        if (bytes.contains('\0'))
            return false;
        for (auto line : bytes.toLower().replace('\r', '\n').split('\n')) {
            int semi = line.indexOf(';');
            if (semi >= 0)
                line.truncate(semi);
            int slash = line.indexOf("//");
            if (slash >= 0)
                line.truncate(slash);
            line = line.simplified();
            if (line.isEmpty())
                continue;
            if (line.size() > 1024)
                return false;
            if (!major) {
                auto header = line.replace('.', '_').split('_');
                if (header.size() != 3 || (header[0] != "ps" && header[0] != "vs") ||
                    !profile(decimal(header[1]), decimal(header[2]), header[0] == "ps"))
                    return false;
                continue;
            }
            if (line == "nop")
                continue;
            int space = line.indexOf(' ');
            if (space < 1)
                return false;
            auto name = line.left(space);
            auto parts = line.mid(space + 1).split(',');
            Operation op;
            if (!argument(parts.front(), true, op.dest))
                return false;
            if (name == "def") {
                if (parts.size() != 5)
                    return false;
                QVector4D values;
                for (int i = 0; i < 4; ++i) {
                    bool ok = false;
                    values[i] = parts[i + 1].trimmed().toFloat(&ok);
                    if (!ok)
                        return false;
                }
                if (!define(op.dest, values))
                    return false;
                continue;
            }
            if (name == "dcl" || name.startsWith("dcl_")) {
                if (parts.size() != 1)
                    return false;
                if (pixel) {
                    if (name != "dcl" && name != "dcl_2d" && name != "dcl_cube" && name != "dcl_volume")
                        return false;
                    if (!declare(0, 0, op.dest))
                        return false;
                } else {
                    auto label = name.mid(4);
                    int index = label.endsWith('1') ? 1 : 0;
                    if (index || label.endsWith('0'))
                        label.chop(1);
                    int use = label == "position"   ? 0
                              : label == "normal"   ? 3
                              : label == "psize"    ? 4
                              : label == "texcoord" ? 5
                              : label == "color"    ? 10
                                                    : -1;
                    if (!declare(use, index, op.dest))
                        return false;
                }
                continue;
            }
            op.saturate = name.endsWith("_sat");
            if (op.saturate)
                name.chop(4);
            op.code = codes.value(name, -1);
            op.count = sources(op.code, pixel, major == 1 && minor < 4);
            if (op.count < 0 || parts.size() != 1 + op.count)
                return false;
            for (int i = 0; i < op.count; ++i)
                if (!argument(parts[i + 1], false, op.args[size_t(i)]))
                    return false;
            if (!add(op))
                return false;
        }
        return outputMask == 15;
    }
    bool parseWords(const QByteArray &data) {
        if (data.size() < 8 || data.size() % 4)
            return false;
        int at = 0, n = data.size() / 4;
        auto word = [&]() {
            return qFromLittleEndian<quint32>(data.constData() + 4 * at++);
        };
        quint32 version = word();
        int kind = int(version >> 16);
        if ((kind != 0xfffe && kind != 0xffff) ||
            !profile((version >> 8) & 255, version & 255, kind == 0xffff))
            return false;
        auto reg = [](quint32 bits, bool dest, Operand &o) {
            if (!(bits & 0x80000000u) || (bits & 0xe000))
                return false;
            o.bank = int(((bits >> 28) & 7) | ((bits >> 8) & 24));
            o.index = int(bits & 2047);
            if (dest) {
                if (bits & 0x0fc00000)
                    return false;
                o.mask = (bits >> 16) & 15;
            } else {
                o.swizzle = (bits >> 16) & 255;
                o.modifier = (bits >> 24) & 15;
            }
            return true;
        };
        while (at < n) {
            quint32 bits = word();
            int code = int(bits & 65535);
            if (bits == 0xffff)
                return at == n && outputMask == 15;
            if (code == 0xfffe) {
                int skip = int((bits >> 16) & 32767);
                if (skip > n - at)
                    return false;
                at += skip;
                continue;
            }
            if (bits & 0xf0ff0000)
                return false;
            if (!bits)
                continue;
            int length = int((bits >> 24) & 15);
            if (code == 31) {
                if (n - at < 2 || (major > 1 && length != 2))
                    return false;
                quint32 semantic = word();
                Operand decl;
                if (!reg(word(), true, decl) || !declare(semantic & 15, (semantic >> 16) & 15, decl))
                    return false;
                continue;
            }
            if (code == 81) {
                if (n - at < 5 || (major > 1 && length != 5))
                    return false;
                Operand c;
                if (!reg(word(), true, c))
                    return false;
                QVector4D v;
                for (int i = 0; i < 4; ++i) {
                    auto part = word();
                    float f;
                    std::memcpy(&f, &part, 4);
                    v[i] = f;
                }
                if (!define(c, v))
                    return false;
                continue;
            }
            Operation op;
            op.code = code;
            op.count = sources(code, pixel, major == 1 && minor < 4);
            if (op.count < 0 || n - at < op.count + 1 || (major > 1 && length != op.count + 1))
                return false;
            quint32 dest = word();
            op.saturate = dest & 0x100000;
            if (!reg(dest, true, op.dest))
                return false;
            for (int j = 0; j < op.count; ++j)
                if (!reg(word(), false, op.args[size_t(j)]))
                    return false;
            if (!add(op))
                return false;
        }
        return false;
    }
    bool parse(const QByteArray &data) {
        if (data.size() < 4 || data.size() > 262144)
            return false;
        return uchar(data.at(3)) == 255 ? parseWords(data) : parseText(data);
    }
    template <class Sample>
    bool evaluate(const QVector<QVector4D> &uniforms, Data &values, Sample sample) const {
        std::array<QVector4D, 32> temps{};
        QVector4D tex = values.uv;
        auto uniform = [&](int index) {
            auto found = constants.constFind(index);
            return found == constants.constEnd() ? uniforms.value(index) : found.value();
        };
        auto input = [&](int index) {
            if (pixel)
                return index ? values.specular : values.color;
            switch (inputs[size_t(index)]) {
                case Pos:
                    return values.position;
                case Normal:
                    return values.normal;
                case Diffuse:
                    return values.color;
                case Specular:
                    return values.specular;
                case UV:
                    return values.uv;
                case Size:
                    return values.size;
                default:
                    return values.ordered[size_t(index)];
            }
        };
        auto scalar = [](float x) {
            return QVector4D(x, x, x, x);
        };
        auto read = [&](const Operand &o) {
            QVector4D v;
            if (o.bank == Temp)
                v = temps[size_t(o.index)];
            else if (o.bank == Input)
                v = input(o.index);
            else if (o.bank == Uniform)
                v = uniform(o.index);
            else if (o.bank == Texture)
                v = tex;
            if (o.swizzle != 0xe4) {
                auto original = v;
                for (int j = 0; j < 4; ++j)
                    v[j] = original[(o.swizzle >> (2 * j)) & 3];
            }
            if (o.modifier >= 11)
                for (int i = 0; i < 4; ++i)
                    v[i] = qAbs(v[i]);
            if (o.modifier == 1 || o.modifier == 12)
                v = -v;
            if (o.modifier == 6)
                v = scalar(1) - v;
            return v;
        };
        auto dot3 = [](const QVector4D &v, const QVector4D &w) {
            return QVector3D::dotProduct(v.toVector3D(), w.toVector3D());
        };
        QVector4D outColor = values.color, outPos = values.position, outUV = values.uv;
        for (const auto &op : operations) {
            auto &d = op.dest;
            QVector4D a, b, c, r;
            if (op.count >= 1)
                a = read(op.args[0]);
            if (op.count >= 2)
                b = read(op.args[1]);
            if (op.count >= 3)
                c = read(op.args[2]);
            switch (op.code) {
                case 1:
                    r = a;
                    break;
                case 2:
                    r = a + b;
                    break;
                case 3:
                    r = a - b;
                    break;
                case 4:
                    r = a * b + c;
                    break;
                case 5:
                    r = a * b;
                    break;
                case 6:
                    r = scalar(a.x() == 0 ? 0 : 1 / a.x());
                    break;
                case 7:
                    r = scalar(a.x() == 0 ? 0 : 1 / std::sqrt(qAbs(a.x())));
                    break;
                case 8:
                    r = scalar(dot3(a, b));
                    break;
                case 9:
                    r = scalar(QVector4D::dotProduct(a, b));
                    break;
                case 10:
                    for (int j = 0; j < 4; ++j)
                        r[j] = qMin(a[j], b[j]);
                    break;
                case 11:
                    for (int j = 0; j < 4; ++j)
                        r[j] = qMax(a[j], b[j]);
                    break;
                case 12:
                    for (int j = 0; j < 4; ++j)
                        r[j] = a[j] < b[j] ? 1 : 0;
                    break;
                case 13:
                    for (int j = 0; j < 4; ++j)
                        r[j] = a[j] >= b[j] ? 1 : 0;
                    break;
                case 14:
                case 78:
                    r = scalar(std::exp2(a.x()));
                    break;
                case 15:
                case 79:
                    r = scalar(a.x() != 0 ? std::log2(qAbs(a.x())) : 0);
                    break;
                case 16:
                    r = {1, qMax(0.f, a.x()),
                         a.x() > 0 ? std::pow(qMax(a.y(), 0.f), qBound(-128.f, a.w(), 128.f)) : 0, 1};
                    break;
                case 17:
                    r = {1, a.y() * b.y(), a.z(), b.w()};
                    break;
                case 18:
                    r = a * b + (scalar(1) - a) * c;
                    break;
                case 19:
                    for (int j = 0; j < 4; ++j)
                        r[j] = a[j] - std::floor(a[j]);
                    break;
                case 20:
                case 21:
                case 22:
                case 23:
                case 24: {
                    int rows = op.code == 20 || op.code == 22 ? 4 : op.code == 24 ? 2 : 3;
                    for (int j = 0; j < rows; ++j) {
                        auto row = uniform(op.args[1].index + j);
                        r[j] = op.code <= 21 ? QVector4D::dotProduct(a, row) : dot3(a, row);
                    }
                    break;
                }
                case 32:
                    r = scalar(std::pow(qAbs(a.x()), b.x()));
                    break;
                case 33:
                    r = QVector4D(QVector3D::crossProduct(a.toVector3D(), b.toVector3D()), 1);
                    break;
                case 35:
                    for (int j = 0; j < 4; ++j)
                        r[j] = qAbs(a[j]);
                    break;
                case 36:
                    r = QVector4D(a.toVector3D().normalized(), 1);
                    break;
                case 65: {
                    auto v = d.bank == Texture ? tex : temps[size_t(d.index)];
                    if (v.x() < 0 || v.y() < 0 || v.z() < 0)
                        return false;
                    continue;
                }
                case 66:
                    r = sample((op.count ? a : tex).toVector3D());
                    break;
                case 80:
                    for (int j = 0; j < 4; ++j)
                        r[j] = (minor < 4 ? a.w() : a[j]) > 0.5f ? b[j] : c[j];
                    break;
                case 88:
                    for (int j = 0; j < 4; ++j)
                        r[j] = a[j] >= 0 ? b[j] : c[j];
                    break;
                case 90:
                    r = scalar(a.x() * b.x() + a.y() * b.y() + c.x());
                    break;
                default:
                    return false;
            }
            QVector4D &destination = d.bank == Temp       ? temps[size_t(d.index)]
                                     : d.bank == Position ? outPos
                                     : d.bank == Texture  ? tex
                                     : d.bank == Coord    ? outUV
                                                          : outColor;
            for (int j = 0; j < 4; ++j)
                if (d.mask & (1 << j)) {
                    if (!std::isfinite(r[j]))
                        return false;
                    destination[j] = op.saturate ? qBound(0.f, r[j], 1.f) : r[j];
                }
        }
        values.color = pixel && major == 1 ? temps[0] : outColor;
        values.position = outPos;
        values.uv = outUV;
        return true;
    }
};
} // namespace e::scene

namespace e::scene {
namespace {
bool newProgram(Value *device, Object *path, Value *out, bool pixel) {
    if (!device || !device->device || !out || out->kind != (pixel ? 39 : 21))
        return false;
    QFile file(str(path));
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) || file.size() < 4 ||
        file.size() > 262144)
        return false;
    QByteArray data = file.read(262145);
    if (data.size() != file.size())
        return false;
    auto program = std::make_shared<Program>();
    program->pixel = pixel;
    if (!program->parse(data))
        return false;
    auto resource = std::make_shared<Resource>();
    resource->owner = device->device;
    resource->type = pixel ? 11 : 10;
    resource->program = std::move(program);
    return attach(out, resource);
}
bool setProgram(Value *device, Value *shader, bool pixel) {
    if (!device || !device->device || !shader || shader->kind != (pixel ? 39 : 21))
        return false;
    auto &state = device->device->state;
    auto r = asset(shader);
    if (r && (r->owner.lock() != device->device || !r->program || r->program->pixel != pixel))
        return false;
    (pixel ? state.pixelProgram : state.vertexProgram) = r;
    return true;
}
bool uniforms(Value *device, int start, Array *data, Value *matrix, int count, bool pixel) {
    int limit = pixel ? 32 : 256;
    if (!device || !device->device || start < 0 || start >= limit || count <= 0 || count > limit - start)
        return false;
    if (data) {
        if (data->managed || data->dims.size() != 1 || data->dims[0] < count * 4 ||
            data->data.size() != size_t(data->dims[0]))
            return false;
    } else if (!matrix || matrix->kind != 4 || count > 4)
        return false;
    auto &state = device->device->state;
    auto &destination = pixel ? state.pixelUniforms : state.vertexUniforms;
    QVector<QVector4D> values(count);
    for (int i = 0; i < count * 4; ++i) {
        float value = data ? loadValue<float>(&data->data[size_t(i)]) : matrix->numbers[size_t(i)];
        if (!std::isfinite(value))
            return false;
        values[i / 4][i % 4] = value;
    }
    if (destination.size() < start + count)
        destination.resize(start + count);
    std::copy(values.cbegin(), values.cend(), destination.begin() + start);
    return true;
}
} // namespace
} // namespace e::scene

using namespace e::scene;
extern "C" {
i32 e_scene_vertex_shader(Value *v, Object *path, Value *out) {
    return newProgram(v, path, out, false);
}
i32 e_scene_pixel_shader(Value *v, Object *path, Value *out) {
    return newProgram(v, path, out, true);
}
i32 e_scene_vertex_values(Value *v, i32 start, Array *values, i32 n) {
    return uniforms(v, start, values, nullptr, n, false);
}
i32 e_scene_pixel_values(Value *v, i32 start, Array *values, i32 n) {
    return uniforms(v, start, values, nullptr, n, true);
}
i32 e_scene_vertex_matrix(Value *v, i32 start, Value *matrix, i32 n) {
    return uniforms(v, start, nullptr, matrix, n, false);
}
i32 e_scene_pixel_matrix(Value *v, i32 start, Value *matrix, i32 n) {
    return uniforms(v, start, nullptr, matrix, n, true);
}
i32 e_scene_set_vertex_shader(Value *v, Value *object) {
    return setProgram(v, object, false);
}
i32 e_scene_set_pixel_shader(Value *v, Value *object) {
    return setProgram(v, object, true);
}
i32 e_scene_get_vertex_shader(Value *v, Value *out) {
    return v->device && attach(out, v->device->state.vertexProgram);
}
i32 e_scene_get_pixel_shader(Value *v, Value *out) {
    return v->device && attach(out, v->device->state.pixelProgram);
}
} // extern "C"
