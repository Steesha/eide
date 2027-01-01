// Runtime calls have a stable C ABI. No Qt types are exposed in generated IR.
#include "runtime/internal.hpp"
#include "rt_array.hpp"
#include "platform/arguments.hpp"
#include "platform/display.hpp"
#include <cstdio>
#include <cstdlib>

#ifdef Q_OS_WIN
#include "platform/localfile_win.hpp"
#include <fcntl.h>
#include <io.h>
#else
#include <termios.h>
#include <unistd.h>
#endif
using namespace e::rt;
#ifdef Q_OS_WIN
namespace e::rt {
QFunctionPointer bufferApi(QFunctionPointer api, const char *name);
}
#endif
namespace {
QStringList arguments;
QFileInfo program;
QString workingRoot;
QElapsedTimer uptime;
} // namespace

bool e::rt::testingRequested() {
    return arguments.contains("--ecc-test");
}
extern "C" {
i32 e_system_language() {
    const auto locale = QLocale::system();
    if (locale.language() == QLocale::Japanese)
        return 4;
    if (locale.language() != QLocale::Chinese)
        return 2;
    return locale.script() == QLocale::TraditionalChineseScript ? 3 : 1;
}
i32 e_os_version_part(i32 part) {
    const auto os = QOperatingSystemVersion::current();
    if (part == 1)
        return os.majorVersion();
    if (part == 2)
        return os.minorVersion();
    if (part == 3)
        return os.microVersion();
    return -1;
}
i32 e_platform_version(i32 detail) {
#if defined(Q_OS_WIN)
    if (!detail)
        return 3;
    auto os = QOperatingSystemVersion::current();
    bool workstation = true;
    OSVERSIONINFOEXW info{};
    info.dwOSVersionInfoSize = sizeof info;
    info.wProductType = VER_NT_WORKSTATION;
    workstation =
        VerifyVersionInfoW(&info, VER_PRODUCT_TYPE, VerSetConditionMask(0, VER_PRODUCT_TYPE, VER_EQUAL));
    if (os.majorVersion() >= 10)
        return workstation ? 5 : 6;
    if (os.majorVersion() == 6 && os.minorVersion() >= 0 && os.minorVersion() <= 3) {
        static const int versions[][2] = {{13, 14}, {12, 11}, {10, 9}, {8, 7}};
        return versions[os.minorVersion()][workstation];
    }
    return 3;
#elif defined(Q_OS_LINUX)
    Q_UNUSED(detail)
    return 4;
#else
    Q_UNUSED(detail)
    // The legacy enum has no macOS value.
    return 0;
#endif
}
void e_start(i32 argc, char **argv) {
    e::configureDisplay();
#ifdef Q_OS_WIN
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    uptime.start();
    workingRoot = qEnvironmentVariable("ECC_RUN_DIRECTORY");
    qunsetenv("ECC_RUN_DIRECTORY");
    arguments.clear();
#ifdef Q_OS_WIN
    auto wide = e::windowsArguments();
    if (!wide.isEmpty()) {
        std::vector<wchar_t> path(32768);
        auto n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        program = QFileInfo(n > 0 && n < path.size() ? QString::fromWCharArray(path.data(), int(n))
                                                     : wide.first());
        arguments = wide.mid(1);
        return;
    }
#endif
    if (argc)
        program = QFileInfo(QString::fromLocal8Bit(argv[0]));
    for (int i = 1; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));
}
QFunctionPointer e_native_symbol(const char *library, const char *symbol) {
    thread_local QMap<QPair<QByteArray, QByteArray>, QFunctionPointer> resolved;
    auto key = qMakePair(QByteArray(library), QByteArray(symbol));
    if (resolved.contains(key))
        return resolved.value(key);
    auto filename = QString::fromUtf8(library);
    QLibrary lib(filename);
    lib.setLoadHints(QLibrary::PreventUnloadHint);
    auto fn = lib.resolve(symbol);
    if (!fn)
        error("无法解析外部命令 " + filename + " · " + QString::fromUtf8(symbol) + "  " +
              lib.errorString());
#ifdef Q_OS_WIN
    fn = bufferApi(fn, symbol);
#endif
    resolved.insert(key, fn);
    return fn;
}
const char *e_native_bytes(const Object *value) {
    return value ? static_cast<const Text *>(value)->data.constData() : "";
}
Object *e_native_string(const char *value, i32 ansiText) {
    if (!value)
        return new Text({});
    return ansiText ? text(decode(value)) : text(value);
}
Object *e_arguments() {
    return stringArray(arguments);
}
Object *e_program_path() {
    return text(QDir::toNativeSeparators(program.absoluteFilePath()));
}
Object *e_host_name() {
    return text(QSysInfo::machineHostName());
}
Object *e_directory(i32 kind) {
    if (kind == 65)
        return text(QDir::toNativeSeparators(workingRoot.isEmpty() ? program.absolutePath() : workingRoot));
    if (kind == 66)
        return text(program.fileName());
    return text(QDir::toNativeSeparators(QDir::currentPath()));
}
Object *e_env(Object *name) {
    return text(qEnvironmentVariable(bytes(name).constData()));
}
i32 e_setenv(Object *name, Object *value) {
    auto k = bytes(name);
    if (k.isEmpty() || k.contains('=') || k.contains('\0'))
        return 0;
    return qputenv(k.constData(), str(value).toLocal8Bit());
}
i32 e_ticks() {
    return i32(uptime.elapsed());
}
void e_pump() {
    if (QCoreApplication::instance())
        QCoreApplication::processEvents();
}
void e_delay(i32 n) {
    if (n > 0)
        QThread::msleep(n);
}
i32 e_run_command(Object *command, i32 wait, i32 display) {
    auto args = QProcess::splitCommand(str(command));
    if (args.isEmpty())
        return 0;
    auto name = args.takeFirst();
    QProcess child;
    child.setProgram(name);
    child.setArguments(args);
    child.setProcessChannelMode(QProcess::ForwardedChannels);
#ifdef Q_OS_WIN
    if (display)
        child.setCreateProcessArgumentsModifier([display](QProcess::CreateProcessArguments *p) {
            p->startupInfo->dwFlags |= 1;
            p->startupInfo->wShowWindow = WORD(display);
        });
#else
    Q_UNUSED(display)
#endif
    if (!wait)
        return child.startDetached();
    child.start();
    return child.waitForStarted() && child.waitForFinished(-1);
}
Object *e_file_read(Object *path) {
    constexpr int limit = 512 * 1024 * 1024;
    auto filename = str(path).replace('\\', '/');
#ifdef Q_OS_WIN
    if (filename.endsWith(".lnk", Qt::CaseInsensitive))
        return new Text(winfile::readLocal(winfile::localPath(filename), limit));
#endif
    QFile f(filename);
    if (!f.open(QIODevice::ReadOnly) || f.size() > limit)
        return new Text({});
    return new Text(f.readAll());
}
i32 e_file_write(Object *path, Object *data) {
    auto filename = str(path).replace('\\', '/');
    auto content = bytes(data);
#ifdef Q_OS_WIN
    if (filename.endsWith(".lnk", Qt::CaseInsensitive))
        return winfile::saveShortcut(filename, content);
#endif
    QSaveFile f(filename);
    return f.open(QIODevice::WriteOnly) && f.write(content) == content.size() && f.commit();
}
void e_print(Object *value, i32 end) {
    auto b = bytes(value);
    std::fwrite(b.data(), 1, size_t(b.size()), stdout);
    if (end)
        std::fputc('\n', stdout);
    std::fflush(stdout);
}
void e_console(Object *value, i32 device) {
    auto out = device == 2 ? stderr : stdout;
#ifdef Q_OS_WIN
    HANDLE handle = GetStdHandle(device == 2 ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode = 0, n = 0;
    if (GetConsoleMode(handle, &mode)) {
        auto line = str(value);
        WriteConsoleW(handle, line.utf16(), DWORD(line.size()), &n, nullptr);
        return;
    }
#endif
    auto b = bytes(value);
    std::fwrite(b.constData(), 1, size_t(b.size()), out);
    std::fflush(out);
}
Object *e_console_input(i32 echo) {
#ifdef Q_OS_WIN
    auto input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0, n = 0;
    if (GetConsoleMode(input, &mode)) {
        bool quiet = !echo && SetConsoleMode(input, (mode | ENABLE_LINE_INPUT) & ~ENABLE_ECHO_INPUT);
        wchar_t buf[2050];
        bool ok = ReadConsoleW(input, buf, 2050, &n, nullptr);
        if (quiet)
            SetConsoleMode(input, mode);
        if (!ok)
            return text("");
        while (n && (buf[n - 1] == '\r' || buf[n - 1] == '\n'))
            --n;
        return text(QString::fromWCharArray(buf, int(qMin<DWORD>(2048, n))));
    }
#else
    termios mode{};
    bool quiet = !echo && tcgetattr(STDIN_FILENO, &mode) == 0;
    if (quiet) {
        auto settings = mode;
        settings.c_lflag &= ~ECHO;
        quiet = tcsetattr(STDIN_FILENO, TCSANOW, &settings) == 0;
    }
#endif
    QByteArray inputBytes;
    for (int c; (c = std::getc(stdin)) != EOF && c != '\n';)
        if (inputBytes.size() < 8192)
            inputBytes += char(c);
#ifndef Q_OS_WIN
    if (quiet)
        tcsetattr(STDIN_FILENO, TCSANOW, &mode);
#endif
    if (inputBytes.endsWith('\r'))
        inputBytes.chop(1);
    return text(QString::fromUtf8(inputBytes).left(2048));
}
void e_check(i32 failed, const char *location) {
    if (failed)
        std::fprintf(stderr, "%s  检查条件未成立\n", location);
}
void e_exit(i32 code) {
    endProgram(code);
}

void e_core_init(i32 argc, char **argv) {
    // A non-GUI project still needs Qt's plugin search paths and event
    // dispatcher, e.g. for database drivers and asynchronous components.
    static int count = argc;
    static QCoreApplication app(count, argv);
}
} // extern "C"
