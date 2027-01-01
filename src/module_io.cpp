#include "legacy.hpp"
#include "dependencies.hpp"
#include "preprocessor.hpp"
#include <QDateTime>
#include <QTemporaryFile>

namespace e::legacy {
namespace {
Str pathName(const Str &file, const Json &ref) {
    auto path = ref["路径"].toString();
    if (path.startsWith('$'))
        return path;
    auto installed = libraryPath(file);
    auto info = QFileInfo(file);
    if (!installed.isEmpty() &&
        info.canonicalPath() == QFileInfo(installed + "/../ecom").canonicalFilePath())
        return "$" + info.fileName();
    // Portable projects keep the module next to the original program or in
    // a subdirectory. Paths are written using the Windows separator.
    if (path.isEmpty() || QDir::isAbsolutePath(path) || path.startsWith("../"))
        return info.fileName();
    return path.replace('/', '\\');
}
Bytes fileStamp(const Str &file) {
    auto info = QFileInfo(file);
    quint64 time = (info.lastModified().toMSecsSinceEpoch() + 11644473600000LL) * 10000;
    return dword(info.size()) + dword(time) + dword(time >> 32) + dword(0);
}
// A visible field or parameter can use a non-public structure, including
// another private nested structure declared later. Carry only the types
// necessary to describe the exported interface, in original declaration order.
QSet<Str> interfaceTypes(const Source &module) {
    QMap<Str, QStringList> children;
    QStringList pending;
    Str record;
    bool dll = false;
    for (const auto &line : module.declarations) {
        auto d = line.directive;
        auto type = line.fields.value(1).toCaseFolded();
        if (d == "成员") {
            if (!record.isEmpty())
                children[record] << type;
            continue;
        }
        if (d == "参数") {
            if (dll)
                pending << type;
            continue;
        }
        record.clear();
        dll = d == "DLL命令" && line.fields.value(4).contains("公开");
        if (d == "数据类型") {
            record = line.name().toCaseFolded();
            if (line.fields.value(1).contains("公开"))
                pending << record;
        } else if (dll || (d == "全局变量" && line.fields.value(2).contains("公开")))
            pending << type;
    }
    for (const auto &unit : module.units) {
        if (unit.head.directive == "类" && !unit.head.fields.value(2).contains("公开"))
            continue;
        for (const auto &method : unit.methods) {
            if (!method.head.fields.value(2).contains("公开"))
                continue;
            pending << method.head.fields.value(1).toCaseFolded();
            for (const auto &arg : method.params)
                pending << arg.fields.value(1).toCaseFolded();
        }
    }
    QSet<Str> needed;
    while (!pending.isEmpty()) {
        auto name = pending.takeLast();
        if (name.isEmpty() || needed.contains(name))
            continue;
        needed.insert(name);
        pending += children.value(name);
    }
    return needed;
}
int findRecord(const List &order, int tag) {
    for (int i = 0; i < order.size(); ++i)
        if (order[i].toObject()["段"].toInt() == tag)
            return i;
    return -1;
}
void updateRecord(List &order, int tag, const Bytes &content) {
    int i = findRecord(order, tag);
    if (i < 0) {
        if (content.isEmpty())
            return;
        auto after = tag == 11 ? findRecord(order, 12) : -1;
        if (after < 0)
            after = findRecord(order, 8);
        i = after >= 0 ? after + 1 : order.size() - 1;
        order.insert(i, Json{{"段", tag}});
    }
    auto record = order.at(i).toObject();
    record["内容"] = bin(content);
    order[i] = record;
}
// An .e keeps both forwarding records and the name of the .ec that supplied
// them. Relocate that file without renumbering the saved interface. Keep its
// original timestamp so the old editor can detect changes to the new .ec.
void relocateRecord(Project &p, Json &ref, const Str &path) {
    const auto old = ref.value("原路径").toString();
    if (old == path)
        return;
    auto layout = p.index.value("原格式").toObject();
    auto order = layout.value("段序").toArray();
    const auto index = findRecord(order, 12), record = ref.value("记录").toInt(-1);
    require(index >= 0 && record >= 0, "旧版模块引用无法自动改名，请保留模块原路径 " + old);
    Reader reader(bytes(order.at(index).toObject()["内容"]));
    auto count = reader.u32();
    require(count <= 4096 && Id(record) < count, "原版模块记录索引无效 " + old);
    for (int i = 0; i <= record; ++i) {
        require(reader.u32() == 2, "未识别的模块记录版本 " + old);
        reader.skip(16);
        reader.skip(reader.u32());
        const int start = reader.pos;
        const auto name = reader.text();
        if (i == record) {
            require(name == old, "模块记录路径与已保存接口不符 " + old);
            reader.data.replace(start, reader.pos - start, string(path));
            break;
        }
        reader.skip(reader.u32());
        reader.skip(reader.u32());
    }
    updateRecord(order, 12, reader.data);
    layout["段序"] = order;
    p.index["原格式"] = layout;
    ref["原路径"] = path;
}
} // namespace
void ModuleImports::declare(Project &p, Source &src) {
    auto refs = p.index.value("模块").toArray();
    bool fresh = false;
    for (auto value : refs)
        if (!value.toObject().contains("原路径"))
            fresh = true;
    if (!fresh)
        return;
    auto deps = Dependencies::inspectTarget(p, MacroTarget::original());
    require(deps.legacyErrors.isEmpty(), deps.legacyErrors.join("\n"));
    QMap<Str, int> count;
    for (auto &line : src.declarations) {
        auto table = declarationTable(line.directive);
        if (!table.isEmpty())
            ++count[table];
    }
    for (auto &dep : deps.items) {
        if (dep.kind != DependencyKind::Module || !dep.owner.isEmpty())
            continue;
        auto value = refs.at(dep.key.toInt());
        auto ref = value.isString() ? Json{{"路径", value}} : value.toObject();
        if (ref.contains("原路径"))
            continue;
        require(!dep.missing(), dep.problem);
        auto it = std::find_if(deps.modules.cbegin(), deps.modules.cend(),
                               [&](const auto &m) { return m.path == dep.path; });
        require(it != deps.modules.cend(), "易模块未定位 " + dep.name);
        auto &project = it->project;
        auto module = Source::parse(project);
        Pending record;
        record.title = project.index.value("模块名称").toString(dep.name);
        record.path = pathName(dep.path, ref);
        record.stamp = fileStamp(dep.path);
        Unit plain;
        plain.head = splitLine(".程序集 __HIDDEN_TEMP_MOD__", 1, dep.name);
        auto append = [&](Unit &u) {
            record.units << src.units.size();
            stubs.insert(src.units.size());
            src.units << u;
        };
        auto needed = interfaceTypes(module);
        Str child;
        for (const auto &d : module.declarations) {
            if (!child.isEmpty() && d.directive == child) {
                src.declarations << d;
                continue;
            }
            child.clear();
            auto table = declarationTable(d.directive);
            if (table.isEmpty())
                continue;
            int visibility = d.directive == "数据类型" ? 1 : d.directive == "DLL命令" ? 4 : 2;
            if (!d.fields.value(visibility).contains("公开") &&
                !(d.directive == "数据类型" && needed.contains(d.name().toCaseFolded())))
                continue;
            auto item = d;
            // Imported types retain their public flag. The other record
            // kinds have distinct forwarding flags in the legacy tables.
            if (d.directive != "数据类型")
                item.fields[visibility].clear();
            if (d.directive == "数据类型")
                child = "成员";
            if (d.directive == "DLL命令")
                child = "参数";
            if (d.directive == "图片" || d.directive == "声音") {
                auto path = unfield(item.fields.value(1));
                require(project.paths("资源").contains(path), "易模块缺少资源 " + path);
                auto info = QFileInfo(path);
                auto dest = p.uniquePath("资源", info.completeBaseName(), "." + info.suffix());
                p.add("资源", dest, project.files.value(path));
                item.fields[1] = quote(dest);
            }
            record.declarations[table] << count[table]++;
            src.declarations << item;
        }
        for (auto &unit : module.units) {
            bool cls = unit.head.directive == "类";
            if (cls && !unit.head.fields.value(2).contains("公开"))
                continue;
            Unit klass;
            klass.head = unit.head;
            if (cls)
                klass.head.fields[2].clear();
            for (auto &method : unit.methods) {
                if (!method.head.fields.value(2).contains("公开"))
                    continue;
                Method stub;
                stub.head = method.head;
                if (!cls)
                    stub.head.fields[2].clear();
                stub.params = method.params;
                stub.body.append(splitLine({}, 0, dep.name));
                (cls ? klass : plain).methods << stub;
            }
            if (cls)
                append(klass);
        }
        if (!plain.methods.isEmpty())
            append(plain);
        require(!record.units.isEmpty() || !record.declarations.isEmpty(),
                "易模块没有可供原格式引用的公开声明 " + dep.name);
        added << record;
    }
}
void ModuleImports::markDeclarations(Json &layout) const {
    if (added.isEmpty())
        return;
    const QMap<Str, int> flags{{"全局变量", 0x200}, {"DLL命令", 4}, {"常量资源", 4}};
    for (auto it = flags.cbegin(); it != flags.cend(); ++it) {
        auto records = layout.take(it.key()).toArray();
        for (const auto &module : added)
            for (int i : module.declarations.value(it.key())) {
                auto entry = records.at(i).toObject();
                entry["标志"] = entry["标志"].toInt() | it.value();
                records[i] = entry;
            }
        layout[it.key()] = records;
    }
}
void ModuleImports::sections(List &order, const Source &src, const State &st,
                             const List &originalUnits) const {
    auto units = st.layout["程序集"].toArray();
    if (!added.isEmpty()) {
        int index = findRecord(order, 12);
        Bytes old = index < 0 ? Bytes{} : bytes(order[index].toObject()["内容"]);
        Id count = old.size() >= 4 ? qFromLittleEndian<Id>(old.constData()) : 0;
        Bytes data = dword(count + added.size()) + old.mid(4);
        for (auto &record : added) {
            QVector<Id> first, length;
            auto range = [&](Id n) {
                if (!first.isEmpty() && first.last() + length.last() == n)
                    ++length.last();
                else {
                    first << n;
                    length << 1;
                }
            };
            for (auto table : {"数据类型", "全局变量", "DLL命令", "常量资源"}) {
                auto records = st.layout[table].toArray();
                for (auto i : record.declarations.value(table))
                    range(id(records.at(i).toObject()["编号"]));
            }
            for (auto i : record.units)
                range(id(units[i].toObject()["编号"]));
            for (auto i : record.units)
                for (auto m : units[i].toObject()["子程序"].toArray())
                    range(id(m.toObject()["编号"]));
            data += dword(2) + record.stamp + string(record.title) + string(record.path) +
                    blob(pack(first)) + blob(pack(length));
        }
        updateRecord(order, 12, data);
    }
    // Preserve auxiliary rows byte-for-byte unless a known declaration
    // changed. Old projects can include unknown IDs, zeroes or duplicates.
    QSet<Id> removed;
    for (auto row : originalUnits) {
        const auto unit = row.toObject();
        // A new source project may store only method folding preferences.
        // Such a unit has no previous class ID to remove.
        if (row.isObject() && !unit.contains("编号"))
            continue;
        auto n = id(unit["编号"]);
        if ((n >> 24) == 0x49)
            removed.insert(n);
    }
    QMap<Id, Id> flags, changed;
    QVector<QPair<Id, Id>> sequence;
    int index = findRecord(order, 11);
    if (index >= 0) {
        Reader in(bytes(order[index].toObject()["内容"]));
        if (in.left() % 8)
            return;
        while (in.left()) {
            auto n = in.u32(), value = in.u32();
            sequence.append({n, value});
            flags[n] |= value;
        }
    }
    Bytes extra;
    for (int i = 0; i < units.size(); ++i) {
        auto n = id(units[i].toObject()["编号"]);
        removed.remove(n);
        auto value = flags.value(n);
        if (src.units[i].head.directive == "类") {
            value &= ~1u;
            if (src.units[i].head.fields.value(2).contains("公开"))
                value |= 1;
        }
        if (stubs.contains(i))
            value |= 2;
        if (!flags.contains(n)) {
            if (value)
                extra += dword(n) + dword(value);
        } else if (value != flags.value(n))
            changed[n] = value;
    }
    Bytes data;
    for (auto row : sequence) {
        auto n = row.first, value = row.second;
        if (removed.contains(n))
            continue;
        if (changed.contains(n)) {
            auto mask = flags.value(n) ^ changed.value(n);
            value = (value & ~mask) | (changed.value(n) & mask);
            if (!value)
                continue;
        }
        data += dword(n) + dword(value);
    }
    updateRecord(order, 11, data + extra);
}
} // namespace e::legacy

