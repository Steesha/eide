// Static DirectX .x meshes. Parse tokens locally, including numeric lists in
// binary streams. Material texture names are metadata and are never opened.
struct InvalidX {};
void expectX(bool ok) {
    if (!ok)
        throw InvalidX{};
}
constexpr int maxXBytes = 64 * 1024 * 1024, maxXMaterials = 16384;
struct XMaterial {
    Material value;
    QString filename;
};
class XReader {
    enum Kind { End, Name, Open, Close, Number, String, Other };
    struct Token {
        Kind kind = End;
        QByteArray bytes{};
        double value = 0;
    };
    const QByteArray &data;
    bool binary, wide;
    int offset = 16, list = 0;
    bool integral = false;
    Token current;
    struct Polygon {
        int start = 0, size = 0, group = 0;
    };
    struct Corner {
        int position = 0, normal = 0;
    };
    QVector<Corner> corners;
    QVector<Polygon> polygons;
    QVector<QVector3D> positions, normals;
    QVector<QVector2D> coordinates;
    QVector<QRgb> colors;
    QHash<QByteArray, XMaterial> named;
    QMatrix4x4 transform;
    int faces = 0;

    const char *take(int count) {
        expectX(count >= 0 && count <= data.size() - offset);
        const char *p = data.constData() + offset;
        offset += count;
        return p;
    }
    template <typename T> T little() { return qFromLittleEndian<T>(take(int(sizeof(T)))); }
    int size(int limit) {
        quint32 n = little<quint32>();
        expectX(n <= quint32(limit));
        return int(n);
    }
    Token binaryToken() {
        while (offset < data.size()) {
            if (list > 0) {
                --list;
                double v;
                if (integral)
                    v = little<quint32>();
                else if (wide) {
                    auto bits = little<quint64>();
                    std::memcpy(&v, &bits, 8);
                } else
                    v = readFloat(take(4));
                return {Number, {}, v};
            }
            int tag = little<quint16>();
            switch (tag) {
                case 1:
                case 2: {
                    int n = size(4096);
                    QByteArray value(take(n), n);
                    if (!value.isEmpty() && value.back() == '\0')
                        value.chop(1);
                    expectX(!value.contains('\0'));
                    if (tag == 2)
                        take(2);
                    return {tag == 1 ? Name : String, value};
                }
                case 3:
                    return {Number, {}, double(little<quint32>())};
                case 5:
                    take(16);
                    return {Other};
                case 6:
                case 7:
                    list = size(maxXBytes / 4);
                    integral = tag == 6;
                    expectX(list <= (data.size() - offset) / (wide && !integral ? 8 : 4));
                    break;
                case 10:
                    return {Open};
                case 11:
                    return {Close};
                case 19:
                case 20:
                    break;
                case 31:
                    return {Name, "template"};
                default:
                    expectX((tag >= 12 && tag <= 18) || (tag >= 40 && tag <= 52));
                    return {Other};
            }
        }
        return {};
    }
    Token textToken() {
        while (offset < data.size()) {
            char c = data.at(offset++);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ';' || c == ',' || c == '\0')
                continue;
            if (c == '#' || (c == '/' && offset < data.size() && data.at(offset) == '/')) {
                while (offset < data.size() && data.at(offset) != '\n' && data.at(offset) != '\r')
                    ++offset;
                continue;
            }
            if (c == '{')
                return {Open};
            if (c == '}')
                return {Close};
            if (c == '"') {
                QByteArray value;
                while (offset < data.size()) {
                    char part = data.at(offset++);
                    if (part == '"')
                        return {String, value};
                    expectX(part != '\0' && part != '\r' && part != '\n' && value.size() < 4096);
                    if (part == '\\' && offset < data.size() &&
                        (data.at(offset) == '\\' || data.at(offset) == '"'))
                        part = data.at(offset++);
                    value.append(part);
                }
                throw InvalidX{};
            }
            int start = offset - 1;
            while (offset < data.size()) {
                char t = data.at(offset);
                if (uchar(t) <= 32 || t == '{' || t == '}' || t == ';' || t == ',' || t == '"' ||
                    t == '#' || t == '/')
                    break;
                ++offset;
            }
            expectX(offset - start <= 4096);
            auto value = data.mid(start, offset - start);
            if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+') {
                bool ok = false;
                double number = value.toDouble(&ok);
                if (ok)
                    return {Number, {}, number};
            }
            return {Name, value};
        }
        return {};
    }
    void advance() { current = binary ? binaryToken() : textToken(); }
    QByteArray token(Kind kind) {
        expectX(current.kind == kind);
        auto result = current.bytes;
        advance();
        return result;
    }
    QByteArray begin() {
        QByteArray label;
        if (current.kind == Name)
            label = token(Name);
        token(Open);
        return label;
    }
    void skip() {
        begin();
        int depth = 1;
        while (depth) {
            expectX(current.kind != End && depth <= 64);
            if (current.kind == Open)
                ++depth;
            else if (current.kind == Close)
                --depth;
            advance();
        }
    }
    int index(int maximum) {
        expectX(current.kind == Number && current.value >= 0 && current.value <= maximum &&
                current.value == int(current.value));
        int n = int(current.value);
        advance();
        return n;
    }
    float real() {
        expectX(current.kind == Number && std::isfinite(current.value) && std::abs(current.value) <= 1.e16);
        float value = float(current.value);
        advance();
        return value;
    }
    QVector3D triple() { return {real(), real(), real()}; }
    QVector4D colorValue(bool alpha) {
        auto rgb = triple();
        return {rgb, alpha ? real() : 1.f};
    }
    XMaterial readMaterial() {
        auto name = begin();
        XMaterial entry;
        auto &m = entry.value;
        m.diffuse = colorValue(true);
        m.ambient = m.diffuse;
        m.power = real();
        m.specular = colorValue(false);
        m.emissive = colorValue(false);
        while (current.kind != Close) {
            auto type = token(Name);
            if (type.compare("TextureFilename", Qt::CaseInsensitive) == 0) {
                begin();
                auto raw = token(String);
                auto utf = QString::fromUtf8(raw);
                entry.filename = utf.toUtf8() == raw ? utf : decode(raw);
                token(Close);
            } else
                skip();
        }
        token(Close);
        if (!name.isEmpty()) {
            expectX(named.size() < maxXMaterials);
            named.insert(name, entry);
        }
        return entry;
    }
    void readMaterials() {
        begin();
        int count = index(maxXMaterials), runs = index(polygons.size());
        expectX(count > 0 && (runs == polygons.size() || runs == 1) && materials.isEmpty());
        if (runs == 1) {
            int group = index(count - 1);
            for (auto &p : polygons)
                p.group = group;
        } else
            for (auto &p : polygons)
                p.group = index(count - 1);
        for (int j = 0; j < count; ++j) {
            if (current.kind == Open) {
                token(Open);
                auto name = token(Name);
                expectX(named.contains(name));
                materials.append(named.value(name));
                token(Close);
            } else {
                expectX(token(Name) == "Material");
                materials.append(readMaterial());
            }
        }
        token(Close);
    }
    void readNormals() {
        begin();
        int count = index(maxVertices);
        expectX(count > 0 && normals.isEmpty());
        normals.resize(count);
        for (auto &n : normals)
            n = triple();
        expectX(index(polygons.size()) == polygons.size());
        for (auto &p : polygons) {
            expectX(index(p.size) == p.size);
            for (int i = 0; i < p.size; ++i)
                corners[p.start + i].normal = index(count - 1);
        }
        token(Close);
    }
    void readMesh(const QMatrix4x4 &matrix) {
        expectX(positions.isEmpty());
        begin();
        transform = matrix;
        int count = index(maxVertices);
        expectX(count >= 3);
        positions.resize(count);
        for (auto &v : positions)
            v = triple();
        int n = index(maxFaces);
        expectX(n > 0);
        polygons.resize(n);
        for (auto &p : polygons) {
            p.size = index(maxVertices);
            p.start = corners.size();
            expectX(p.size >= 3 && p.size <= count && (faces += p.size - 2) <= maxFaces);
            for (int j = 0; j < p.size; ++j)
                corners.append(Corner{index(count - 1), 0});
        }
        while (current.kind != Close) {
            auto part = token(Name);
            if (part == "MeshNormals")
                readNormals();
            else if (part == "MeshTextureCoords") {
                begin();
                expectX(coordinates.isEmpty() && index(count) == count);
                coordinates.resize(count);
                for (auto &uv : coordinates)
                    uv = {real(), real()};
                token(Close);
            } else if (part == "MeshVertexColors") {
                begin();
                expectX(colors.isEmpty());
                int total = index(count);
                colors.fill(qRgb(255, 255, 255), count);
                auto channel = [](float v) {
                    return qRound(qBound(0.f, v, 1.f) * 255);
                };
                for (int i = 0; i < total; ++i) {
                    int k = index(count - 1);
                    auto c = colorValue(true);
                    colors[k] = qRgba(channel(c.x()), channel(c.y()), channel(c.z()), channel(c.w()));
                }
                token(Close);
            } else if (part == "MeshMaterialList")
                readMaterials();
            else if (part == "MeshVertexDuplicationIndices" || part == "VertexDuplicationIndices" ||
                     part == "XSkinMeshHeader" || part == "MeshFaceWraps")
                skip();
            else
                throw InvalidX{};
        }
        token(Close);
    }
    void readObjects(int depth, QMatrix4x4 parent) {
        expectX(depth < 64);
        bool child = false;
        while (current.kind != End && current.kind != Close) {
            auto type = token(Name);
            if (type == "template" || type == "Header")
                skip();
            else if (type == "Material")
                readMaterial();
            else if (type == "Mesh") {
                readMesh(parent);
                child = true;
            } else if (type == "Frame") {
                begin();
                readObjects(depth + 1, parent);
                token(Close);
                child = true;
            } else if (type == "FrameTransformMatrix") {
                expectX(depth > 0 && !child);
                begin();
                QMatrix4x4 local;
                auto *m = local.data();
                for (int i = 0; i < 16; ++i)
                    m[i] = real();
                token(Close);
                parent *= local;
            } else
                throw InvalidX{};
        }
    }

