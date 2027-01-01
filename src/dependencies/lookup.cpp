#include "dependencies/lookup.hpp"
#include <QRegularExpression>

namespace e::resolution {

Str cleanPlatform(const Str &s) {
    for (auto &target : allPlatforms())
        if (!target.compare(s.trimmed(), Qt::CaseInsensitive))
            return target;
    return {};
}
Str nativeTargetName(const Str &target, bool splitByArchitecture) {
    if (target.isEmpty())
        return {};
    auto os = cleanPlatform(target);
    if (!os.isEmpty())
        return os;
    auto parsed = MacroTarget::parse(target);
    return splitByArchitecture ? parsed.name() : parsed.system;
}
Str unquoted(const Str &s) {
    return (s.startsWith('"') || s.startsWith("“")) ? unquote(s) : s;
}
Str guid(Str g) {
    return g.remove(QRegularExpression("[-{}]")).toLower();
}
Str normalized(Str s) {
    return s.replace('\\', '/').normalized(Str::NormalizationForm_C);
}
Str basename(Str path) {
    path = normalized(path).section('/', -1);
    if (path.startsWith('$'))
        path.remove(0, 1);
    return path;
}
bool moduleFile(const Str &path) {
    return path.endsWith(".ec", Qt::CaseInsensitive) || path.endsWith(".eproj", Qt::CaseInsensitive);
}
Json moduleRef(QJsonValue value) {
    Json ref = value.isString() ? Json{{"路径", value}} : value.toObject();
    auto path = ref["路径"].toString();
    require(moduleFile(path), "易模块引用需要指定 .eproj 或 .ec 路径");
    if (ref["名称"].toString().isEmpty())
        ref["名称"] = QFileInfo(basename(path)).completeBaseName();
    return ref;
}
Str relative(const Project &p, const Str &filename) {
    auto path = QFileInfo(filename).absoluteFilePath();
    return p.root.isEmpty() ? path : QDir(p.root).relativeFilePath(path);
}
void rememberSelection(Project &p, const Str &filename) {
    auto path = normalized(QFileInfo(filename).absoluteFilePath());
    if (path.startsWith("//"))
        p.selectedShareFiles.insert(path);
}
void intersect(QStringList &available, const QStringList &wanted) {
    for (int i = available.size() - 1; i >= 0; --i)
        if (!wanted.contains(available[i]))
            available.removeAt(i);
}
Str libraryFile(Str name) {
    return name.endsWith(".npk", Qt::CaseInsensitive) ? name : name + ".fne";
}
Str actualFile(const Str &dir, const Str &name) {
    if (dir.isEmpty() || name.isEmpty())
        return {};
    QDir folder(dir);
    auto path = folder.filePath(name);
    if (QFileInfo(path).isFile())
        return QFileInfo(path).canonicalFilePath();
    if (!folder.exists())
        return {};
    for (auto &entry : folder.entryList(QDir::Files))
        if (!normalized(entry).compare(normalized(name), Qt::CaseInsensitive))
            return QFileInfo(folder.filePath(entry)).canonicalFilePath();
    return {};
}
Str installed(const Project &p) {
    return libraryPath(p.root.isEmpty() ? Str{} : QDir(p.root).filePath("工程.eproj"));
}
QStringList searchFolders(const Project &p, FileKind kind) {
    const bool module = kind == FileKind::Module;
    QStringList folders;
    if (!p.root.isEmpty())
        folders << p.root << p.root + (module ? "/模块" : "/支持库")
                << p.root + (module ? "/ecom" : "/lib");
    if (!module && !p.root.isEmpty())
        folders << p.root + "/NPK" << p.root + "/npk";
    auto env = qEnvironmentVariable(module ? "ECC_MODULE_PATH" : "ECC_LIB_PATH");
    folders << env.split(QDir::listSeparator(), Qt::SkipEmptyParts);
    Str folder = installed(p);
    if (!folder.isEmpty())
        folders << (module ? QDir(folder).absoluteFilePath("../ecom") : folder);
    folders.removeDuplicates();
    return folders;
}
Str findFile(const Project &p, const Str &request, const Str &fallback, FileKind kind) {
    const bool module = kind == FileKind::Module;
    if (!request.isEmpty()) {
        auto path = normalized(request);
        if (path.startsWith('$'))
            path.remove(0, 1);
        // Old projects can contain absolute DOS paths from another machine.
        // Never discover UNC servers automatically. A CLI --module or file
        // picker selection authorizes only the exact file for this session.
        if ((!path.startsWith("//") || p.selectedShareFiles.contains(path)) &&
            !path.contains(QChar::Null) && (!path.contains(':') || QDir::isAbsolutePath(path))) {
            auto name = QDir(p.root).absoluteFilePath(path);
            if (QFileInfo(name).isFile())
                return QFileInfo(name).canonicalFilePath();
        }
    }
    // A subproject selects a specific source tree. A library search path
    // containing a same-named project must never silently replace it.
    if (module && request.endsWith(".eproj", Qt::CaseInsensitive))
        return {};
    auto folders = searchFolders(p, kind);
    for (auto &dir : folders) {
        for (auto name : {basename(request), basename(fallback)}) {
            auto path = actualFile(dir, name);
            if (!path.isEmpty())
                return path;
        }
    }
    return {};
}
bool core(const Json &ref) {
    auto g = guid(ref["标识"].toString());
    return ref["名称"].toString().compare("krnln", Qt::CaseInsensitive) == 0 &&
           (g.isEmpty() || g == "d09f2340818511d396f6aaf844c7e325");
}
bool builtin(const Json &ref) {
    if (core(ref))
        return true;
    auto port = nativeLibrary(ref["名称"].toString(), ref["标识"].toString());
    if (!port.name.isEmpty()) {
        auto v = ref["版本"].toString().split('.');
        int major = v.value(0).toInt();
        return major < port.major || (major == port.major && v.value(1).toInt() <= port.minor);
    }
    return false;
}
Library verifyLibrary(const Json &ref, const Str &path) {
    auto lib = Library::fromFile(path);
    auto id = guid(ref["标识"].toString());
    if (!id.isEmpty())
        require(guid(lib.guid) == id, "支持库标识不匹配，期望 " + id + "，实际 " + lib.guid);
    else
        require(!lib.name.compare(ref["名称"].toString(), Qt::CaseInsensitive),
                "支持库名称不匹配，实际 " + lib.name);
    auto version = ref["版本"].toString().split('.');
    if (version.value(0).toInt() > 0)
        require(lib.major > version.value(0).toInt() ||
                    (lib.major == version.value(0).toInt() && lib.minor >= version.value(1).toInt()),
                Str("支持库版本不兼容，需要 %1，实际 %2.%3")
                    .arg(ref["版本"].toString())
                    .arg(lib.major)
                    .arg(lib.minor));
    auto snapshot = ref["引用"].toObject();
    for (auto kind : {"命令", "类型", "常量"}) {
        auto recorded = snapshot[kind].toObject();
        auto &current = Str(kind) == "命令"   ? lib.commands
                        : Str(kind) == "类型" ? lib.types
                                              : lib.constants;
        for (auto it = recorded.begin(); it != recorded.end(); ++it) {
            auto actual = current.value(it.key().toInt());
            if (!actual.isEmpty() && !it.value().toString().isEmpty())
                require(actual == it.value().toString(), Str(kind) + "编号 " + it.key() +
                                                             " 的名称不匹配，需要 " +
                                                             it.value().toString() + "，实际 " + actual);
        }
    }
    return lib;
}
Json describeLibrary(const Library &lib, const Str &path) {
    Json ref{{"名称", lib.name},
             {"说明", lib.caption},
             {"标识", lib.guid},
             {"版本", Str("%1.%2").arg(lib.major).arg(lib.minor)}};
    if (!path.isEmpty())
        ref["路径"] = path;
    if (!lib.interfaceData.isEmpty())
        ref["附加信息"] = lib.interfaceData;
    QSet<Str> all;
    for (auto &list : {lib.commands, lib.constants, lib.types})
        for (auto &s : list)
            if (!s.isEmpty())
                all.insert(s);
    for (auto &props : lib.props)
        for (auto &s : props)
            if (!s.isEmpty())
                all.insert(s);
    ref["引用"] = lib.references(all);
    return ref;
}
} // namespace e::resolution