namespace e {
namespace {
void writeNew(const Str &file, const Bytes &data) {
    QTemporaryFile pending(QFileInfo(file).absolutePath() + "/.ecc-XXXXXX");
    require(pending.open() && pending.write(data) == data.size() && pending.flush(),
            "无法写入 " + file + "  " + pending.errorString());
    pending.close();
    require(pending.rename(file), "无法创建 " + file + "  " + pending.errorString());
    pending.setAutoRemove(false);
}
} // namespace
QStringList saveLegacy(const Project &source, const Str &file, const Str &libDir, LegacyFormat format,
                       bool replace) {
    // Source-native modules can be embedded directly. An imported module's
    // preserved instructions and numeric IDs belong to its original tables.
    // Export it as a real sibling .ec and let the original IDE link its API.
    require(replace || !QFileInfo::exists(file), "输出文件已存在 " + file);
    const auto refs = source.index.value("模块").toArray();
    const bool hasProjects = std::any_of(refs.begin(), refs.end(), [](QJsonValue ref) {
        return ref.toString(ref.toObject()["路径"].toString()).endsWith(".eproj", Qt::CaseInsensitive);
    });
    Project root = source;
    QStringList products, created;
    try {
        if (hasProjects) {
            auto deps = Dependencies::inspectTarget(source, MacroTarget::original());
            require(deps.preprocessingError.isEmpty(), deps.preprocessingError);
            QSet<Str> standalone;
            QMap<Str, List> references;
            references.insert({}, refs);
            for (const auto &m : deps.modules)
                references.insert(m.path, m.project.index.value("模块").toArray());
            for (const auto &d : deps.items) {
                if (d.kind != DependencyKind::Module || !d.path.endsWith(".eproj", Qt::CaseInsensitive))
                    continue;
                const auto list = references.value(d.owner);
                int i = d.key.toInt();
                if (i >= 0 && i < list.size() && list.at(i).toObject().contains("原路径"))
                    standalone.insert(d.path);
            }
            QMap<Str, Str> converted;
            auto bind = [&](Project &p, const Str &owner) {
                auto list = p.index.value("模块").toArray();
                bool changed = false;
                for (const auto &d : deps.items) {
                    if (d.kind != DependencyKind::Module || d.owner != owner || !converted.contains(d.path))
                        continue;
                    int i = d.key.toInt();
                    require(i >= 0 && i < list.size(), "模块引用在导出过程中发生变化 " + d.name);
                    auto ref = list.at(i).toObject();
                    if (ref.contains("原路径"))
                        legacy::relocateRecord(p, ref, QFileInfo(converted.value(d.path)).fileName());
                    ref["路径"] = converted.value(d.path);
                    ref["名称"] = d.name;
                    list[i] = ref;
                    changed = true;
                }
                if (changed)
                    p.index["模块"] = list;
                return changed;
            };
            auto dir = QFileInfo(file).absoluteDir();
            for (const auto &m : deps.modules) {
                if (!m.path.endsWith(".eproj", Qt::CaseInsensitive))
                    continue;
                auto child = Project::read(m.path);
                if (!bind(child, m.path) && !child.index.contains("原格式") && !standalone.contains(m.path))
                    continue;
                auto name = safeName(QFileInfo(m.path).completeBaseName());
                auto target = dir.absoluteFilePath(name + ".ec");
                if (!target.compare(QFileInfo(file).absoluteFilePath(), Qt::CaseInsensitive))
                    target = dir.absoluteFilePath(name + "_引用.ec");
                auto bytes = encodeLegacy(child, libraryPath(m.path), LegacyFormat::Module);
                if (QFileInfo::exists(target)) {
                    require(readFile(target) == bytes,
                            "已有不同内容的同名易模块，未覆盖。请另选导出目录 " + target);
                } else {
                    writeNew(target, bytes);
                    created << target;
                }
                products << target;
                converted.insert(m.path, target);
            }
            bind(root, {});
        }
        auto bytes = encodeLegacy(root, libDir, format);
        if (replace)
            saveFile(file, bytes);
        else
            writeNew(file, bytes);
    } catch (...) {
        for (const auto &path : created)
            QFile::remove(path);
        throw;
    }
    return products;
}

Stats checkLegacy(const Project &source, const Str &libDir) {
    // Exercise the same writer as F7, including any sibling modules. Do not
    // alter the user's output, even when it already contains an older build.
    QTemporaryDir scratch;
    require(scratch.isValid(), "无法创建原格式检查目录");
    const bool module = source.index["类型"] == "易模块";
    const auto format = module ? LegacyFormat::Module : LegacyFormat::Program;
    const auto path = scratch.filePath(module ? "检查.ec" : "检查.e");
    auto files = saveLegacy(source, path, libDir, format);
    files << path;
    Stats result;
    for (const auto &file : files) {
        Stats stats;
        auto bytes = readFile(file);
        const auto copy = decodeLegacy(bytes, libDir, &stats, {}, scratch.path());
        const auto name = QFileInfo(file).fileName();
        require(originalFormat(copy) == (file == path ? format : LegacyFormat::Module),
                "原格式类型不符 " + name);
        require(encodeLegacy(copy, libDir) == bytes, "原格式回读后内容不一致 " + name);
        if (file == path)
            result = stats;
    }
    return result;
}
} // namespace e
