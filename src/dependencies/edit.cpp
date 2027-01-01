#include "dependencies/lookup.hpp"
#include "dependencies/usage.hpp"
#include "preprocessor.hpp"
#include "support.hpp"
#include <functional>

namespace e {
using namespace resolution;

QStringList Dependencies::availableLibraries(const Project &p) {
    auto result = nativeLibraryNames();
    for (auto &folder : searchFolders(p, FileKind::Library))
        for (auto &file : QDir(folder).entryList({"*.fne"}, QDir::Files)) {
            auto name = QFileInfo(file).completeBaseName();
            if (!result.contains(name, Qt::CaseInsensitive))
                result << name;
        }
    return result;
}
static void saveLibrary(Project &p, const Library &lib, const Str &file, bool fromSource) {
    for (auto &f : p.paths("支持库")) {
        auto ref = json(p.files[f]);
        require(guid(ref["标识"].toString()) != guid(lib.guid) &&
                    ref["名称"].toString().compare(lib.name, Qt::CaseInsensitive),
                "已经引入这个支持库");
    }
    auto full = describeLibrary(lib, relative(p, file));
    if (fromSource)
        full["按源码引用"] = true;
    p.add("支持库", p.uniquePath("支持库", lib.name, ".elib"), dump(full));
    rememberSelection(p, file);
}
void Dependencies::addLibrary(Project &p, const Str &file) {
    if (file.endsWith(".eproj", Qt::CaseInsensitive))
        return addSupport(p, file);
    saveLibrary(p, Library::fromFile(file), file, false);
}
void Dependencies::addNativeLibrary(Project &p, const Str &name) {
    auto lib = nativeLibrary(name);
    require(!lib.name.isEmpty(), "没有内置支持库 " + name);
    for (const auto &path : p.paths("支持库")) {
        auto ref = json(p.files.value(path));
        require(ref["名称"].toString().compare(lib.name, Qt::CaseInsensitive) &&
                    guid(ref["标识"].toString()) != guid(lib.guid),
                "已经引入这个支持库");
    }
    p.add("支持库", p.uniquePath("支持库", lib.name, ".elib"), dump(describeLibrary(lib, {})));
}
void Dependencies::materializeLibraries(Project &p) {
    auto declarations = imports(p);
    QStringList paths;
    QSet<Str> existing;
    for (const auto &ref : activeLibraries(p, declarations)) {
        paths << ref.file;
        existing.insert(ref.descriptor["名称"].toString().toCaseFolded());
    }
    auto saved = p.paths("支持库");
    if (saved != paths) {
        for (const auto &name : saved)
            if (!paths.contains(name))
                p.files.remove(name);
        p.index["支持库"] = List::fromStringList(paths);
    }
    if (!p.index.contains("原格式") && !existing.contains("krnln")) {
        auto core = Project::create("核心", false);
        auto file = p.uniquePath("支持库", "krnln", ".elib");
        p.files[file] = core.files[core.paths("支持库").first()];
        paths.prepend(file);
        p.index["支持库"] = List::fromStringList(paths);
        existing.insert("krnln");
    }
    // In standalone .ecc files the directive is the only record of a reference.
    // Append new libraries, preserving the numeric indices of imported ones.
    for (auto &l : declarations)
        if (l.directive == "支持库") {
            auto name = libraryName(l);
            if (existing.contains(name.toCaseFolded()))
                continue;
            if (name.isEmpty())
                l.error("请输入支持库名称");
            auto lib = nativeLibrary(name);
            if (lib.name.isEmpty()) {
                auto path = findFile(p, {}, libraryFile(name), FileKind::Library);
                if (path.isEmpty())
                    l.error("未找到 " + libraryFile(name));
                addLibrary(p, path);
            } else
                addNativeLibrary(p, name);
            existing.insert(name.toCaseFolded());
        }
}
static void checkSourceCycle(const Project &client, const Project &child) {
    if (!child.entryPath.endsWith(".eproj", Qt::CaseInsensitive))
        return;
    QSet<Str> active, done;
    if (!client.entryPath.isEmpty())
        active.insert(QFileInfo(client.entryPath).canonicalFilePath());
    std::function<void(const Project &)> visit = [&](const Project &p) {
        const auto path = QFileInfo(p.entryPath).canonicalFilePath();
        require(!active.contains(path), "循环引用 " + path);
        require(active.size() < 32 && done.size() < 512, "易模块嵌套或引用数量过多");
        active.insert(path);
        for (auto item : p.index.value("模块").toArray()) {
            auto ref = moduleRef(item);
            auto name = ref["路径"].toString();
            if (!name.endsWith(".eproj", Qt::CaseInsensitive))
                continue;
            auto target = findFile(p, name, {}, FileKind::Module);
            if (target.isEmpty() || done.contains(target))
                continue;
            require(!active.contains(target), "循环引用 " + target);
            visit(Project::read(target));
        }
        active.remove(path);
        done.insert(path);
    };
    visit(child);
}
void Dependencies::addModule(Project &p, const Str &file, bool buildOverride) {
    require(moduleFile(file), "请选择易模块工程 .eproj 或 .ec");
    QFileInfo info(file);
    require(info.isFile(), "找不到易模块 " + file);
    const auto canonical = info.canonicalFilePath();
    if (!p.entryPath.isEmpty())
        require(QFileInfo(p.entryPath).canonicalFilePath() != canonical, "易模块不能引用自身 " + file);
    auto refs = p.index.value("模块").toArray();
    int replace = -1;
    for (int i = 0; i < refs.size(); ++i) {
        auto ref = moduleRef(refs.at(i));
        auto path = ref["路径"].toString();
        auto name = basename(path);
        bool sameFile = QFileInfo(QDir(p.root), path).canonicalFilePath() == canonical;
        if (sameFile && buildOverride) {
            rememberSelection(p, file);
            return;
        }
        bool sameName = !name.compare(info.fileName(), Qt::CaseInsensitive);
        bool migrate =
            name.endsWith(".ec", Qt::CaseInsensitive) && file.endsWith(".eproj", Qt::CaseInsensitive) &&
            !QFileInfo(name).completeBaseName().compare(info.completeBaseName(), Qt::CaseInsensitive);
        if (migrate || (buildOverride && sameName)) {
            require(replace < 0, "同名易模块引用不唯一，请在依赖配置中选择要替换的文件 " + name);
            replace = i;
        } else
            require(!sameFile && !sameName, "易模块已存在 " + file);
    }
    auto module = e::open(file);
    require(module.isModule(), "文件不是易模块 " + file);
    checkSourceCycle(p, module);
    rememberSelection(p, file);
    if (replace < 0)
        refs.append(Json{{"名称", info.completeBaseName()}, {"路径", relative(p, file)}});
    else {
        // Retain the original interface and its numeric IDs for .e export.
        auto ref = moduleRef(refs.at(replace));
        ref["路径"] = relative(p, file);
        refs[replace] = ref;
    }
    p.index["模块"] = refs;
}
void Dependencies::locate(Project &p, int index, const Str &file) const {
    require(index >= 0 && index < items.size(), "请选择要定位的依赖");
    auto &d = items[index];
    require(QFileInfo(file).isFile(), "找不到文件 " + file);
    if (d.kind == DependencyKind::Module) {
        auto module = e::open(file);
        require(moduleFile(file) && module.isModule(), "需要易模块工程 .eproj 或 .ec");
        checkSourceCycle(p, module);
        rememberSelection(p, file);
        if (!d.owner.isEmpty()) {
            auto overrides = p.index.value("依赖位置").toObject();
            overrides[basename(d.requested)] = relative(p, file);
            p.index["依赖位置"] = overrides;
            return;
        }
        auto refs = p.index.value("模块").toArray();
        int i = d.key.toInt();
        auto ref = moduleRef(refs.at(i));
        ref["路径"] = relative(p, file);
        refs[i] = ref;
        p.index["模块"] = refs;
    } else if (d.kind == DependencyKind::Library) {
        if (d.key.startsWith("@support/")) {
            auto lib = loadSupport(file, MacroTarget::host());
            if (!d.missing())
                require(!lib.name.compare(d.name, Qt::CaseInsensitive), "支持库名称不匹配 " + lib.name);
            auto refs = p.index["源码支持库"].toArray();
            refs[d.key.section('/', 1).toInt()] = relative(p, file);
            p.index["源码支持库"] = refs;
            return;
        }
        if (!d.owner.isEmpty() || d.key.isEmpty()) {
            Json ref{{"名称", d.name}};
            if (!d.owner.isEmpty() && !d.key.isEmpty())
                for (auto &m : modules)
                    if (m.path == d.owner && m.project.files.contains(d.key))
                        ref = json(m.project.files[d.key]);
            auto lib = verifyLibrary(ref, file);
            if (d.owner.isEmpty())
                saveLibrary(p, lib, file, true);
            else {
                auto overrides = p.index.value("依赖位置").toObject();
                overrides[libraryFile(d.name)] = relative(p, file);
                p.index["依赖位置"] = overrides;
            }
        } else {
            auto ref = json(p.files[d.key]);
            auto lib = verifyLibrary(ref, file);
            ref["路径"] = relative(p, file);
            rememberSelection(p, file);
            ref["引用"] = describeLibrary(lib, {})["引用"];
            p.files[d.key] = dump(ref);
        }
    } else
        fail("外部命令在源码中指定库名");
}
// Saving a standalone source as a project can move it away from a local
// SDK. Remember only discoveries that the new search path would lose or
// shadow. Keep them conditional even when the current OS skips that branch.
static void rememberLocalLibraries(Project &p, const Project &destination) {
    QSet<Str> known;
    for (const auto &file : p.paths("支持库"))
        known.insert(json(p.files.value(file))["名称"].toString().toCaseFolded());
    const auto definitions = p.index.value("宏定义").toObject();
    QVector<MacroTarget> targets{MacroTarget::legacy(), MacroTarget::original()};
    for (const auto &os : allPlatforms())
        targets << MacroTarget{os, "x86_64"} << MacroTarget{os, "arm64"};
    for (const auto &file : p.editableSources()) {
        auto source = p.files.value(file);
        if (!source.contains("支持库"))
            continue;
        auto text = utf8(source);
        auto expand = !definitions.isEmpty() || hasDirectives(text);
        auto lines = libraryDirectives(text, file, definitions, expand ? targets : QVector<MacroTarget>{});
        for (const auto &line : lines) {
            try {
                auto name = libraryName(splitLine(line, 0, file));
                if (name.isEmpty() || known.contains(name.toCaseFolded()))
                    continue;
                known.insert(name.toCaseFolded());
                Json ref{{"名称", name}};
                if (builtin(ref))
                    continue;
                auto request = libraryFile(name);
                auto found = findFile(p, {}, request, FileKind::Library);
                if (found.isEmpty() || found == findFile(destination, {}, request, FileKind::Library))
                    continue;
                saveLibrary(p, verifyLibrary(ref, found), found, true);
            } catch (const Error &) {
                // An unfinished directive or an unreadable SDK must not block
                // saving. The IDE diagnoses it when its branch is selected.
            }
        }
    }
}
void Dependencies::rebase(Project &p, const Str &directory) {
    QDir root(directory);
    Project destination;
    destination.root = root.absolutePath();
    rememberLocalLibraries(p, destination);
    auto support = p.index.value("源码支持库").toArray();
    for (int i = 0; i < support.size(); ++i)
        support[i] = root.relativeFilePath(QDir(p.root).absoluteFilePath(support.at(i).toString()));
    if (!support.isEmpty())
        p.index["源码支持库"] = support;
    auto move = [&](const Str &path, const Str &fallback, FileKind kind) {
        auto loc = findFile(p, path, fallback, kind);
        if (loc.isEmpty())
            return path;
        if ((path.isEmpty() || path.startsWith('$')) && loc == findFile(destination, path, fallback, kind))
            return path;
        return root.relativeFilePath(loc);
    };
    for (auto &file : p.paths("支持库")) {
        auto ref = json(p.files.value(file));
        auto path = ref.value("路径").toString();
        if (path.isEmpty() && builtin(ref))
            continue;
        auto next = move(path, libraryFile(ref.value("名称").toString()), FileKind::Library);
        if (path != next) {
            ref["路径"] = next;
            p.files[file] = dump(ref);
        }
    }
    auto refs = p.index.value("模块").toArray();
    for (int i = 0; i < refs.size(); ++i) {
        auto ref = moduleRef(refs[i]);
        ref["路径"] = move(ref.value("路径").toString(), ref.value("原路径").toString(), FileKind::Module);
        refs[i] = ref;
    }
    if (!refs.isEmpty())
        p.index["模块"] = refs;
    auto overrides = p.index.value("依赖位置").toObject();
    for (auto it = overrides.begin(); it != overrides.end(); ++it)
        it.value() = move(it.value().toString(), it.key(),
                          moduleFile(it.key()) ? FileKind::Module : FileKind::Library);
    if (!overrides.isEmpty())
        p.index["依赖位置"] = overrides;
    p.root = destination.root;
}
} // namespace e
