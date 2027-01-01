#pragma once
#include "syntax.hpp"

namespace e {
struct MacroTarget;
bool isSupport(const Project &project);
Library sourceInterface(const Project &active, const Str &entry = {});
Library loadSupport(const Str &entry, const MacroTarget &target);
QStringList sourceProjects(const Project &p, bool transitive = false);
void addSupport(Project &p, const Str &path);
Str supportPrefix(const Str &name);
void addBundledSupport(QVector<Library> &ports);
} // namespace e
