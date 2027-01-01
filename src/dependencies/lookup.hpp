#pragma once
#include "dependencies.hpp"

namespace e::resolution {
Str cleanPlatform(const Str &s);
Str nativeTargetName(const Str &target, bool splitByArchitecture);
Str unquoted(const Str &s);
Str guid(Str g);
Str normalized(Str s);
Str basename(Str path);
bool moduleFile(const Str &path);
Json moduleRef(QJsonValue value);
Str relative(const Project &p, const Str &filename);
void rememberSelection(Project &p, const Str &filename);
void intersect(QStringList &available, const QStringList &wanted);
Str libraryFile(Str name);
Str actualFile(const Str &dir, const Str &name);
Str installed(const Project &p);
enum class FileKind { Module, Library };
QStringList searchFolders(const Project &p, FileKind kind);
Str findFile(const Project &p, const Str &request, const Str &fallback, FileKind kind);
bool core(const Json &ref);
bool builtin(const Json &ref);
Library verifyLibrary(const Json &ref, const Str &path);
Json describeLibrary(const Library &lib, const Str &path);
} // namespace e::resolution
