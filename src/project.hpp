#pragma once
#include "storage.hpp"
#include "library.hpp"

namespace e {
inline constexpr int projectVersion = 3;
Json readProjectIndex(const Bytes &bytes);
Bytes projectText(const Json &index);
Str safeName(const Str &s);

struct Project {
    Json index{{"格式", "易工程"}, {"版本", projectVersion}, {"类型", "程序"}};
    QMap<Str, Bytes> files;
    Str root;      // Local base directory for external references, never serialized.
    Str entryPath; // Open document path for 取程序名称 (3/4). Never written to the project.
    // Active definitions by file, macro name and original line. Project
    // definitions start at line zero. Like root, this is transient state.
    using MacroScope = QMap<Str, QMap<int, bool>>;
    QMap<Str, MacroScope> macroScopes;
    // Populated only by the module linker. A path supplied in an .eproj
    // must never opt a local source file out of compiler diagnostics.
    QSet<Str> linkedSources;
    // Maps qualified private names back to their original spelling for
    // diagnostics. This map is never read from or written to disk.
    QHash<Str, Str> linkedOriginalNames;
    // Explicitly selected share paths for this open document only. A path
    // from a project file cannot authorize its own network lookup.
    QSet<Str> selectedShareFiles;

    bool isModule() const { return index.value("类型") == "易模块"; }
    void add(const Str &kind, const Str &file, const Bytes &data);
    Str uniquePath(const Str &dir, const Str &stem, const Str &ext) const;
    QStringList paths(const Str &kind) const;
    QStringList editableSources() const;
    QStringList localResources() const;
    static Project read(const Str &path);
    void write(const Str &path, bool overwrite = false) const;
    void validate() const;
    Str writeCMake(const Str &path) const;
    static Project create(const Str &name, bool window = true);
    static Project createModule(const Str &name);
    static Project createSupport(const Str &name);
};

struct Stats {
    int units = 0, methods = 0, windows = 0, controls = 0, resources = 0;
    int statements = 0, undecoded = 0, preserved = 0;
    int interfaceUnits = 0, interfaceMethods = 0, x86Statements = 0;
    Str summary() const;
};

Project decodeLegacy(const Bytes &, const Str &libDir, Stats *stats = nullptr,
                     const QMap<Str, Library> &libraries = {}, const Str &root = {});
enum class LegacyFormat { Preserve, Program, Module };
LegacyFormat originalFormat(const Project &);
Bytes encodeLegacy(const Project &, const Str &libDir, LegacyFormat format = LegacyFormat::Preserve);
QStringList saveLegacy(const Project &, const Str &file, const Str &libDir, LegacyFormat format,
                       bool replace = false);
Stats checkLegacy(const Project &, const Str &libDir);
// One-based source line -> inclusive last line. Zero selects the whole method.
QMap<int, int> legacyFolds(const Project &project, const Str &file);
Project open(const Str &path, Stats *stats = nullptr);
} // namespace e
