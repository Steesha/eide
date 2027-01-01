#include "workbench.hpp"
#include "cmake_paths.hpp"
#include "workbench/progress.hpp"
#include <QThreadPool>

namespace e::ide {
void Workbench::RemoveBuild::operator()(BuildDirectory *dir) const {
#ifdef Q_OS_WIN
    // Waiting for a just-exited program to release its executable must
    // not delay the next edit or F5. Only the temporary directory moves.
    if (!QCoreApplication::closingDown()) {
        QThreadPool::globalInstance()->start([dir] { delete dir; });
        return;
    }
#endif
    delete dir;
}
namespace {
#ifdef Q_OS_WIN
const Str nativeSuffix = ".exe";
#else
const Str nativeSuffix;
#endif
} // namespace

void Workbench::step(bool compileAndRun, bool checkOnly) {
    if (!projectOpen || process.state() != QProcess::NotRunning)
        return;
    require(!compileAndRun || runnable(), project.index["类型"].toString() + "不能单独运行");
    require(!compileAndRun || buildTarget.runnableHere(),
            "本机不能运行 " + buildTarget.name() + "，请使用编译命令。");
    if (useCMake->isChecked()) {
        cmakeStart(checkOnly ? CMakeTask::Check : compileAndRun ? CMakeTask::Run : CMakeTask::Build);
        return;
    }
    if (!compileAndRun && buildTarget.artifactTarget(project).originalFormat) {
        if (checkOnly) {
            sync();
            auto stats =
                background(this, "检查易模块", path, {"正在生成并回读 Windows x86 易模块"},
                           [p = project, lib = libraryPath(path)](auto &) { return checkLegacy(p, lib); });
            showInfo("原版 Windows x86 .ec 生成和回读校验通过  " + stats.summary(), true);
        } else
            exportOriginal(LegacyFormat::Module);
        return;
    }
    sync();
    // F5 needs only the selected branch. The platform panel keeps the
    // multi-target result used by the editor and the dependency dialog.
    auto current = background(
        this, "检查编译依赖", path, {"正在检查 " + buildTarget.name() + " 的依赖"},
        [p = project, target = buildTarget](auto &) { return Dependencies::inspectTarget(p, target); });
    if (!current.problems().isEmpty()) {
        if (!manageDependencies(true))
            return;
        current = dependencies;
    }
    current.check(buildTarget.name());
    buildDir.reset(new BuildDirectory);
    require(buildDir->isValid(), "无法创建编译目录");
    auto temp = buildDir->filePath("程序.eproj");
    auto copy = project;
    Dependencies::rebase(copy, buildDir->path());
    copy.write(temp);
    launching = compileAndRun;
    stopping = false;
    Str cmd = checkOnly ? "check" : (compileAndRun || buildsProgram()) ? "build" : "object";
    QStringList args{cmd, temp, "--target", buildTarget.name()};
    // Rebasing a relative reference from a shared project into a local
    // build directory can turn it into an absolute UNC path. The compiler
    // process only sees the snapshot, not the IDE's in-memory selection.
    for (const auto &item : current.items) {
        if (item.kind == DependencyKind::Module && item.owner.isEmpty() &&
            QDir::fromNativeSeparators(item.path).startsWith("//"))
            args << "--module" << item.path;
    }
    if (!checkOnly) {
        executable = buildDir->filePath("program" + nativeSuffix);
        if (!compileAndRun) {
            const Str suffix = buildTarget.system == "Windows" ? (buildsProgram() ? ".exe" : ".obj")
                                                               : (buildsProgram() ? "" : ".o");
            executable = QFileDialog::getSaveFileName(
                this, (buildsProgram() ? Str("编译") : Str("编译为目标文件")) + "  " + buildTarget.name(),
                safeName(project.index["名称"].toString()) + suffix);
            if (executable.isEmpty()) {
                buildDir.reset();
                return;
            }
            require(!QFileInfo::exists(executable), "文件已存在，请选择其他输出文件名");
        }
        args << executable;
        if (compileAndRun)
            args << "--debug";
    }
    log->clear();
    showInfo("正在检查程序...   当前目标 " + buildTarget.name() + "    依赖允许 " +
                 current.targets.join("、"),
             true);
    debugActions(false);
    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    process.setWorkingDirectory(path.isEmpty() ? QDir::currentPath() : QFileInfo(path).absolutePath());
    process.start(QCoreApplication::applicationDirPath() + "/ecc" + nativeSuffix, args);
}
void Workbench::processOutput() {
    auto bytes = process.readAllStandardOutput();
    auto text = outputDecoder ? outputDecoder->toUnicode(bytes) : Str::fromUtf8(bytes);
#ifdef Q_OS_WIN
    if (!cmake.pendingConfigure.isEmpty()) {
        cmake.pendingOutput += text;
        return;
    }
    if (cmake.task != CMakeTask::Idle && !cmake.configuring)
        text = cmakeBuildMessages(cmake.pendingOutput, text, process.state() == QProcess::NotRunning);
#endif
    if (!text.isEmpty()) {
        auto c = log->textCursor();
        c.movePosition(QTextCursor::End);
        c.insertText(text);
        log->setTextCursor(c);
    }
}
void Workbench::processFinished(int result, QProcess::ExitStatus status) {
    processOutput();
    if (cmake.task != CMakeTask::Idle && cmakeFinished(result, status))
        return;
    if (launching && !result && status == QProcess::NormalExit && !stopping) {
        launching = false;
        showInfo("编译通过，正在运行。", true);
        try {
            listenForDebugger();
        } catch (const Error &e) {
            showError(e.message);
            disconnectDebugger();
            buildDir.reset();
            debugActions(true);
            return;
        }
        process.start(executable, runArguments);
        return;
    }
    showInfo(stopping                         ? "已停止。"
             : status == QProcess::NormalExit ? Str("执行完毕，退出码 %1。").arg(result)
                                              : "进程异常退出。",
             true);
    disconnectDebugger();
    buildDir.reset();
    debugActions(true);
}
void Workbench::stop() {
    stopping = true;
    if (process.state() != QProcess::NotRunning)
        process.kill();
}
} // namespace e::ide
