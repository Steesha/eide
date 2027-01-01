#pragma once
#include "syntax.hpp"

namespace e {
struct MacroTarget;
enum class DependencyKind { Library, Module, External };
struct Dependency {
    DependencyKind kind = DependencyKind::Library;
    Str name, owner, path, requested, key, problem, description, nativeIssue;
    QStringList platforms, restrictions;
    Library library;
    bool builtin = false;
    bool missing() const { return !problem.isEmpty(); }
    Str label() const;
    Str implementation() const;
};
struct Dependencies {
    QVector<Dependency> items;
    QStringList targets, legacyErrors, declaredLibraries;
    Str selectedTarget;
    QMap<Str, QStringList> variants;
    int x86Blocks = 0;
    bool conditionalModules = false;
    Str preprocessingError;
    Str architectureNotice() const;
    // Dependency order, with indirect modules before the clients that use them.
    struct Module {
        Str path;
        Project project;
    };
    QVector<Module> modules;
    static Dependencies inspect(const Project &p);
    static Dependencies inspect(const Project &p, const MacroTarget &selected);
    static Dependencies inspectTarget(const Project &p, const MacroTarget &target);
    QStringList problems(const Str &target = {}) const;
    QStringList nativeTargets() const;
    QStringList inputs(const Project &p, const Str &entry) const;
    static QStringList buildInputs(const Project &p, const Str &entry, const MacroTarget &target, bool scan,
                                   QStringList *supports = nullptr);
    QStringList supportProjects(const Project &p, bool transitive) const;
    Str summary() const;
    void check(const Str &target) const;
    Project link(const Project &p, const Str &target = {}) const;
    void locate(Project &p, int index, const Str &filename) const;
    static void addModule(Project &p, const Str &filename, bool buildOverride = false);
    static void addLibrary(Project &p, const Str &filename);
    static void addNativeLibrary(Project &p, const Str &name);
    static void materializeLibraries(Project &p);
    static QStringList embedSourceModules(Project &p);
    static QStringList availableLibraries(const Project &p);
    static void rebase(Project &p, const Str &directory);
};
Str hostPlatform();
QStringList allPlatforms();
Str externalPlatform(const Line &line);
QStringList libraryTargets(const Json &ref);
// A null owner accepts the declared receiver(s). A non-null empty owner
// explicitly requests a global command. The port is the compiled catalog.
bool matchesNativeCommand(const Library &lib, const Library &port, int id, const Str &owner = {});
// Display only. Does not change the SDK or the interface saved in a project.
Str libraryCommandHelp(const Library &lib, int id, const Str &owner = {}, Str *current = nullptr);
Library legacyLibrary(const Project &p, const Json &ref, const Str &folder);
void readModuleReferences(Project &p, const Json &layout, const Bytes &data, Stats *stats = nullptr);
void migrateModuleInterfaces(Project &p);
void detachModuleInterfaces(Project &p, const Json &layout, Stats *stats);
Project moduleInterface(const Json &ref);
void prepareLegacyTarget(Project &p, const Source &source);
} // namespace e
