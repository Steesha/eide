#include "cli/driver.hpp"
#include "libs/catalog.hpp"
#include "dependencies.hpp"
#include "support.hpp"
#include <QDirIterator>

namespace e::cli {
static void describePlatforms(Json &info, const Library &library) {
    auto store = [&](const Str &key, const QMap<int, QStringList> &rules) {
        if (rules.isEmpty())
            return;
        Json entries;
        for (auto it = rules.cbegin(); it != rules.cend(); ++it)
            entries[Str::number(it.key())] = List::fromStringList(it.value());
        info[key] = entries;
    };
    store("命令平台", library.commandPlatforms);
    store("常量平台", library.constantPlatforms);
    store("类型平台", library.typePlatforms);
}
// Report entry points the compiler actually knows. A registered widget is
// deliberately counted separately from callable symbols. Its dispatch table
// may implement only part of the SDK, and core intrinsics have no ABI entry.
int Driver::portInventory(const Str &path, bool machine) {
    List entries;
    int count = 0, source = 0;
    auto inspect = [&](const Str &name, const Library *sdk) {
        auto port = nativeLibrary(name, sdk ? sdk->guid : Str{});
        const bool core = !name.compare("krnln", Qt::CaseInsensitive) &&
                          (!sdk || !sdk->guid.compare(catalog::wedbLibrary().guid, Qt::CaseInsensitive));
        if (core)
            port = catalog::wedbLibrary();
        const bool known = !port.name.isEmpty();
        const auto &api = sdk ? *sdk : port;
        int visible = 0, linked = 0, wrappers = 0;
        QStringList widgets;
        Json reasons;
        for (int i = 0; i < api.commands.size(); ++i) {
            const auto &command = api.commands.at(i);
            auto sig = api.signatures.constFind(i);
            if (command.isEmpty() || command == "???" || api.group.value(i, 1) == 0 ||
                (sig != api.signatures.cend() && sig->abi && (sig->abi->flags & 12)))
                continue;
            ++visible;
            if (port.commands.value(i) != command)
                continue;
            if (port.unavailableCommands.contains(i)) {
                reasons[Str::number(i)] = port.unavailableCommands.value(i);
                continue;
            }
            if (port.nativeSymbols.value(i).isEmpty())
                continue;
            ++linked;
            if (port.implementations.contains(i))
                ++wrappers;
        }
        for (int i = 0; i < api.types.size(); ++i) {
            auto type = api.types.at(i);
            if (type.isEmpty() || !known || widgets.contains(type))
                continue;
            if ((port.types.value(i) == type &&
                 (port.nativeComponents.contains(i + 1) || port.widgetTypes.contains(i + 1))) ||
                ((core || name.startsWith("iext", Qt::CaseInsensitive) || name == "CnCalendar") &&
                 nativeWidgets().contains(type)))
                widgets << type;
        }
        auto mode = !known                          ? Str("仅接口")
                    : core                          ? Str("核心库")
                    : !port.sourceProject.isEmpty() ? Str("易语言")
                                                    : Str("原生");
        if (known)
            ++count;
        if (!port.sourceProject.isEmpty())
            ++source;
        Json item{{"名称", name},
                  {"说明", api.caption},
                  {"实现", mode},
                  {"已接入", known},
                  {"直接绑定命令", linked},
                  {"源码命令", wrappers},
                  {"组件", List::fromStringList(widgets)}};
        if (sdk)
            item["原版公开命令"] = visible;
        if (!reasons.isEmpty())
            item["不可用命令"] = reasons;
        if (!port.unavailableTypes.isEmpty()) {
            Json types;
            for (auto it = port.unavailableTypes.cbegin(); it != port.unavailableTypes.cend(); ++it)
                types[port.types.value(it.key() - 1)] = it.value();
            item["不可用类型"] = types;
        }
        if (!port.sourceProject.isEmpty())
            item["工程"] = port.sourceProject;
        describePlatforms(item, port);
        entries << item;
        if (!machine)
            out << name << "\t" << mode << "\t" << linked << "\t" << wrappers << "\t" << widgets.join("、")
                << "\n";
    };
    if (!machine)
        out << Str("支持库\t实现\t直接绑定命令\t源码命令\t已注册组件\n");
    if (path.isEmpty()) {
        auto names = nativeLibraryNames();
        names.sort(Qt::CaseInsensitive);
        for (const auto &name : names)
            inspect(name, nullptr);
    } else {
        QDir dir(path);
        require(dir.exists(), "找不到支持库目录 " + path);
        const auto files =
            dir.entryInfoList({"*.fne"}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
        require(!files.isEmpty(), "此目录没有 .fne 支持库 " + path);
        for (const auto &file : files) {
            try {
                const auto sdk = Library::fromFile(file.absoluteFilePath());
                inspect(file.completeBaseName(), &sdk);
            } catch (const Error &error) {
                entries << Json{{"名称", file.completeBaseName()},
                                {"已接入", false},
                                {"实现", "无法读取"},
                                {"错误", error.message}};
                if (!machine)
                    out << file.fileName() << "\t" << error.message << "\n";
            }
        }
    }
    const Str note =
        "接入仅表示已注册。直接绑定命令包含源码命令，不计组件分派和编译器内建操作。具体工程请用 ecc targets 和 ecc check 检查。";
    if (machine)
        out << Str::fromUtf8(
            dump({{"支持库", entries}, {"已接入", count}, {"源码支持库", source}, {"说明", note}}));
    else
        out << Str("已接入 %1/%2 个库，其中 %3 个提供易语言源码。\n")
                   .arg(count)
                   .arg(entries.size())
                   .arg(source)
            << note << "\n";
    return 0;
}

int Driver::library(const Options &opt) {
    const auto &path = opt.path;
    auto lib = path.endsWith(".eproj", Qt::CaseInsensitive) ? loadSupport(path, MacroTarget::host())
                                                            : Library::fromFile(path);
    if (opt.json) {
        QSet<Str> names;
        for (auto &list : {lib.commands, lib.constants, lib.types})
            for (auto &name : list)
                names.insert(name);
        for (auto &list : lib.props)
            for (auto &name : list)
                names.insert(name);
        names.remove("");
        auto spec = lib.references(names);
        spec["名称"] = lib.name;
        spec["标识"] = lib.guid;
        spec["说明"] = lib.caption;
        spec["版本"] = Str("%1.%2").arg(lib.major).arg(lib.minor);
        Json properties, events;
        for (auto it = lib.propTypes.cbegin(); it != lib.propTypes.cend(); ++it)
            properties[Str::number(it.key())] = List::fromStringList(it.value());
        for (auto it = lib.eventSignatures.cbegin(); it != lib.eventSignatures.cend(); ++it) {
            Json types;
            for (auto s = it->cbegin(); s != it->cend(); ++s)
                types[s.key()] = Json{{"返回", s->result}, {"参数", List::fromStringList(s->args)}};
            events[Str::number(it.key())] = types;
        }
        List categories;
        for (const auto &group : lib.commandGroups()) {
            List entries;
            for (int i : group.ordinals)
                entries.append(lib.commands.at(i));
            categories.append(Json{{"名称", group.name}, {"命令", entries}});
        }
        if (!categories.isEmpty())
            spec["命令分类"] = categories;
        spec["属性类型"] = properties;
        spec["事件原型"] = events;
        describePlatforms(spec, lib);
        if (!lib.sourceProject.isEmpty()) {
            Json definitions;
            for (auto i = lib.implementations.cbegin(); i != lib.implementations.cend(); ++i)
                definitions[Str::number(i.key())] =
                    Json{{"源码", i->file}, {"行号", i->line}, {"子程序", lib.sourceCommands.key(i.key())}};
            spec["实现位置"] = definitions;
        }
        Json unavailable, types;
        for (auto i = lib.unavailableCommands.cbegin(); i != lib.unavailableCommands.cend(); ++i)
            unavailable[Str::number(i.key())] = i.value();
        for (auto i = lib.unavailableTypes.cbegin(); i != lib.unavailableTypes.cend(); ++i)
            types[lib.types.value(i.key() - 1)] = i.value();
        if (!unavailable.isEmpty())
            spec["不可用命令"] = unavailable;
        if (!types.isEmpty())
            spec["不可用类型"] = types;
        if (lib.name.endsWith(".npk", Qt::CaseInsensitive))
            spec["实现"] = "仅原版 COM 接口";
        out << Str::fromUtf8(dump(spec));
        return 0;
    }
    out << lib.caption << " " << lib.major << "." << lib.minor << "  " << lib.guid << Qt::endl;
    out << lib.types.size() << Str(" 个类型  ") << lib.commands.size() << Str(" 个命令  ")
        << lib.constants.size() << Str(" 个常量\n");
    if (opt.types) {
        for (int i = 0; i < lib.types.size(); ++i) {
            out << (i + 1) << "\t" << lib.types[i] << "\t" << lib.members.value(i + 1).size() << "\t"
                << lib.props.value(i + 1).join(" ") << "\t" << lib.events.value(i + 1).join(" ") << "\n";
        }
    } else
        for (int i = 0; i < lib.commands.size(); ++i)
            out << i << "\t" << lib.commands[i] << "\n";
    return 0;
}
} // namespace e::cli
