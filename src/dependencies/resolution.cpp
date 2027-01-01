#include "dependencies/resolution.hpp"
#include "dependencies/usage.hpp"
#include "dependencies/lookup.hpp"
#include "dependencies/native.hpp"
#include "preprocessor.hpp"
#include "support.hpp"
#include <QScopeGuard>
#include <utility>
#include <algorithm>

namespace e::resolution {

namespace {
// A source dependency is a separate compilation unit. Track its availability
// recursively without leaking its private imports into the caller's namespace.
struct SourceGraph {
    QSet<Str> active;
    QMap<Str, Str> paths;
    QMap<Str, Dependency> resolved;
    ProjectCache *cache = nullptr;
    Project open(const Str &file) {
        if (!cache)
            return e::open(file);
        auto entry = cache->constFind(file);
        if (entry != cache->cend())
            return *entry;
        auto project = e::open(file);
        cache->insert(file, project);
        return project;
    }
};

// Modules form one namespace. A source support library instead starts its own
// module traversal, sharing just the source graph with the parent.
class Inspection {
    const Project &root;
    const MacroTarget &target;
    SourceGraph &graph;
    Json overrides;
    QMap<Str, QStringList> done;
    QSet<Str> active;
    void visit(const Project &project, const Str &owner);
    void addModule(const Project &project, const Str &owner, const Json &ref, int index);
    void visitModule(Dependency &d);

public:
    Dependencies deps;
    Inspection(const Project &project, const MacroTarget &architecture, SourceGraph &sources)
        : root(project), target(architecture), graph(sources),
          overrides(project.index.value("依赖位置").toObject()) {}
    Dependencies run();
    Str overridePath(const Str &key) const {
        auto path = overrides.value(key).toString();
        return path.isEmpty() ? Str{} : QDir(root.root).absoluteFilePath(path);
    }
    Dependency support(const Str &canonical);
};

class Imports {
    Inspection &inspection;
    Dependencies &deps;
    const Project &project;
    Str owner;
    const Str folder;
    QSet<Str> seen;
    std::optional<LibraryUse> use;
    const LibraryUse &usage() {
        if (!use)
            use.emplace(project);
        return *use;
    }
    void addLibrary(const Json &ref, const Str &key);
    void addSupport(const Str &request, int index);
    void restrictCore(Dependency &d);
    void bindNative(Dependency &d);

public:
    Imports(Inspection &context, const Project &p, const Str &path)
        : inspection(context), deps(context.deps), project(p), owner(path), folder(installed(p)) {}
    void collect();
};

void Imports::restrictCore(Dependency &d) {
    // Saved SDK snapshots usually contain every command. Determine
    // portability from calls in active sources, not the snapshot.
    for (const auto &file : project.editableSources()) {
        const auto &bytes = project.files.value(file);
        if (!bytes.contains("易包") && !bytes.contains("对象") && !bytes.contains("注册表项") &&
            !bytes.contains("注册项") && !bytes.contains("快照"))
            continue;

        const auto &used = usage();
        for (auto cmd : {"载入易包文件", "载入易包数据", "卸载易包", "易包是否被载入"})
            if (used.calls.contains(cmd)) {
                d.nativeIssue =
                    Str(cmd) + " 依赖包含 x86 机器码的 .epk 易包，需要提供可重新编译的易语言源码";
                break;
            }
        if (!used.comIssue.isEmpty()) {
            intersect(d.platforms, {"Windows"});
            d.restrictions << used.comIssue + "  COM 自动化需要 Windows";
        }
        if (used.calls.contains("快照"))
            d.restrictions << "快照仅绘制本程序中可见的窗口或组件，省略句柄时取本程序活动窗口或启动窗口";
        const auto settings = [&](int first, int last) {
            for (int id = first; id <= last; ++id)
                if (used.calls.contains(d.library.commands.value(id)))
                    return true;
            return false;
        };
        const bool fullPath = settings(422, 427);
        if (fullPath || settings(186, 190))
            d.restrictions
                << "程序设置在 Windows 使用当前用户注册表，在 macOS 和 Linux 使用用户配置目录下的 ecc";
        if (fullPath)
            d.restrictions << "注册项只支持 #现行用户 的 Software\\应用\\节\\项，末尾反斜杠表示节的默认值";
        break;
    }
}
void Imports::bindNative(Dependency &d) {
    const auto port = nativeLibrary(d.name, d.library.guid);
    if (!port.sourceProject.isEmpty() || !port.extensionCommands.isEmpty()) {
        mergeNativeInterface(d.library, port);
        for (auto &name : port.extensionCommands)
            if (usage().referenced(name))
                deps.legacyErrors << "原版支持库不含扩展命令 " + name;
    }
    if (port.name == "ePlatform")
        deps.legacyErrors << "跨平台系统接口 ePlatform 不能导出到原格式";
    d.nativeIssue = usage().unsupported(d.library, port);
    usage().restrictTargets(d, port);
}
void Imports::addLibrary(const Json &ref, const Str &key) {
    Dependency d;
    d.owner = owner;
    d.key = key;
    d.kind = DependencyKind::Library;
    d.name = ref["名称"].toString();
    seen.insert(d.name.toCaseFolded());
    d.description = ref["说明"].toString();
    d.requested = ref["路径"].toString();
    d.builtin = builtin(ref);
    d.platforms = libraryTargets(ref);
    if (d.builtin) {
        // Keep an explicitly located SDK as an interface/build input.
        // The native implementation remains available after a move.
        if (!d.requested.isEmpty())
            d.path = findFile(project, d.requested, libraryFile(d.name), FileKind::Library);
        const auto sdk = d.path.isEmpty() ? folder : QFileInfo(d.path).absolutePath();
        d.library = Library::load(sdk, d.name, ref["标识"].toString());
    } else {
        try {
            if (!owner.isEmpty())
                d.path = inspection.overridePath(libraryFile(d.name));
            if (d.path.isEmpty())
                d.path = findFile(project, d.requested, libraryFile(d.name), FileKind::Library);
            require(!d.path.isEmpty(), "未找到 " + libraryFile(d.name));
            d.library = verifyLibrary(ref, d.path);
        } catch (const Error &error) {
            d.problem = error.message;
            d.library.name = d.name;
        }
    }
    d.library.applyReferences(ref["引用"].toObject());

    if (core(ref)) {
        restrictCore(d);
    } else if (d.builtin) {
        bindNative(d);
    } else if (!d.missing()) {
        d.nativeIssue =
            d.name.endsWith(".npk", Qt::CaseInsensitive)
                ? "仅可读取原版 COM 包接口和导出原格式，Windows 原生编译可改用对象的 COM 自动化接口。"
                : "仅可读取原版支持库接口，缺少 64 位原生实现";
    }
    if (!d.nativeIssue.isEmpty() && !ref.contains("平台"))
        d.platforms = QStringList{"Windows"};
    intersect(deps.targets, d.platforms);
    if (!d.platforms.contains("Windows"))
        deps.legacyErrors << "支持库 " + d.name + " 缺少 Windows 版本";
    else if (d.missing() && key.isEmpty())
        deps.legacyErrors << d.problem;
    deps.items << d;
}

Dependency Inspection::support(const Str &canonical) {
    require(graph.active.size() < 32 && graph.resolved.size() < 512 && !graph.active.contains(canonical),
            "源码支持库循环引用或嵌套过深 " + canonical);
    // Re-evaluate across architectures, even when the client is
    // unconditional. Its library may hide a #ifdef in a child.
    deps.conditionalModules = true;

    auto existing = graph.resolved.constFind(canonical);
    if (existing != graph.resolved.cend())
        return existing.value();
    graph.active.insert(canonical);
    auto restore = qScopeGuard([&] { graph.active.remove(canonical); });
    auto original = graph.open(canonical);
    deps.x86Blocks += legacyX86Blocks(original);
    auto child = preprocess(original, target);
    Dependency details;
    details.library = sourceInterface(child, canonical);
    auto key = details.library.name.toCaseFolded();
    require(!graph.paths.contains(key) || graph.paths.value(key) == canonical,
            "存在同名的源码支持库 " + details.library.name);
    graph.paths[key] = canonical;
    auto nested = Inspection(child, target, graph).run();
    deps.x86Blocks += nested.x86Blocks;
    details.platforms = nested.targets;
    details.problem = nested.problems().join("，");
    for (const auto &item : nested.items) {
        if (!item.nativeIssue.isEmpty())
            details.nativeIssue += item.name + " " + item.nativeIssue + " ";
        if (item.platforms != allPlatforms())
            details.restrictions << item.name + " 需要 " + item.platforms.join("、");
    }

    graph.resolved.insert(canonical, details);
    return details;
}

void Imports::addSupport(const Str &request, int index) {
    Dependency d;
    d.kind = DependencyKind::Library;
    d.owner = owner;
    d.requested = request;
    d.name = QFileInfo(d.requested).completeBaseName();
    d.key = "@support/" + Str::number(index);
    d.platforms = allPlatforms();
    try {
        auto file = QFileInfo(QDir(project.root), d.requested);
        auto canonical = file.canonicalFilePath();
        require(file.isFile() && d.requested.endsWith(".eproj", Qt::CaseInsensitive),
                "找不到源码支持库工程 " + file.absoluteFilePath());

        const auto details = inspection.support(canonical);
        d.library = details.library;
        d.name = d.library.name;
        d.path = d.library.sourceProject;
        d.description = d.library.caption;
        d.platforms = details.platforms;
        d.problem = details.problem;
        d.nativeIssue = details.nativeIssue;
        if (!d.library.unavailableCommands.isEmpty() || !d.library.unavailableTypes.isEmpty())
            d.nativeIssue += usage().unsupported(d.library, d.library);
        d.restrictions = details.restrictions;
        if (!d.library.commandPlatforms.isEmpty() || !d.library.constantPlatforms.isEmpty() ||
            !d.library.typePlatforms.isEmpty()) {
            usage().restrictTargets(d, d.library);
        }
        intersect(deps.targets, d.platforms);
        require(!seen.contains(d.name.toCaseFolded()), "支持库重复 " + d.name);
        require(d.name.compare("krnln", Qt::CaseInsensitive) &&
                    d.name.compare("ePlatform", Qt::CaseInsensitive),
                "不可替换系统接口 " + d.name);
    } catch (const Error &error) {
        d.problem = error.message;
    }
    seen.insert(d.name.toCaseFolded());
    deps.legacyErrors << "源码支持库 " + d.name + " 没有原版支持库接口";
    deps.items << d;
}

void Imports::collect() {
    QVector<Line> declared;
    externalItems(deps, project, owner, declared, use);
    if (owner.isEmpty())
        for (const auto &l : declared)
            deps.declaredLibraries << unquoted(l.name());

    const auto stored = activeLibraries(project, declared);
    if (std::none_of(stored.cbegin(), stored.cend(),
                     [](const LibraryRef &ref) { return core(ref.descriptor); }))
        addLibrary(Json{{"名称", "krnln"}}, {});
    for (const auto &ref : stored)
        addLibrary(ref.descriptor, ref.file);

    const auto supports = project.index.value("源码支持库").toArray();
    for (int i = 0; i < supports.size(); ++i)
        addSupport(supports[i].toString(), i);
    for (auto &line : declared) {
        auto name = libraryName(line);
        if (!name.isEmpty() && !seen.contains(name.toCaseFolded()))
            addLibrary(Json{{"名称", name}}, {});
    }
}

void Inspection::visitModule(Dependency &d) {
    require(!d.path.isEmpty(), "未找到 " + basename(d.requested));
    require(!active.contains(d.path), "循环引用 " + d.path);

    const auto found = done.constFind(d.path);
    if (found != done.cend()) {
        d.platforms = found.value();
        return;
    }
    auto original = graph.open(d.path);
    deps.x86Blocks += legacyX86Blocks(original);
    if (usesMacros(original))
        deps.conditionalModules = true;
    auto module = preprocess(original, target);
    require(module.isModule(), "请引用类型为“易模块”的 .eproj 或 .ec，当前文件为 " + d.path);
    active.insert(d.path);

    auto restore = qScopeGuard([&] { active.remove(d.path); });
    const int start = deps.items.size();
    visit(module, d.path);
    for (int k = start; k < deps.items.size(); ++k)
        intersect(d.platforms, deps.items[k].platforms);
    done.insert(d.path, d.platforms);
    deps.modules.append({d.path, std::move(module)});
}

void Inspection::addModule(const Project &project, const Str &owner, const Json &ref, int index) {
    Dependency d;
    d.kind = DependencyKind::Module;
    d.owner = owner;
    d.key = Str::number(index);
    d.name = ref["名称"].toString();
    d.requested = ref["路径"].toString();
    if (!ref["接口"].toObject().isEmpty())
        d.description = "已保存模块接口，可在缺少 .ec 时查看声明和补全。编译需要模块文件。";
    if (!owner.isEmpty())
        d.path = overridePath(basename(d.requested));
    if (d.path.isEmpty())
        d.path = findFile(project, d.requested, ref["原路径"].toString(), FileKind::Module);
    if (!d.path.isEmpty())
        d.path = QFileInfo(d.path).canonicalFilePath();
    d.platforms = allPlatforms();
    try {
        visitModule(d);
    } catch (const Error &error) {
        d.problem = error.message;
    }
    deps.items << d;
}

void Inspection::visit(const Project &project, const Str &owner) {
    require(active.size() < 32 && done.size() < 512, "易模块嵌套或引用数量过多");
    if (project.index["模块记录未识别"].toBool()) {
        Dependency d;
        d.kind = DependencyKind::Module;
        d.owner = owner;
        d.name = project.index["名称"].toString();
        d.problem = "尚未识别易模块记录，无法解析接口";
        deps.items << d;
    }

    Imports(*this, project, owner).collect();
    const auto refs = project.index.value("模块").toArray();
    for (int i = 0; i < refs.size(); ++i)
        addModule(project, owner, moduleRef(refs[i]), i);
}

Dependencies Inspection::run() {
    deps.targets = allPlatforms();
    deps.selectedTarget = target.name();
    if (!root.entryPath.isEmpty())
        active.insert(QFileInfo(root.entryPath).canonicalFilePath());
    visit(root, {});
    return std::move(deps);
}
} // namespace

Dependencies inspectResolved(const Project &p, const MacroTarget &target, ProjectCache *cache) {
    SourceGraph graph;
    graph.cache = cache;
    return Inspection(p, target, graph).run();
}
} // namespace e::resolution
