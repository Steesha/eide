#include "wizard.hpp"
#include "../libs/variant.hpp"
#include "../preprocessor.hpp"
#include <utility>

namespace e::wizard {
namespace {
thread_local Plan pending;
Str normalized(Str name) {
    return name.replace('\\', '/');
}
bool ordinaryFile(const QFileInfo &info) {
    return info.isFile() && !info.isSymLink() && !info.isJunction() && info.size() >= 0 &&
           info.size() <= maxInput;
}
void checkOutput(const Str &name) {
    require(!name.isEmpty(), "请先用置向导输出路径指定新的 .e 或独立目录下的 .eproj");
    const QFileInfo target(name);
    require(localPath(name) && safeName(target.fileName()) == target.fileName(),
            "请指定有效的本地输出路径");
    require(!target.exists() && !target.isSymLink() && !target.isJunction(),
            "输出文件已存在，向导不会覆盖");
    const auto ext = target.suffix().toLower();
    require(ext == "e" || ext == "eproj", "向导输出需要 .e 或 .eproj");
    QFileInfo dir(target.absolutePath());
    if (ext == "eproj") {
        require(!dir.exists() && !dir.isSymLink() && !dir.isJunction(), "请为 .eproj 指定新的独立目录");
        require(safeName(dir.fileName()) == dir.fileName(), "工程目录名无效");
        dir = QFileInfo(dir.absolutePath());
    }
    require(dir.isDir() && !dir.isSymLink() && !dir.isJunction(), "输出位置需要已有的本地父目录");
}
Project readProject(const Str &templateFile) {
    require(localPath(templateFile), "模板路径仅支持本地工程");
    QFileInfo info(templateFile);
    require(info.suffix().toLower() == "eproj" && ordinaryFile(info), "请选择本地 .eproj 模板文件");
    auto index = readProjectIndex(readFile(info.absoluteFilePath()));
    require(index["格式"] == "易工程" && index["类型"].toString("程序") == "程序",
            "需要易语言应用程序模板");
    qint64 total = info.size();
    for (auto group : {"源码", "支持库", "窗口", "资源"})
        for (auto value : index[group].toArray()) {
            auto path = value.toString();
            require(localPath(path) && QDir::isRelativePath(path) && QDir::cleanPath(path) == path,
                    "模板工程成员需要使用内部相对路径");
            auto root = info.absolutePath();
            for (auto part : path.split('/')) {
                root += "/" + part;
                QFileInfo entry(root);
                require(!entry.isSymLink() && !entry.isJunction(), "模板成员不能是链接");
            }
            QFileInfo child(root);
            require(ordinaryFile(child), "模板成员缺失或超出限制");
            total += child.size();
            require(total <= maxInput, "模板工程超过 64 MiB");
        }
    auto p = Project::read(info.absoluteFilePath());
    if (!p.index.contains("类型"))
        p.index["类型"] = "程序";
    p.root.clear();
    return p;
}
Bytes legacy(const Project &p) {
    require(!p.index.contains("源码支持库"), "带源码支持库的模板请输出为 .eproj");
    for (auto entry : p.index["模块"].toArray())
        require(entry.toObject().contains("原路径"), "新增模块引用请输出为 .eproj，向导不会加载外部模块");
    // The normal CLI resolves absent .支持库 declarations on disk. Never
    // trigger this fallback when exporting a user-supplied template. Check
    // the exact branch and macro expansion that the .e writer will see.
    const auto expanded = preprocess(p, MacroTarget::original(), true);
    QSet<Str> known;
    for (const auto &path : expanded.paths("支持库"))
        known.insert(json(expanded.files.value(path)).value("名称").toString().toCaseFolded());
    for (const auto &file : expanded.editableSources()) {
        const auto lines = utf8(expanded.files.value(file)).split('\n');
        for (int i = 0; i < lines.size(); ++i) {
            const auto s = lines.at(i).trimmed();
            if ((!s.startsWith('.') && !s.startsWith("．")) || Lexer(s).next().spelling != ".支持库")
                continue;
            auto line = splitLine(lines.at(i), i + 1, file);
            auto name = fieldValue(line.name());
            if (name.endsWith(".fne", Qt::CaseInsensitive))
                name.chop(4);
            if (!known.contains(name.toCaseFolded()) && nativeLibrary(name).name.isEmpty())
                line.error("工程缺少支持库声明，向导不会从磁盘查找 " + name);
        }
    }
    return encodeLegacy(p, {});
}
void publish(const Project &p, const Str &name) {
    const QFileInfo target(name);
    if (target.suffix().toLower() == "e") {
        auto output = legacy(p);
        require(output.size() <= maxInput, "生成的易程序超过 64 MiB");
        QFile file(target.absoluteFilePath());
        require(file.open(QIODevice::WriteOnly | QIODevice::NewOnly), "无法新建易程序，已有文件不会被覆盖");
        if (file.write(output) != output.size() || !file.flush()) {
            file.remove();
            fail("保存易程序失败");
        }
        return;
    }
    // Stage the whole tree next to the requested fresh directory. A failure
    // while writing one member cannot leave a partially published project.
    auto root = QFileInfo(target.absolutePath());
    QTemporaryDir stage(root.dir().absoluteFilePath(".ecc-wizard-XXXXXX"));
    require(stage.isValid(), "无法创建向导临时目录");
    p.write(stage.filePath(target.fileName()));
    require(!root.exists() && QDir().rename(stage.path(), root.absoluteFilePath()),
            "无法保存独立工程目录，已有工程不会被覆盖");
    stage.setAutoRemove(false);
}
Str generate(const Bytes &data, bool standalone, const Str &file, bool project) {
    auto plan = std::exchange(pending, Plan{});
    try {
        LocalCatalogScope localOnly;
        require(plan.error.isEmpty(), plan.error);
        require(standalone, "独立向导不能合并当前编辑器中的程序，请使用独立输出");
        checkOutput(plan.path);
        if (!project)
            require(data.size() <= maxInput && data.startsWith("CNWTEPRG"), "需要完整的未加密易程序模板");
        Project p = project ? readProject(normalized(file)) : decodeLegacy(data, {});
        require(p.index["类型"] == "程序", "向导需要普通应用程序模板");
        const bool original = QFileInfo(plan.path).suffix().toLower() == "e";
        if (original && project && p.index.value("原格式").toObject().value("段序").toArray().isEmpty())
            p = decodeLegacy(legacy(p), {});
        if (p.index["名称"].toString().isEmpty())
            p.index["名称"] = QFileInfo(plan.path).completeBaseName();
        Template instance(p, original);
        instance.apply(plan.actions);
        p.validate();
        publish(p, plan.path);
        return {};
    } catch (const Error &error) {
        return error.message;
    } catch (const std::exception &) {
        return "无法处理指定模板";
    }
}
} // namespace

bool localPath(const Str &input) {
    auto path = normalized(input);
    if (path.isEmpty() || path.startsWith("//") || path.contains(QChar::Null) || path.contains("://") ||
        path.split('/').contains(".."))
        return false;
#ifdef Q_OS_WIN
    if (path.size() > 2 && path[1] == ':' && path[0].isLetter() && path[2] == '/')
        path.remove(0, 2);
#endif
    return !path.contains(':');
}
void Plan::add(Operation op) {
    if (!error.isEmpty())
        return;
    size += 2LL * (op.target.size() + op.marker.size());
    size += op.value.type() == QVariant::ByteArray ? op.value.toByteArray().size()
                                                   : 2LL * op.value.toString().size();
    if (actions.size() >= 4096 || size > maxInput) {
        error = "向导修改记录过多或超过 64 MiB";
        return;
    }
    if (!op.value.isValid()) {
        error = "模板只接受系统基本类型的值";
        return;
    }
    actions.append(std::move(op));
}

using namespace e::rt;
extern "C" {
void e_os_wizard_record(i32 code, i32 kind, Object *target, i32 property, const void *slot, i32 type) {
    pending.add({code, kind, property, str(target), {}, readValue(slot, type)});
}
void e_os_wizard_code(i32 code, Object *method, Object *marker, Object *value) {
    pending.add({code, Method, 0, str(method), str(marker), str(value)});
}
void e_os_wizard_clear() {
    pending = {};
}
void e_os_wizard_path(Object *path) {
    pending.path = normalized(str(path));
}
Object *e_os_wizard_generate(Object *data, i32 standalone) {
    return text(generate(bytes(data), standalone != 0, {}, false));
}
Object *e_os_wizard_project(Object *file) {
    return text(generate({}, true, str(file), true));
}
} // extern "C"
} // namespace e::wizard
