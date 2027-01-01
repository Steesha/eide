#include "legacy.hpp"
#include "dependencies.hpp"
#include "preprocessor.hpp"
#include "support.hpp"
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QDebug>

namespace e::legacy {
Str field(const Str &s) {
    static const QRegularExpression quoteRequired("[,，\"'“”’＇\\r\\n\\x00]");
    if (s.trimmed() != s || s.contains(quoteRequired)) {
        auto data = QJsonDocument(List{s}).toJson(QJsonDocument::Compact);
        return Str::fromUtf8(data.mid(1, data.size() - 2));
    }
    return s;
}
Str unfield(const Str &s) {
    if (s.startsWith('"') || s.startsWith("“"))
        return unquote(s);
    return s;
}
Str physicalName(const Str &s, Id n) {
    return s == symbolPlaceholder(n) ? Str{} : s;
}

namespace {
const QMap<int, Str> tags{{1, "用户信息段"},
                          {2, "系统信息段"},
                          {3, "程序段"},
                          {4, "程序资源段"},
                          {5, "可丢失程序段"},
                          {6, "编辑信息段"},
                          {7, ""},
                          {8, "初始模块段"},
                          {9, "编辑信息段2"},
                          {10, "辅助信息段1"},
                          {11, "辅助信息段2"},
                          {12, "易模块记录段"},
                          {13, "易包信息段1"}};

Id checksum(const Bytes &data) {
    Id n = 0;
    int i = 0;
    for (; i <= data.size() - 4; i += 4)
        n ^= qFromLittleEndian<Id>(data.constData() + i);
    for (; i < data.size(); ++i)
        n ^= Id(uchar(data[i])) << (8 * (i % 4));
    return n;
}
Bytes sectionName(int tag) {
    auto b = toGb(tags.value(tag)).leftJustified(30, '\0');
    auto k = dword(0x7319u + (Id(tag) << 24));
    if (tag != 7)
        for (int i = 0; i < b.size(); ++i)
            b[i] = char(b[i] ^ k[(i + 1) % 4]);
    return b;
}
Bytes section(Json record, int order, const Bytes &data) {
    int tag = record["段"].toInt();
    auto name = record.contains("段名") ? bytes(record["段名"]) : sectionName(tag);
    auto end = record.contains("保留") ? bytes(record["保留"]) : Bytes(40, 0);
    int optional = record["可选"].toInt(
        (tag == 1 || tag == 5 || tag == 6 || tag == 9 || tag == 10 || tag == 11 || tag == 13) ? 1 : 0);
    auto header = dword(0x7319u + (Id(tag) << 24)) + name + word(0) + dword(record["顺序"].toInt(order)) +
                  dword(optional) + dword(checksum(data)) + dword(data.size()) + end;
    require(header.size() == 92, "段头长度无效");
    return dword(0x15117319) + dword(checksum(header)) + header + data;
}
Str segmentLabel(int tag) {
    auto s = tags.value(tag);
    return s.isEmpty() ? Str("第 %1 号段").arg(tag) : s;
}
QMap<int, Bytes> sections(const Bytes &b, Json &layout, QMap<int, int> &starts) {
    Reader r(b);
    require(r.take(8) == "CNWTEPRG", "不支持的易程序格式，需要未加密的 .e 或 .ec");
    List order;
    QMap<int, Bytes> result;
    while (r.left()) {
        auto start = r.offset();
        if (r.u32() != 0x15117319)
            fail(Str("段起始标志无效，文件位置 %1").arg(start));
        auto sum = r.u32();
        auto h = r.sub(92);
        if (checksum(h.data) != sum)
            fail(Str("段头校验失败，文件位置 %1").arg(start));
        auto n = h.u32();
        int tag = n >> 24;
        if ((n & 0xffffff) != 0x7319 || result.contains(tag))
            fail(Str("段编号无效或重复，文件位置 %1").arg(start));
        Json entry{{"段", tag}};
        auto name = h.take(30);
        if (name != sectionName(tag))
            entry["段名"] = bin(name);
        require(h.u16() == 0, "原文件使用未知的段头格式");
        auto index = h.u32();
        if (int(index) != order.size() + 1)
            entry["顺序"] = int(index);
        entry["可选"] = int(h.u32());
        auto want = h.u32();
        starts[tag] = r.offset();
        auto length = h.u32();
        if (length > Id(r.left()))
            fail(Str("%1越界，文件位置 %2，需要 %3 字节，剩余 %4 字节")
                     .arg(segmentLabel(tag))
                     .arg(r.offset())
                     .arg(length)
                     .arg(r.left()));
        auto data = r.take(length);
        if (checksum(data) != want)
            fail(Str("数据校验失败 %1，文件位置 %2").arg(segmentLabel(tag)).arg(starts[tag]));
        auto tail = h.take(40);
        if (tail != Bytes(40, 0))
            entry["保留"] = bin(tail);
        result[tag] = data;
        if (tag != 3 && tag != 4 && !data.isEmpty())
            entry["内容"] = bin(data);
        order.append(entry);
    }
    require(!order.isEmpty() && order.last().toObject()["段"].toInt() == 7 && result.contains(2) &&
                result.contains(3) && result.contains(4),
            "缺少必要的工程段");
    layout["段序"] = order;
    return result;
}
Str token(const Bytes &data) {
    return bin(QCryptographicHash::hash(data, QCryptographicHash::Sha256));
}
// Compatibility fields store only bytes which the canonical writer could not
// reproduce, for example legacy reference table order and discarded symbols.
Json differences(const Bytes &canonical, const Bytes &original) {
    if (original == canonical)
        return {};
    Json j{{"输入", token(canonical)}};
    int i = 0;
    List edits;
    while (i < original.size()) {
        if (i < canonical.size() && original[i] == canonical[i]) {
            ++i;
            continue;
        }
        int start = i;
        int same = 0;
        while (i < original.size()) {
            if (i < canonical.size() && original[i] == canonical[i])
                ++same;
            else
                same = 0;
            ++i;
            if (same >= 8)
                break;
        }
        edits.append(List{start, bin(original.mid(start, i - start - same))});
    }
    j["长度"] = original.size();
    j["差异"] = edits;
    return j;
}
Bytes restore(Bytes canonical, const Json &info) {
    if (info.isEmpty() || info["输入"] != token(canonical))
        return canonical;
    int n = info["长度"].toInt(-1);
    require(n >= 0 && n <= 256 * 1024 * 1024, "兼容字段过长");
    canonical = canonical.left(n).leftJustified(n, '\0');
    for (auto part : info["差异"].toArray()) {
        auto edit = part.toArray();
        int i = edit.at(0).toInt(-1);
        auto data = bytes(edit.at(1));
        require(i >= 0 && i <= n - data.size(), "兼容字段越界");
        canonical.replace(i, data.size(), data);
    }
    return canonical;
}
Str clean(const Str &v, Id n) {
    static const QRegularExpression invalid("[\\s,，'\"“”\\x00]");
    if (v.isEmpty() || v.contains(invalid))
        return symbolPlaceholder(n);
    return v;
}
// Section 5 starts with the last output path and an optional table of
// IDs, hashes, name offsets and NUL-terminated GB strings. Saved programs
// can still use earlier declaration IDs in their instructions. This is
// not a scope table, so declaration matching must wait for each use site.
void readRetiredNames(State &st, const Bytes &data) {
    Reader r(data);
    if (r.left() < 12)
        return;
    auto path = r.u32();
    if (path > Id(r.left() - 8))
        return;
    r.skip(path);
    auto count = r.u32(), size = r.u32();
    if (size > Id(r.left()) || count > size / 12)
        return;
    int base = r.pos + int(count * 12), end = r.pos + int(size);
    for (Id j = 0; j < count; ++j) {
        auto n = r.u32();
        switch (n >> 24) {
            case 0x04:
            case 0x05:
            case 0x06:
            case 0x15:
            case 0x16:
            case 0x25:
            case 0x35:
            case 0x52:
                break;
            default:
                continue;
        }
        if (st.names.items.contains(n))
            continue;
        auto offset = qFromLittleEndian<Id>(data.constData() + base - 4 * (count - j));
        if (offset >= Id(end - base))
            continue;
        int start = base + int(offset), limit = qMin(end - start, 1024);
        if (start > base && data[start - 1])
            continue;
        auto stop = static_cast<const char *>(std::memchr(data.constData() + start, 0, size_t(limit)));
        if (!stop)
            continue;
        auto raw = data.mid(start, int(stop - (data.constData() + start)));
        // A form's own control has no physical name. Keep this evidence
        // separate from ordinary controls, including conflicting entries.
        if ((n >> 24) == 0x06) {
            auto &old = st.names.retiredNames;
            if (!raw.isEmpty() || old.contains(n))
                old[n].clear();
            else
                old[n] = "本窗口";
            continue;
        }
        auto name = gb(raw);
        if (clean(name, n) == name && !name.startsWith("_符号_") &&
            !name.contains(QChar::ReplacementCharacter) && toGb(name) == raw) {
            auto &old = st.names.retiredNames;
            if (old.contains(n) && old[n] != name)
                old[n].clear();
            else
                old[n] = name;
        }
    }
}
Str readName(State &st, Json &meta, const Bytes &b, Id owner = 0, Id type = 0) {
    auto n = id(meta["编号"]);
    auto s = st.names.define(n, clean(gb(b), n), owner, type);
    if (toGb(physicalName(s, n)) != b)
        meta["原名"] = bin(b);
    return s;
}
Bytes encodedName(const Json &meta, const Str &s, const State *st = nullptr) {
    auto n = id(meta["编号"]);
    if (st && st->conversion == LegacyFormat::Program && s == symbolPlaceholder(n))
        return toGb(n == st->entry ? Str("_启动子程序") : s);
    auto b = bytes(meta["原名"]);
    if (meta.contains("原名") && clean(gb(b), n) == s)
        return b;
    // The outer variable was used by ID despite an identically named local.
    // Preserve the local's original bytes only while its import alias remains.
    if (((n >> 24) == 0x25 || (n >> 24) == 0x45) && meta["名称"] == s && meta.contains("同名原文")) {
        auto original = bytes(meta["同名原文"]);
        if (!original.contains('\0') && s.startsWith(gb(original) + "_"))
            return original;
    }
    return toGb(physicalName(s, n));
}
Str note(Json &m, const Bytes &b) {
    if (toGb(gb(b)) != b)
        m["原备注"] = bin(b);
    return field(gb(b));
}
Bytes writeNote(const Json &m, const Str &v) {
    auto s = unfield(v);
    if (m.contains("原备注") && gb(bytes(m["原备注"])) == s)
        return bytes(m["原备注"]);
    return toGb(s);
}
Id get(const Json &o) {
    return id(o["编号"]);
}
Json metaAt(const List &list, int index) {
    return list.at(index).toObject();
}
// Reserve exact matches before considering renames. Inserting a declaration at
// the start of a file must not shift every object ID or reassign button events.
template <typename T>
QVector<Json> alignLayout(const List &previous, const QVector<T> &current,
                          const QMap<int, int> &reserved = {}) {
    QVector<Json> records(current.size());
    QMap<Str, QList<int>> byName;
    QSet<int> used;
    for (auto it = reserved.cbegin(); it != reserved.cend(); ++it) {
        auto i = it.key(), j = it.value();
        require(i >= 0 && i < current.size() && j >= 0 && j < previous.size() && !used.contains(j),
                "模块接口记录位置无效");
        records[i] = metaAt(previous, j);
        require(records[i]["名称"] == current[i].name(), "模块接口名称与原记录不一致 " + current[i].name());
        used.insert(j);
    }
    for (int i = 0; i < previous.size(); ++i)
        if (!used.contains(i))
            byName[metaAt(previous, i)["名称"].toString().toCaseFolded()].append(i);
    for (int i = 0; i < current.size(); ++i) {
        if (!records[i].isEmpty())
            continue;
        auto &hits = byName[current[i].name().toCaseFolded()];
        if (hits.isEmpty())
            continue;
        int j = hits.takeFirst();
        used.insert(j);
        records[i] = metaAt(previous, j);
    }
    for (int i = 0; i < qMin(previous.size(), current.size()); ++i) {
        if (records[i].isEmpty() && !used.contains(i))
            records[i] = metaAt(previous, i);
    }
    return records;
}
Json ensure(State &st, Json m, int kind) {
    if (!m.contains("编号"))
        m["编号"] = double(st.allocate(kind));
    return m;
}
List readVars(State &st, Reader &r, Id owner, const Str &kind) {
    List result;
    readRecords(r, kind, [&](Id identifier, Reader &x) {
        // Some writers count the length word itself, even for just one
        // variable in an otherwise regular table. Never read across the
        // next indexed offset, and preserve this choice per declaration.
        auto size = x.u32();
        bool inclusive = size == Id(x.left()) + 4u;
        if (!inclusive) {
            x.check(size);
            require(size == Id(x.left()), Str("变量长度与索引不符，位置 %1").arg(x.offset() - 4));
        }
        auto tp = x.u32();
        int flags = x.u16(), dims = x.u8();
        QStringList dimensions;
        for (int i = 0; i < dims; ++i)
            dimensions << Str::number(x.u32());
        Json v{{"编号", double(identifier)}, {"标志", flags}, {"类型", double(tp)}};
        if (inclusive)
            v["长度含头"] = true;
        auto name = readName(st, v, x.zero(), owner, tp);
        v["名称"] = name;
        v["数组"] = dimensions.join(",");
        v["备注"] = note(v, x.zero());
        // Some newer writers append an extension after the NUL-terminated
        // comment (including four zero bytes on imported module parameters).
        // The enclosing table already bounds this record. Keep the suffix
        // attached to its declaration, including when declarations move.
        if (x.left())
            v["附加数据"] = bin(x.take(x.left()));
        result.append(v);
    });
    return result;
}
// The original format assigns a different visibility bit to each kind of
// declaration. Bit 1 on a parameter/member is the by-reference flag.
constexpr int publicGlobal = 0x100, publicRecord = 0x01;
Str varText(const State &st, const Json &v, const Str &tag) {
    QStringList flags;
    int f = v["标志"].toInt();
    auto name = v["名称"].toString(), tp = st.names.type(id(v["类型"])), doc = v["备注"].toString();
    if (tag == "参数") {
        if (f & 2)
            flags << "参考";
        if (f & 4)
            flags << "可空";
        if (f & 8)
            flags << "数组";
        return declaration(tag, {name, tp, flags.join(" "), doc});
    }
    auto dims = v["数组"].toString();
    if (!dims.isEmpty())
        dims = "\"" + dims + "\"";
    if (tag == "全局变量") {
        return declaration(tag, {name, tp, (f & publicGlobal) ? "公开" : "", dims, doc});
    }
    if (tag == "成员")
        return declaration(tag, {name, tp, (f & 2) ? "参考" : "", dims, doc});
    return declaration(tag, {name, tp, (f & 1) ? "静态" : "", dims, doc});
}
List identifiers(const List &fields) {
    List names;
    for (auto f : fields) {
        auto v = f.toObject();
        for (auto key : {"备注", "类型"})
            v.remove(key);
        names.append(v);
    }
    return names;
}
void readLibraries(State &st, Project &p, Reader &r, const Str &folder,
                   const QMap<Str, Library> &resolved) {
    auto &layout = st.layout;
    st.next = r.u32();
    layout["最后编号"] = double(st.next);
    int from = r.pos;
    r.skip(4);
    for (int i = 0; i < 3; ++i)
        r.blob();
    layout["库统计"] = bin(r.data.mid(from, r.pos - from));
    int count = r.u16();
    for (int i = 0; i < count; ++i) {
        auto raw = r.blob();
        auto parts = gb(raw).split('\r');
        auto n = parts.value(0);
        Json ref{{"名称", n},
                 {"标识", parts.value(1)},
                 {"版本", parts.value(2) + "." + parts.value(3)},
                 {"说明", parts.value(4)}};
        auto lib = resolved.contains(n) ? resolved[n] : legacyLibrary(p, ref, folder);
        // Keep the wire identity even if the SDK is missing or was renamed.
        if (!parts.value(1).isEmpty())
            lib.guid = parts.value(1);
        st.names.libs.append(lib);
        if (parts.size() > 5)
            ref["附加信息"] = parts.mid(5).join("\r");
        if (parts.size() < 5 || toGb(gb(raw)) != raw)
            ref["原值"] = bin(raw);
        p.add("支持库", p.uniquePath("支持库", n, ".elib"), dump(ref));
    }
    from = r.pos;
    r.skip(8);
    r.blob();
    r.blob();
    layout["程序配置"] = bin(r.data.mid(from, r.pos - from));
}
Bytes writeLibraries(State &st, const Project &p, const Str &folder) {
    Bytes records, cmd, types, constants;
    for (auto &path : p.paths("支持库")) {
        auto j = json(p.files[path]);
        auto n = j["名称"].toString(), g = j["标识"].toString();
        auto versions = j["版本"].toString().split('.');
        auto lib = legacyLibrary(p, j, folder);
        lib.applyReferences(j["引用"].toObject());
        st.names.libs.append(lib);
        Str ref = QStringList{n, g, versions.value(0), versions.value(1), j["说明"].toString()}.join("\r");
        if (j.contains("附加信息"))
            ref += "\r" + j["附加信息"].toString();
        records += blob(j.contains("原值") ? bytes(j["原值"]) : toGb(ref));
        cmd += dword(lib.commands.size());
        types += word(lib.types.size());
        constants += word(lib.constants.size());
    }
    require(st.names.libs.size() <= 65535, "支持库数量超过原格式上限");
    auto fields = dword(0x030bef3f) + blob(cmd) + blob(types) + blob(constants);
    if (st.layout.contains("库统计")) {
        Reader saved(bytes(st.layout["库统计"]));
        auto prefix = saved.take(4);
        auto oldCmd = saved.blob(), oldTypes = saved.blob(), oldConstants = saved.blob();
        if (oldCmd.size() < cmd.size() && oldTypes.size() * 2 == oldCmd.size() &&
            oldConstants.size() == oldTypes.size()) {
            fields = prefix + blob(oldCmd + cmd.mid(oldCmd.size())) +
                     blob(oldTypes + types.mid(oldTypes.size())) +
                     blob(oldConstants + constants.mid(oldConstants.size()));
        } else
            fields = saved.data;
    }
    auto config = st.layout.contains("程序配置") ? bytes(st.layout["程序配置"]) : Bytes(16, 0);
    return fields + word(st.names.libs.size()) + records + config;
}

struct Procedure {
    Json record;
    Str name, doc;
    Id ret;
    List locals, params;
    Code body;
};
struct Module {
    Json record;
    Str name, doc;
    List vars;
};
struct Declarations {
    List globals, types, dlls, resources;
    Bytes tail;
};
// Some module compilers move private names into an otherwise empty note.
// Recognize only the complete marker on an anonymous declaration. A literal
// note in an .e, a named row, and malformed text must survive as user data.
bool markerName(const Str &name) {
    if (name.isEmpty() || name.startsWith("_符号_"))
        return false;
    const auto t = Lexer(name).next();
    return t.kind == TokenKind::Identifier && t.raw == name;
}
QPair<Str, Str> readHeading(State &st, Json &meta, Reader &r, bool compiled, Id owner = 0, Id type = 0) {
    const auto raw = r.blob();
    const auto doc = r.blob();
    if (compiled && raw.isEmpty() && doc.startsWith(owner ? "_-@S<" : "_-@M<") && doc.endsWith('>')) {
        const auto data = doc.mid(5, doc.size() - 6);
        const auto name = gb(data);
        if (markerName(name) && toGb(name) == data) {
            meta["模块名称标记"] = true;
            return {st.names.define(get(meta), name, owner, type), {}};
        }
    }
    return {readName(st, meta, raw, owner, type), note(meta, doc)};
}
Bytes writeHeading(const State &st, const Json &meta, const Str &name, const Str &doc, bool hidden,
                   bool method) {
    const bool marked =
        st.conversion == LegacyFormat::Preserve && meta["模块名称标记"].toBool() && doc.isEmpty();
    if ((hidden || marked) && markerName(name))
        return dword(0) + string(Str(method ? "_-@S<" : "_-@M<") + name + ">");
    if (hidden)
        return Bytes(8, 0);
    return blob(encodedName(meta, name, &st)) + blob(writeNote(meta, doc));
}
void readCode(State &st, Reader &r, QVector<Module> &mods, QVector<Procedure> &subs, Declarations &decl,
              bool compiled) {
    Directory units(r);
    st.layout["程序集指针"] = bin(units.pointers);
    for (auto n : units.ids) {
        Json v{{"编号", double(n)}, {"窗口", double(r.u32())}, {"基类", double(r.u32())}};
        if ((id(v["基类"]) >> 24) == 0x49)
            st.names.baseClasses[n] = id(v["基类"]);
        auto [name, doc] = readHeading(st, v, r, compiled);
        auto order = r.blob();
        v["方法顺序"] = bin(order);
        auto variables = readVars(st, r, n, "程序集变量");
        mods.append({v, name, doc, variables});
    }
    Directory methods(r);
    st.layout["子程序指针"] = bin(methods.pointers);
    st.layout["子程序顺序"] = bin(pack(methods.ids));
    const QSet<Id> liveUnits(units.ids.cbegin(), units.ids.cend());
    QHash<Id, Id> listedIn;
    for (auto n : methods.ids) {
        const auto storedOwner = r.u32();
        const int start = r.pos;
        auto owner = storedOwner;
        if (!liveUnits.contains(owner)) {
            // A method moved between classes can retain the deleted class ID
            // in its header. Only the exact method ID in one surviving unit's
            // directory can establish a new owner. Never guess by name.
            if (listedIn.isEmpty()) {
                for (const auto &unit : mods) {
                    for (auto method : numbers(bytes(unit.record["方法顺序"]))) {
                        if (listedIn.contains(method))
                            listedIn[method] = 0;
                        else
                            listedIn.insert(method, get(unit.record));
                    }
                }
            }
            owner = listedIn.value(n);
            require(owner && (!storedOwner || owner >> 24 == storedOwner >> 24),
                    "子程序 " + hex(n) + " 的所属程序集 " + hex(storedOwner) +
                        " 不存在，无法从方法目录唯一确定归属");
        }
        auto flags = r.u32(), ret = r.u32();
        Json v{{"编号", double(n)}, {"所属", double(owner)}, {"标志", double(flags)}};
        auto [name, doc] = readHeading(st, v, r, compiled, owner, ret);
        if ((owner >> 24) == 0x49 && !(flags & 8))
            st.names.privateMethods.insert(n);
        auto locals = readVars(st, r, n, "局部变量"), params = readVars(st, r, n, "参数");
        auto &optional = st.names.optionalParameters[n];
        for (auto param : params)
            optional.append(bool(param.toObject()["标志"].toInt() & 4));
        auto body = Code::read(r);
        if (owner != storedOwner) {
            v["原所属"] = double(storedOwner);
            v["归属核对"] = token(dword(owner) + r.data.mid(start, r.pos - start));
        }
        subs.append({v, name, doc, ret, locals, params, body});
    }
    decl.globals = readVars(st, r, 0, "全局变量");
    Directory types(r);
    st.layout["类型指针"] = bin(types.pointers);
    for (auto n : types.ids) {
        Json t{{"编号", double(n)}, {"标志", double(r.u32())}};
        t["名称"] = readName(st, t, r.blob());
        t["备注"] = note(t, r.blob());
        t["成员"] = readVars(st, r, n, "数据类型成员");
        decl.types.append(t);
    }
    Directory dlls(r);
    st.layout["DLL指针"] = bin(dlls.pointers);
    for (auto n : dlls.ids) {
        auto flags = r.u32(), ret = r.u32();
        Json t{{"编号", double(n)}, {"标志", double(flags)}, {"类型", double(ret)}};
        t["名称"] = readName(st, t, r.blob(), 0, ret);
        t["备注"] = note(t, r.blob());
        auto lib = r.blob(), entry = r.blob();
        t["库"] = quote(gb(lib));
        t["入口"] = quote(gb(entry));
        if (toGb(gb(lib)) != lib)
            t["原库"] = bin(lib);
        if (toGb(gb(entry)) != entry)
            t["原入口"] = bin(entry);
        t["参数"] = readVars(st, r, n, "DLL 命令参数");
        decl.dlls.append(t);
    }
    st.layout["程序保留"] = bin(r.take(r.left()));
    st.stats.units = mods.size();
    st.stats.methods = subs.size();
}
} // namespace

namespace {
void readResources(State &st, Project &p, Reader &r, Declarations &d) {
    readTable(r, "常量或资源", [&](Id n, Reader &x) {
        Json v{{"编号", double(n)}, {"标志", x.u16()}};
        v["名称"] = readName(st, v, x.zero());
        v["备注"] = note(v, x.zero());
        if ((n >> 24) == 0x18) {
            int start = x.pos;
            auto text = literal(x, x.u8());
            auto raw = x.data.mid(start, x.pos - start);
            v["值"] = text;
            try {
                auto encoded = text.isEmpty() ? Bytes("\x16") : encodeLiteral(expression(text));
                if (encoded != raw)
                    v["原常量"] = bin(raw);
            } catch (const Error &) {
                v["原常量"] = bin(raw);
            }
        } else {
            auto path = addResource(p, v["名称"].toString(), x.blob());
            v["值"] = quote(path);
            ++st.stats.resources;
        }
        // An optional trailing word belongs to the record, not to the
        // literal or asset. Do not leak it into the extracted resource.
        if (x.left() == 4)
            v["附加数据"] = bin(x.take(4));
        d.resources.append(v);
    });
    st.layout["资源保留"] = bin(r.take(r.left()));
}
void globalText(State &st, Project &p, const Declarations &d) {
    auto add = [&](const Str &name, const QStringList &lines) {
        if (!lines.isEmpty())
            p.add("源码", p.uniquePath("源码", name, ".ecc"),
                  (".版本 2\n" + lines.join('\n') + "\n").toUtf8());
    };
    QStringList lines;
    for (auto item : d.globals)
        lines << varText(st, item.toObject(), "全局变量");
    st.layout["全局变量"] = identifiers(d.globals);
    add("全局变量", lines);
    lines.clear();
    List layout;
    for (auto item : d.types) {
        auto t = item.toObject();
        lines << declaration("数据类型",
                             {t["名称"].toString(), t["标志"].toInt() & publicRecord ? "公开" : "",
                              t.take("备注").toString()});
        auto fields = t["成员"].toArray();
        for (auto f : fields)
            lines << varText(st, f.toObject(), "成员");
        t["成员"] = identifiers(fields);
        layout.append(t);
    }
    st.layout["数据类型"] = layout;
    add("数据类型", lines);
    lines.clear();
    layout = List{};
    for (auto item : d.dlls) {
        auto m = item.toObject();
        lines << declaration("DLL命令", {m["名称"].toString(), st.names.type(id(m.take("类型"))),
                                         m.take("库").toString(), m.take("入口").toString(),
                                         m["标志"].toInt() & 2 ? "公开" : "", m.take("备注").toString()});
        auto params = m["参数"].toArray();
        for (auto f : params)
            lines << varText(st, f.toObject(), "参数");
        m["参数"] = identifiers(params);
        layout.append(m);
    }
    st.layout["DLL命令"] = layout;
    add("DLL命令", lines);
    lines.clear();
    layout = List{};
    for (auto item : d.resources) {
        auto v = item.toObject();
        auto tag = (get(v) >> 24) == 0x18   ? (v["标志"].toInt() & 0x10 ? "长文本" : "常量")
                   : (get(v) >> 24) == 0x28 ? "图片"
                                            : "声音";
        lines << declaration(tag, {v["名称"].toString(), v.take("值").toString(),
                                   v["标志"].toInt() & 2 ? "公开" : "", v.take("备注").toString()});
        layout.append(v);
    }
    st.layout["常量资源"] = layout;
    add("常量资源", lines);
}
Str bodyText(const QVector<Line> &body) {
    QStringList lines;
    for (auto &l : body)
        lines << l.text + "\t" + l.comment;
    return lines.join('\n');
}
void rememberCode(State &st, Json &m, const Procedure &sub, const QVector<Str> &body, const Str &file) {
    QVector<Line> source;
    for (auto &line : body)
        source.append(splitLine(line, source.size() + 1, file));
    try {
        auto attributes = m["行属性"].toArray();
        if (!attributes.isEmpty())
            m["源码核对"] = token(bodyText(source).toUtf8());
        auto canonical = Code::encode(source, st.names, attributes);
        auto check = [&](const Str &key, const Bytes &a, const Bytes &b) {
            if (a != b)
                m[key] = differences(a, b);
        };
        check("索引", canonical.lines, sub.body.lines);
        check("块", canonical.blocks, sub.body.blocks);
        check("命令引用", canonical.methods, sub.body.methods);
        check("变量引用", canonical.vars, sub.body.vars);
        check("常量引用", canonical.constants, sub.body.constants);
        check("指令", canonical.data, sub.body.data);
        if (m.contains("指令")) {
            // Byte offsets in all five tables refer to the same instruction
            // stream. Only restore them together if that stream still matches.
            m["编码核对"] = token(canonical.pack());
            ++st.stats.preserved;
            if (qEnvironmentVariableIsSet("ECC_TRACE_CODE")) {
                auto &a = canonical.data;
                auto &b = sub.body.data;
                int i = 0;
                while (i < qMin(a.size(), b.size()) && a[i] == b[i])
                    ++i;
                auto lines = numbers(canonical.lines);
                int start =
                    qMax(0, int(std::upper_bound(lines.begin(), lines.end(), i) - lines.begin()) - 1);
                qInfo().noquote() << "DIFF" << (i - int(lines.value(start))) << a.size() << b.size()
                                  << a.mid(i, 10).toHex() << b.mid(i, 10).toHex() << file << sub.name
                                  << body.value(start).left(120);
            }
        }
    } catch (const Error &error) {
        if (qEnvironmentVariableIsSet("ECC_TRACE_CODE")) {
            int line = error.message.section("  ", 0, 0).section(':', -1).toInt() - 1;
            qInfo().noquote() << "KEEP" << error.message << sub.name << body.value(line).left(160);
        }
        // Only used for code containing unresolved native extensions. Refuse
        // to reuse the bytes once the visible source has been edited.
        m["原指令"] = bin(sub.body.pack());
        m["源码核对"] = token(bodyText(source).toUtf8());
        ++st.stats.preserved;
    }
}
QStringList guardLegacyCode(const QVector<Str> &body, const QSet<int> &x86) {
    if (x86.isEmpty())
        return body.toList();
    QStringList result;
    Str indent;
    for (int i = 0; i < body.size(); ++i) {
        if (x86.contains(i) && !x86.contains(i - 1)) {
            int pos = 0;
            while (pos < body[i].size() && body[i][pos].isSpace())
                ++pos;
            indent = body[i].left(pos);
            result << indent + legacyX86Guard;
        }
        result << body[i];
        if (x86.contains(i) && !x86.contains(i + 1))
            result << indent + "#如果结束";
    }
    return result;
}
// IDs in compiled instructions can distinguish two variables that bare
// .ecc names cannot. Only disambiguate a local when the outer variable is
// actually referenced in this method. Ordinary lexical shadowing stays as is.
bool disambiguateLocals(Symbols &names, List &vars, const QSet<Str> &outer, const Str &suffix) {
    bool changed = false;
    for (int i = 0; i < vars.size(); ++i) {
        auto v = vars[i].toObject();
        const auto name = v["名称"].toString(), key = name.toCaseFolded();
        if (!outer.contains(key))
            continue;
        auto n = get(v);
        if (names.item(n).owner != names.method || names.scoped.contains({names.method, n}) ||
            ((n >> 24) != 0x25 && (n >> 24) != 0x45))
            continue;
        const auto base = name + "_" + suffix;
        auto alias = base;
        for (int j = 2; names.lookup.contains(alias.toCaseFolded()); ++j)
            alias = base + Str::number(j);
        v["同名原文"] = bin(encodedName(v, name));
        v["名称"] = alias;
        vars[i] = v;
        names.lookup.remove(key, n);
        names.items[n].name = alias;
        names.lookup.insert(alias.toCaseFolded(), n);
        changed = true;
    }
    return changed;
}
void sourceText(State &st, Project &p, const QVector<Module> &mods, const QVector<Procedure> &subs) {
    List units;
    QMap<Id, const Procedure *> byId;
    QMap<Id, QVector<Id>> byOwner;
    for (const auto &sub : subs) {
        auto n = get(sub.record);
        byId.insert(n, &sub);
        byOwner[id(sub.record["所属"])].append(n);
    }
    QSet<Id> publicClasses;
    for (auto entry : st.layout["段序"].toArray()) {
        auto obj = entry.toObject();
        if (obj["段"] != 11)
            continue;
        Reader in(bytes(obj["内容"]));
        while (in.left() >= 8) {
            auto n = in.u32();
            if (in.u32() & 1)
                publicClasses.insert(n);
        }
    }
    for (auto &mod : mods) {
        auto meta = mod.record;
        st.names.unit = get(meta);
        auto base = id(meta["基类"]);
        auto file = p.uniquePath("源码", mod.name, ".ecc");
        QStringList lines{".版本 2"};
        lines << declaration((st.names.unit >> 24) == 0x49 ? "类" : "程序集",
                             {mod.name, base != 0 && base != 0xffffffff ? st.names.name(base) : Str{},
                              publicClasses.contains(st.names.unit) ? "公开" : "", mod.doc});
        for (auto item : mod.vars)
            lines << varText(st, item.toObject(), "程序集变量");
        meta["变量"] = identifiers(mod.vars);
        meta["名称"] = mod.name;
        meta["文件"] = file;
        List methods;
        // The global method directory is storage order. The assembler's own
        // list is the order users see and edit in the original IDE.
        auto order = numbers(bytes(meta["方法顺序"]));
        auto storage = byOwner.value(st.names.unit);
        QSet<Id> present(storage.begin(), storage.end());
        if (order.size() != storage.size() || present != QSet<Id>(order.begin(), order.end())) {
            order = storage;
            meta["顺序缺失"] = true;
        }
        for (auto number : order) {
            const auto &sub = *byId.value(number);
            auto m = sub.record;
            st.names.method = get(m);
            m["名称"] = sub.name;
            lines << declaration(
                "子程序", {sub.name, st.names.type(sub.ret), m["标志"].toInt() & 8 ? "公开" : "", sub.doc});
            auto params = sub.params, locals = sub.locals;
            List attributes;
            QSet<int> x86;
            QSet<Str> outer;
            const auto before = st.stats;
            auto body = sub.body.decode(st.names, st.stats, attributes, x86,
                                        params.isEmpty() && locals.isEmpty() ? nullptr : &outer);
            if (!outer.isEmpty()) {
                bool renamed = disambiguateLocals(st.names, locals, outer, "局部");
                renamed |= disambiguateLocals(st.names, params, outer, "参数");
                if (renamed) {
                    st.stats = before;
                    attributes = {};
                    x86.clear();
                    body = sub.body.decode(st.names, st.stats, attributes, x86);
                }
            }
            for (auto item : params)
                lines << varText(st, item.toObject(), "参数");
            for (auto item : locals)
                lines << varText(st, item.toObject(), "局部变量");
            m["参数"] = identifiers(params);
            m["变量"] = identifiers(locals);
            if (!attributes.isEmpty())
                m["行属性"] = attributes;
            // Keep malformed legacy source and comment bytes representable as
            // a single valid line; the original encoding remains reversible.
            for (auto &str : body) {
                try {
                    require(!str.contains('\n') && !str.contains('\r') && !str.contains(QChar::Null),
                            "换行");
                    splitLine(str, 1, file);
                } catch (const Error &) {
                    str = ".未解码 0  ' " + quote(str);
                    ++st.stats.undecoded;
                }
            }
            // Keep the original line numbers and patch tables relative to
            // the body that will be re-created after Win32 preprocessing.
            rememberCode(st, m, sub, body, file);
            lines += guardLegacyCode(body, x86);
            methods.append(m);
        }
        st.names.method = 0;
        meta["子程序"] = methods;
        units.append(meta);
        p.add("源码", file, (lines.join('\n') + "\n").toUtf8());
    }
    st.layout["程序集"] = units;
}

struct Globals {
    QVector<Line> vars, res, types, dlls;
    QVector<QVector<Line>> fields, args;
    explicit Globals(const Source &source) {
        for (auto &l : source.declarations) {
            if (l.directive == "全局变量")
                vars.append(l);
            else if (l.directive == "数据类型") {
                types.append(l);
                fields.append(QVector<Line>{});
            } else if (l.directive == "成员" && !fields.isEmpty())
                fields.last().append(l);
            else if (l.directive == "DLL命令") {
                dlls.append(l);
                args.append(QVector<Line>{});
            } else if (l.directive == "参数" && !args.isEmpty())
                args.last().append(l);
            else if (l.directive == "常量" || l.directive == "图片" || l.directive == "声音")
                res.append(l);
            else
                l.error("无法写入该声明");
        }
    }
};
List assignVars(State &st, Id owner, const QVector<Line> &lines, List previous, int kind,
                const QMap<int, int> &reserved = {}) {
    List result;
    auto old = alignLayout(previous, lines, reserved);
    for (int i = 0; i < lines.size(); ++i) {
        auto meta = ensure(st, old[i], kind);
        const auto &f = lines[i].fields;
        auto type = st.names.findType(f.value(1));
        st.names.define(get(meta), f.value(0), owner, type);
        result.append(meta);
    }
    return result;
}
// Blank editor rows have numeric IDs too. Never discard the anonymous
// symbols of a previously compiled module, or a placeholder still in use.
bool emptyRow(const State &st, const Json &meta, const Line &line) {
    return !st.keepPlaceholders && st.strips(get(meta)) && line.name().startsWith("_符号_") &&
           encodedName(meta, line.name(), &st).isEmpty() &&
           !st.referencedPlaceholders.contains(line.name().toCaseFolded());
}
Bytes writeVars(const QVector<Line> &lines, const List &layout, const State &st,
                bool privateScope = false) {
    Table out;
    for (int i = 0; i < lines.size(); ++i) {
        auto j = metaAt(layout, i);
        auto tag = lines[i].directive;
        auto f = lines[i].fields;
        int flags = j["标志"].toInt();
        auto attrs = f.value(2);
        if ((tag == "局部变量" || tag == "程序集变量") && f.value(1).isEmpty() && attrs.isEmpty() &&
            f.value(3).isEmpty() && emptyRow(st, j, lines[i]))
            continue;
        int doc = 4;
        auto dims = j["数组"].toString();
        if (tag == "参数") {
            if (st.strips(get(j)))
                flags &= ~1;
            flags = (flags & ~14) | (attrs.contains("参考") ? 2 : 0) | (attrs.contains("可空") ? 4 : 0) |
                    (attrs.contains("数组") ? 8 : 0);
            doc = 3;
        } else {
            if (tag == "局部变量" && st.strips(get(j))) {
                if (attrs.contains("静态"))
                    continue; // serialized in the module global table
                flags &= ~14;
            }
            if (tag == "成员")
                flags = (flags & ~2) | (attrs.contains("参考") ? 2 : 0);
            else if (tag == "全局变量")
                flags = (flags & ~publicGlobal) | (attrs.contains("公开") ? publicGlobal : 0);
            else
                flags = (flags & ~1) | (attrs.contains("静态") ? 1 : 0);
            dims = unfield(f.value(3));
        }
        auto dimensions = dims.split(',', Qt::SkipEmptyParts);
        require(dimensions.size() <= 255, "数组维数过多");
        auto type = st.names.findType(f.value(1));
        if (!type && st.conversion == LegacyFormat::Module)
            type = basicId("整数型");
        Bytes data = dword(type) + word(flags) + char(dimensions.size());
        for (auto &d : dimensions) {
            bool ok;
            data += dword(d.toUInt(&ok));
            if (!ok)
                lines[i].error("数组定义错误");
        }
        if (st.strips(get(j)) &&
            (tag == "局部变量" || privateScope || (tag == "全局变量" && !(flags & publicGlobal))))
            data += Bytes(2, 0);
        else
            data += encodedName(j, f.value(0), &st) + '\0' + writeNote(j, f.value(doc)) + '\0';
        if (j.contains("附加数据"))
            data += bytes(j["附加数据"]);
        out.append({get(j), data, j["长度含头"].toBool()});
    }
    return table(out);
}
void registerDecls(State &st, const Source &src, const Globals &g, const Project &p,
                   const ModuleImports &imports) {
    List units, types, dlls, res;
    QSet<Str> windowUnits;
    QSet<Id> windowIds;
    for (auto &file : p.paths("窗口")) {
        auto form = json(p.files[file]);
        windowUnits.insert(form["程序集"].toString().toCaseFolded());
        if (form.contains("程序集编号"))
            windowIds.insert(id(form["程序集编号"]));
    }
    auto old = alignLayout(st.layout["程序集"].toArray(), src.units, imports.positions.value("程序集"));
    auto oldTypes =
        alignLayout(st.layout["数据类型"].toArray(), g.types, imports.positions.value("数据类型"));
    auto oldRes = alignLayout(st.layout["常量资源"].toArray(), g.res, imports.positions.value("常量资源"));
    auto oldDlls = alignLayout(st.layout["DLL命令"].toArray(), g.dlls, imports.positions.value("DLL命令"));
    for (int i = 0; i < src.units.size(); ++i) {
        auto &u = src.units[i];
        auto m = old[i];
        auto previous = m.contains("编号") ? get(m) : Id{};
        bool wasClass = (previous >> 24) == 0x49;
        bool isClass = u.head.directive == "类";
        bool window = windowUnits.contains(u.name().toCaseFolded()) ||
                      (previous && (windowIds.contains(previous) || (previous >> 24) == 0x19));
        if (isClass && window && !wasClass)
            u.head.error("窗口程序集不能转换为类 " + u.name());
        // The high byte of the ID encodes the declaration kind. Positional
        // matching after a rename or #if must never silently change it back.
        if (previous && isClass != wasClass)
            m = {};
        int kind = isClass ? 0x49 : window ? 0x19 : 0x09;
        m = ensure(st, m, kind);
        st.names.define(get(m), u.name());
        units.append(m);
    }
    for (int i = 0; i < g.types.size(); ++i) {
        auto t = ensure(st, oldTypes[i], 0x41);
        st.names.define(get(t), g.types[i].fields[0]);
        types.append(t);
    }
    for (int i = 0; i < g.res.size(); ++i) {
        auto &l = g.res[i];
        int k = l.directive == "常量" ? 0x18 : l.directive == "图片" ? 0x28 : 0x38;
        auto r = ensure(st, oldRes[i], k);
        if (int(get(r) >> 24) != k)
            r = ensure(st, {}, k);
        st.names.define(get(r), l.fields[0]);
        res.append(r);
    }
    for (int i = 0; i < g.dlls.size(); ++i) {
        auto t = ensure(st, oldDlls[i], 10);
        st.names.define(get(t), g.dlls[i].fields[0]);
        t["参数"] = assignVars(st, get(t), g.args[i], t["参数"].toArray(), 0x45);
        dlls.append(t);
    }
    for (int i = 0; i < g.types.size(); ++i) {
        auto m = metaAt(types, i);
        m["成员"] = assignVars(st, get(m), g.fields[i], m["成员"].toArray(), 0x35);
        types[i] = m;
    }
    st.layout["数据类型"] = types;
    st.layout["常量资源"] = res;
    st.layout["DLL命令"] = dlls;
    st.layout["全局变量"] =
        assignVars(st, 0, g.vars, st.layout["全局变量"].toArray(), 5, imports.positions.value("全局变量"));
    imports.markDeclarations(st.layout);
    for (auto &pending : imports.added)
        for (int i : pending.units) {
            auto m = metaAt(units, i);
            List methods;
            for (auto &proc : src.units[i].methods)
                methods.append(
                    Json{{"编号", double(st.allocate(4))}, {"名称", proc.name()}, {"标志", 128}});
            m["子程序"] = methods;
            units[i] = m;
        }
    for (int i = 0; i < src.units.size(); ++i) {
        auto &u = src.units[i];
        auto m = metaAt(units, i);
        const auto parent = u.head.fields.value(1);
        if (!parent.isEmpty())
            st.names.baseClasses[get(m)] = st.names.find(parent, 0, 0x49);
        m["变量"] = assignVars(st, get(m), u.fields, m["变量"].toArray(), 0x15);
        List subs;
        auto prev = alignLayout(m["子程序"].toArray(), u.methods);
        for (int j = 0; j < u.methods.size(); ++j) {
            auto &method = u.methods[j];
            auto sub = ensure(st, prev[j], 4);
            st.names.define(get(sub), method.name(), get(m),
                            st.names.findType(method.head.fields.value(1)));
            if (u.head.directive == "类" && !method.head.fields.value(2).contains("公开"))
                st.names.privateMethods.insert(get(sub));
            sub["参数"] = assignVars(st, get(sub), method.params, sub["参数"].toArray(), 0x25);
            sub["变量"] = assignVars(st, get(sub), method.locals, sub["变量"].toArray(), 0x25);
            subs.append(sub);
        }
        m["子程序"] = subs;
        units[i] = m;
    }
    st.layout["程序集"] = units;
    if (st.conversion == LegacyFormat::Module) {
        // Forwarded declarations are required to link a nested .ec. Their
        // names are part of the saved interface even if not re-exported.
        auto remember = [&](const Str &kind, int row) {
            st.moduleInterfaces.insert(get(metaAt(st.layout.value(kind).toArray(), row)));
        };
        for (auto t = imports.positions.cbegin(); t != imports.positions.cend(); ++t)
            for (int row : t.value().keys())
                remember(t.key(), row);
        for (const auto &pending : imports.added) {
            for (int row : pending.units)
                remember("程序集", row);
            for (auto t = pending.declarations.cbegin(); t != pending.declarations.cend(); ++t)
                for (int row : t.value())
                    remember(t.key(), row);
        }
    }
}

// The original module loader expects anonymous storage for static locals
// in its global table. Keep lexical lookup local while encoding each body.
void prepareModuleStorage(State &st, const Source &src, Globals &g) {
    if (st.conversion != LegacyFormat::Module)
        return;
    const auto units = st.layout["程序集"].toArray();
    QMap<Id, QPair<Line, Json>> moved;
    for (int i = 0; i < src.units.size(); ++i) {
        const auto methods = metaAt(units, i)["子程序"].toArray();
        const auto &unit = src.units[i];
        for (int k = 0; k < unit.methods.size(); ++k) {
            const auto &method = unit.methods[k];
            for (const auto &line : method.body) {
                if (line.directive == "未解码")
                    st.keepPlaceholders = true;
                if (!line.text.contains("_符号_"))
                    continue;
                for (const auto &token : line.tokens)
                    if (token.kind == TokenKind::Identifier && token.raw.startsWith("_符号_"))
                        st.referencedPlaceholders.insert(token.raw.toCaseFolded());
            }
            const auto meta = metaAt(methods, k);
            const auto locals = meta["变量"].toArray();
            for (int j = 0; j < method.locals.size(); ++j) {
                auto row = method.locals[j];
                if (!row.fields.value(2).contains("静态"))
                    continue;
                auto record = metaAt(locals, j);
                auto old = get(record);
                Id id = 0x05000000u | (old & 0xffffffu);
                while (st.names.items.contains(id) || moved.contains(id))
                    id = st.allocate(5);
                record["编号"] = double(id);
                record["标志"] = 1;
                row.directive = "全局变量";
                st.staticLocals[get(meta)].insert(old, id);
                moved.insert(id, qMakePair(row, record));
            }
        }
    }
    if (moved.isEmpty())
        return;
    auto table = st.layout["全局变量"].toArray();
    // Forwarding ranges in the caller refer to existing row positions.
    const bool prepend = st.moduleInterfaces.isEmpty();
    for (const auto &entry : moved) {
        if (prepend) {
            g.vars.prepend(entry.first);
            table.prepend(entry.second);
        } else {
            g.vars.append(entry.first);
            table.append(entry.second);
        }
    }
    st.layout["全局变量"] = table;
}
Bytes emitGlobals(const State &st, const Globals &g) {
    Bytes result = writeVars(g.vars, st.layout["全局变量"].toArray(), st);
    QVector<Id> ids;
    Bytes body;
    for (int i = 0; i < g.types.size(); ++i) {
        auto j = metaAt(st.layout["数据类型"].toArray(), i);
        auto f = g.types[i].fields;
        ids << get(j);
        const auto flags = (j["标志"].toInt() & ~publicRecord) | (f.value(1) == "公开" ? publicRecord : 0);
        const bool hidden = st.strips(get(j)) && !(flags & publicRecord);
        body += dword(flags);
        body +=
            hidden ? Bytes(8, 0) : blob(encodedName(j, f.value(0), &st)) + blob(writeNote(j, f.value(2)));
        body += writeVars(g.fields[i], j["成员"].toArray(), st, hidden);
    }
    result += Directory::write(ids, bytes(st.layout["类型指针"])) + body;
    ids.clear();
    body.clear();
    for (int i = 0; i < g.dlls.size(); ++i) {
        auto j = metaAt(st.layout["DLL命令"].toArray(), i);
        auto f = g.dlls[i].fields;
        ids << get(j);
        const auto flags = (j["标志"].toInt() & ~2) | (f.value(4) == "公开" ? 2 : 0);
        const bool hidden = st.strips(get(j)) && !(flags & 2);
        body += dword(flags) + dword(st.names.findType(f.value(1)));
        body +=
            hidden ? Bytes(8, 0) : blob(encodedName(j, f.value(0), &st)) + blob(writeNote(j, f.value(5)));
        body += j.contains("原库") ? blob(bytes(j["原库"])) : string(unfield(f.value(2)));
        auto entry = j.contains("原入口") ? bytes(j["原入口"]) : toGb(unfield(f.value(3)));
        if (hidden && entry.isEmpty())
            entry = encodedName(j, f.value(0), &st);
        body += blob(entry);
        body += writeVars(g.args[i], j["参数"].toArray(), st, hidden);
    }
    return result + Directory::write(ids, bytes(st.layout["DLL指针"])) + body;
}
Bytes emitResources(const State &st, const Project &p, const Globals &g) {
    Table records;
    for (int i = 0; i < g.res.size(); ++i) {
        auto j = metaAt(st.layout["常量资源"].toArray(), i);
        auto &l = g.res[i];
        auto f = l.fields;
        if (emptyRow(st, j, l)) {
            if (l.directive == "常量" && f.value(1).isEmpty() && !j.contains("原常量"))
                continue;
            if (l.directive != "常量" && p.files.contains(unfield(f.value(1))) &&
                p.files[unfield(f.value(1))].isEmpty())
                continue;
        }
        Bytes b = word((j["标志"].toInt() & ~2) | (f.value(2) == "公开" ? 2 : 0) | (l.longText ? 0x10 : 0));
        if (st.strips(get(j)) && f.value(2) != "公开")
            b += Bytes(2, 0);
        else
            b += encodedName(j, f.value(0), &st) + '\0' + writeNote(j, f.value(3)) + '\0';
        if (l.directive == "常量") {
            auto raw = bytes(j["原常量"]);
            bool reuse = false;
            if (!raw.isEmpty()) {
                Reader old(raw);
                reuse = literal(old, old.u8()) == f.value(1);
            }
            if (reuse)
                b += raw;
            else if (f.value(1).isEmpty())
                b += '\x16';
            else
                b += encodeLiteral(expression(f.value(1)));
        } else {
            auto path = unfield(f.value(1));
            if (!p.paths("资源").contains(path))
                l.error("缺少资源 " + path);
            b += blob(p.files[path]);
        }
        if (j.contains("附加数据")) {
            auto tail = bytes(j["附加数据"]);
            require(tail.size() == 4, "常量或资源附加字段长度错误");
            b += tail;
        }
        records.append({get(j), b});
    }
    return table(records);
}
Bytes emitMethod(const State &st, const Method &m, const Json &j, bool module) {
    auto f = m.head.fields;
    auto flags = (j["标志"].toInt() & ~8) | (f.value(2).contains("公开") ? 8 : 0);
    const bool privateMethod = st.strips(st.names.unit) && !(flags & 8);
    // Class methods retain names for dispatch, including lifecycle hooks.
    // A plain assembly's initialization routine is identified by number.
    const bool stripped = privateMethod && (st.names.unit >> 24) == 0x09;
    auto data = dword(st.names.unit) + dword(flags) + dword(st.names.findType(f.value(1))) +
                writeHeading(st, j, f.value(0), privateMethod ? Str{} : f.value(3), stripped, true) +
                writeVars(m.locals, j["变量"].toArray(), st) +
                writeVars(m.params, j["参数"].toArray(), st, privateMethod);
    auto finish = [&](const Bytes &body) {
        auto record = data + body;
        if (st.conversion == LegacyFormat::Preserve && j.contains("原所属") &&
            j["归属核对"] == token(record)) {
            const auto previous = id(j["原所属"]);
            if (!st.names.items.contains(previous))
                record.replace(0, 4, dword(previous));
        }
        return record;
    };
    auto convert = [&](Code &c) {
        if (st.conversion == LegacyFormat::Module) {
            try {
                c.prepareModule(st.names, st.staticLocals.value(get(j)));
            } catch (const Error &error) {
                m.head.error(error.message);
            }
        }
        if (st.conversion == LegacyFormat::Program) {
            try {
                c.rebuildEditorMaps(st.names);
            } catch (const Error &error) {
                m.head.error(error.message);
            }
        }
        return finish(c.pack());
    };
    if (j.contains("原指令") && token(bodyText(m.body).toUtf8()) == j["源码核对"].toString()) {
        auto body = bytes(j["原指令"]);
        if (st.conversion == LegacyFormat::Preserve)
            return finish(body);
        Reader r(body);
        auto original = Code::read(r);
        return convert(original);
    }
    auto attributes = j["行属性"].toArray();
    if (!attributes.isEmpty() && token(bodyText(m.body).toUtf8()) != j["源码核对"].toString())
        attributes = List{};
    auto c = Code::encode(m.body, st.names, attributes);
    const bool matches = !j.contains("编码核对") || j["编码核对"] == token(c.pack());
    if (matches) {
        c.lines = restore(c.lines, j["索引"].toObject());
        c.blocks = restore(c.blocks, j["块"].toObject());
        c.methods = restore(c.methods, j["命令引用"].toObject());
        c.vars = restore(c.vars, j["变量引用"].toObject());
        c.constants = restore(c.constants, j["常量引用"].toObject());
        c.data = restore(c.data, j["指令"].toObject());
    }
    if (module && (!matches || !j.contains("索引"))) {
        c.lines.clear();
        c.blocks.clear();
    }
    return convert(c);
}
Bytes emitProgram(State &st, const Source &src, const Project &p, bool module) {
    QVector<Id> modules, methods;
    QMap<Id, Bytes> compiled;
    Bytes data;
    auto layout = st.layout["程序集"].toArray();
    for (int i = 0; i < src.units.size(); ++i) {
        auto &unit = src.units[i];
        auto m = metaAt(layout, i);
        st.names.unit = get(m);
        modules << get(m);
        auto f = unit.head.fields;
        Id parent = m["基类"].isDouble() ? id(m["基类"]) : unit.head.directive == "类" ? 0xffffffff : 0;
        if ((parent >> 24) == 0x49)
            parent = 0xffffffff;
        if (!f.value(1).isEmpty()) {
            parent = st.names.find(f.value(1), 0, 0x49);
            require(parent, "缺少基类 " + f.value(1));
        }
        Id window = m.contains("窗口") ? id(m["窗口"]) : 0;
        if (!m.contains("窗口")) {
            for (auto &file : p.paths("窗口")) {
                auto form = json(p.files[file]);
                if (id(form["程序集编号"]) == get(m))
                    window = id(form["窗口编号"]);
            }
        }
        const bool hidden = st.strips(get(m)) && !window && !f.value(2).contains("公开");
        data += dword(window) + dword(parent);
        data += writeHeading(st, m, unit.name(), f.value(3), hidden, false);
        QVector<Id> subIds;
        for (int k = 0; k < unit.methods.size(); ++k) {
            auto proc = metaAt(m["子程序"].toArray(), k);
            st.names.method = get(proc);
            require(!compiled.contains(get(proc)), "子程序编号冲突");
            compiled[get(proc)] = emitMethod(st, unit.methods[k], proc, module);
            subIds << get(proc);
            methods << get(proc);
        }
        auto order = subIds;
        if (m["顺序缺失"].toBool()) {
            order = numbers(bytes(m["方法顺序"]));
            auto old = numbers(bytes(st.layout["子程序顺序"]));
            for (auto n : subIds)
                if (!old.contains(n))
                    order << n;
        }
        data += blob(pack(order)) + writeVars(unit.fields, m["变量"].toArray(), st, hidden);
    }
    auto order = numbers(bytes(st.layout["子程序顺序"]));
    order.erase(std::remove_if(order.begin(), order.end(), [&](Id n) { return !compiled.contains(n); }),
                order.end());
    QSet<Id> known(order.begin(), order.end());
    for (auto n : methods)
        if (!known.contains(n))
            order << n;
    require(order.size() == compiled.size(), "子程序编号或顺序无效");
    data += Directory::write(order, bytes(st.layout["子程序指针"]));
    for (auto n : order) {
        require(compiled.contains(n), "未找到子程序 " + hex(n));
        data += compiled[n];
    }
    return Directory::write(modules, bytes(st.layout["程序集指针"])) + data;
}
// The optional editor state is an active tab index and a sequence of
// length-prefixed records. A type 1 record is code, type 5 a window.
Bytes initialTabs(const Project &p, const State &st) {
    Bytes records;
    auto modules = st.layout["程序集"].toArray();
    auto forms = p.paths("窗口");
    auto form = forms.isEmpty() ? Json{} : json(p.files[forms.first()]);
    Id unit = form.contains("程序集编号") ? id(form["程序集编号"])
              : modules.isEmpty()         ? 0
                                          : get(modules.first().toObject());
    if (unit)
        records += blob(char(1) + dword(unit) + word(0) + word(0) + word(0x8000) + Bytes(9, 0));
    bool first = records.isEmpty();
    if (!forms.isEmpty())
        records += blob(char(5) + dword(id(form["窗口编号"])));
    if (records.isEmpty())
        return {};
    return dword(!first && !forms.isEmpty() ? 1 : 0) + records;
}
// Event records refer to the window, control, signed SDK event index and
// method. Preserve the order of existing records, including third-party
// events whose support library is currently unavailable.
Bytes bindings(const Project &p, const State &st, const Bytes &old, List *recognized = nullptr) {
    QMap<Id, Bytes> items;
    QSet<QPair<Id, Id>> existing;
    QMap<Id, QList<Id>> methods;
    for (auto it = st.names.items.begin(); it != st.names.items.end(); ++it)
        if ((it.key() >> 24) == 4)
            methods[it.value().owner].append(it.key());
    for (auto &file : p.paths("窗口")) {
        auto f = json(p.files[file]);
        if (f["无窗体"].toBool())
            continue;
        auto win = id(f["窗口编号"]), unit = id(f["程序集编号"]);
        auto list = f["组件"].toArray();
        list.prepend(f);
        for (auto obj : list) {
            auto c = obj.toObject();
            auto ctrl = id(c["编号"]);
            existing.insert({win, ctrl});
            auto type = c["原格式"].toObject().value("类型号");
            auto tp = type.isDouble() ? id(type) : st.names.findType(c["类型"].toString());
            auto lib = int(tp >> 16) - 1;
            if (lib < 0 || lib >= st.names.libs.size())
                continue;
            auto prefix = "_" + c["名称"].toString() + "_";
            for (auto method : methods.value(unit)) {
                auto name = st.names.name(method);
                if (!name.startsWith(prefix, Qt::CaseInsensitive))
                    continue;
                int event = st.names.libs[lib].eventIndex(tp & 65535, name.mid(prefix.size()));
                if (event != INT_MIN)
                    items[method] = pack({win, ctrl, Id(event), method});
            }
        }
    }
    Bytes data;
    QSet<Id> originalBindings;
    for (auto n : st.layout["已识别事件"].toArray())
        originalBindings.insert(id(n));
    Reader in(old);
    while (in.left() >= 16) {
        auto start = in.pos;
        auto win = in.u32(), control = in.u32();
        in.skip(4);
        auto method = in.u32();
        if (items.contains(method)) {
            data += items.take(method);
            if (recognized)
                recognized->append(double(method));
        } else if (!originalBindings.contains(method) && existing.contains({win, control}) &&
                   st.names.items.contains(method))
            data += old.mid(start, 16);
    }
    for (auto &record : items)
        data += record;
    return data;
}
List defaults(const Project &p, bool module, const State &st, bool moduleSource = false) {
    List order;
    auto sys = pack({0x70005, 1, 1, 0x30001, module ? 3u : 1u, 0,
                     (module || moduleSource)    ? 1000u
                     : p.paths("窗口").isEmpty() ? 1u
                                                 : 0u}) +
               Bytes(32, 0);
    order.append(Json{{"段", 2}, {"内容", bin(sys)}});
    auto user = string(p.index["名称"].toString()) + Bytes(36, 0) + dword(1) + Bytes(44, 0);
    order.append(Json{{"段", 1}, {"内容", bin(user)}});
    order.append(Json{{"段", 4}});
    order.append(Json{{"段", 3}});
    order.append(Json{{"段", 8}, {"内容", bin(Bytes(6, 0))}});
    if (!module)
        order.append(Json{{"段", 5}, {"内容", bin(Bytes(28, 0) + dword(~Id(0)))}});
    auto tabs = initialTabs(p, st);
    if (!module && !tabs.isEmpty())
        order.append(Json{{"段", 9}, {"内容", bin(tabs)}});
    order.append(Json{{"段", 7}});
    return order;
}
List convertSections(const List &original, const Project &p, bool module, const State &st) {
    List result;
    QSet<int> present;
    for (auto value : original) {
        auto entry = value.toObject();
        int tag = entry["段"].toInt();
        if (tag == 7 || (module && (tag == 5 || tag == 6 || tag == 9 || tag == 14)))
            continue;
        entry.remove("顺序");
        if (tag == 2) {
            auto info = bytes(entry["内容"]);
            require(info.size() >= 28, "原程序系统信息段不完整");
            info.replace(16, 4, dword(module ? 3 : 1));
            // 1000 identifies a module source in the editor as well.
            info.replace(24, 4, dword(1000));
            entry["内容"] = bin(info);
        }
        result.append(entry);
        present.insert(tag);
    }
    if (!module)
        for (auto value : defaults(p, false, st)) {
            auto tag = value.toObject()["段"].toInt();
            if ((tag == 5 || tag == 9) && !present.contains(tag))
                result.append(value);
        }
    result.append(Json{{"段", 7}});
    return result;
}
} // namespace
} // namespace e::legacy

