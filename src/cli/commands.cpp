#include "cli/driver.hpp"
#include <iterator>
#include <string_view>

namespace e::cli {
namespace {
struct CommandInfo {
    Command id;
    const char *name;
    const char *arguments;
    const char *description;
};

constexpr CommandInfo commands[]{
    {Command::New, "new", "工程.eproj [--console|--module|--support]",
     "默认新建窗口程序。也可以创建控制台、模块或支持库。"},
    {Command::Add, "add", "工程.eproj <内置库名|支持库.eproj|支持库.fne|模块.eproj|模块.ec>",
     "把依赖写入工程，后续检查和构建都使用该依赖。"},
    {Command::Import, "import", "程序.e|模块.ec 工程.eproj [--module]",
     "将输入文件展开为可编辑的工程、源码和资源。"},
    {Command::Export, "export", "工程或源码 程序.e|模块.ec [--replace-output]",
     "按 Windows x86 分支导出。只有 .ec 可显式替换已有输出。"},
    {Command::Compact, "compact", "工程.eproj", "整理分段文本并省略默认值，保留源码和资源。"},
    {Command::Verify, "verify", "文件或目录 [--disk]",
     "逐字节比较 .e 和 .ec 转换前后的内容。--disk 还会验证工程落盘后重读的结果。"},
    {Command::Check, "check", "工程或源码 [--keep-going]",
     "汇总错误时加 --keep-going。检查整个模块的 LLVM 代码可用 --target win32，回读验证用 --target legacy。"},
    {Command::Run, "run", "工程或源码 [选项] [-- 运行参数...]",
     "编译到临时目录并运行。模块也可以直接运行。首个程序参数之后的内容原样转交。"},
    {Command::Build, "build", "工程或源码 可执行文件|模块.ec [--debug]",
     "生成本机程序或发布 Windows x86 易模块。仅 .ec 可用 --replace-output，且不能加 --debug。"},
    {Command::Object, "object", "工程或源码 输出.o|输出.obj [--debug] [--module-test] [--replace-output]",
     "只生成目标文件。为易模块加 --module-test 可以保留入口和临时子程序。"},
    {Command::IR, "ir", "工程或源码 [输出.ll] [--debug]", "输出 LLVM IR。省略输出路径时写入标准输出。"},
    {Command::CMake, "cmake", "工程.eproj", "在工程旁生成 CMake 构建脚本，保留已有脚本。"},
    {Command::Targets, "targets", "工程或源码", "查看目标平台、依赖限制和导出兼容性。"},
    {Command::Toolchain, "toolchain", "[--target 平台-架构] --json", "查看链接器、目标运行库和库目录。"},
    {Command::Macros, "macros", "[--target 平台-架构]", "查看目标预定义的宏。"},
    {Command::Preprocess, "preprocess", "工程或源码", "查看条件编译和宏展开后的源码。"},
    {Command::Inputs, "inputs", "工程或源码 [--json] [--scan]", "列出构建所需的输入文件。"},
    {Command::Inspect, "inspect", "工程或源码", "查看工程和声明信息。"},
    {Command::Source, "source", "工程或源码", "输出工程中的源码。"},
    {Command::Tokens, "tokens", "工程或源码 [--json]", "查看词法单元、行列位置及原始文本。"},
    {Command::Ports, "ports", "[支持库目录] [--json]", "列出支持库的可用命令和组件。"},
    {Command::Library, "library", "支持库.fne|包装库.npk|源码支持库.eproj [--types|--json]",
     "查看单个支持库的命令、类型或接口。"},
};

constexpr bool complete() {
    if (std::size(commands) != static_cast<size_t>(Command::Unknown) - 1)
        return false;
    for (const auto &item : commands) {
        if (item.id == Command::Help || item.id == Command::Unknown)
            return false;
        for (const auto &other : commands)
            if (&item != &other && (item.id == other.id || std::string_view(item.name) == other.name))
                return false;
    }
    return true;
}
static_assert(complete(), "Each command needs exactly one name and synopsis");
} // namespace

Command commandNamed(const Str &name) {
    if (name == "deps")
        return Command::Targets;
    for (const auto &item : commands)
        if (name == QLatin1String(item.name))
            return item.id;
    return Command::Unknown;
}

void Driver::usage(Command topic) {
    if (topic == Command::Help) {
        out << QStringLiteral(
            "易语言工具链 · ECC\n使用 ecc help 命令名 查看详细选项，例如 ecc help check。\n\n");
        for (const auto &item : commands)
            out << "  ecc " << Str::fromLatin1(item.name).leftJustified(12) << Str::fromUtf8(item.arguments)
                << '\n';
        if (serve)
            out << QStringLiteral(
                "  ecc mcp         [--root 工作目录] [--ide 连接名] [--write] [--build]\n"
                "  ecc mcp config  客户端 [选项]  生成注册命令或配置，详见 ecc help mcp\n");
        return;
    }
    for (const auto &item : commands)
        if (item.id == topic)
            out << "ecc " << item.name << ' ' << Str::fromUtf8(item.arguments) << '\n'
                << Str::fromUtf8(item.description) << '\n';
    Options opt;
    opt.command = topic;
    if (opt.usesProjectTarget())
        out << QStringLiteral("  --target 平台-架构   例如 win32、win64、linux-x64 或 macos-arm64\n");
    if (opt.acceptsDefinitions())
        out << QStringLiteral("  -D名称[=值]          本次定义宏，可重复使用\n"
                              "  --support 库.eproj   本次使用源码支持库\n");
    if (opt.acceptsModules())
        out << QStringLiteral("  --module 依赖        本次引用模块工程 .eproj 或 .ec\n");
    if (opt.emitsFile())
        out << QStringLiteral("  -o 路径              也可用此选项指定输出文件\n");
}
} // namespace e::cli