public:
    QVector<XMaterial> materials;
    explicit XReader(const QByteArray &raw) : data(raw) {
        expectX(raw.size() >= 16 && raw.startsWith("xof ") &&
                (raw.mid(4, 4) == "0302" || raw.mid(4, 4) == "0303"));
        binary = raw.mid(8, 4) == "bin ";
        wide = raw.mid(12, 4) == "0064";
        expectX((binary || raw.mid(8, 4) == "txt ") && (wide || raw.mid(12, 4) == "0032"));
        advance();
        readObjects(0, QMatrix4x4{});
        expectX(current.kind == End && !positions.isEmpty());
    }
    Asset build(Value *device, int flags) {
        // Split only the vertices whose normals differ from face to face.
        QVector<int> posIndex(positions.size()), normalIndex(positions.size(), -1);
        std::iota(posIndex.begin(), posIndex.end(), 0);
        QHash<quint64, int> split;
        if (!normals.isEmpty())
            for (auto &c : corners) {
                if (normalIndex[c.position] < 0)
                    normalIndex[c.position] = c.normal;
                if (normalIndex.at(c.position) == c.normal)
                    continue;
                quint64 key = quint64(quint32(c.position)) << 32 | quint32(c.normal);
                auto found = split.constFind(key);
                if (found != split.constEnd())
                    c.position = *found;
                else {
                    int next = posIndex.size();
                    expectX(next < maxVertices);
                    posIndex.append(c.position);
                    normalIndex.append(c.normal);
                    split.insert(key, next);
                    c.position = next;
                }
            }
        int fvf = 2 | (normals.isEmpty() ? 0 : 16) | (colors.isEmpty() ? 0 : 64) |
                  (coordinates.isEmpty() ? 0 : 256);
        auto mesh = makeMesh(device, faces, posIndex.size(), flags, fvf);
        expectX(bool(mesh));
        VertexLayout layout(fvf);
        auto inverseTranspose = transform.inverted().transposed();
        for (int i = 0; i < posIndex.size(); ++i) {
            int n = posIndex.at(i);
            auto point = transform.map(positions.at(n));
            expectX(finiteVector(point));
            writeVector(mesh, i, 0, point);
            if (layout.normal >= 0 && normalIndex.at(i) >= 0) {
                auto normal = inverseTranspose.mapVector(normals.at(normalIndex.at(i))).normalized();
                expectX(finiteVector(normal));
                writeVector(mesh, i, layout.normal, normal);
            }
            auto *p = mesh->vertices->buffer.data() + i * layout.bytes;
            if (layout.diffuse >= 0)
                qToLittleEndian<quint32>(colors.at(n), p + layout.diffuse);
            if (layout.tex >= 0) {
                writeFloat(p + layout.tex, coordinates.at(n).x());
                writeFloat(p + layout.tex + 4, coordinates.at(n).y());
            }
        }
        int face = 0;
        for (const auto &p : polygons)
            for (int k = 1; k < p.size - 1; ++k, ++face) {
                int j = 0;
                for (int i : {0, k, k + 1})
                    writeIndex(mesh->indices, face * 3 + j++, corners.at(p.start + i).position);
                qToLittleEndian<i32>(p.group, mesh->attributes.data() + face * 4);
            }
        return mesh;
    }
};
class XWriter {
    bool binary;
    QByteArray data, values;
    quint16 sequence = 0;
    template <typename T> static void little(QByteArray &array, T value) {
        char encoded[sizeof(T)];
        qToLittleEndian<T>(value, encoded);
        array.append(encoded, int(sizeof(T)));
    }
    void flush() {
        if (values.isEmpty())
            return;
        little(data, sequence);
        little<quint32>(data, values.size() / 4);
        data.append(values);
        values.clear();
        expectX(data.size() <= maxXBytes);
    }
    void scalar(quint16 kind, quint32 bits) {
        if (sequence != kind || values.size() >= 1024 * 1024)
            flush();
        sequence = kind;
        little(values, bits);
    }
    void integer(int x) {
        if (binary)
            scalar(6, quint32(x));
        else
            data.append(QByteArray::number(x));
    }
    void number(float value) {
        expectX(std::isfinite(value) && std::abs(value) <= 1.e16);
        if (binary) {
            quint32 bits;
            std::memcpy(&bits, &value, 4);
            scalar(7, bits);
        } else
            data.append(QByteArray::number(value, 'g', 9));
    }
    void sep(char c = ';') {
        if (!binary) {
            data.append(c);
            expectX(data.size() <= maxXBytes);
        }
    }
    void next(bool last) {
        sep(last ? ';' : ',');
        sep('\n');
    }
    void begin(const QByteArray &type) {
        flush();
        if (binary) {
            little<quint16>(data, 1);
            little<quint32>(data, type.size());
            data.append(type);
            little<quint16>(data, 10);
        } else
            data.append(type).append(" {\n");
    }
    void end() {
        flush();
        if (binary)
            little<quint16>(data, 11);
        else
            data.append("}\n");
    }
    void vector(const QVector3D &v) {
        for (int j = 0; j < 3; ++j) {
            number(v[j]);
            sep();
        }
    }
    void color(QVector4D v, bool alpha) {
        for (int i = 0; i < (alpha ? 4 : 3); ++i) {
            number(v[i]);
            sep();
        }
        sep();
    }
    void entries(const Asset &mesh, int offset) {
        integer(mesh->vertexCount);
        sep();
        sep('\n');
        for (int i = 0; i < mesh->vertexCount; ++i) {
            vector(vectorAt(mesh, i, offset));
            next(i + 1 == mesh->vertexCount);
        }
        integer(mesh->faceCount);
        sep();
        sep('\n');
        for (int i = 0; i < mesh->faceCount; ++i) {
            integer(3);
            sep();
            auto t = triangleAt(mesh, i);
            integer(t[0]);
            sep(',');
            integer(t[1]);
            sep(',');
            integer(t[2]);
            sep();
            next(i + 1 == mesh->faceCount);
        }
    }
    void writeMaterial(const XMaterial &item) {
        begin("Material");
        auto &m = item.value;
        color(m.diffuse, true);
        number(m.power);
        sep();
        color(m.specular, false);
        color(m.emissive, false);
        sep('\n');
        if (!item.filename.isEmpty()) {
            begin("TextureFilename");
            auto name = ansi(item.filename);
            expectX(!name.contains('\n') && !name.contains('\r') && !name.contains('\0') &&
                    name.size() <= 4096 && decode(name) == item.filename);
            if (binary) {
                little<quint16>(data, 2);
                little<quint32>(data, name.size());
                data.append(name);
                little<quint16>(data, 20);
            } else {
                name.replace("\\", "\\\\").replace("\"", "\\\"");
                data.append('"').append(name).append("\";\n");
            }
            end();
        }
        end();
    }

public:
    explicit XWriter(bool bin) : binary(bin), data(bin ? "xof 0303bin 0032" : "xof 0303txt 0032\n") {}
    QByteArray write(const Asset &mesh, const QVector<XMaterial> &materials) {
        VertexLayout l(mesh->fvf);
        expectX(l.bytes && !l.transformed && l.count <= 1 && (l.tex < 0 || l.dimensions == 2) &&
                l.point < 0 && l.specular < 0);
        begin("Mesh");
        entries(mesh, 0);
        if (l.normal >= 0) {
            begin("MeshNormals");
            entries(mesh, l.normal);
            end();
        }
        if (l.tex >= 0) {
            begin("MeshTextureCoords");
            integer(mesh->vertexCount);
            sep();
            for (int i = 0; i < mesh->vertexCount; ++i) {
                auto *p = meshVertex(mesh, i) + l.tex;
                number(readFloat(p));
                sep();
                number(readFloat(p + 4));
                sep();
                next(i + 1 == mesh->vertexCount);
            }
            end();
        }
        if (l.diffuse >= 0) {
            begin("MeshVertexColors");
            integer(mesh->vertexCount);
            sep();
            for (int i = 0; i < mesh->vertexCount; ++i) {
                QRgb pixel = qFromLittleEndian<quint32>(meshVertex(mesh, i) + l.diffuse);
                integer(i);
                sep();
                color(QVector4D(qRed(pixel), qGreen(pixel), qBlue(pixel), qAlpha(pixel)) / 255.f, true);
                next(i + 1 == mesh->vertexCount);
            }
            end();
        }
        if (!materials.isEmpty()) {
            begin("MeshMaterialList");
            integer(materials.size());
            sep();
            integer(mesh->faceCount);
            sep();
            for (int i = 0; i < mesh->faceCount; ++i) {
                auto n = groupId(mesh, i);
                expectX(n >= 0 && n < materials.size());
                integer(n);
                sep(i + 1 == mesh->faceCount ? ';' : ',');
            }
            sep('\n');
            for (const auto &m : materials)
                writeMaterial(m);
            end();
        } else
            for (int i = 0; i < mesh->faceCount; ++i)
                expectX(!groupId(mesh, i));
        end();
        expectX(data.size() <= maxXBytes);
        return data;
    }
};
bool loadMesh(Object *path, int flags, Value *device, Array *neighbors, Array *materials, Array *names,
              Value *out) {
    if (!device || !device->device || !out || (neighbors && !shapedArray(neighbors, false, false)) ||
        (materials && !recordArray(materials, 5, 15)) || (names && !shapedArray(names, true, false)))
        return false;
    QFile file(str(path));
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) || file.size() < 16 ||
        file.size() > maxXBytes)
        return false;
    auto data = file.read(maxXBytes + 1);
    if (data.size() != file.size() || data.size() > maxXBytes)
        return false;
    try {
        XReader reader(data);
        auto mesh = reader.build(device, flags);
        i32 n = reader.materials.size();
        if (materials) {
            materials->resize(false, 1, &n);
            for (int i = 0; i < n; ++i)
                if (!sceneMaterial(materials->data[size_t(i)].object, reader.materials[i].value, true))
                    return false;
        }
        if (names) {
            names->resize(false, 1, &n);
            for (int i = 0; i < n; ++i)
                if (!writeValue(&names->data[size_t(i)].object, ir::Text, reader.materials.at(i).filename))
                    return false;
        }
        if (neighbors && !integerOutput(neighbors, adjacency(mesh)))
            return false;
        return attach(out, mesh);
    } catch (const InvalidX &) {
        return false;
    }
}
bool saveMesh(Object *path, Value *model, Array *neighbors, Array *materials, int count, int format,
              Array *names) {
    auto mesh = asset(model);
    if (!validIndices(mesh) || !validAdjacency(neighbors, mesh->faceCount) ||
        (format != 0 && format != 1) || count < 0 || count > maxXMaterials ||
        !recordArray(materials, 5, 15) || !shapedArray(names, true, false) ||
        materials->data.size() < size_t(count))
        return false;
    QVector<XMaterial> entries(count);
    for (int i = 0; i < count; ++i) {
        if (!sceneMaterial(materials->data[size_t(i)].object, entries[i].value, false))
            return false;
        if (size_t(i) < names->data.size()) {
            auto *value = names->data[size_t(i)].object;
            if (value && !dynamic_cast<Text *>(value))
                return false;
            entries[i].filename = str(value);
        }
    }
    try {
        auto data = XWriter(format == 0).write(mesh, entries);
        QSaveFile file(str(path));
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
    } catch (const InvalidX &) {
        return false;
    }
}
