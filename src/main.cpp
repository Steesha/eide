#include "project.hpp"
#include "platform/arguments.hpp"
#include "program_environment.hpp"
#include "compiler.hpp"
#include "support.hpp"
#include "libs/catalog.hpp"
#include "dependencies.hpp"
#include "lexer.hpp"
#include "preprocessor.hpp"
#ifdef ECC_ENABLE_MCP
#include "mcp_server.hpp"
#endif
#include <QProcess>
#include <QCoreApplication>
#include <QDirIterator>
#include <QTextStream>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cstdio>

namespace {
using namespace e;
QTextStream out(stdout);
QTextStream err(stderr);
// A Visual Studio custom build can transcode UTF-8 as the OEM code page
// before the IDE ever sees it. Only frame messages during an IDE build.
// In particular the machine-readable inputs and toolchain JSON stay UTF-8.
bool framedMessages = false;
void buildMessage(QTextStream &stream, const Str &message) {
    if (framedMessages)
        stream << "ECC_LOG=hex:" << message.toUtf8().toHex();
    else
        stream << message;
    stream << Qt::endl;
}
int verify(const Str &path, bool disk) {
    QStringList inputs;
    if (QFileInfo(path).isDir()) {
        QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            auto f = it.next();
            auto ext = QFileInfo(f).suffix().toLower();
            if (ext == "e" || ext == "ec")
                inputs << f;
        }
        inputs.sort();
    } else
        inputs << path;
    require(!inputs.isEmpty(), "没有找到 .e 或 .ec 文件");
    int ok = 0, e = 0, ec = 0;
    Stats total;
    for (auto &f : inputs) {
        try {
            auto raw = readFile(f);
            Stats n;
            auto libs = libraryPath(f);
            auto project = decodeLegacy(raw, libs, &n, {}, QFileInfo(f).absolutePath());
            Bytes b;
            if (disk) {
                QTemporaryDir temp;
                require(temp.isValid(), "无法创建临时工程目录");
                auto file = temp.filePath("工程.eproj");
                project.write(file);
                auto independent = Project::read(file);
                // Exercise the persisted interface without falling back to
                // either the original SDK or automatic project discovery.
                independent.root.clear();
                b = encodeLegacy(independent, {});
            } else {
                project.index = readProjectIndex(projectText(project.index));
                b = encodeLegacy(project, libs);
            }
            if (b != raw) {
                int pos = 0;
                while (pos < b.size() && pos < raw.size() && b[pos] == raw[pos])
                    ++pos;
                int diff = 0;
                for (int j = pos; j < qMin(b.size(), raw.size()); ++j)
                    if (b[j] != raw[j])
                        ++diff;
                err << f << Str("  首个差异 0x") << hex(pos) << "  " << raw.size() << Str(" → ") << b.size()
                    << Str("  差异 ") << diff;
                int shown = 0;
                for (int j = pos; j < qMin(b.size(), raw.size()) && shown < 10; ++j)
                    if (b[j] != raw[j]) {
                        ++shown;
                        err << "  " << hex(j) << " " << raw.mid(j, 1).toHex() << "/" << b.mid(j, 1).toHex();
                    }
                err << Qt::endl;
                continue;
            }
            if (originalFormat(project) == LegacyFormat::Module)
                ++ec;
            else
                ++e;
            ++ok;
            total.x86Statements += n.x86Statements;
            total.interfaceUnits += n.interfaceUnits;
            total.interfaceMethods += n.interfaceMethods;
            total.units += n.units;
            total.methods += n.methods;
            total.windows += n.windows;
            total.controls += n.controls;
            total.resources += n.resources;
            total.statements += n.statements;
            total.undecoded += n.undecoded;
            total.preserved += n.preserved;
            if (inputs.size() == 1)
                out << f << Str("  逐字节相同") << Qt::endl;
        } catch (const Error &x) {
            err << f << "  " << x.message << Qt::endl;
        }
    }
    out << Str("逐字节相同 ") << ok << "/" << inputs.size() << "  .e " << e << "  .ec " << ec << Qt::endl
        << total.summary() << Qt::endl;
    return ok == inputs.size() ? 0 : 1;
}
void describePlatforms(Json &info, const Library &library) {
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
int portInventory(const Str &path, bool machine) {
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
void usage() {
    out << Str("易语言工具链 · ECC\n") << Str("  ecc new     <工程.eproj> [--console|--module|--support]\n")
        << Str("  ecc import  <程序.e|模块.ec> <工程.eproj> [--module]\n")
        << Str("  ecc compact <工程.eproj>  整理分段文本并省略默认列，保留源码和资源\n")
        << Str("  ecc export  <工程.eproj|源码.ecc|程序.e|模块.ec> <程序.e|模块.ec> [--replace-output]（仅限 .ec）\n")
        << Str("  ecc build   <工程或源码> <模块.ec> [--target win32] [--replace-output]\n")
        << Str("  ecc inspect <工程或源码>\n") << Str("  ecc targets <工程或源码>\n")
        << Str("  ecc macros [--target win32|win64|linux-arm64|macos-x64...]\n")
        << Str("  ecc preprocess <工程或源码> [--target 平台-架构] [-D名称[=值]]\n")
        << Str("  inputs、targets、check、ir、object、build、run、export 也支持 -D名称[=值]，导出固定使用 win32。\n")
        << Str("  ecc inputs  <工程或源码> [--target 平台-架构] [--json] [--scan]\n")
        << Str("  ecc cmake   <工程.eproj>\n") << Str("  ecc toolchain [--target 平台-架构] --json\n")
        << Str("  check、ir、object、build 支持 --target win32|win64|windows-arm64|linux-x64|macos-arm64 等，链接需要对应运行库。\n")
        << Str("  ecc add     <工程.eproj> <内置库名|支持库.eproj|支持库.fne|模块.eproj|模块.ec>\n")
        << Str("  ecc source  <工程或源码>\n") << Str("  ecc tokens  <工程或源码> [--json]\n")
        << Str("  ecc verify  <文件或目录> [--disk]\n") << Str("  ecc ports   [支持库目录] [--json]\n")
        << Str("  ecc library <支持库.fne|包装库.npk|源码支持库.eproj> [--types|--json]\n")
        << Str("  ecc check   <工程或源码> [--module 模块.eproj|模块.ec] [--support 支持库.eproj]\n")
        << Str("  ecc check   <工程或源码> --target win32 --keep-going  汇总各子程序的首处原生编译错误\n")
        << Str("  Win32 易模块默认按 F7 检查 .ec，显式 --target win32 则检查原生 LLVM 代码。\n")
        << Str("  ecc check   <工程或源码> --target legacy  按 Windows x86 生成并回读原版 .e 或 .ec\n")
        << Str("  ecc ir      <工程或源码> [输出.ll] [--debug]\n")
        << Str("  ecc object  <工程或源码> <程序.o> [--debug] [--module 模块.eproj|模块.ec] [--replace-output]\n")
        << Str("  易模块可用 run 或 build 独立试跑。object 加 --module-test 时保留入口和临时子程序。\n")
        << Str("  ecc build   <工程或源码> <可执行文件> [--debug]\n")
        << Str("  ecc run     <工程或源码> [-D名称[=值]] [-- 运行参数...]\n");
#ifdef ECC_ENABLE_MCP
    out << Str(
        "  ecc mcp     [--root 工作目录] [--ide 连接名] [--write] [--build]  启动标准输入输出 MCP 服务\n");
#endif
}
struct Options {
    Str path, dest;
    MacroTarget target = MacroTarget::host();
    QStringList definitions, modules, arguments, supports;
    bool support = false;
    bool console = false, module = false, json = false, types = false, scan = false, disk = false;
    bool debug = false, replaceOutput = false, targetSet = false, keepGoing = false, moduleTest = false;
};
Options parseOptions(const Str &cmd, const QStringList &args) {
    Options opt;
    int i = 2;
    auto value = [&](const Str &message) {
        require(i < args.size() && !args[i].isEmpty() && !args[i].startsWith('-'), message);
        return args.at(i++);
    };
    if (i < args.size() && (args.at(i) == "--target" || args.at(i).startsWith("--target=")) &&
        (cmd == "check" || cmd == "build" || cmd == "ir" || cmd == "run" || cmd == "object" ||
         cmd == "inputs" || cmd == "preprocess")) {
        auto ordered = args;
        auto flag = ordered.takeAt(i);
        if (flag == "--target") {
            require(i < ordered.size() && !ordered.at(i).startsWith('-'), "--target 需要平台和架构");
            flag += "=" + ordered.takeAt(i);
        }
        require(i < ordered.size() && !ordered.at(i).startsWith('-'), "请指定输入文件或工程目录");
        ordered.insert(i + 1, flag);
        return parseOptions(cmd, ordered);
    }
    if (cmd == "ports") {
        if (i < args.size() && !args[i].startsWith('-'))
            opt.path = value("请指定支持库目录");
    } else if (cmd != "macros" && cmd != "toolchain")
        opt.path = value("请指定输入文件或工程目录");
    const bool emitFile = cmd == "ir" || cmd == "object" || cmd == "build";
    const bool acceptsDest = emitFile || cmd == "import" || cmd == "export" || cmd == "add";
    const bool acceptsDefines = emitFile || cmd == "run" || cmd == "check" || cmd == "export" ||
                                cmd == "preprocess" || cmd == "inputs" || cmd == "targets" || cmd == "deps";
    while (i < args.size()) {
        const auto &arg = args.at(i++);
        if (arg == "--target" || arg.startsWith("--target=")) {
            require(cmd == "macros" || cmd == "preprocess" || cmd == "inputs" || cmd == "check" ||
                        cmd == "toolchain" || cmd == "run" || emitFile,
                    "此命令不支持 --target，导出原格式固定为 Windows x86。");
            require(!opt.targetSet, "请勿重复指定 --target");
            opt.target =
                MacroTarget::parse(arg == "--target" ? value("--target 需要平台和架构") : arg.mid(9));
            require(cmd != "run" || opt.target.runnableHere(),
                    "本机不能运行 " + opt.target.name() + "，可改用 build 交叉编译。传递程序参数请加 --。");
            opt.targetSet = true;
        } else if (acceptsDefines && arg.startsWith("-D")) {
            opt.definitions << (arg == "-D" ? value("-D 需要宏名") : arg.mid(2));
        } else if (arg == "--support" && cmd == "new")
            opt.support = true;
        else if (arg == "--support" && acceptsDefines) {
            opt.supports << value("--support 需要支持库工程路径");
        } else if (arg == "--module" && (emitFile || cmd == "check" || cmd == "inputs" || cmd == "run")) {
            opt.modules << value("--module 需要易模块工程 .eproj 或 .ec 文件");
        } else if (cmd == "run") {
            // After -- or the first program argument, never consume another compiler option.
            opt.arguments = args.mid(arg == "--" ? i : i - 1);
            break;
        } else if (arg == "--module" && (cmd == "new" || cmd == "import"))
            opt.module = true;
        else if (arg == "--console" && cmd == "new")
            opt.console = true;
        else if (arg == "--types" && cmd == "library")
            opt.types = true;
        else if (arg == "--json" && (cmd == "library" || cmd == "ports" || cmd == "inputs" ||
                                     cmd == "tokens" || cmd == "toolchain"))
            opt.json = true;
        else if (arg == "--scan" && cmd == "inputs")
            opt.scan = true;
        else if (arg == "--keep-going" && cmd == "check")
            opt.keepGoing = true;
        else if (arg == "--disk" && cmd == "verify")
            opt.disk = true;
        else if (arg == "--debug" && emitFile)
            opt.debug = true;
        else if (arg == "--module-test" && cmd == "object")
            opt.moduleTest = true;
        else if (arg == "--replace-output" && (cmd == "object" || cmd == "export" || cmd == "build"))
            opt.replaceOutput = true;
        else if (arg == "-o" && emitFile && opt.dest.isEmpty())
            opt.dest = value("-o 需要输出路径");
        else if (acceptsDest && opt.dest.isEmpty() && !arg.isEmpty() && !arg.startsWith('-'))
            opt.dest = arg;
        else
            fail("ecc " + cmd + " 不支持此选项或多余参数 " + arg);
    }
    require(int(opt.console) + int(opt.module) + int(opt.support) <= 1,
            "新建工程只能选择 --console、--module、--support 之一");
    if (cmd == "build" && opt.dest.endsWith(".ec", Qt::CaseInsensitive)) {
        require(!opt.targetSet || opt.target.name() == MacroTarget::legacy().name(),
                "原版 .ec 编译目标固定为 Windows x86");
        require(!opt.debug, "原版 .ec 不保留调试信息");
        opt.target = MacroTarget::original();
    }
    if (opt.target.originalFormat && (cmd == "run" || cmd == "object" || cmd == "ir" ||
                                      (cmd == "build" && !opt.dest.endsWith(".ec", Qt::CaseInsensitive))))
        fail("legacy 用于检查或生成原版文件。生成 Windows x86 原生代码请用 --target win32。");
    require(!opt.json || !opt.types, "请仅使用 --types 或 --json 之一");
    if (acceptsDest && cmd != "ir")
        require(!opt.dest.isEmpty(), cmd == "add" ? "请指定支持库或模块" : "请指定输出路径");
    return opt;
}
int run(const QStringList &args) {
    if (args.size() < 2 || args[1] == "--help" || args[1] == "-h") {
        usage();
        return 0;
    }
    const auto &cmd = args[1];
    auto opt = parseOptions(cmd, args);
    const auto &path = opt.path, &dest = opt.dest;
    if (cmd == "toolchain") {
        auto kit = toolchain(true, opt.target);
        out << Str::fromUtf8(dump({{"runtime", kit.runtime},
                                   {"libraries", List::fromStringList(kit.libraries)},
                                   {"rpath", kit.rpath},
                                   {"platform", opt.target.system},
                                   {"linker", kit.linker},
                                   {"linkOptions", List::fromStringList(kit.linkOptions)},
                                   {"architecture", opt.target.cpu},
                                   {"bits", opt.target.bits()}}));
        return 0;
    }
    if (cmd == "macros") {
        auto names = opt.target.builtins();
        for (auto it = names.cbegin(); it != names.cend(); ++it)
            out << it.key() << "=" << it.value() << "\n";
        return 0;
    }
    if (cmd == "verify")
        return verify(path, opt.disk);
    if (cmd == "compact") {
        require(path.endsWith(".eproj", Qt::CaseInsensitive), "需要 .eproj 工程路径");
        const auto original = readFile(path);
        const auto index = readProjectIndex(original);
        const auto text = projectText(index);
        require(readProjectIndex(text) == index, "转换后工程信息不一致，已保留原文件");
        if (text != original)
            saveFile(path, text);
        out << path << "  " << original.size() << Str(" → ") << text.size() << Str(" 字节") << Qt::endl;
        return 0;
    }
    if (cmd == "ports")
        return portInventory(path, opt.json);
    if (cmd == "library") {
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
                    definitions[Str::number(i.key())] = Json{
                        {"源码", i->file}, {"行号", i->line}, {"子程序", lib.sourceCommands.key(i.key())}};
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
                    << lib.props.value(i + 1).join(" ") << "\t" << lib.events.value(i + 1).join(" ")
                    << "\n";
            }
        } else
            for (int i = 0; i < lib.commands.size(); ++i)
                out << i << "\t" << lib.commands[i] << "\n";
        return 0;
    }
    if (cmd == "new") {
        auto name = QFileInfo(path).completeBaseName();
        auto p = opt.support  ? Project::createSupport(name)
                 : opt.module ? Project::createModule(name)
                              : Project::create(name, !opt.console);
        p.write(path);
        out << Str("已创建 ") << path << Qt::endl;
        return 0;
    }
    Stats stats;
    auto p = e::open(path, &stats);
    require(!opt.moduleTest || p.index.value("类型") == "易模块", "--module-test 仅用于易模块");
    if (!opt.targetSet && !opt.target.originalFormat &&
        (cmd == "check" || cmd == "inputs" || cmd == "preprocess" || cmd == "ir" || cmd == "object" ||
         cmd == "build" || cmd == "run")) {
        opt.target = MacroTarget::projectDefault(p);
        // With no override, check the same artifact that F7 builds. An
        // explicit CPU target always requests native validation (also used
        // by CMake source modules), even if it matches the project default.
        if (cmd == "check" && !opt.keepGoing && opt.target.buildsLegacyModule(p))
            opt.target = MacroTarget::original();
        require(cmd != "run" || opt.target.runnableHere(),
                "本机不能运行 " + opt.target.name() + "，可改用 build 交叉编译。");
    }
    if (!opt.definitions.isEmpty()) {
        const auto existing = p.index.value("宏定义");
        require(existing.isUndefined() || existing.isObject(), "工程宏定义应按名称和值分列");
        auto definitions = existing.toObject();
        for (const auto &argument : opt.definitions)
            defineMacro(definitions, argument);
        p.index["宏定义"] = definitions;
    }
    for (auto &file : opt.supports)
        addSupport(p, file);
    // CMake module targets can live outside the source tree. Bind
    // their freshly built files for this invocation only.
    for (const auto &file : opt.modules)
        Dependencies::addModule(p, file, true);
    const CompileNotice notice = [](const Str &message) {
        buildMessage(err, "提醒  " + message);
    };
    if (cmd == "preprocess") {
        auto selected = preprocess(p, opt.target, true);
        for (auto &file : selected.editableSources()) {
            auto text = utf8(selected.files[file]);
            out << text;
            if (!text.endsWith('\n'))
                out << "\n";
        }
        return 0;
    }
    if (cmd == "cmake") {
        out << Str("已创建 ") << p.writeCMake(path) << Qt::endl;
        return 0;
    }
    if (cmd == "inputs") {
        QStringList supports;
        auto inputs = Dependencies::buildInputs(p, path, opt.target, opt.scan, &supports);
        if (opt.json)
            out << Str::fromUtf8(dump({{"inputs", List::fromStringList(inputs)},
                                       {"supports", List::fromStringList(supports)},
                                       {"kind", isSupport(p)                  ? "support"
                                                : p.index["类型"] == "易模块" ? "module"
                                                                              : "program"}}));
        else
            out << inputs.join("\n") << Qt::endl;
        return 0;
    }
    auto checkOutput = [&](bool managed) {
        require(managed || !opt.replaceOutput, "--replace-output 仅可用于 .ec 模块或 .o、.obj 目标文件");
        if (!QFileInfo::exists(dest))
            return;
        require(opt.replaceOutput, "输出文件已存在 " + dest);
        const auto target = cmd == "export" ? MacroTarget::original() : opt.target;
        auto active = preprocess(p, target);
        for (auto &input : Dependencies::inspectTarget(active, target).inputs(active, path))
            require(QFileInfo(dest) != QFileInfo(input), "输出文件与工程输入冲突 " + dest);
    };
    if (cmd == "targets" || cmd == "deps") {
        auto deps = Dependencies::inspect(p);
        out << deps.summary() << Qt::endl;
        return !deps.nativeTargets().isEmpty() ? 0 : 1;
    }
    if (cmd == "add") {
        require(path.endsWith(".eproj", Qt::CaseInsensitive), "请指定 .eproj 工程");
        if (dest.endsWith(".ec", Qt::CaseInsensitive) ||
            (dest.endsWith(".eproj", Qt::CaseInsensitive) && Project::read(dest).index["类型"] == "易模块"))
            Dependencies::addModule(p, dest);
        else if (dest.endsWith(".eproj", Qt::CaseInsensitive))
            addSupport(p, dest);
        else if (dest.endsWith(".npk", Qt::CaseInsensitive))
            fail("COM 包装库只用于原格式编辑和导出。可以用 ecc library 查看原接口。");
        else if (dest.endsWith(".fne", Qt::CaseInsensitive))
            Dependencies::addLibrary(p, dest);
        else
            Dependencies::addNativeLibrary(p, dest);
        p.write(path, true);
        out << Dependencies::inspect(p).summary() << Qt::endl;
        return 0;
    }
    if (cmd == "tokens") {
        bool invalid = false;
        for (auto &file : p.editableSources()) {
            auto bytes = p.files.value(file);
            auto source = utf8(bytes);
            if (bytes.startsWith("\xef\xbb\xbf"))
                source.prepend(QChar(0xfeff));
            Lexer lexer(source);
            if (!opt.json)
                out << file << "\n";
            for (;;) {
                auto t = lexer.next();
                auto kind = Token::kindName(t.kind);
                if (opt.json) {
                    Json obj{{"file", file},
                             {"kind", kind},
                             {"raw", t.raw},
                             {"spelling", t.spelling},
                             {"line", t.line},
                             {"column", t.column},
                             {"offset", t.offset},
                             {"length", t.length},
                             {"byteOffset", t.byteOffset},
                             {"byteLength", t.byteLength}};
                    out << Str::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)) << "\n";
                } else {
                    auto literal = QJsonDocument(List{t.raw}).toJson(QJsonDocument::Compact);
                    out << t.line << ":" << t.column << "\t" << kind << "\t"
                        << Str::fromUtf8(literal.mid(1, literal.size() - 2));
                    if (t.raw != t.spelling)
                        out << Str(" → ") << t.spelling;
                    out << "\n";
                }
                if (t.kind == TokenKind::End)
                    break;
                if (t.kind == TokenKind::Invalid)
                    invalid = true;
            }
        }
        return invalid ? 1 : 0;
    } else if (cmd == "export" || (cmd == "build" && dest.endsWith(".ec", Qt::CaseInsensitive))) {
        const bool module = dest.endsWith(".ec", Qt::CaseInsensitive);
        require(module || dest.endsWith(".e", Qt::CaseInsensitive), "目标文件扩展名必须为 .e 或 .ec");
        checkOutput(module);
        auto modules = saveLegacy(p, dest, libraryPath(path),
                                  module ? LegacyFormat::Module : LegacyFormat::Program, opt.replaceOutput);
        for (const auto &file : modules)
            buildMessage(out, "配套易模块 " + file);
        buildMessage(out, (module ? Str("已生成 Windows x86 易模块 ") : Str("已导出 ")) + dest);
    } else if (cmd == "check" && opt.target.originalFormat) {
        require(!opt.keepGoing, "--keep-going 仅用于原生检查，请指定 --target win32 等编译目标。");
        const auto stats = checkLegacy(p, libraryPath(path));
        const Str kind = p.index["类型"] == "易模块" ? ".ec" : ".e";
        buildMessage(out, "原版 Windows x86 " + kind + " 生成和回读校验通过  " + stats.summary());
    } else if (cmd == "check") {
        compile(p, opt.keepGoing ? Output::CheckMethods : Output::Check, false, opt.target, notice);
        buildMessage(out, "LLVM 校验通过");
    } else if (cmd == "ir" || cmd == "object" || cmd == "build") {
        if (cmd == "ir" && dest.isEmpty())
            out << Str::fromUtf8(compile(p, Output::IR, opt.debug, opt.target, notice));
        else {
            auto ext = QFileInfo(dest).suffix().toLower();
            checkOutput(cmd == "object" && (ext == "o" || ext == "obj"));
            if (cmd == "build")
                build(p, dest, opt.debug, opt.target, notice);
            else {
                const auto kind = cmd == "ir"      ? Output::IR
                                  : opt.moduleTest ? Output::ProgramObject
                                                   : Output::Object;
                saveFile(dest, compile(p, kind, opt.debug, opt.target, notice));
            }
            buildMessage(out, "已生成 " + dest);
        }
    } else if (cmd == "run") {
        BuildDirectory temp;
        require(temp.isValid(), "临时目录不可用");
#ifdef Q_OS_WIN
        auto exe = temp.filePath("app.exe");
#else
        auto exe = temp.filePath("app");
#endif
        build(p, exe, false, opt.target, notice);
        QProcess process;
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        process.setInputChannelMode(QProcess::ForwardedInputChannel);
        auto env = programEnvironment(opt.target);
        env.insert("ECC_RUN_DIRECTORY", QFileInfo(path).absolutePath());
        process.setProcessEnvironment(env);
        process.start(exe, opt.arguments);
        if (!process.waitForStarted() || !process.waitForFinished(-1) ||
            process.exitStatus() != QProcess::NormalExit)
            fail("程序运行失败 " + process.errorString());
        return process.exitCode();
    } else if (cmd == "inspect" || cmd == "source") {
        if (cmd == "inspect") {
            out << p.index["名称"].toString() << "  " << p.index["类型"].toString() << Qt::endl;
            if (stats.units || stats.windows)
                out << stats.summary() << Qt::endl;
            for (auto entry : p.index["模块"].toArray()) {
                auto ref = entry.toObject();
                out << Str("引用易模块    ") << ref["名称"].toString() << "    "
                    << ref["路径"].toString(entry.toString()) << Qt::endl;
            }
            for (Str key : {"支持库", "源码", "窗口", "资源"}) {
                auto list = key == "资源"   ? p.localResources()
                            : key == "源码" ? p.editableSources()
                                            : p.paths(key);
                for (auto &name : list)
                    out << name << "  " << p.files[name].size() << '\n';
            }
        } else {
            for (auto &src : p.editableSources())
                out << utf8(p.files[src]);
        }
    } else if (cmd == "import") {
        require(path.endsWith(".e", Qt::CaseInsensitive) || path.endsWith(".ec", Qt::CaseInsensitive),
                "只能导入 .e 或 .ec 文件");
        if (opt.module)
            p.index["类型"] = "易模块";
        Dependencies::rebase(p, QFileInfo(dest).absolutePath());
        p.write(dest);
        out << stats.summary() << Str("\n已生成 ") << dest << Qt::endl;
    } else {
        usage();
        return 2;
    }
    return 0;
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    out.setCodec("UTF-8");
    err.setCodec("UTF-8");
    auto args = e::applicationArguments();
    auto cmd = args.value(1);
    framedMessages = (cmd == "check" || cmd == "object" || cmd == "export") &&
                     qgetenv("ECC_IDE_BUILD_MESSAGES") == "utf8-hex";
    try {
#ifdef ECC_ENABLE_MCP
        if (cmd == "mcp")
            return e::mcp::serve(args.mid(2));
#endif
        return run(args);
    } catch (const std::exception &x) {
        buildMessage(err, QString::fromUtf8(x.what()));
        return 1;
    }
}
