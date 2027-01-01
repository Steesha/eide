#pragma once
#include "project.hpp"

namespace e {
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
    bool buildsLegacyModule(const Project &p) const {
        return system == "Windows" && cpu == "x86" && p.index["类型"] == "易模块";
    }
    int bits() const { return cpu.contains("64") ? 64 : 32; }
    bool runnableHere() const {
        return name() == host().name() || (system == "Windows" && host().system == system && cpu == "x86");
    }
};
inline const Str legacyX86Guard = "#如果 已定义(WIN32) 且 已定义(X86)  ' 原版 x86 专用，其他架构需另行实现";
int legacyX86Blocks(const Project &project);
struct MacroChange {
    int line;
    Str name, replacement;
    bool removed = false;
};
struct ExpandedSource {
    Str text;
    QSet<int> inactive;
    QVector<int> sourceLines; // Original line for every emitted compact line.
    QVector<MacroChange> changes;
    Project::MacroScope scope;
};
Str macroValueText(const QJsonValue &value);
void defineMacro(Json &definitions, const Str &argument);
bool hasDirectives(const Str &text);
bool usesMacros(const Project &p);
bool onlyLegacyGuards(const Project &p, bool *separateFormat = nullptr);
bool macroDefined(const Project &p, const Str &file, int line, const Str &name, const MacroTarget &target);
const QSet<Str> &builtinMacros();
ExpandedSource expandSource(const Str &source, const Str &file, const Json &definitions,
                            const MacroTarget &target, bool compact = false, bool editing = false);
Project preprocess(const Project &p, const MacroTarget &target = MacroTarget::host(), bool compact = false,
                   QMap<Str, QVector<int>> *originalLines = nullptr);
} // namespace e
