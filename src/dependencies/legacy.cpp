#include "dependencies/lookup.hpp"
#include "dependencies/usage.hpp"
#include "support.hpp"
#include "wire.hpp"

namespace e {
using namespace resolution;

// E 5 stores ranges of imported object IDs in section 12. Earlier releases
// leave forwarding declarations in an assembly whose note names the .ec.
void readModuleReferences(Project &p, const Json &layout, const Bytes &data, Stats *stats) {
    using namespace wire;
    List refs;
    auto units = layout["程序集"].toArray();
    QSet<Id> hidden;
    for (auto row : layout["段序"].toArray()) {
        auto entry = row.toObject();
        if (entry["段"] != 11)
            continue;
        Reader flags(bytes(entry["内容"]));
        while (flags.left() >= 8) {
            Id n = flags.u32();
            if (flags.u32() & 2)
                hidden.insert(n);
        }
    }
    if (!data.isEmpty()) {
        try {
            Reader r(data);
            auto count = r.u32();
            require(count <= 4096, "易模块引用数无效");
            for (Id i = 0; i < count; ++i) {
                auto version = r.u32();
                require(version == 2, "未知易模块记录版本");
                r.skip(16);
                auto name = r.text();
                auto path = r.text();
                auto first = numbers(r.blob());
                auto sizes = numbers(r.blob());
                require(first.size() == sizes.size(), "易模块引用范围无效");
                Json ref{{"名称", name}, {"路径", basename(path)}, {"原路径", path}, {"记录", int(i)}};
                auto contains = [&](Id number) {
                    for (int j = 0; j < first.size(); ++j)
                        if (number >= first[j] && number - first[j] < sizes[j])
                            return true;
                    return false;
                };
                List files;
                for (auto value : units) {
                    auto unit = value.toObject();
                    auto number = id(unit["编号"]);
                    bool owned = contains(number);
                    // Some writers include a non-class forwarding assembly
                    // (09xxxxxx) in the same 49xxxxxx range as their classes.
                    // Require the independent "imported" bit or the reserved
                    // name plus matching procedure IDs. Never mask all IDs.
                    if (!owned && (hidden.contains(number) || unit["名称"] == "__HIDDEN_TEMP_MOD__")) {
                        if (hidden.contains(number) && (number >> 24) == 9)
                            owned = contains(number | 0x40000000u);
                        auto methods = unit["子程序"].toArray();
                        if (!owned && !methods.isEmpty()) {
                            owned = true;
                            for (auto method : methods)
                                if (!contains(id(method.toObject()["编号"]))) {
                                    owned = false;
                                    break;
                                }
                        }
                    }
                    if (owned)
                        files.append(unit["文件"]);
                }
                if (!files.isEmpty())
                    ref["接口源码"] = files;
                List ids;
                for (auto field : {"全局变量", "数据类型", "DLL命令", "常量资源"}) {
                    for (auto it : layout[field].toArray()) {
                        auto number = id(it.toObject()["编号"]);
                        if (contains(number))
                            ids.append(double(number));
                    }
                }
                if (!ids.isEmpty())
                    ref["接口编号"] = ids;
                refs.append(ref);
            }
            r.done();
        } catch (const Error &) {
            // Preserve unknown records verbatim for round trips. The compiler
            // must not silently substitute the forwarding declarations.
            refs = List{};
            p.index["模块记录未识别"] = true;
        }
    }
    for (auto item : units) {
        auto unit = item.toObject();
        auto name = unit["名称"].toString();
        if (!name.startsWith("_模块_"))
            continue;
        auto file = unit["文件"].toString();
        if (!p.files.contains(file))
            continue;
        auto line = utf8(p.files.value(file)).section('\n', 1, 1);
        auto note = unquoted(splitLine(line, 2, file).fields.value(3));
        Str marker = "** 不要更改此处 ";
        if (!note.startsWith(marker) || !note.endsWith(".ec", Qt::CaseInsensitive))
            continue;
        auto path = note.mid(marker.size());
        Json ref{{"名称", name.mid(4)},
                 {"路径", basename(path)},
                 {"原路径", path},
                 {"占位程序集", name},
                 {"接口源码", List{file}}};
        refs.append(ref);
    }
    if (!refs.isEmpty()) {
        p.index["模块"] = refs;
        detachModuleInterfaces(p, layout, stats);
    }
    if (p.isModule()) {
        auto cfg = bytes(layout["程序配置"]);
        if (cfg.size() < 8)
            return;
        Reader r(cfg);
        r.skip(4);
        auto entry = r.u32();
        if (!entry)
            return;
        for (auto unit : units)
            for (auto proc : unit.toObject()["子程序"].toArray()) {
                auto s = proc.toObject();
                if (id(s["编号"]) == entry)
                    p.index["初始化子程序"] = s["名称"];
            }
    }
}
void prepareLegacyTarget(Project &p, const Source &source) {
    require(!isSupport(p), "源码支持库请通过 CMake 构建，不能导出成原格式程序");
    for (const auto &unit : source.units)
        for (const auto &method : unit.methods)
            if (method.head.fields.value(1).endsWith("[]"))
                method.head.error("原版不支持子程序直接返回数组，请使用参考数组参数");
    require(p.index["源码支持库"].toArray().isEmpty(), "源码支持库依赖没有原版接口，不能导出为 .e 或 .ec");
    Dependencies::materializeLibraries(p);
    std::optional<LibraryUse> use;
    for (auto &l : source.declarations)
        if (l.directive == "外部命令")
            l.error(".外部命令 " + l.name() + " 不能导出到 .e 或 .ec，原格式仅支持 Windows 的 .DLL命令");
    for (auto &file : p.paths("支持库")) {
        auto ref = json(p.files.value(file));
        auto port = nativeLibrary(ref["名称"].toString(), ref["标识"].toString());
        require(port.name != "ePlatform", "跨平台系统接口 ePlatform 不能导出为 .e 或 .ec");
        if (!port.extensionCommands.isEmpty()) {
            if (!use)
                use.emplace(p);
            for (const auto &name : port.extensionCommands)
                if (use->referenced(name))
                    fail("原版支持库 " + port.name + " 不含扩展命令 " + name);
        }
        require(libraryTargets(ref).contains("Windows"),
                "支持库 " + ref["名称"].toString() + " 缺少 Windows 实现，不能导出到原格式");
    }
}
} // namespace e
