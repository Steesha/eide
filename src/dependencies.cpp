#include "dependencies.hpp"
#include "dependencies/resolution.hpp"
#include "dependencies/lookup.hpp"
#include "dependencies/usage.hpp"
#include "preprocessor.hpp"
#include "support.hpp"
#include <algorithm>

namespace e {
using namespace resolution;

Str Dependency::label() const {
    return kind == DependencyKind::Library  ? "支持库"
           : kind == DependencyKind::Module ? "易模块"
                                            : "外部命令";
}
static Dependencies inspectForEditor(const Project &p, const MacroTarget &target, bool conditional,
                                     Project &local, ProjectCache *cache = nullptr) {
    Dependencies deps;
    try {
        local = conditional ? preprocess(p, target) : p;
        deps = inspectResolved(local, target, cache);
    } catch (const Error &error) {
        if (!conditional)
            throw;
        // A #error for this machine should not prevent evaluating Windows
        // export or a different native build. Keep project-level references.
        local = p;
        local.index.remove("宏定义");
        for (const auto &file : p.editableSources())
            local.files[file].clear();
        deps = inspectResolved(local, target, cache);
        deps.preprocessingError = error.message;
    }
    if (conditional)
        deps.x86Blocks += legacyX86Blocks(p);
    return deps;
}
Dependencies Dependencies::inspectTarget(const Project &p, const MacroTarget &target) {
    Project local;
    return inspectForEditor(p, target, usesMacros(p), local);
}
Dependencies Dependencies::inspect(const Project &p) {
    return inspect(p, MacroTarget::host());
}
Dependencies Dependencies::inspect(const Project &p, const MacroTarget &selected) {
    bool conditional = usesMacros(p);
    Project local;
    // Share parsed inputs only for this inspection. An edit saved between
    // builds must be visible even if it keeps the same size and timestamp.
    ProjectCache cache;
    auto deps = inspectForEditor(p, selected, conditional, local, &cache);
    if (!conditional && !deps.conditionalModules)
        return deps;
    const auto baseline = deps;
    // Classify the whole input graph once. Imported x86 guards split the
    // native targets into two groups. Original-format export is a third
    // group if any source explicitly selects a native replacement.
    bool separateFormat = false;
    auto grouped = [&](const Project &source) {
        return onlyLegacyGuards(source, &separateFormat);
    };
    const bool simple = deps.preprocessingError.isEmpty() && (!conditional || grouped(p)) &&
                        std::all_of(cache.cbegin(), cache.cend(), grouped) &&
                        !(separateFormat && selected.originalFormat);
    const auto legacy = MacroTarget::legacy();
    std::optional<Dependencies> alternate;
    deps.targets.clear();
    for (const auto &os : allPlatforms()) {
        bool enabled = false;
        QStringList processors{"x86_64", "arm64"};
        if (os != "macOS")
            processors << "x86" << "arm";
        if (os == selected.system && !processors.contains(selected.cpu))
            processors << selected.cpu;
        for (const auto &cpu : processors) {
            MacroTarget target{os, cpu};
            try {
                const bool selectedCpu = target.name() == selected.name();
                const bool current = selectedCpu && !selected.originalFormat;
                if (current && !deps.preprocessingError.isEmpty()) {
                    deps.variants[target.name()] = QStringList{deps.preprocessingError};
                    continue;
                }
                auto inspect = [&]() {
                    if (current)
                        return baseline;
                    if (simple) {
                        if ((target.name() == legacy.name()) == (selected.name() == legacy.name()))
                            return baseline;
                        if (!alternate)
                            alternate = inspectResolved(preprocess(p, target), target, &cache);
                        return *alternate;
                    }
                    auto other = preprocess(p, target);
                    if (!deps.conditionalModules && deps.preprocessingError.isEmpty() &&
                        other.files == local.files)
                        return baseline;
                    return inspectResolved(other, target, &cache);
                };
                auto variant = inspect();
                if (target.name() == legacy.name())
                    deps.legacyErrors = variant.legacyErrors;
                auto issues = variant.problems(os);
                if (!variant.targets.contains(os) && issues.isEmpty())
                    issues << "没有共同的目标平台";
                deps.variants[target.name()] = issues;
                if (variant.targets.contains(os) && (os != selected.system || selectedCpu))
                    enabled = true;
            } catch (const Error &error) {
                deps.variants[target.name()] = QStringList{error.message};
                if (target.name() == legacy.name())
                    deps.legacyErrors = QStringList{error.message};
            }
        }
        if (enabled)
            deps.targets << os;
    }
    // Native Win32 code may use the portable runtime. Exporting .e/.ec
    // follows its own branch, including inside a referenced source project.
    if (!simple || separateFormat) {
        const auto original = MacroTarget::original();
        try {
            deps.legacyErrors = inspectResolved(preprocess(p, original), original, &cache).legacyErrors;
        } catch (const Error &error) {
            deps.legacyErrors = QStringList{error.message};
        }
    }
    return deps;
}
QStringList Dependencies::supportProjects(const Project &p, bool transitive) const {
    auto result = sourceProjects(p, transitive);
    for (const auto &module : modules)
        result << sourceProjects(module.project, transitive);
    result.removeDuplicates();
    return result;
}
QStringList Dependencies::buildInputs(const Project &p, const Str &entry, const MacroTarget &target,
                                      bool scan, QStringList *supports) {
    auto collect = [&](const Project &active) {
        auto deps = inspectResolved(active, target);
        if (supports)
            *supports = deps.supportProjects(active, false);
        return deps.inputs(active, entry);
    };
    if (!scan || !usesMacros(p)) {
        auto active = preprocess(p, target);
        return collect(active);
    }
    // CMake runs this before target_compile_definitions and configuration
    // generator expressions are known. Watch literal libraries in every
    // branch as well as any that the known definitions already resolve.
    Project index = p;
    const auto definitions = p.index.value("宏定义").toObject();
    index.index.remove("宏定义");
    for (const auto &file : p.editableSources()) {
        auto declarations = libraryDirectives(utf8(p.files.value(file)), file, definitions, {target});
        index.files[file] = declarations.join('\n').toUtf8();
    }
    return collect(index);
}

QStringList Dependencies::inputs(const Project &p, const Str &entry) const {
    QStringList result{QFileInfo(entry).absoluteFilePath()};
    auto members = [&](const Str &path, const Project &project) {
        if (!path.endsWith(".eproj", Qt::CaseInsensitive))
            return;
        // Use the on-disk index. Legacy interface migration can remove
        // members from the in-memory project while they remain build inputs.
        auto index = readProjectIndex(readFile(path));
        for (auto kind : {"源码", "窗口", "支持库", "资源"})
            for (auto member : index[kind].toArray())
                result << QDir(project.root).absoluteFilePath(member.toString());
    };
    members(entry, p);
    for (const auto &module : modules)
        members(module.path, module.project);
    for (auto &file : supportProjects(p, true)) {
        result << file;
        const auto lib = Project::read(file);
        for (auto category : {"源码", "资源", "支持库"})
            for (auto &member : lib.paths(category))
                result << QDir(lib.root).absoluteFilePath(member);
    }
    for (const auto &item : items) {
        if (item.kind == DependencyKind::External)
            continue;
        auto file = item.path;
        if (file.isEmpty() && item.builtin && safeName(item.name) == item.name) {
            auto owner = item.owner.isEmpty() ? entry : item.owner;
            file = actualFile(libraryPath(owner), libraryFile(item.name));
        }
        if (!file.isEmpty() && QFileInfo(file).isFile())
            result << file;
    }
    result.removeDuplicates();
    return result;
}

QStringList Dependencies::problems(const Str &requestedTarget) const {
    Str target;
    try {
        target = nativeTargetName(requestedTarget, !variants.isEmpty());
    } catch (const Error &error) {
        return {error.message};
    }
    QStringList result;
    if (!target.isEmpty() && variants.isEmpty() && !preprocessingError.isEmpty())
        result << preprocessingError;
    if (!target.isEmpty() && !variants.isEmpty()) {
        if (variants.contains(target))
            return variants.value(target);
        if (selectedTarget.startsWith(target + "-"))
            return variants.value(selectedTarget);
        for (auto it = variants.cbegin(); it != variants.cend(); ++it) {
            if (!it.key().startsWith(target + "-"))
                continue;
            if (it.value().isEmpty())
                return {};
            for (const auto &message : it.value())
                result << it.key() + "  " + message;
        }
        if (!result.isEmpty())
            return result;
    }
    for (auto &d : items) {
        auto where = d.owner.isEmpty() ? Str{} : QFileInfo(d.owner).fileName() + " 引用的";
        auto label = where + d.label() + " " + d.name;
        if (d.missing())
            result << label + "  " + d.problem;
        if (!target.isEmpty() && !d.nativeIssue.isEmpty())
            result << label + "  " + d.nativeIssue;
        if (!target.isEmpty() && !d.platforms.contains(target) &&
            (!d.platforms.isEmpty() || !d.restrictions.isEmpty())) {
            auto location =
                d.kind == DependencyKind::External ? "  " + d.key + "  " + d.description : Str{};
            if (!d.restrictions.isEmpty())
                location += "  " + d.restrictions.join("，");
            result << label +
                          (d.platforms.isEmpty() ? Str("  缺少共同平台")
                                                 : "  仅支持 " + d.platforms.join("、")) +
                          "，当前目标为 " + target + location;
        }
    }
    result.removeDuplicates();
    return result;
}
QStringList Dependencies::nativeTargets() const {
    if (!variants.isEmpty()) {
        QStringList result;
        for (auto &os : targets)
            for (auto it = variants.cbegin(); it != variants.cend(); ++it) {
                if (!it.value().isEmpty() || !it.key().startsWith(os + "-"))
                    continue;
                if (selectedTarget.startsWith(os + "-") && it.key() != selectedTarget)
                    continue;
                result << os;
                break;
            }
        return result;
    }
    for (const auto &d : items)
        if (d.missing() || !d.nativeIssue.isEmpty())
            return {};
    return targets;
}
Str Dependency::implementation() const {
    if (missing())
        return problem;
    if (!nativeIssue.isEmpty())
        return nativeIssue;
    if (!library.sourceProject.isEmpty())
        return "易语言源码    " + QDir::toNativeSeparators(library.sourceProject) +
               (restrictions.isEmpty() ? Str{} : "    " + restrictions.join("，"));
    if (builtin)
        return restrictions.isEmpty() ? Str("内置原生实现") : "内置原生实现    " + restrictions.join("，");
    return path.isEmpty() ? description : QDir::toNativeSeparators(path);
}
void Dependencies::check(const Str &target) const {
    auto errors = problems(target);
    require(errors.isEmpty(), errors.join("\n"));
    const auto name = nativeTargetName(target, !variants.isEmpty());
    require(variants.contains(name) || targets.contains(name), "引用的支持库或外部命令没有共同的目标平台");
}
Str Dependencies::architectureNotice() const {
    if (!x86Blocks)
        return {};
    return Str("含 %1 处原版 x86 条件块。其他架构跳过原实现，请在 #否则 分支补充对应实现。").arg(x86Blocks);
}
Str Dependencies::summary() const {
    QStringList lines;
    lines << "当前目标    " + (selectedTarget.isEmpty() ? MacroTarget::host().name() : selectedTarget);
    if (x86Blocks)
        lines << architectureNotice();
    if (!preprocessingError.isEmpty())
        lines << "当前目标预处理失败    " + preprocessingError;
    bool missing = !problems().isEmpty();
    auto native = nativeTargets();
    lines << Str("依赖声明的平台    ") + (targets.isEmpty() ? "无共同目标" : targets.join("、"));
    lines << Str("原生目标    ") + (missing && variants.isEmpty() ? "依赖未齐，待核实"
                                    : native.isEmpty()            ? "暂无可用目标"
                                                                  : native.join("、"));
    lines << (legacyErrors.isEmpty() ? "原格式    Windows 版易语言，导出时检查格式兼容性"
                                     : "无法导出原格式    " + legacyErrors.join("\n"));
    for (auto &d : items) {
        auto label = d.label() + "    " + d.name;
        auto status = d.implementation();
        if (!d.path.isEmpty() && !d.nativeIssue.isEmpty())
            status += "    " + QDir::toNativeSeparators(d.path);
        if (!d.owner.isEmpty())
            label = QFileInfo(d.owner).fileName() + " → " + label;
        lines << label + "    " + d.platforms.join("、") + "    " + status;
    }
    for (auto it = variants.cbegin(); it != variants.cend(); ++it)
        lines << it.key() + "    " + (it.value().isEmpty() ? Str("依赖可用") : it.value().join("，"));
    lines << "平台筛选仅检查依赖。使用“检查程序”验证 LLVM 前端是否支持所用命令。";
    return lines.join("\n");
}
} // namespace e
