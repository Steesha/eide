#include "cli/driver.hpp"
#include "linker.hpp"

namespace e::cli {
// A Visual Studio custom build can transcode UTF-8 as the OEM code page
// before the IDE ever sees it. Only frame messages during an IDE build.
// In particular the machine-readable inputs and toolchain JSON stay UTF-8.
void Driver::buildMessage(QTextStream &stream, const Str &message) {
    if (framedMessages)
        stream << "ECC_LOG=hex:" << message.toUtf8().toHex();
    else
        stream << message;
    stream << Qt::endl;
}

void Driver::usage() {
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
    if (serve)
        out << Str(
            "  ecc mcp     [--root 工作目录] [--ide 连接名] [--write] [--build]  启动标准输入输出 MCP 服务\n"
            "  ecc mcp config 客户端 [选项]  生成注册命令或配置，详见 ecc mcp --help\n");
}

int Driver::run(const QStringList &args) {
    const auto verb = args.value(0);
    framedMessages = (verb == "check" || verb == "object" || verb == "export") &&
                     qgetenv("ECC_IDE_BUILD_MESSAGES") == "utf8-hex";
    try {
        if (serve && verb == "mcp")
            return serve(args.mid(1));
        return execute(parseOptions(args));
    } catch (const std::exception &error) {
        buildMessage(err, Str::fromUtf8(error.what()));
        return 1;
    }
}

int Driver::execute(Options opt) {
    const auto cmd = opt.command;
    if (cmd == Command::Help || cmd == Command::Unknown) {
        usage();
        return cmd == Command::Help ? 0 : 2;
    }
    const auto &path = opt.path;
    if (cmd == Command::Toolchain) {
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
    if (cmd == Command::Macros) {
        auto names = opt.target.builtins();
        for (auto it = names.cbegin(); it != names.cend(); ++it)
            out << it.key() << "=" << it.value() << "\n";
        return 0;
    }
    if (cmd == Command::Verify)
        return verify(path, opt.disk);
    if (cmd == Command::Compact) {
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
    if (cmd == Command::Ports)
        return portInventory(path, opt.json);
    if (cmd == Command::Library)
        return library(opt);
    if (cmd == Command::New) {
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
    opt.applyTo(p);
    return projectCommand(opt, p, stats);
}
} // namespace e::cli
