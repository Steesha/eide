#pragma once
#include "project.hpp"
#include <QSysInfo>

namespace e {
// CMake marks the default generator with an asterisk in --help. Its
// capabilities JSON lists all installed generators but not the default.
inline Str cmakeDefaultGenerator(const Str &help) {
    for (auto line : help.split('\n')) {
        line = line.trimmed();
        if (line.startsWith("* "))
            return line.mid(2).section('=', 0, 0).trimmed();
    }
    return {};
}
inline QStringList visualStudioOptions(const Str &generator,
                                       const Str &cpu = QSysInfo::buildCpuArchitecture()) {
    QStringList args;
    if (!generator.startsWith("Visual Studio"))
        return args;
    if (cpu == "x86") {
        args << "-A" << "Win32";
        if (qEnvironmentVariableIsEmpty("CMAKE_GENERATOR_TOOLSET"))
            args << "-T" << "host=x86";
    }
    if (cpu == "arm64")
        args << "-A" << "ARM64";
    if (cpu == "x86_64") {
        args << "-A" << "x64";
        // ARM Windows may have x64 tools without an ARM64-hosted x64 compiler.
        if (qEnvironmentVariableIsEmpty("CMAKE_GENERATOR_TOOLSET"))
            args << "-T" << "host=x64";
    }
    return args;
}
inline Str cmakeReportedPath(const Str &value) {
    // MSBuild transcodes the console output of external tools. Accept both
    // UTF-8 hex and the plain paths reported by other generators.
    if (!value.startsWith("hex:"))
        return value;
    auto hex = value.mid(4).toLatin1();
    auto bytes = Bytes::fromHex(hex);
    if (bytes.toHex() != hex || bytes.contains('\0'))
        return {};
    auto path = Str::fromUtf8(bytes);
    return path.toUtf8() == bytes ? path : Str{};
}
// QProcess can split an encoded message anywhere, including in its prefix.
// Keep just the unfinished line, and leave other tools' output unchanged.
inline Str cmakeBuildMessages(Str &pending, const Str &chunk, bool finished) {
    pending += chunk;
    int end = finished ? pending.size() : pending.lastIndexOf('\n') + 1;
    if (!end)
        return {};
    auto result = pending.left(end);
    pending.remove(0, end);
    if (!result.contains("hex:"))
        return result;
    auto lines = result.split('\n');
    for (auto &line : lines) {
        auto trimmed = line.trimmed();
        int start = -1;
        if (trimmed.startsWith("ECC_LOG=hex:") || trimmed.startsWith("ECC_RUN=hex:"))
            start = 8;
        else if (trimmed.startsWith("ECC_TARGET="))
            start = trimmed.indexOf(" hex:") + 1;
        if (start <= 0)
            continue;
        auto message = cmakeReportedPath(trimmed.mid(start));
        if (!message.isEmpty())
            line = trimmed.startsWith("ECC_LOG=") ? message : trimmed.left(start) + message;
    }
    return lines.join('\n');
}
} // namespace e
