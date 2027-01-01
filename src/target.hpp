#pragma once
#include "base.hpp"

namespace e {
struct Project;
Str hostPlatform();
QStringList allPlatforms();

// The preprocessor, dependency resolver, LLVM and linker share this target.
struct MacroTarget {
    Str system, cpu;
    bool originalFormat = false;
    static MacroTarget host();
    static MacroTarget projectDefault(const Project &p);
    static MacroTarget legacy() { return {"Windows", "x86"}; }
    static MacroTarget original() { return {"Windows", "x86", true}; }
    static MacroTarget parse(const Str &value);
    QMap<Str, Str> builtins() const;
    Str name() const { return system + "-" + cpu; }
    bool isWindowsX86() const { return system == "Windows" && cpu == "x86"; }
    bool buildsLegacyModule(const Project &project) const;

    // F7 and the default check agree on the deliverable. An explicit LLVM
    // target and a module's standalone test still use the native target.
    MacroTarget artifactTarget(const Project &project) const;
    static MacroTarget select(const Project &project, const Str &overrideName);
    int bits() const { return cpu.contains("64") ? 64 : 32; }
    bool runnableHere() const {
        return name() == host().name() || (system == "Windows" && host().system == system && cpu == "x86");
    }
};
} // namespace e
