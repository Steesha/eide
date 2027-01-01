#include "dependencies/lookup.hpp"
#include "dependencies/usage.hpp"

namespace e {
using namespace resolution;

namespace {
void stripInterfaces(Project &p) {
    // Copied module assets are needed to reconstruct .e. At link time the
    // actual module supplies its own assets under the module directory.
    auto local = p.localResources();
    for (const auto &file : p.paths("资源"))
        if (!local.contains(file))
            p.files.remove(file);
    p.index["资源"] = List::fromStringList(local);
    QSet<Str> skip, types;
    for (auto item : p.index.value("模块").toArray()) {
        auto ref = moduleRef(item);
        for (auto text : ref["接口源码"].toArray())
            skip.insert(text.toString());
        for (auto type : ref["接口类型"].toArray())
            types.insert(type.toString());
    }
    auto files = p.paths("源码");
    for (auto &file : skip) {
        p.files.remove(file);
        files.removeAll(file);
    }
    p.index["源码"] = List::fromStringList(files);
    if (types.isEmpty())
        return;
    for (auto &f : files) {
        auto data = p.files[f];
        if (!data.contains(".数据类型"))
            continue;
        QStringList output;
        bool skipping = false;
        for (auto &s : utf8(data).split('\n')) {
            auto l = splitLine(s, 0, f);
            if (l.directive == "数据类型")
                skipping = types.contains(l.name());
            else if (!l.directive.isEmpty() && l.directive != "成员")
                skipping = false;
            if (!skipping)
                output << s;
        }
        p.files[f] = output.join('\n').toUtf8();
    }
}
QJsonValue renamed(const QJsonValue &v, const QMap<Str, Str> &names, const Str &prefix) {
    if (v.isObject()) {
        auto j = v.toObject();
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it.key() == "原格式")
                continue;
            if (it.key() == "图片" || it.key() == "资源" || it.key() == "底图" || it.key() == "图标") {
                if (it.value().isString() && !it.value().toString().isEmpty())
                    it.value() = prefix + "/" + it.value().toString();
            } else if (it.key() == "名称" || it.key() == "程序集" || it.key() == "父组件")
                it.value() = names.value(it.value().toString(), it.value().toString());
            else if (it.value().isArray() || it.value().isObject())
                it.value() = renamed(it.value(), names, prefix);
        }
        return j;
    }
    if (v.isArray()) {
        List a;
        for (auto item : v.toArray())
            a.append(renamed(item, names, prefix));
        return a;
    }
    return v;
}
void merge(Project &dest, Project src, const Str &folder, const Str &prefix, List &init) {
    stripInterfaces(src);
    // Legacy modules omit private names. Their replacement IDs are local to
    // the file, so qualify them before sharing the main program's namespace.
    auto source = Source::parse(src);
    QMap<Str, Str> names;
    auto qualify = [&](Str name) {
        if (!name.isEmpty())
            names[name] = prefix + name;
    };
    auto start = src.index.value("初始化子程序").toString();
    for (auto &u : source.units) {
        auto isClass = u.head.directive == "类";
        if (!isClass || !u.head.fields.value(2).contains("公开") || u.name().startsWith("_符号_"))
            qualify(u.name());
        for (auto &m : u.methods) {
            if (isClass)
                continue;
            if (m.name() == "_启动子程序" && start.isEmpty())
                start = m.name();
            if (!m.head.fields.value(2).contains("公开") || m.name() == "_启动子程序" ||
                m.name() == "_临时子程序")
                qualify(m.name());
        }
    }
    for (auto &l : source.declarations) {
        auto d = l.directive;
        if (d == "成员" || d == "参数")
            continue;
        if (!l.fields.value(d == "数据类型"   ? 1
                            : d == "DLL命令"  ? 4
                            : d == "外部命令" ? 5
                                              : 2)
                 .contains("公开"))
            qualify(l.name());
    }
    for (auto &name : src.paths("窗口")) {
        auto form = json(src.files[name]);
        qualify(form["名称"].toString());
        for (auto control : form["组件"].toArray()) {
            auto obj = control.toObject()["名称"].toString();
            if (obj.startsWith("_符号_"))
                qualify(obj);
        }
    }
    if (!start.isEmpty())
        init.append(names.value(start, start));
    for (auto name = names.cbegin(); name != names.cend(); ++name)
        dest.linkedOriginalNames.insert(name.value().toCaseFolded(), name.key());
    for (auto &file : src.paths("资源"))
        dest.add("资源", folder + "/" + file, src.files[file]);
    for (auto &file : src.paths("源码")) {
        Str text;
        for (auto &line : utf8(src.files[file]).split('\n')) {
            auto tokens = Lexer(line).all();
            bool asset = false;
            for (auto &t : tokens) {
                if (t.kind == TokenKind::Directive)
                    asset = t.spelling == ".图片" || t.spelling == ".声音" || t.spelling == ".外部文件";
                if (t.kind == TokenKind::Identifier) {
                    if (t.raw.startsWith("_符号_") && !names.contains(t.raw) && !callResultName(t.raw))
                        qualify(t.raw);
                    text += names.value(t.raw, t.raw);
                } else if (asset && t.kind == TokenKind::Text && src.paths("资源").contains(unquote(t.raw)))
                    text += quote(folder + "/" + unquote(t.raw));
                else
                    text += t.raw;
            }
            text += '\n';
        }
        text.chop(1);
        auto path = folder + "/" + file;
        dest.add("源码", path, text.toUtf8());
        dest.linkedSources.insert(path);
        if (src.macroScopes.contains(file))
            dest.macroScopes[path] = src.macroScopes.value(file);
    }
    for (auto &file : src.paths("窗口"))
        dest.add("窗口", folder + "/" + file,
                 dump(renamed(json(src.files[file]), names, folder).toObject()));
}
} // namespace
QStringList Dependencies::embedSourceModules(Project &p) {
    const auto refs = p.index.value("模块").toArray();
    List keep;
    QSet<Str> external;
    for (auto item : refs) {
        const auto ref = moduleRef(item);
        auto path = ref["路径"].toString();
        if (path.endsWith(".eproj", Qt::CaseInsensitive)) {
            require(!ref.contains("原路径"),
                    "原版工程的已保存接口指向 .ec，请先将该源码工程编译为 .ec 并重新定位 " + path);
            continue;
        }
        keep.append(item);
        external.insert(findFile(p, path, ref["原路径"].toString(), FileKind::Module));
    }
    if (keep.size() == refs.size())
        return {};
    // The original IDE has no concept of a source project reference. Flatten
    // only source modules, in dependency order, retaining actual .ec imports.
    auto graph = inspectTarget(p, MacroTarget::original());
    require(graph.preprocessingError.isEmpty(), graph.preprocessingError);
    const auto issues = graph.problems();
    require(issues.isEmpty(), issues.join("\n"));
    require(graph.legacyErrors.isEmpty(), graph.legacyErrors.join("\n"));
    if (keep.isEmpty())
        p.index.remove("模块");
    else
        p.index["模块"] = keep;
    materializeLibraries(p);
    QMap<Str, Json> libraries;
    for (const auto &file : p.paths("支持库")) {
        auto ref = json(p.files.value(file));
        libraries[ref["名称"].toString().toCaseFolded()] = ref;
    }
    for (const auto &d : graph.items) {
        if (d.kind != DependencyKind::Module || !d.owner.endsWith(".eproj", Qt::CaseInsensitive) ||
            !d.path.endsWith(".ec", Qt::CaseInsensitive) || external.contains(d.path))
            continue;
        addModule(p, d.path);
        external.insert(d.path);
    }
    List init;
    int number = 0;
    for (const auto &m : graph.modules) {
        if (!m.path.endsWith(".eproj", Qt::CaseInsensitive))
            continue;
        auto child = m.project;
        materializeLibraries(child);
        for (const auto &file : child.paths("支持库")) {
            auto ref = json(child.files.value(file));
            auto name = ref["名称"].toString();
            auto key = name.toCaseFolded();
            if (libraries.contains(key)) {
                const auto saved = libraries.value(key);
                require((core(saved) && core(ref)) ||
                            guid(saved["标识"].toString()) == guid(ref["标识"].toString()),
                        "同名支持库的标识不一致 " + name);
                continue;
            }
            auto found = findFile(child, ref["路径"].toString(), libraryFile(name), FileKind::Library);
            if (!found.isEmpty())
                ref["路径"] = relative(p, found);
            ref.remove("按源码引用");
            p.add("支持库", p.uniquePath("支持库", name, ".elib"), dump(ref));
            libraries.insert(key, ref);
        }
        ++number;
        auto dir = Str("模块/%1_").arg(number) + safeName(QFileInfo(m.path).fileName());
        merge(p, child, dir, Str("_易模块%1_").arg(number), init);
    }
    QStringList names;
    for (auto value : init)
        names << value.toString();
    return names;
}
Project Dependencies::link(const Project &p, const Str &target) const {
    check(target.isEmpty() ? MacroTarget::host().name() : target);
    if (modules.isEmpty())
        return p;
    Project result = p;
    stripInterfaces(result);
    List init;
    for (int i = 0; i < modules.size(); ++i) {
        auto &m = modules[i];
        auto dir = Str("模块/%1_").arg(i + 1) + safeName(QFileInfo(m.path).fileName());
        merge(result, m.project, dir, Str("_易模块%1_").arg(i + 1), init);
    }
    result.index.remove("模块");
    result.index["模块初始化"] = init;
    return result;
}
} // namespace e
