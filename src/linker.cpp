#include "linker.hpp"
#include "target_runtime.hpp"
#include <QProcess>
#include <QStandardPaths>

namespace e {
static QStringList windowsLibraries() {
    return {"user32.lib",      "shell32.lib", "ole32.lib",   "oleaut32.lib", "uuid.lib",
            "advapi32.lib",    "sapi.lib",    "mpr.lib",     "winmm.lib",    "setupapi.lib",
            "xinput9_1_0.lib", "gdi32.lib",   "comctl32.lib"};
}
static Toolchain crossToolchain(const MacroTarget &target) {
    require(target.system == "Windows",
            "尚未配置 " + target.name() + " 链接器和运行库，可用 object 生成目标文件");
    const auto root = runtimeDirectory(target);
    Toolchain kit;
    kit.runtime = root.filePath("ert.lib");
    require(root.exists("ert.lib") && root.exists("eproject.lib"),
            "缺少 " + target.name() + " 运行库，请安装到 " + root.absolutePath() +
                " 或用 ECC_TARGETS_DIR 指定目标目录");
    kit.libraries << root.filePath("eproject.lib");
    for (const auto &name :
         QStringList{"PrintSupport", "Sql", "Xml", "Network", "Multimedia", "Widgets", "Gui", "Core"}) {
        const auto path = "lib/Qt5" + name + ".lib";
        if (name == "Multimedia" && !root.exists(path))
            continue;
        require(root.exists(path), "缺少 " + target.name() + " 导入库 " + root.filePath(path));
        kit.libraries << root.filePath(path);
    }
    kit.libraries << "winsqlite3.lib" << windowsLibraries() << "kernel32.lib" << "msvcrt.lib"
                  << "msvcprt.lib"
                  << "vcruntime.lib" << "ucrt.lib" << "oldnames.lib";
    const auto arch = target.cpu == "x86_64" ? Str("x64") : target.cpu;
    kit.linkOptions << "/nologo" << "/machine:" + arch << "/subsystem:console";
    auto dirs = qEnvironmentVariable("ECC_WINDOWS_LIB").split(QDir::listSeparator(), Qt::SkipEmptyParts);
#ifdef ECC_MSVC_LIB_DIRS
    if (dirs.isEmpty()) {
        for (const auto &path : Str(ECC_MSVC_LIB_DIRS).split('|', Qt::SkipEmptyParts)) {
            auto original = QDir::fromNativeSeparators(path);
            dirs << original.section('/', 0, -2) + "/" + arch;
        }
    }
    kit.linker = QFileInfo(ECC_CXX).dir().filePath("link.exe");
#else
    kit.linker = QStandardPaths::findExecutable("lld-link");
#ifdef ECC_LLD_LINK
    if (kit.linker.isEmpty() && QFileInfo(ECC_LLD_LINK).isExecutable())
        kit.linker = ECC_LLD_LINK;
#endif
#endif
    if (root.exists("lib/msvc"))
        dirs << root.filePath("lib/msvc");
    for (const auto &dir : dirs)
        kit.linkOptions << "/libpath:" + QDir::toNativeSeparators(dir);
    return kit;
}
Toolchain toolchain(bool debug, const MacroTarget &target) {
    if (target.name() != MacroTarget::host().name())
        return crossToolchain(target);
    Toolchain kit;
    kit.linker = ECC_CXX;
    kit.runtime = QCoreApplication::applicationDirPath() + "/" + ECC_RT;
    kit.libraries << QCoreApplication::applicationDirPath() + "/" + ECC_PROJECT;
    kit.libraries << Str(ECC_QT_PRINT) << Str(ECC_SQLITE) << Str(ECC_QT_SQL) << Str(ECC_QT_XML);
    Q_UNUSED(debug)
    kit.libraries << Str(ECC_QT_NETWORK);
#ifdef Q_OS_MACOS
    kit.libraries << "-Wl,-framework,CoreFoundation" << "-Wl,-framework,Foundation"
                  << "-Wl,-framework,AVFoundation" << "-Wl,-framework,CoreMIDI"
                  << "-Wl,-framework,CoreAudio" << "-lobjc";
#elif defined(ECC_ICU_I18N)
    kit.libraries << Str(ECC_ICU_I18N) << Str(ECC_ICU_CORE);
#endif
#ifdef ECC_QT_TTS
    kit.libraries << Str(ECC_QT_TTS);
#endif
#ifdef ECC_ESPEAK
    kit.libraries << Str(ECC_ESPEAK);
#endif
#ifdef ECC_ALSA
    kit.libraries << Str(ECC_ALSA);
#endif
#ifdef ECC_PAD_LIBRARY
    kit.libraries << Str(ECC_PAD_LIBRARY);
#endif
#ifdef ECC_QT_MEDIA
    kit.libraries << Str(ECC_QT_MEDIA);
#endif
    kit.libraries << Str(ECC_QT_WIDGETS) << Str(ECC_QT_GUI) << Str(ECC_QT_CORE);
#ifdef Q_OS_WIN
    const QDir installed(QCoreApplication::applicationDirPath() + "/lib");
    for (auto &path : kit.libraries) {
        const auto name = QFileInfo(path).fileName();
        if (name.startsWith("Qt5") && installed.exists(name))
            path = installed.filePath(name);
    }
    kit.libraries << windowsLibraries();
#else
    QDir folder = QFileInfo(ECC_QT_CORE).absoluteDir();
#ifdef Q_OS_MACOS
    while (folder.absolutePath().contains(".framework") && folder.cdUp()) {
    }
#endif
    kit.rpath = folder.absolutePath();
#endif
    return kit;
}
void linkProgram(QStringList args, const Str &output, bool debug, const MacroTarget &target) {
    auto kit = toolchain(debug, target);
    require(QFileInfo::exists(kit.runtime), "找不到运行库 " + kit.runtime);
    auto dest = QFileInfo(output).absoluteFilePath();
    QProcess linker;
    args << kit.runtime;
    args << kit.libraries;
    if (target.name() != MacroTarget::host().name()) {
        require(!kit.linker.isEmpty(), "找不到 lld-link，请安装 LLVM 的 LLD 链接器");
        require(kit.linkOptions.filter("/libpath:").size() > 0,
                "请使用 ECC_WINDOWS_LIB 指定目标架构的 MSVC、UCRT 和 Windows SDK 库目录");
        // Invoke link.exe / lld-link directly, so explicitly include their
        // default asInvoker manifest in the PE, as the CMake driver does.
        args << kit.linkOptions << "/manifest:embed" << "/out:" + dest;
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove("LIB"); // The host development prompt may target another CPU.
#ifdef ECC_WINDOWS_SDK_BIN
        env.insert("PATH", QDir::toNativeSeparators(ECC_WINDOWS_SDK_BIN) + ";" + env.value("PATH"));
#endif
        linker.setProcessEnvironment(env);
    } else {
#ifdef Q_OS_WIN
        args << "/Fe:" + dest;
#ifdef ECC_MSVC_LIB_DIRS
        args << "/link";
        for (const auto &path : Str(ECC_MSVC_LIB_DIRS).split('|', Qt::SkipEmptyParts))
            args << "/LIBPATH:" + QDir::toNativeSeparators(path);
#endif
#else
        args << "-Wl,-rpath," + kit.rpath << "-o" << dest;
#endif
    }
    linker.setProcessChannelMode(QProcess::MergedChannels);
    linker.start(kit.linker, args);
    if (!linker.waitForStarted() || !linker.waitForFinished(120000))
        fail("链接失败 " + linker.errorString() + "\n" + Str::fromUtf8(linker.readAll()));
    if (linker.exitStatus() != QProcess::NormalExit || linker.exitCode() != 0)
        fail(Str("链接失败，退出码 %1\n").arg(linker.exitCode()) + Str::fromUtf8(linker.readAll()));
}
} // namespace e