namespace e {
using namespace legacy;

QMap<int, int> legacyFolds(const Project &project, const Str &file) {
    QHash<Str, QHash<Str, Json>> folded;
    for (auto item : project.index.value("原格式").toObject().value("程序集").toArray()) {
        const auto unit = item.toObject();
        if (unit.value("文件").toString() != file)
            continue;
        for (auto record : unit.value("子程序").toArray()) {
            const auto method = record.toObject();
            bool block = false;
            for (auto entry : method.value("行属性").toArray()) {
                const auto attr = entry.toArray();
                if (attr.size() >= 4 && (attr.at(1).toInt() & 8)) {
                    block = true;
                    break;
                }
            }
            if (block || (method.value("标志").toInt() & 0x30) == 0x30)
                folded[unit.value("名称").toString()][method.value("名称").toString()] = method;
        }
    }
    if (folded.isEmpty())
        return {};
    QMap<int, int> result;
    try {
        // Legacy offsets address the compact Win32 body, before the importer
        // surrounded architecture-specific statements with source guards.
        auto source = utf8(project.files.value(file));
        QVector<int> mapping;
        auto macros = project.index.value("宏定义").toObject();
        if (!macros.isEmpty() || hasDirectives(source)) {
            auto expanded = expandSource(source, file, macros, MacroTarget::original(), true);
            source = expanded.text;
            mapping = expanded.sourceLines;
        }
        const auto lines = sourceLines(source, file, mapping);
        QHash<Str, Json> methods;
        for (int i = 0; i < lines.size(); ++i) {
            const auto &head = lines[i];
            if (head.directive == "程序集" || head.directive == "类") {
                methods = folded.value(head.name());
                continue;
            }
            if (head.directive != "子程序")
                continue;
            const auto method = methods.take(head.name());
            if (method.isEmpty())
                continue;
            if ((method.value("标志").toInt() & 0x30) == 0x30)
                result.insert(head.number, 0);
            if (!method.contains("行属性"))
                continue;
            QVector<Line> body;
            for (int n = i + 1; n < lines.size(); ++n) {
                const auto &line = lines[n];
                const auto &tag = line.directive;
                if (tag == "子程序" || tag == "程序集" || tag == "类" || !lifecycleName(tag).isEmpty())
                    break;
                if (tag != "参数" && tag != "局部变量")
                    body.append(line);
            }
            // A stale byte count may point into unrelated statements after
            // an edit. Use the same content check as the legacy writer.
            if (token(bodyText(body).toUtf8()) != method.value("源码核对").toString())
                continue;
            for (auto entry : method.value("行属性").toArray()) {
                const auto attr = entry.toArray();
                if (attr.size() < 4 || !(attr.at(1).toInt() & 8))
                    continue;
                int start = attr.at(0).toInt(-1), count = attr.at(3).toInt();
                if (start < 0 || start >= body.size() || count < 1 || count >= body.size() - start)
                    continue;
                if (!body[start].commentOnly())
                    continue;
                result.insert(body[start].number, body[start + count].number);
            }
        }
    } catch (const Error &) {
        // An incomplete source file must still be editable.
        return {};
    }
    return result;
}
// The editor stores file kind and project kind separately. An unstripped
// module source is an .e (1), with project kind 1000 like a compiled .ec (3).
static bool moduleSource(const Bytes &sys) {
    return sys.mid(16, 4) == dword(1) && sys.mid(24, 4) == dword(1000);
}
static Bytes systemInfo(const Project &p) {
    for (auto value : p.index.value("原格式").toObject().value("段序").toArray()) {
        auto section = value.toObject();
        if (section["段"] == 2)
            return bytes(section["内容"]);
    }
    return {};
}
LegacyFormat originalFormat(const Project &p) {
    if (p.index["类型"] != "易模块" || moduleSource(systemInfo(p)))
        return LegacyFormat::Program;
    return LegacyFormat::Module;
}
Project decodeLegacy(const Bytes &data, const Str &libDir, Stats *stats, const QMap<Str, Library> &resolved,
                     const Str &root) {
    State st;
    Project p;
    p.root = root;
    QMap<int, int> starts;
    auto parts = sections(data, st.layout, starts);
    auto readPart = [&](int tag, auto parse) {
        Reader r(parts.value(tag), starts.value(tag));
        try {
            parse(r);
        } catch (const Error &e) {
            fail(Str("%1（文件起点 %2）  %3").arg(segmentLabel(tag)).arg(r.origin).arg(e.message));
        }
    };
    readPart(2, [&](Reader &sys) {
        sys.skip(16);
        p.index["类型"] = sys.u32() == 3 ? "易模块" : "程序";
    });
    if (p.index["类型"] == "易模块" && parts.value(1).size() >= 4) {
        readPart(1, [&](Reader &info) {
            auto title = info.text();
            if (!title.isEmpty())
                p.index["模块名称"] = title;
        });
    }
    QVector<Module> mods;
    QVector<Procedure> subs;
    Declarations decl;
    readPart(3, [&](Reader &r) {
        readLibraries(st, p, r, libDir, resolved);
        readCode(st, r, mods, subs, decl, p.index["类型"] == "易模块");
    });
    readPart(4, [&](Reader &forms) {
        readForms(st, p, forms);
        readResources(st, p, forms, decl);
    });
    readRetiredNames(st, parts.value(5));
    globalText(st, p, decl);
    sourceText(st, p, mods, subs);
    readModuleReferences(p, st.layout, parts.value(12), &st.stats);
    List orphaned;
    for (auto i = st.names.missingTypes.cbegin(); i != st.names.missingTypes.cend(); ++i)
        orphaned.append(List{double(i.key()), double(i.value())});
    if (!orphaned.isEmpty())
        st.layout["缺失组件类型"] = orphaned;
    if (!p.paths("窗口").isEmpty() && p.index["类型"] != "易模块") {
        auto old = parts.value(10);
        List known;
        auto canonical = bindings(p, st, old, &known);
        if (!known.isEmpty())
            st.layout["已识别事件"] = known;
        if (canonical != old)
            st.layout["事件核对"] = token(canonical);
    }
    auto refs = p.paths("支持库");
    for (int i = 0; i < refs.size(); ++i) {
        auto &data = p.files[refs[i]];
        auto ref = json(data);
        ref["引用"] = st.names.libs[i].references(st.names.used);
        data = dump(ref);
    }
    p.index["原格式"] = st.layout;
    // Decode editor sections and window bindings as source before exposing
    // the module to project references, the IDE and CMake.
    if (moduleSource(parts.value(2)))
        p.index["类型"] = "易模块";
    if (stats)
        *stats = st.stats;
    return p;
}
static void addModuleInitializers(Project &p, Source &src, const QStringList &names) {
    if (names.isEmpty())
        return;
    const auto entry = p.index["初始化子程序"].toString("_启动子程序");
    QVector<Line> calls;
    for (auto name : names)
        calls << splitLine(name + " ()", calls.size() + 1, "模块初始化");
    for (auto &unit : src.units) {
        if (unit.head.directive == "类")
            continue;
        for (auto &method : unit.methods)
            if (!method.name().compare(entry, Qt::CaseInsensitive)) {
                method.body = calls + method.body;
                return;
            }
    }
    // A module without its own entry may still import another module whose
    // initialization must run before its methods can be called.
    Unit unit;
    unit.head = splitLine(".程序集 _引用模块初始化", 1, "模块初始化");
    Method method;
    method.head = splitLine(".子程序 " + entry + ", 整数型", 2, "模块初始化");
    method.body = calls;
    method.body << splitLine("返回 (0)", calls.size() + 3, "模块初始化");
    unit.methods << method;
    src.units << unit;
}
Bytes encodeLegacy(const Project &input, const Str &libDir, LegacyFormat format) {
    input.validate();
    require(!isSupport(input), "源码支持库请通过 CMake 构建，不能导出成原格式程序");
    // The original IDE can only consume the Windows x86 expansion.
    QMap<Str, QVector<int>> originalLines;
    Project p = preprocess(input, MacroTarget::original(), true, &originalLines);
    State st;
    st.layout = p.index.value("原格式").toObject();
    const bool module =
        (format == LegacyFormat::Preserve ? originalFormat(p) : format) == LegacyFormat::Module;
    // A module project can be imported from an unstripped .e. Its current
    // project kind is not necessarily the kind of the preserved sections.
    bool originalModule = module && format == LegacyFormat::Preserve;
    const auto sys = systemInfo(p);
    if (!sys.isEmpty()) {
        require(sys.size() >= 20, "原格式系统信息段无效");
        originalModule = sys.mid(16, 4) == dword(3);
    }
    if (module != originalModule)
        st.conversion = module ? LegacyFormat::Module : LegacyFormat::Program;
    p.index["类型"] = module ? "易模块" : "程序";
    if (st.layout.contains("最后编号"))
        st.next = id(st.layout["最后编号"]);
    auto initializers = Dependencies::embedSourceModules(p);
    auto src = Source::parse(p, originalLines);
    // Saving a module source (.e) or reproducing an existing .ec verbatim
    // must not discard editable code. Explicit .ec publication strips tests.
    src.clearModuleTests(p, module && (format == LegacyFormat::Module || !originalModule || sys.isEmpty()));
    addModuleInitializers(p, src, initializers);
    prepareLegacyTarget(p, src);
    ModuleImports imports;
    imports.restore(p, src);
    imports.declare(p, src);
    src.checkClassContracts();
    Globals globals(src);
    auto header = writeLibraries(st, p, libDir);
    registerDecls(st, src, globals, p, imports);
    prepareModuleStorage(st, src, globals);
    if (!input.index.contains("原格式") || !p.macroScopes.isEmpty()) {
        st.names.conditionalProject = &p;
        for (const auto &line : globals.res) {
            if (line.directive != "常量" || line.fields.value(1).isEmpty())
                continue;
            auto arg = expression(line.fields.at(1));
            if (arg.kind == Expr::String)
                st.names.textConstants[st.names.find(line.name(), 0, 0x18)] = arg.text;
        }
    }
    if (st.conversion != LegacyFormat::Preserve ||
        (module && (!st.layout.contains("程序配置") || !initializers.isEmpty()))) {
        const auto length = st.layout.contains("程序配置") ? bytes(st.layout["程序配置"]).size() : 16;
        require(length >= 16 && length <= header.size(), "原程序配置段无效");
        auto name = p.index["初始化子程序"].toString("_启动子程序");
        st.entry = st.names.find(name, 0, 4);
        header.replace(header.size() - length + 4, 4, dword(module ? st.entry : 0));
    }
    registerForms(st, p);
    for (auto v : st.layout["缺失组件类型"].toArray()) {
        auto a = v.toArray();
        auto n = id(a.at(0));
        if (!st.names.items.contains(n))
            st.names.missingTypes[n] = id(a.at(1));
    }
    auto code = dword(st.next) + header + emitProgram(st, src, p, module) + emitGlobals(st, globals);
    code += st.layout.contains("程序保留") ? bytes(st.layout["程序保留"]) : Bytes(40, 0);
    auto resources = writeForms(st, p) + emitResources(st, p, globals);
    resources += st.layout.contains("资源保留") ? bytes(st.layout["资源保留"]) : dword(0);
    auto order = st.layout["段序"].toArray();
    if (order.isEmpty())
        order = defaults(p, module, st, input.index["类型"] == "易模块");
    else if (st.conversion != LegacyFormat::Preserve)
        order = convertSections(order, p, module, st);
    imports.sections(order, src, st, p.index["原格式"].toObject()["程序集"].toArray());
    if (!module && !p.paths("窗口").isEmpty()) {
        int pos = -1;
        for (int j = 0; j < order.size(); ++j)
            if (order.at(j).toObject()["段"] == 10)
                pos = j;
        auto entry = pos < 0 ? Json{{"段", 10}} : order.at(pos).toObject();
        auto old = bytes(entry["内容"]);
        auto updated = bindings(p, st, old);
        if (updated != old && st.layout.value("事件核对") != token(updated)) {
            entry["内容"] = bin(updated);
            if (pos >= 0)
                order[pos] = entry;
            else
                order.insert(order.size() - 1, entry);
        }
    }
    Bytes output = "CNWTEPRG";
    int i = 0;
    for (auto item : order) {
        auto entry = item.toObject();
        int tag = entry["段"].toInt();
        auto data = tag == 3 ? code : tag == 4 ? resources : bytes(entry["内容"]);
        output += section(entry, ++i, data);
    }
    return output;
}
} // namespace e
