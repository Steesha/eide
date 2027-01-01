#include "cli/driver.hpp"
#include "compiler.hpp"
#include "dependencies.hpp"
#include "program_environment.hpp"
#include <QProcess>

namespace e::cli {
int Driver::compileCommand(const Options &opt, const Project &p) {
    const auto cmd = opt.command;
    const auto &path = opt.path, &dest = opt.dest;
    const CompileNotice notice = [this](const Str &message) {
        buildMessage(err, "提醒  " + message);
    };
    auto checkOutput = [&](bool managed) {
        require(managed || !opt.replaceOutput, "--replace-output 仅可用于 .ec 模块或 .o、.obj 目标文件");
        if (!QFileInfo::exists(dest))
            return;
        require(opt.replaceOutput, "输出文件已存在 " + dest);
        const auto target = cmd == Command::Export ? MacroTarget::original() : opt.target;
        auto active = preprocess(p, target);
        for (auto &input : Dependencies::inspectTarget(active, target).inputs(active, path))
            require(QFileInfo(dest) != QFileInfo(input), "输出文件与工程输入冲突 " + dest);
    };
    if (cmd == Command::Export || opt.exportsModule()) {
        const bool module = dest.endsWith(".ec", Qt::CaseInsensitive);
        require(module || dest.endsWith(".e", Qt::CaseInsensitive), "目标文件扩展名必须为 .e 或 .ec");
        checkOutput(module);
        auto modules = saveLegacy(p, dest, libraryPath(path),
                                  module ? LegacyFormat::Module : LegacyFormat::Program, opt.replaceOutput);
        for (const auto &file : modules)
            buildMessage(out, "配套易模块 " + file);
        buildMessage(out, (module ? Str("已生成 Windows x86 易模块 ") : Str("已导出 ")) + dest);
    } else if (cmd == Command::Check && opt.target.originalFormat) {
        require(!opt.keepGoing, "--keep-going 仅用于原生检查，请指定 --target win32 等编译目标。");
        const auto stats = checkLegacy(p, libraryPath(path));
        const Str kind = p.isModule() ? ".ec" : ".e";
        buildMessage(out, "原版 Windows x86 " + kind + " 生成和回读校验通过  " + stats.summary());
    } else if (cmd == Command::Check) {
        compile(p, opt.keepGoing ? Output::CheckMethods : Output::Check, false, opt.target, notice);
        buildMessage(out, "LLVM 校验通过");
    } else if (cmd == Command::IR || cmd == Command::Object || cmd == Command::Build) {
        if (cmd == Command::IR && dest.isEmpty())
            out << Str::fromUtf8(compile(p, Output::IR, opt.debug, opt.target, notice));
        else {
            auto ext = QFileInfo(dest).suffix().toLower();
            checkOutput(cmd == Command::Object && (ext == "o" || ext == "obj"));
            if (cmd == Command::Build)
                build(p, dest, opt.debug, opt.target, notice);
            else {
                const auto kind = cmd == Command::IR ? Output::IR
                                  : opt.moduleTest   ? Output::ProgramObject
                                                     : Output::Object;
                saveFile(dest, compile(p, kind, opt.debug, opt.target, notice));
            }
            buildMessage(out, "已生成 " + dest);
        }
    } else if (cmd == Command::Run) {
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
    } else {
        usage();
        return 2;
    }
    return 0;
}
} // namespace e::cli
