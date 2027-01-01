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

int Driver::run(const QStringList &args) {
    const auto verb = args.value(0);
    framedMessages = (verb == "check" || verb == "object" || verb == "export") &&
                     qgetenv("ECC_IDE_BUILD_MESSAGES") == "utf8-hex";
    try {
        if (serve && verb == "mcp")
            return serve(args.mid(1));
        // Only treat a help flag in the command position as a topic.
        // In particular, "run app.eproj --help" belongs to the program.
        if (verb == "help" && args.size() == 1) {
            usage();
            return 0;
        }
        if (args.size() == 2 && (verb == "help" || args[1] == "--help" || args[1] == "-h")) {
            const auto &topic = verb == "help" ? args[1] : verb;
            if (serve && topic == "mcp")
                return serve({"--help"});
            const auto command = commandNamed(topic);
            if (command == Command::Unknown) {
                buildMessage(err, "未知命令 " + topic);
                return 2;
            }
            usage(command);
            return 0;
        }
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
