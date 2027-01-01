#pragma once
#include "dependencies.hpp"

namespace e::resolution {
// .elib contains an interface snapshot, often of the *entire* library.
// Only declared types, controls and actual calls constrain a partial port.
struct LibraryUse {
    QSet<Str> types, calls, constants, members, declaredTypes;
    Str comIssue;

    explicit LibraryUse(const Project &p);
    bool referenced(const Str &name) const { return calls.contains(name) || members.contains(name); }

    void restrictTargets(Dependency &dependency, const Library &port) const;
    Str unsupported(const Library &lib, const Library &port) const;
};

QVector<Line> imports(const Project &p);
Str libraryName(const Line &line);
struct LibraryRef {
    Str file;
    Json descriptor;
};
QVector<LibraryRef> activeLibraries(const Project &p, const QVector<Line> &declarations);
void externalItems(Dependencies &deps, const Project &p, const Str &owner, QVector<Line> &libraries,
                   std::optional<LibraryUse> &use);
QStringList libraryDirectives(const Str &text, const Str &file, const Json &definitions,
                              const QVector<MacroTarget> &targets);
} // namespace e::resolution
