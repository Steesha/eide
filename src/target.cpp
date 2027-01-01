#include "target.hpp"
#include "project.hpp"
#include <QSysInfo>

namespace e {
Str hostPlatform() {
#ifdef Q_OS_WIN
    return "Windows";
#elif defined(Q_OS_MACOS)
    return "macOS";
#else
    return "Linux";
#endif
}
QStringList allPlatforms() {
    return {"Windows", "Linux", "macOS"};
}
MacroTarget MacroTarget::host() {
    return {hostPlatform(), QSysInfo::buildCpuArchitecture()};
}
MacroTarget MacroTarget::projectDefault(const Project &p) {
    const auto value = p.index.value("编译目标");
    if (!value.isUndefined()) {
        require(value.isString() && !value.toString().trimmed().isEmpty(), "工程的编译目标应为平台和架构");
        auto target = parse(value.toString());
        require(!target.originalFormat, "工程的编译目标请使用 win32。legacy 仅用于原格式操作。");
        return target;
    }
    // Original module sources and compiled modules open ready for F7. A
    // referenced module always takes its caller's target, never this default.
    if (p.isModule() && p.index.value("原格式").toObject().contains("程序配置"))
        return legacy();
    return host();
}
MacroTarget MacroTarget::parse(const Str &value) {
    auto text = value.trimmed().toLower();
    if (text == "host" || text == "本机")
        return host();
    if (text == "legacy")
        return original();
    if (text == "win32")
        return legacy();
    if (text == "win64")
        return {"Windows", "x86_64"};
    auto system = text.section('-', 0, 0);
    auto cpu = text.section('-', 1);
    if (system == "win")
        system = "windows";
    if (system == "darwin" || system == "mac")
        system = "macos";
    if (cpu == "x64" || cpu == "amd64" || cpu == "x86-64")
        cpu = "x86_64";
    if (cpu == "i386" || cpu == "i686")
        cpu = "x86";
    if (cpu == "aarch64")
        cpu = "arm64";
    if (cpu == "arm32")
        cpu = "arm";
    for (auto &name : allPlatforms())
        if (system == name.toLower()) {
            if (cpu.isEmpty())
                cpu = system == "windows" ? "x86_64" : host().cpu;
            if (QStringList{"x86", "x86_64", "arm", "arm64"}.contains(cpu))
                return {name, cpu};
        }
    fail("未知预处理目标 " + value +
         "。可用 win32、win64、windows-arm64、linux-x64、linux-arm64、macos-x64、macos-arm64");
}
QMap<Str, Str> MacroTarget::builtins() const {
    bool wide = bits() == 64;
    QMap<Str, Str> values{
        {"__ECC__", "1"}, {"PTR_BITS", wide ? "64" : "32"}, {wide ? "BITS_64" : "BITS_32", "1"}};
    values[originalFormat ? "__ECC_LEGACY__" : "__ECC_NATIVE__"] = "1";
    auto add = [&](const Str &names) {
        for (auto &name : names.split(' ', Qt::SkipEmptyParts))
            values[name] = "1";
    };
    if (system == "Windows") {
        add("WINDOWS _WIN32");
        add(wide ? "WIN64 _WIN64" : "WIN32");
        if (cpu == "x86")
            values["_M_IX86"] = "600";
        else if (cpu == "x86_64")
            values["_M_X64"] = "100";
        else if (cpu == "arm64")
            add("_M_ARM64");
        else if (cpu == "arm")
            values["_M_ARM"] = "7";
    } else {
        add("UNIX __unix__");
        if (system == "macOS")
            add("MACOS __APPLE__ __MACH__");
        if (system == "Linux")
            add("LINUX __linux__");
    }
    if (cpu == "x86")
        add("X86 __i386__");
    else if (cpu == "x86_64")
        add("X64 X86_64 __x86_64__");
    else if (cpu == "arm64")
        add("ARM64 AARCH64 __aarch64__ __arm64__");
    else if (cpu == "arm")
        add("ARM ARM32 __arm__");
    return values;
}

bool MacroTarget::buildsLegacyModule(const Project &project) const {
    return isWindowsX86() && project.isModule();
}

MacroTarget MacroTarget::artifactTarget(const Project &project) const {
    return buildsLegacyModule(project) ? original() : *this;
}

MacroTarget MacroTarget::select(const Project &project, const Str &overrideName) {
    return overrideName.isEmpty() ? projectDefault(project) : parse(overrideName);
}
} // namespace e
