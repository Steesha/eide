#include "mcp_server.hpp"
#include "compiler.hpp"
#include "completion.hpp"
#include "dependencies.hpp"
#include "support.hpp"
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTemporaryFile>

namespace e::mcp {
namespace {
Json string(const Str &description) {
    return {{"type", "string"}, {"description", description}};
}
Json number(int min = 1, int max = 0x7fffffff) {
    return {{"type", "integer"}, {"minimum", min}, {"maximum", max}};
}
enum Access { Read, Navigate, Write, Build };
void validate(const Json &schema, const Json &args) {
    const auto properties = schema["properties"].toObject();
    for (auto key : schema["required"].toArray())
        require(args.contains(key.toString()), "缺少参数 " + key.toString());
    for (auto it = args.constBegin(); it != args.constEnd(); ++it) {
        const auto &value = it.value();
        auto spec = properties.value(it.key()).toObject();
        require(!spec.isEmpty(), "未声明的参数 " + it.key());
        auto type = spec.value("type");
        if (type == "integer") {
            const auto n = value.toInt(-1);
            require(n >= spec["minimum"].toInt() && n <= spec["maximum"].toInt(),
                    "整数参数超出范围 " + it.key());
        } else if (type == "boolean")
            require(value.isBool(), "需要布尔参数 " + it.key());
        else {
            require(value.isString() && !value.toString().contains(QChar::Null),
                    "需要文本参数 " + it.key());
            if (spec.contains("enum"))
                require(spec["enum"].toArray().contains(value), "无效选项 " + it.key());
        }
    }
}
} // namespace

Tools::Tools(Config c) : config(std::move(c)) {
    const auto project =
        string("相对工作目录的 .eproj、.ecc、.e、.ec 路径，或 @ide 表示正在共享的 IDE 工程");
    const auto file = string("工程内的源码相对路径，省略时使用当前编辑页或唯一源码");
    const auto target = string("host、win32、win64、macos-arm64、linux-x64 等，默认跟随工程或 IDE");
    auto add = [&](Str name, Str detail, Json fields = {}, List required = {}, Access access = Read,
                   bool page = false) {
        if (name != "projects") {
            fields["project"] = project;
            required.prepend("project");
        }
        if (page) {
            fields["offset"] = number(0);
            fields["limit"] = number(1, 200);
        }
        Json schema{{"type", "object"}, {"properties", fields}, {"additionalProperties", false}};
        if (!required.isEmpty())
            schema["required"] = required;
        Json hints{{"readOnlyHint", access == Read},
                   {"destructiveHint", access == Write},
                   {"idempotentHint", access == Read || access == Navigate},
                   {"openWorldHint", false}};
        definitions << Json{{"name", "eyuyan_" + name},
                            {"description", detail},
                            {"inputSchema", schema},
                            {"annotations", hints}};
    };
    add("projects", "列出工作目录中的工程和已共享的 IDE。返回的路径可直接用作 project。",
        {{"format", Json{{"type", "string"},
                         {"enum", List{"eproj", "e", "ec", "ecc", "all"}},
                         {"description", "默认 eproj。可另选原版程序、易模块、单个源码或全部格式。"}}},
         {"includeBuilds",
          Json{{"type", "boolean"}, {"description", "包含 CMake 构建目录中的副本，默认跳过。"}}}},
        {}, Read, true);
    add("project", "查看工程类型、编译目标、源码与窗口列表。@ide 包括当前文件、光标、选区和未保存状态。");
    add("read",
        "读取源码或窗口定义，返回编辑所需的 version。行列从 1 开始，按 UTF-16 计算，换行统一为 LF。",
        {{"file", file}, {"line", number()}, {"column", number()}, {"count", number(1, 500)}});
    add("search", "按字面量搜索源码，返回行、列和附近文本。",
        {{"file", file}, {"query", string("非空搜索文本")}, {"caseSensitive", Json{{"type", "boolean"}}}},
        {"query"}, Read, true);
    add("symbols", "枚举本工程声明和引用模块的公开符号。query 可用中文、拼音首字母或英文别名。",
        {{"file", file},
         {"query", string("名称或拼音前缀")},
         {"kind", string("如 子程序、类、全局变量")},
         {"target", target}},
        {}, Read, true);
    const Json cursor{{"file", file}, {"line", number()}, {"column", number()}, {"target", target}};
    add("definition", "在给定源码位置查定义，与 IDE 的 Ctrl+B 共用解析。行列从 1 开始，省略时取 IDE 光标。",
        cursor);
    auto completion = cursor;
    completion["prefix"] = string("可选，用此段光标前文本替代当前行，不修改源码");
    add("complete", "按所在作用域补全命令、成员、拼音和参数提示。位置使用从 1 开始的 UTF-16 行列。",
        completion, {}, Read, true);
    add("dependencies", "检查选定目标的模块、支持库、平台限制及缺失依赖。", {{"target", target}}, {}, Read,
        true);
    add("check",
        "用 LLVM 检查工程，各子程序返回第一处诊断。默认每页 100 条，用 nextOffset 续查。target=legacy 检查原版格式。",
        {{"target", target}}, {}, Read, true);
    if (config.write)
        add("edit",
            "仅修改 .ecc 源码。需先 read 获取 version，原文必须唯一或指定起点。磁盘直接写入，@ide 可撤销且不保存。",
            {{"file", file},
             {"version", string("read 返回的完整源码版本")},
             {"oldText", string("待替换的精确原文，指定行列后可用空串插入")},
             {"newText", string("新的源码文本")},
             {"line", number()},
             {"column", number()}},
            {"oldText", "newText", "version"}, Write);
    if (config.build)
        add("build", "从磁盘或 IDE 当前快照编译到工作目录下的新文件，不覆盖已有文件，不执行程序。",
            {{"target", target},
             {"output", string("相对工作目录的输出路径，父目录须存在")},
             {"kind",
              Json{{"type", "string"},
                   {"enum", List{"object", "program", "module"}},
                   {"description",
                    "object 生成目标文件，program 链接可执行程序或独立模块测试，module 发布 Win32 .ec"}}}},
            {"kind", "output"}, Build);
    if (!config.ide.isEmpty()) {
        add("navigate",
            "仅 @ide，在共享窗口打开源码位置并可选中指定长度的文本。行列从 1 开始，长度按 UTF-16 计算。",
            {{"file", file}, {"line", number()}, {"column", number()}, {"length", number(0)}}, {"line"},
            Navigate);
        add("output", "仅 @ide，读取当前 IDE 输出面板末尾的文本。");
        if (config.write)
            add("save",
                "仅 @ide，保存当前已命名的 .eproj 或 .ecc，包括所有未保存编辑。需提供最新 revision。",
                {{"revision", string("project 或 edit 返回的 IDE 工程版本")}}, {"revision"}, Write);
    }
}

Json Tools::live(const Json &request, bool allowOffline) const {
    require(!config.ide.isEmpty(), "未配置 IDE 连接，请用 --ide 指定连接名");
    QLocalSocket socket;
    socket.setReadBufferSize(snapshotLimit + 1);
    socket.connectToServer(channel(config.ide));
    if (!socket.waitForConnected(2000)) {
        if (allowOffline && (socket.error() == QLocalSocket::ServerNotFoundError ||
                             socket.error() == QLocalSocket::ConnectionRefusedError))
            return {};
        fail("未连接到 IDE，请在工具菜单开启 MCP 共享并检查连接名");
    }
    const auto bytes = compact(request) + '\n';
    require(bytes.size() <= requestLimit && socket.write(bytes) == bytes.size(), "发送 IDE 请求失败");
    QElapsedTimer timer;
    timer.start();
    while (socket.bytesToWrite() > 0) {
        if (timer.elapsed() > 10000 || !socket.waitForBytesWritten(10000))
            fail("IDE 未接收请求");
    }
    Bytes reply;
    do {
        if (!socket.bytesAvailable() && !socket.waitForReadyRead(10000))
            break;
        reply += socket.readAll();
        require(reply.size() <= snapshotLimit, "IDE 工程快照过大");
    } while (!reply.endsWith('\n') && timer.elapsed() < 30000);
    require(reply.endsWith('\n'), "IDE 连接中断或响应超时，请检查窗口状态");
    auto answer = json(reply);
    require(!answer.contains("error"), answer.value("error").toString());
    return answer;
}
bool Tools::shared(const Str &path) const {
    if (config.ide.isEmpty())
        return false;
    // An absent IDE is fine. If a connected IDE is busy or stopped replying,
    // never assume its files are free to overwrite.
    return live({{"action", "owns"}, {"path", path}}, true)["shared"].toBool();
}

namespace {
Str relativePath(const Str &root, Str name, bool output = false) {
    require(!root.isEmpty(), "没有指定磁盘工作目录，请使用 @ide");
    name = QDir::fromNativeSeparators(name);
    require(!name.isEmpty() && !QDir::isAbsolutePath(name) && !name.contains('\\') && !name.contains(':') &&
                QDir::cleanPath(name) == name && name != "." && name != ".." && !name.startsWith("../"),
            "必须使用工作目录内的相对路径");
    Str result = root;
    for (const auto &part : name.split('/')) {
        result = QDir(result).filePath(part);
        require(!QFileInfo(result).isSymLink(), "不允许通过符号链接访问工作目录");
    }
    QFileInfo info(result);
    if (output)
        require(!info.exists() && info.dir().exists(), "输出文件已存在或父目录不存在");
    else
        require(info.isFile(), "找不到工程文件 " + name);
    const auto folder = info.dir().canonicalPath();
    auto relative = QDir(root).relativeFilePath(folder);
    require(!folder.isEmpty() && !QDir::isAbsolutePath(relative) && relative != ".." &&
                !relative.startsWith("../"),
            "文件不在工作目录内");
    return result;
}
struct Page {
    int offset, limit, total = 0;
    List items;
    explicit Page(const Json &args, int size = 50)
        : offset(args["offset"].toInt()), limit(args["limit"].toInt(size)) {}
    bool take() { return total++ >= offset && items.size() < limit; }
    Json finish(Json result = {}) const {
        result["items"] = items;
        result["total"] = total;
        if (total - offset > items.size())
            result["nextOffset"] = offset + items.size();
        return result;
    }
};
Json search(const Project &p, const Json &args) {
    Page page(args);
    const auto query = args["query"].toString();
    require(!query.isEmpty() && !query.contains('\n') && !query.contains('\r'), "请输入单行非空搜索文本");
    auto sensitivity = args["caseSensitive"].toBool() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const auto files = args.contains("file") ? QStringList{member(p, args, {})} : p.editableSources();
    for (auto &file : files) {
        int line = 0;
        const auto text = sourceText(p.files.value(file));
        for (const auto &row : text.split('\n')) {
            ++line;
            for (int col = 0; (col = row.indexOf(query, col, sensitivity)) != -1; col += query.size()) {
                if (!page.take())
                    continue;
                int left = qMax(0, col - 100);
                if (row.at(left).isLowSurrogate())
                    --left;
                page.items << Json{
                    {"file", file}, {"line", line}, {"column", col + 1}, {"excerpt", row.mid(left, 320)}};
            }
        }
    }
    return page.finish();
}

Json symbol(const ide::Symbol &item, const Str &root, bool details = false) {
    auto file = item.file, project = item.sourceProject;
    if (!project.isEmpty() && QDir::isAbsolutePath(file)) {
        file = QFileInfo(project).dir().relativeFilePath(file);
        if (!root.isEmpty())
            project = QDir(root).relativeFilePath(project);
    }
    Json result{{"name", item.name}, {"kind", item.category}};
    if (item.line)
        result["line"] = item.line;
    if (!file.isEmpty())
        result["file"] = file;
    if (!project.isEmpty())
        result["project"] = project;
    if (!item.library.isEmpty())
        result["library"] = item.library;
    if (!item.unit.isEmpty())
        result["unit"] = item.unit;
    if (!item.owner.isEmpty())
        result["owner"] = item.owner;
    if (!item.scope.isEmpty())
        result["scope"] = item.scope;
    if (!item.type.isEmpty())
        result["type"] = item.type;
    if (!item.modifiers.isEmpty())
        result["modifiers"] = item.modifiers;
    if (!item.english.isEmpty())
        result["english"] = item.english;
    if (!item.args.isEmpty())
        result["parameters"] = List::fromStringList(item.args);
    if (details)
        result["documentation"] = item.description().left(4096);
    return result;
}
Json lookup(const Project &p, const Str &tool, const Json &args, const Json &state,
            const MacroTarget &target, const Str &root) {
    const auto deps = Dependencies::inspectTarget(p, target);
    QVector<Library> libs;
    for (const auto &d : deps.items)
        if (d.kind == DependencyKind::Library && d.owner.isEmpty())
            libs << d.library;
    ide::CompletionIndex index;
    index.target = target;
    index.reset(p, libs);
    Page page(args);
    const auto query = args["query"].toString(), category = args["kind"].toString();
    auto collect = [&](const QVector<ide::Symbol> &symbols) {
        for (const auto &s : symbols) {
            if (!category.isEmpty() && s.category != category)
                continue;
            if (!query.isEmpty() && !s.name.contains(query, Qt::CaseInsensitive) &&
                !s.initials.startsWith(query, Qt::CaseInsensitive) &&
                !s.english.startsWith(query, Qt::CaseInsensitive))
                continue;
            if (page.take())
                page.items << symbol(s, root);
        }
    };
    if (tool == "symbols") {
        if (args.contains("file")) {
            collect(index.fileSymbols(member(p, args, state)));
            return page.finish();
        }
        for (const auto &file : p.editableSources())
            collect(index.fileSymbols(file));
    }
    for (const auto &m : deps.modules) {
        auto exports = index.addModule(m.project, QFileInfo(m.path).fileName());
        if (tool == "symbols")
            collect(exports);
    }
    if (tool == "symbols")
        return page.finish();
    const auto file = member(p, args, state);
    auto cursor = file == state["file"].toString() ? state["cursor"].toObject() : Json{};
    const int line = args.value("line").toInt(cursor["line"].toInt(1));
    const int col = args.value("column").toInt(args.contains("line") ? 1 : cursor["column"].toInt(1));
    const auto source = sourceText(p.files.value(file));
    bool preview = args.contains("prefix");
    auto start = position(source, line, 1);
    if (!preview)
        position(source, line, col);
    auto text =
        preview ? args["prefix"].toString() : source.mid(start, source.indexOf('\n', start) - start);
    require(!text.contains('\r') && !text.contains('\n'), "prefix 只能是一行文本");
    bool definition = tool == "definition";
    auto found = index.lookup(file, line, text, preview ? text.size() : col - 1, true, definition);
    if (definition) {
        if (found.entries.isEmpty())
            return {{"found", false}};
        return {{"found", true}, {"symbol", symbol(found.entries.first(), root, true)}};
    }
    for (const auto &s : found.entries)
        if (page.take())
            page.items << symbol(s, root);
    return page.finish({{"prefix", found.prefix},
                        {"signature", found.signature},
                        {"parameterHelp", found.parameterHelp},
                        {"startColumn", found.start + 1},
                        {"endColumn", found.end + 1}});
}
Json dependencies(const Project &p, const Json &args, const MacroTarget &target) {
    const auto deps = Dependencies::inspectTarget(p, target);
    Page page(args);
    for (const auto &item : deps.items) {
        if (!page.take())
            continue;
        auto kind = item.kind == DependencyKind::Module    ? "module"
                    : item.kind == DependencyKind::Library ? "library"
                                                           : "external";
        Json data{{"name", item.name}, {"kind", kind}, {"platforms", List::fromStringList(item.platforms)}};
        if (!item.owner.isEmpty())
            data["owner"] = item.owner;
        if (!item.path.isEmpty())
            data["path"] = item.path;
        if (!item.problem.isEmpty())
            data["problem"] = item.problem;
        if (!item.nativeIssue.isEmpty())
            data["nativeIssue"] = item.nativeIssue;
        if (!item.restrictions.isEmpty())
            data["restrictions"] = List::fromStringList(item.restrictions);
        page.items << data;
    }
    return page.finish({{"problems", List::fromStringList(deps.problems(target.name()))},
                        {"nativeTargets", List::fromStringList(deps.nativeTargets())},
                        {"x86Blocks", deps.x86Blocks}});
}
Json diagnostics(const Str &reason, const Json &args) {
    static const QRegularExpression location("^(.+?):(\\d+)(?::(\\d+))?\\s+(.+)$");
    const Str owner = "所在子程序  ";
    const auto lines = reason.split('\n', Qt::SkipEmptyParts);
    Page page(args, 100);
    for (int i = 0; i < lines.size(); ++i) {
        auto hit = location.match(lines.at(i));
        if (!hit.hasMatch() || !page.take())
            continue;
        Json item{{"file", hit.captured(1)},
                  {"line", hit.captured(2).toInt()},
                  {"message", hit.captured(4).left(1000)}};
        if (!hit.captured(3).isEmpty())
            item["column"] = hit.captured(3).toInt();
        if (i + 1 < lines.size() && lines.at(i + 1).startsWith(owner))
            item["procedure"] = lines.at(i + 1).mid(owner.size(), 512);
        page.items << item;
    }
    auto result = page.finish({{"ok", false},
                               {"error", reason.left(16384)},
                               {"locatedErrors", page.total},
                               {"diagnosticsTruncated", page.total > page.items.size()},
                               {"errorTruncated", reason.size() > 16384}});
    result["diagnostics"] = result.take("items");
    return result;
}
// Compile to a private location, then publish one complete, new artifact.
void publish(const Str &dest, const Bytes &data, bool executable = false) {
    QTemporaryFile file(QFileInfo(dest).dir().filePath(".ecc-XXXXXX"));
    require(file.open() && file.write(data) == data.size() && file.flush(), "写入编译结果失败");
#ifndef Q_OS_WIN
    if (executable)
        require(file.setPermissions(file.permissions() | QFile::ExeOwner), "无法设置执行权限");
#else
    Q_UNUSED(executable)
#endif
    file.close();
    require(file.rename(dest), "无法写入新文件，目标可能已经存在 " + dest);
    file.setAutoRemove(false);
}
Json compileTool(const Project &p, const Str &tool, const Json &args, const MacroTarget &target,
                 const Str &root) {
    List notices;
    const auto notice = [&](const Str &message) {
        notices << message;
    };
    Json result{{"ok", true}};
    try {
        if (tool == "check") {
            if (target.originalFormat)
                result["summary"] = checkLegacy(p, libraryPath(p.entryPath)).summary();
            else
                compile(p, Output::CheckMethods, false, target, notice);
        } else {
            const auto path = args["output"].toString();
            const auto output = relativePath(root, path, true);
            const auto suffix = QFileInfo(output).suffix().toLower();
            const auto kind = args["kind"].toString();
            if (kind == "module") {
                require(suffix == "ec" && target.name() == MacroTarget::legacy().name(),
                        "原版模块要求 .ec 文件和 win32 目标");
                publish(output, encodeLegacy(p, libraryPath(p.entryPath), LegacyFormat::Module));
            } else if (kind == "object") {
                require(!target.originalFormat && (suffix == "obj" || suffix == "o"),
                        "原生目标文件扩展名必须为 .o 或 .obj");
                publish(output, compile(p, Output::Object, false, target, notice));
            } else {
                require(!target.originalFormat &&
                            (target.system == "Windows" ? suffix == "exe" : suffix.isEmpty()),
                        "Windows 程序请用 .exe，其他平台的程序名不带扩展名");
                BuildDirectory directory;
                require(directory.isValid(), "无法创建临时编译目录");
                const auto executable = directory.filePath(target.system == "Windows" ? "app.exe" : "app");
                build(p, executable, false, target, notice);
                publish(output, readFile(executable), true);
            }
            result["output"] = path;
            result["bytes"] = QFileInfo(output).size();
        }
    } catch (const Error &error) {
        result = diagnostics(error.message, args);
    }
    result["notices"] = notices;
    return result;
}
} // namespace

Json Tools::call(const Str &name, const Json &args) {
    bool enabled = false;
    for (const auto &tool : std::as_const(definitions)) {
        auto spec = tool.toObject();
        if (spec["name"] == name) {
            validate(spec["inputSchema"].toObject(), args);
            enabled = true;
            break;
        }
    }
    require(enabled, "未启用或不存在的工具 " + name);
    const auto tool = name.mid(7);
    if (tool == "projects") {
        Page page(args);
        Json result;
        if (!config.ide.isEmpty()) {
            try {
                auto state = live({{"action", "state"}});
                if (page.take())
                    page.items << Json{
                        {"project", "@ide"}, {"name", state["name"]}, {"entry", state["entry"]}};
            } catch (const Error &e) {
                result["ideError"] = e.message;
            }
        }
        if (!config.root.isEmpty()) {
            QStringList paths;
            const QDir root(config.root);
            auto format = args["format"].toString("eproj");
            QStringList filters = format == "all" ? QStringList{"*.eproj", "*.e", "*.ec", "*.ecc"}
                                                  : QStringList{"*." + format};
            QStringList directories{config.root};
            while (!directories.isEmpty()) {
                QDirIterator files(directories.takeLast(), filters,
                                   QDir::Files | QDir::AllDirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
                while (files.hasNext()) {
                    auto path = files.next();
                    if (!files.fileInfo().isDir())
                        paths << root.relativeFilePath(path);
                    else if (args["includeBuilds"].toBool() ||
                             !QFileInfo::exists(path + "/CMakeCache.txt") ||
                             !QFileInfo(path + "/CMakeFiles").isDir())
                        directories << path;
                }
            }
            paths.sort();
            for (auto &path : paths)
                if (page.take())
                    page.items << Json{{"project", path}};
        }
        return page.finish(result);
    }
    const auto project = args["project"].toString();
    const bool editor = project == "@ide";
    if (tool == "navigate" || tool == "save" || tool == "output" ||
        (editor && (tool == "edit" || tool == "project" || tool == "read"))) {
        require(editor, "这个操作要求 project 为 @ide");
        auto result = live({{"action", tool}, {"args", args}});
        if (!config.write && result.contains("writable"))
            result["writable"] = false;
        return result;
    }
    Project p;
    Json state;
    if (editor) {
        auto reply = live({{"action", "snapshot"}, {"known", cachedRevision}});
        state = reply.value("state").toObject();
        auto revision = state.value("revision").toString();
        require(!revision.isEmpty(), "IDE 没有提供工程版本");
        if (reply.contains("snapshot")) {
            cachedProject = unpack(reply.value("snapshot").toObject());
            cachedRevision = revision;
        }
        require(revision == cachedRevision, "工程已切换，请重试");
        p = cachedProject;
    } else {
        const auto path = relativePath(config.root, project);
        p = e::open(path);
    }
    auto entry = QFileInfo(p.entryPath).suffix().toLower();
    const bool canWrite = config.write && (entry == "eproj" || entry == "ecc");
    if (tool == "read") {
        const auto file = member(p, args, state, true);
        auto result = readSource(p, file, args, p.entryPath);
        const bool inIde =
            canWrite && p.editableSources().contains(file) && shared(QDir(p.root).filePath(file));
        if (inIde)
            result["sharedIn"] = "@ide";
        result["writable"] = canWrite && p.editableSources().contains(file) && !inIde;
        return result;
    }
    if (tool == "edit") {
        require(canWrite, ".e 和 .ec 只能读取，请先另存为 .eproj");
        const auto file = member(p, args, state);
        const auto data = p.files.value(file);
        const auto edit = replacement(p.entryPath, file, data, args);
        const auto value = sourceText(data).mid(edit.start, edit.length) == edit.replacement
                               ? data
                               : applyEdit(data, edit);
        auto path =
            relativePath(config.root, QDir(config.root).relativeFilePath(QDir(p.root).filePath(file)));
        require(!shared(path), "工程正在共享，请改用 @ide 编辑，避免覆盖未保存内容");
        require(readFile(path) == data, "源码已在磁盘上变化，请重新读取");
        if (data != value)
            saveFile(path, value);
        return {{"file", file},
                {"version", sourceVersion(p.entryPath, file, value)},
                {"saved", true},
                {"changed", data != value}};
    }
    if (tool == "search")
        return search(p, args);
    auto selected = args.value("target").toString(state.value("target").toString());
    if (tool == "build" && args["kind"] == "module" && !args.contains("target"))
        selected = "legacy";
    const auto target = selected.isEmpty() ? MacroTarget::projectDefault(p) : MacroTarget::parse(selected);
    Json result;
    if (tool == "project") {
        const bool inIde = canWrite && shared(p.entryPath);
        result = overview(p, canWrite && !inIde);
        if (inIde)
            result["sharedIn"] = "@ide";
    } else if (tool == "dependencies")
        result = dependencies(p, args, target);
    else if (tool == "symbols" || tool == "definition" || tool == "complete")
        result = lookup(p, tool, args, state, target, config.root);
    else if (tool == "check" || tool == "build")
        result = compileTool(p, tool, args, target, config.root);
    else
        fail("不支持的工具 " + name);
    result["project"] = project;
    result["target"] = target.name();
    if (editor)
        result["revision"] = state["revision"];
    return result;
}
} // namespace e::mcp
