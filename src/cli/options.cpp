#include "cli/options.hpp"

namespace e::cli {
bool Options::emitsFile() const {
    return command == Command::IR || command == Command::Object || command == Command::Build;
}

bool Options::usesProjectTarget() const {
    return emitsFile() || command == Command::Run || command == Command::Check ||
           command == Command::Inputs || command == Command::Preprocess;
}

bool Options::exportsModule() const {
    return command == Command::Build && dest.endsWith(".ec", Qt::CaseInsensitive);
}

Options parseOptions(const QStringList &args) {
    static const QHash<Str, Command> verbs{
        {"new", Command::New},       {"import", Command::Import},         {"compact", Command::Compact},
        {"export", Command::Export}, {"inspect", Command::Inspect},       {"targets", Command::Targets},
        {"macros", Command::Macros}, {"preprocess", Command::Preprocess}, {"inputs", Command::Inputs},
        {"cmake", Command::CMake},   {"toolchain", Command::Toolchain},   {"add", Command::Add},
        {"source", Command::Source}, {"tokens", Command::Tokens},         {"verify", Command::Verify},
        {"ports", Command::Ports},   {"library", Command::Library},       {"check", Command::Check},
        {"ir", Command::IR},         {"object", Command::Object},         {"build", Command::Build},
        {"run", Command::Run},       {"deps", Command::Targets}};
    Options opt;
    if (args.isEmpty() || args.first() == "--help" || args.first() == "-h")
        return opt;
    const auto &verb = args.first();
    const auto cmd = verbs.value(verb, Command::Unknown);
    opt.command = cmd;
    if (cmd == Command::Unknown)
        return opt;
    int i = 1;
    auto value = [&](const Str &message) {
        require(i < args.size() && !args[i].isEmpty() && !args[i].startsWith('-'), message);
        return args.at(i++);
    };
    auto targetFlag = [](const Str &arg) {
        return arg == "--target" || arg.startsWith("--target=");
    };
    auto readTarget = [&](const Str &arg) {
        require(opt.usesProjectTarget() || cmd == Command::Macros || cmd == Command::Toolchain,
                "此命令不支持 --target，导出原格式固定为 Windows x86。");
        require(!opt.targetSet, "请勿重复指定 --target");
        opt.target = MacroTarget::parse(arg == "--target" ? value("--target 需要平台和架构") : arg.mid(9));
        require(cmd != Command::Run || opt.target.runnableHere(),
                "本机不能运行 " + opt.target.name() + "，可改用 build 交叉编译。传递程序参数请加 --。");
        opt.targetSet = true;
    };
    if (opt.usesProjectTarget() && i < args.size() && targetFlag(args.at(i)))
        readTarget(args.at(i++));
    if (cmd == Command::Ports) {
        if (i < args.size() && !args[i].startsWith('-'))
            opt.path = value("请指定支持库目录");
    } else if (cmd != Command::Macros && cmd != Command::Toolchain)
        opt.path = value("请指定输入文件或工程目录");
    const bool emitFile = opt.emitsFile();
    const bool acceptsDest =
        emitFile || cmd == Command::Import || cmd == Command::Export || cmd == Command::Add;
    const bool acceptsDefines =
        opt.usesProjectTarget() || cmd == Command::Export || cmd == Command::Targets;
    while (i < args.size()) {
        const auto &arg = args.at(i++);
        if (targetFlag(arg)) {
            readTarget(arg);
        } else if (acceptsDefines && arg.startsWith("-D")) {
            opt.definitions << (arg == "-D" ? value("-D 需要宏名") : arg.mid(2));
        } else if (arg == "--support" && cmd == Command::New)
            opt.support = true;
        else if (arg == "--support" && acceptsDefines) {
            opt.supports << value("--support 需要支持库工程路径");
        } else if (arg == "--module" &&
                   (emitFile || cmd == Command::Check || cmd == Command::Inputs || cmd == Command::Run)) {
            opt.modules << value("--module 需要易模块工程 .eproj 或 .ec 文件");
        } else if (cmd == Command::Run) {
            // After -- or the first program argument, never consume another compiler option.
            opt.arguments = args.mid(arg == "--" ? i : i - 1);
            break;
        } else if (arg == "--module" && (cmd == Command::New || cmd == Command::Import))
            opt.module = true;
        else if (arg == "--console" && cmd == Command::New)
            opt.console = true;
        else if (arg == "--types" && cmd == Command::Library)
            opt.types = true;
        else if (arg == "--json" &&
                 (cmd == Command::Library || cmd == Command::Ports || cmd == Command::Inputs ||
                  cmd == Command::Tokens || cmd == Command::Toolchain))
            opt.json = true;
        else if (arg == "--scan" && cmd == Command::Inputs)
            opt.scan = true;
        else if (arg == "--keep-going" && cmd == Command::Check)
            opt.keepGoing = true;
        else if (arg == "--disk" && cmd == Command::Verify)
            opt.disk = true;
        else if (arg == "--debug" && emitFile)
            opt.debug = true;
        else if (arg == "--module-test" && cmd == Command::Object)
            opt.moduleTest = true;
        else if (arg == "--replace-output" &&
                 (cmd == Command::Object || cmd == Command::Export || cmd == Command::Build))
            opt.replaceOutput = true;
        else if (arg == "-o" && emitFile && opt.dest.isEmpty())
            opt.dest = value("-o 需要输出路径");
        else if (acceptsDest && opt.dest.isEmpty() && !arg.isEmpty() && !arg.startsWith('-'))
            opt.dest = arg;
        else
            fail("ecc " + verb + " 不支持此选项或多余参数 " + arg);
    }
    require(int(opt.console) + int(opt.module) + int(opt.support) <= 1,
            "新建工程只能选择 --console、--module、--support 之一");
    if (opt.exportsModule()) {
        require(!opt.targetSet || opt.target.isWindowsX86(), "原版 .ec 编译目标固定为 Windows x86");
        require(!opt.debug, "原版 .ec 不保留调试信息");
        opt.target = MacroTarget::original();
    }
    if (opt.target.originalFormat && (cmd == Command::Run || cmd == Command::Object || cmd == Command::IR ||
                                      (cmd == Command::Build && !opt.exportsModule())))
        fail("legacy 用于检查或生成原版文件。生成 Windows x86 原生代码请用 --target win32。");
    require(!opt.json || !opt.types, "请仅使用 --types 或 --json 之一");
    if (acceptsDest && cmd != Command::IR)
        require(!opt.dest.isEmpty(), cmd == Command::Add ? "请指定支持库或模块" : "请指定输出路径");
    return opt;
}
} // namespace e::cli
