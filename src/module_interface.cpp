#include "dependencies.hpp"
#include "legacy.hpp"

namespace e {
namespace {
// A compiled reference contains declaration records in several independent
// tables. Keep their original ordinal, including interleaved local entries.
// These records are not the module implementation or editable project code.
const QStringList groups{"全局变量", "数据类型", "DLL命令", "常量资源"};
void append(Json &snapshot, const Str &kind, int index, const Str &text) {
    auto list = snapshot.take(kind).toArray();
    list.append(List{index, text});
    snapshot[kind] = list;
}
QMap<int, Str> blocks(const Json &snapshot, const Str &kind) {
    QMap<int, Str> result;
    for (auto record : snapshot[kind].toArray()) {
        auto pair = record.toArray();
        int pos = pair.at(0).toInt(-1);
        require(pos >= 0 && pair.at(1).isString() && !result.contains(pos), "模块接口顺序无效 " + kind);
        result.insert(pos, pair.at(1).toString());
    }
    return result;
}
} // namespace
Str legacy::declarationTable(const Str &tag) {
    if (tag == "常量" || tag == "图片" || tag == "声音")
        return "常量资源";
    return groups.contains(tag) ? tag : Str{};
}

void detachModuleInterfaces(Project &p, const Json &layout, Stats *stats) {
    auto refs = p.index["模块"].toArray();
    QMap<Str, int> files;
    QMap<Id, int> declarations;
    QVector<Json> snapshots(refs.size());
    for (int i = 0; i < refs.size(); ++i) {
        auto ref = refs.at(i).toObject();
        for (auto f : ref.take("接口源码").toArray())
            files.insert(f.toString(), i);
        for (auto n : ref.take("接口编号").toArray())
            declarations.insert(wire::id(n), i);
        refs[i] = ref;
    }
    auto sources = p.paths("源码");
    auto units = layout["程序集"].toArray();
    QSet<Str> unitFiles;
    for (int i = 0; i < units.size(); ++i) {
        auto u = units.at(i).toObject();
        auto file = u["文件"].toString();
        unitFiles.insert(file);
        if (!files.contains(file) || !sources.contains(file))
            continue;
        auto text = utf8(p.files.take(file));
        append(snapshots[files.value(file)], "程序集", i, text);
        sources.removeAll(file);
        if (stats) {
            ++stats->interfaceUnits;
            stats->interfaceMethods += u["子程序"].toArray().size();
        }
    }
    if (!declarations.isEmpty()) {
        // The module and the client can declare the same name, even in
        // the same DLL table. Associate occurrences with the saved IDs.
        QMap<Str, QHash<Str, QList<int>>> positions;
        for (auto &kind : groups) {
            int i = 0;
            for (auto row : layout[kind].toArray())
                positions[kind][row.toObject()["名称"].toString().toCaseFolded()].append(i++);
        }
        for (const auto &file : p.paths("源码")) {
            if (unitFiles.contains(file))
                continue;
            const auto &raw = p.files.value(file);
            bool crlf = raw.contains("\r\n");
            auto lines = utf8(raw).replace("\r\n", "\n").split('\n');
            QStringList output;
            bool removed = false, hasContent = false;
            for (int at = 0; at < lines.size();) {
                auto row = splitLine(lines[at], at + 1, file);
                auto kind = legacy::declarationTable(row.directive);
                if (!kind.isEmpty()) {
                    auto &pending = positions[kind][row.name().toCaseFolded()];
                    if (!pending.isEmpty()) {
                        auto position = pending.takeFirst();
                        auto id = wire::id(layout[kind].toArray().at(position).toObject()["编号"]);
                        if (declarations.contains(id)) {
                            auto begin = at++;
                            auto child = kind == "数据类型" ? "成员" : kind == "DLL命令" ? "参数" : "";
                            if (*child)
                                while (at < lines.size() &&
                                       splitLine(lines[at], at + 1, file).directive == child)
                                    ++at;
                            auto &snapshot = snapshots[declarations.value(id)];
                            append(snapshot, kind, position, lines.mid(begin, at - begin).join('\n'));
                            if (row.directive == "图片" || row.directive == "声音") {
                                auto assets = snapshot.take("资源").toArray();
                                assets.append(legacy::unfield(row.fields.value(1)));
                                snapshot["资源"] = assets;
                            }
                            removed = true;
                            continue;
                        }
                    }
                }
                if (!lines[at].trimmed().isEmpty() && row.directive != "版本")
                    hasContent = true;
                output << lines[at++];
            }
            if (!removed)
                continue;
            if (!hasContent) {
                p.files.remove(file);
                sources.removeAll(file);
            } else {
                auto bom = raw.startsWith("\xef\xbb\xbf") ? Bytes("\xef\xbb\xbf") : Bytes{};
                p.files[file] = bom + output.join(crlf ? "\r\n" : "\n").toUtf8();
            }
        }
    }
    for (int i = 0; i < refs.size(); ++i)
        if (!snapshots[i].isEmpty()) {
            auto ref = refs.at(i).toObject();
            ref["接口"] = snapshots[i];
            refs[i] = ref;
        }
    p.index["模块"] = refs;
    p.index["源码"] = List::fromStringList(sources);
}

void migrateModuleInterfaces(Project &p) {
    // An earlier .eproj included the forwarding units as ordinary .ecc
    // files. Upgrade in memory only, retaining user-selected module paths.
    auto previous = p.index.value("模块").toArray();
    bool legacy = false;
    for (auto value : previous) {
        auto ref = value.toObject();
        if (ref.contains("接口"))
            return;
        if (ref.contains("接口源码") || ref.contains("接口类型") || ref.contains("记录"))
            legacy = true;
    }
    if (!legacy)
        return;
    auto layout = p.index.value("原格式").toObject();
    if (layout.isEmpty())
        return;
    Bytes records;
    for (auto row : layout["段序"].toArray())
        if (row.toObject()["段"] == 12)
            records = wire::bytes(row.toObject()["内容"]);
    Project upgraded = p;
    upgraded.index.remove("模块");
    readModuleReferences(upgraded, layout, records);
    auto found = upgraded.index["模块"].toArray();
    if (found.isEmpty() || found.size() > previous.size())
        return;
    for (int i = 0; i < found.size(); ++i) {
        auto old = previous.at(i).toObject(), current = found.at(i).toObject();
        if (old["原路径"] != current["原路径"])
            return;
        old.remove("接口源码");
        old.remove("接口类型");
        if (current.contains("接口"))
            old["接口"] = current["接口"];
        previous[i] = old;
    }
    upgraded.index["模块"] = previous;
    p = std::move(upgraded);
}

Project moduleInterface(const Json &ref) {
    Project project;
    auto snapshot = ref["接口"].toObject();
    Str text;
    for (auto &kind : groups)
        for (auto &block : blocks(snapshot, kind))
            text += block + "\n";
    for (auto &unit : blocks(snapshot, "程序集")) {
        text += unit;
        if (!text.endsWith('\n'))
            text += '\n';
    }
    if (!text.isEmpty())
        project.add("源码", "接口.ecc", text.toUtf8());
    return project;
}

void legacy::ModuleImports::restore(const Project &p, Source &src) {
    QMap<int, Unit> units;
    QMap<Str, QMap<int, QVector<Line>>> declarations;
    for (auto value : p.index["模块"].toArray()) {
        auto ref = value.toObject();
        auto snapshot = ref["接口"].toObject();
        if (snapshot.isEmpty())
            continue;
        auto path = ref["路径"].toString();
        // Parse a single in-memory string per module, keeping the editor
        // and the LLVM frontend completely independent of forwarders.
        auto original = blocks(snapshot, "程序集");
        if (!original.isEmpty()) {
            Project buffer;
            Str source;
            for (auto &str : original) {
                source += str;
                if (!source.endsWith('\n'))
                    source += '\n';
            }
            buffer.add("源码", "接口.ecc", source.toUtf8());
            auto parsed = Source::parse(buffer);
            require(parsed.units.size() == original.size() && parsed.declarations.isEmpty(),
                    "模块程序集接口无效 " + path);
            int i = 0;
            for (auto it = original.cbegin(); it != original.cend(); ++it) {
                require(!units.contains(it.key()), "模块程序集接口位置重复 " + path);
                units.insert(it.key(), std::move(parsed.units[i++]));
            }
        }
        for (auto &kind : groups) {
            auto records = blocks(snapshot, kind);
            for (auto it = records.cbegin(); it != records.cend(); ++it) {
                auto lines = sourceLines(*it, path);
                require(!lines.isEmpty() && declarationTable(lines.first().directive) == kind,
                        "模块接口声明类型错误 " + path);
                auto &items = declarations[kind];
                require(!items.contains(it.key()), "模块声明位置重复 " + path);
                items.insert(it.key(), std::move(lines));
            }
        }
    }
    for (auto it = units.cbegin(); it != units.cend(); ++it) {
        int pos = qMin(it.key(), src.units.size());
        positions["程序集"][pos] = it.key();
        src.units.insert(pos, *it);
    }
    if (declarations.isEmpty())
        return;
    QVector<Line> result;
    QMap<Str, int> positionsForKind;
    for (auto &line : src.declarations) {
        auto kind = declarationTable(line.directive);
        if (!kind.isEmpty()) {
            auto &items = declarations[kind];
            auto &pos = positionsForKind[kind];
            while (!items.isEmpty() && items.firstKey() <= pos) {
                positions[kind][pos++] = items.firstKey();
                result += items.take(items.firstKey());
            }
            ++pos;
        }
        result.append(line);
    }
    for (auto &kind : groups) {
        const auto &items = declarations[kind];
        for (auto it = items.cbegin(); it != items.cend(); ++it) {
            positions[kind][positionsForKind[kind]++] = it.key();
            result += it.value();
        }
    }
    src.declarations = std::move(result);
}
} // namespace e
