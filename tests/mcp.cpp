#include "workbench.hpp"
#include "mcp_common.hpp"
#include "platform/display.hpp"
#include <QtTest/QTest>
#include <cstdio>

namespace e::ide {
namespace {
const Str entry = "循环求和.eproj", mainFile = "源码/程序集1.ecc", otherFile = "源码/运算.ecc";
const Json meta{{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
                {"io.modelcontextprotocol/clientCapabilities", Json{}}};

// Use the actual stdio executable. Pump GUI events while waiting so requests
// can also go through the workbench's local socket on the test thread.
class Client {
    QProcess process;
    int next = 1;

public:
    explicit Client(QStringList args, const Str &kit = QCoreApplication::applicationDirPath()) {
        auto bin = kit + "/ecc";
#ifdef Q_OS_WIN
        bin += ".exe";
#endif
        args.prepend("mcp");
        process.start(bin, args);
        require(process.waitForStarted(5000), "启动 ecc mcp");
    }
    ~Client() {
        if (process.state() == QProcess::NotRunning)
            return;
        process.closeWriteChannel();
        if (!process.waitForFinished(3000))
            process.kill();
    }
    void send(const Bytes &bytes) { require(process.write(bytes) == bytes.size(), "MCP 输入管道"); }
    Json receive() {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!process.canReadLine() && process.state() != QProcess::NotRunning &&
               elapsed.elapsed() < 45000)
            QTest::qWait(2);
        require(process.canReadLine(), "MCP 没有响应 " + Str::fromUtf8(process.readAllStandardError()));
        return json(process.readLine());
    }
    Json request(const Str &method, Json params = {}, int error = 0) {
        auto id = "消息" + Str::number(next++);
        send(mcp::compact({{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}) + '\n');
        auto msg = receive();
        auto reason = Str::fromUtf8(mcp::compact(msg).left(500));
        require(msg["jsonrpc"] == "2.0" && msg["id"] == id, "应答编号 " + reason);
        if (error) {
            require(msg["error"].toObject()["code"] == error, "错误编号 " + reason);
            return msg["error"].toObject();
        }
        require(msg["result"].isObject(), "RPC 调用失败 " + reason);
        return msg["result"].toObject();
    }
    void initialize() {
        auto init = request("initialize", {{"protocolVersion", "2025-11-25"},
                                           {"capabilities", Json{}},
                                           {"clientInfo", Json{{"name", "test"}, {"version", "1"}}}});
        require(init["protocolVersion"] == "2025-11-25" &&
                    init["capabilities"].toObject().contains("tools"),
                "协商协议版本");
        send("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n");
    }
    Json tool(Str name, Json args = {}, bool fail = false) {
        auto msg = request("tools/call", {{"name", "eyuyan_" + name}, {"arguments", args}});
        auto result = msg["structuredContent"].toObject();
        auto text = msg["content"].toArray().first().toObject()["text"].toString();
        require(!result.isEmpty() && msg["isError"] == fail && json(text.toUtf8()) == result,
                name + " 返回 " + text.left(440));
        return result;
    }
    Json live(Str name, Json args = {}, bool fail = false) {
        args["project"] = "@ide";
        return tool(name, args, fail);
    }
    void finish() {
        process.closeWriteChannel();
        require(process.waitForFinished(5000) && !process.exitCode() &&
                    process.exitStatus() == QProcess::NormalExit &&
                    process.readAllStandardOutput().isEmpty(),
                "MCP 应正常结束且不混入其他输出");
    }
};

void protocol(const Str &root) {
    Client client({"--root", root});
    client.send("bad\n");
    require(client.receive()["error"].toObject()["code"] == -32700, "错误输入可恢复");
    client.request("tools/list", {}, -32602);
    auto discover = client.request("server/discover", {{"_meta", meta}});
    require(discover["supportedVersions"].toArray().contains("2026-07-28"), "协商无状态协议");
    auto list = client.request("tools/list", {{"_meta", meta}});
    require(list["resultType"] == "complete" && list["ttlMs"] == 0 && list["cacheScope"] == "private",
            "无状态列表元数据");
    auto info = client.request("tools/call", {{"name", "eyuyan_projects"}, {"_meta", meta}});
    require(info["resultType"] == "complete" && info["structuredContent"].toObject()["total"] == 1,
            "无状态工具调用");
    auto badVersion = meta;
    badVersion["io.modelcontextprotocol/protocolVersion"] = "unknown";
    client.request("server/discover", {{"_meta", badVersion}}, -32022);
    client.initialize();
    require(client.request("tools/list")["tools"].toArray().size() == 9, "只读工具列表");
    for (const auto &name : {"edit", "save", "build", "output", "navigate"})
        client.request("tools/call", {{"name", Str("eyuyan_") + name}}, -32602);
    client.request("nonexistent", {}, -32601);
    client.tool("read", {{"project", "../越界.ecc"}}, true);
    client.tool("read", {{"project", entry}, {"file", "../../越界.ecc"}}, true);
    client.tool("read", {{"project", "@ide"}}, true);
    client.tool("read", {{"project", entry}, {"file", mainFile}, {"line", 0}}, true);
    client.tool("read", {{"project", entry}, {"file", mainFile}, {"unexpected", true}}, true);
    auto symbol = client
                      .tool("definition",
                            {{"project", entry}, {"file", mainFile}, {"line", 6}, {"column", 24}})["symbol"]
                      .toObject();
    require(symbol["name"] == "求和" && symbol["file"] == otherFile && symbol["line"] == 3, "跨文件跳转");
    auto completion = client.tool(
        "complete", {{"project", entry}, {"file", mainFile}, {"prefix", "qh"}, {"line", 6}, {"limit", 1}});
    require(completion["items"].toArray().first().toObject()["name"] == "求和", "作用域与拼音补全");
    auto symbols = client.tool("symbols", {{"project", entry}, {"query", "求和"}, {"kind", "子程序"}});
    require(symbols["total"] == 1, "声明查询");
    require(
        client.tool("dependencies", {{"project", entry}, {"target", "win32"}}).contains("nativeTargets"),
        "平台依赖");
    auto search = client.tool("search", {{"project", entry}, {"query", "合计"}, {"limit", 1}});
    require(search["nextOffset"] == 1 && search["total"].toInt() > 1, "搜索分页");
    client.finish();
}

void files(const Str &root) {
    const Str name = "混合换行.ecc", path = root + "/" + name;
    Bytes source = Bytes("\xef\xbb\xbf") + ".版本 2\r\n' 😀 第一行\r\n' 第一行\n";
    saveFile(path, source);
    Client c({"--root", root, "--write", "--build"});
    c.initialize();
    const auto read = c.tool("read", {{"project", name}, {"line", 2}, {"count", 1}});
    require(read["nextLine"] == 3 && read["text"] == "' 😀 第一行\n", "读取与换行");
    c.tool("read", {{"project", name}, {"line", 2}, {"column", 4}}, true);
    Json change{{"version", read["version"]},
                {"project", name},
                {"oldText", "第一行"},
                {"newText", "第二行\n' 新行"}};
    c.tool("edit", change, true);
    change["line"] = 2;
    change["column"] = 6;
    c.tool("edit", change);
    require(readFile(path) == Bytes("\xef\xbb\xbf") + ".版本 2\r\n' 😀 第二行\r\n' 新行\r\n' 第一行\n",
            "仅改指定位置，保留 BOM 和不同换行符");
    c.tool("edit", change, true);
    saveFile(path, Bytes(32767, 'a') + "😀尾");
    auto part = c.tool("read", {{"project", name}});
    require(part["nextColumn"] == 32768 && part["nextLine"] == 1, "长行不截断代理对");
    require(c.tool("read", {{"project", name}, {"column", part["nextColumn"]}})["text"] == "😀尾",
            "长行接续");
    require(c.tool("projects", {{"format", "ecc"}})["total"] == 3, "查找单独的源码文件");
#ifndef Q_OS_WIN
    require(QFile::link(path, root + "/link.ecc"), "创建测试链接");
    c.tool("read", {{"project", "link.ecc"}}, true);
#endif
    c.tool("build", {{"project", entry}, {"kind", "object"}, {"output", "../越界.o"}}, true);
    c.finish();
}

void module(const Str &root) {
    const Str project = "时长/时长.eproj";
    e::open("examples/源码模块/" + project).write(root + "/" + project);
    Client c({"--root", root, "--write", "--build"});
    c.initialize();
    c.tool("check", {{"project", project}, {"target", "win32"}});
    c.tool("build",
           {{"project", project}, {"target", "win32"}, {"kind", "object"}, {"output", "时长.obj"}});
    require(readFile(root + "/时长.obj").left(2).toHex() == "4c01", "完整易模块应生成 x86 COFF 目标文件");
    Bytes broken = ".版本 2\n.程序集 模块\n.子程序 _启动子程序, 整数型\n返回 (0)\n";
    for (int i = 0; i < 103; ++i)
        broken += ".子程序 未被调用" + Bytes::number(i) + "\n无此命令 ()\n";
    saveFile(root + "/未引用.ecc", broken);
    auto report = c.tool("check", {{"project", "未引用.ecc"}, {"target", "win32"}}, true);
    auto rows = report["diagnostics"].toArray();
    require(report["locatedErrors"] == 103 && report["diagnosticsTruncated"] == true &&
                report["nextOffset"] == 100 && rows.size() == 100 &&
                rows.first().toObject()["procedure"].toString().contains("未被调用"),
            "全量检查应包含未调用子程序，并明确标注诊断是否截断");
    auto tail = c.tool(
        "check", {{"project", "未引用.ecc"}, {"target", "win32"}, {"offset", report["nextOffset"]}}, true);
    require(tail["diagnostics"].toArray().size() == 3 && tail["locatedErrors"] == 103 &&
                !tail.contains("nextOffset"),
            "超过 100 条的诊断可以续查到最后一条");
    c.tool("check", {{"project", project}, {"target", "legacy"}});
    c.tool("build", {{"project", project}, {"kind", "module"}, {"output", "时长.ec"}});
    auto info = c.tool("project", {{"project", "时长.ec"}});
    require(info["writable"] == false && info["kind"] == "易模块", "原版模块只读");
    auto read = c.tool("read", {{"project", "时长.ec"}});
    require(read["text"].toString().contains("换算秒数"), "读取编译后的公开子程序");
    c.tool("edit",
           {{"project", "时长.ec"},
            {"version", read["version"]},
            {"oldText", "换算秒数"},
            {"newText", "求和"}},
           true);
    c.finish();
}
} // namespace

class McpTest {
    static void connectDialog(Workbench &w, const Str &name) {
        auto action = w.findChild<QAction *>("mcpConnection");
        require(action && action->isEnabled(), "工具菜单入口");
        bool valid = false;
        QTimer::singleShot(0, &w, [&] {
            auto dialog = w.findChild<QDialog *>("mcpSettings");
            if (!dialog)
                return;
            auto id = dialog->findChild<QLineEdit *>("mcpName");
            auto edit = dialog->findChild<QCheckBox *>("mcpWrite");
            auto config = dialog->findChild<QPlainTextEdit *>("mcpConfig");
            auto format = dialog->findChild<QComboBox *>();
            auto box = dialog->findChild<QDialogButtonBox *>();
            if (!id || !edit || !config || !format || !box) {
                dialog->reject();
                return;
            }
            id->clear();
            const bool invalid = !box->button(QDialogButtonBox::Ok)->isEnabled();
            id->setText(name);
            format->setCurrentIndex(format->findData("codex"));
            const auto toml = config->toPlainText();
            format->setCurrentIndex(format->findData("json"));
            auto servers =
                QJsonDocument::fromJson(config->toPlainText().toUtf8()).object()["mcpServers"].toObject();
            valid = invalid && !edit->isChecked() && toml.startsWith("[mcp_servers.eyuyan]") &&
                    toml.contains(name) && !toml.contains("--write") &&
                    servers["eyuyan"].toObject()["args"].toArray() == List{"mcp", "--ide", name};
            dialog->accept();
        });
        action->trigger();
        require(valid && w.mcpBridge, "IDE 只读共享与客户端配置");
    }
    static void live(const Str &root) {
        const auto name = "共享_" + QUuid::createUuid().toString(QUuid::Id128);
        const Str path = root + "/" + mainFile;
        const auto original = readFile(path);
        Workbench w;
        require(!w.findChild<QAction *>("mcpConnection")->isEnabled(), "空窗口不共享");
        require(w.open(root + "/" + entry, false), "打开易工程");
        w.show();
        Client c({"--root", root, "--ide", name, "--write", "--build"});
        c.initialize();
        require(c.request("tools/list")["tools"].toArray().size() == 14, "两端共用工具列表");
        require(c.tool("projects").contains("ideError"), "未连接 IDE 时仍可读磁盘工程");
        connectDialog(w, name);
        auto indicator = w.findChild<QToolButton *>("mcpIndicator");
        require(indicator && !indicator->isHidden() && indicator->text().contains("只读"),
                "状态栏显示只读");
        require(c.tool("projects")["items"].toArray().first().toObject()["project"] == "@ide",
                "发现共享窗口");
        auto state = c.live("navigate", {{"file", mainFile}, {"line", 5}, {"length", 2}});
        require(state["selection"].toObject()["text"] == "数列" &&
                    state["cursor"].toObject()["column"] == 3,
                "定位并获取选区");
        auto read = c.live("read");
        require(read["file"] == mainFile && read["writable"] == false, "IDE 未授权编辑");
        Json edit{{"version", read["version"]}, {"oldText", ", 11}"}, {"newText", ", 缺少变量}"}};
        c.live("edit", edit, true);
        w.shareMcp(name, true);
        require(indicator->text().contains("可编辑"), "状态栏更新修改权限");
        c.live("edit", edit, true); // The old sharing session is gone.
        edit["version"] = c.live("read")["version"];
        auto disk = edit;
        disk["project"] = mainFile;
        auto diskPage = c.tool("read", {{"project", mainFile}});
        require(diskPage["sharedIn"] == "@ide" && diskPage["writable"] == false,
                "磁盘入口提示改用共享编辑器");
        disk["version"] = diskPage["version"];
        c.tool("edit", disk, true);
        auto changed = c.live("edit", edit);
        require(changed["saved"] == false && changed["changed"] == true && w.modified &&
                    readFile(path) == original,
                "保留未保存缓冲区");
        c.live("edit", edit, true);
        auto bad = c.live("check", {{"target", "win32"}}, true);
        const auto where = bad["diagnostics"].toArray().first().toObject();
        require(where["file"] == mainFile && where["line"] == 5 &&
                    where["message"].toString().contains("缺少变量"),
                "未保存源码的检查诊断");
        w.editor()->undo();
        require(c.live("read")["text"] == read["text"], "一次撤销整个操作");
        w.editor()->redo();
        w.activate(otherFile);
        require(c.live("read")["file"] == otherFile &&
                    c.live("read", {{"file", mainFile}})["text"].toString().contains("缺少变量"),
                "切换编辑器后仍可访问未保存页");
        auto ok = c.live("edit", {{"file", mainFile},
                                  {"version", changed["version"]},
                                  {"oldText", "缺少变量"},
                                  {"newText", "13"}});
        require(c.live("check", {{"target", "win32"}})["ok"] == true, "修复诊断后重新检查");
        require(c.live("project")["editor"].toObject()["modified"] == true, "编辑器状态");
        require(c.live("output")["text"].isString(), "输出面板");
        Json build{{"kind", "object"}, {"target", "win32"}, {"output", "求和.obj"}};
        c.live("build", build);
        auto object = readFile(root + "/求和.obj");
        require(object.startsWith(Bytes::fromHex("4c01")), "LLVM x86 目标文件");
        c.live("build", build, true);
        require(readFile(root + "/求和.obj") == object, "不覆盖已生成文件");
#ifdef Q_OS_WIN
        const Str program = "求和.exe";
#else
        const Str program = "求和";
#endif
        c.live("build", {{"kind", "program"}, {"target", "host"}, {"output", program}});
        QProcess sample;
        sample.start(root + "/" + program, QStringList{});
        require(sample.waitForFinished(20000) && sample.exitCode() == 0 &&
                    sample.readAllStandardOutput().contains("30"),
                "本机程序应包含未保存的数列");
        require(readFile(path) == original, "构建不会保存编辑");
        c.live("save", {{"revision", changed["revision"]}}, true);
        saveFile(path, original + "' external edit\n");
        c.live("save", {{"revision", ok["revision"]}}, true);
        require(readFile(path).endsWith("external edit\n"), "拒绝覆盖外部编辑");
        saveFile(path, original);
        c.live("save", {{"revision", ok["revision"]}});
        require(!w.modified && readFile(path).contains(", 13}"), "确认版本后保存");
        w.closeProject();
        require(!w.mcpBridge && !w.projectOpen && indicator->isHidden(), "关闭工程时停止共享");
        c.live("project", {}, true);
        require(c.tool("project", {{"project", entry}})["name"] == "循环求和",
                "关闭窗口后仍可访问磁盘工程");
        c.finish();
    }

public:
    static void moduleX86(const Str &path) {
        QFileInfo file(path);
        require(file.isFile() && file.suffix() == "eproj", "需要完整的易模块 .eproj 源码工程");
        QTemporaryDir temp(file.absolutePath() + "/.ecc-XXXXXX");
        require(temp.isValid(), "创建临时目标文件目录失败");
        Client client({"--root", file.absolutePath(), "--build"});
        client.initialize();
        Json args{{"project", file.fileName()}};
        auto info = client.tool("project", args);
        require(info["kind"] == "易模块", "需要易模块工程");
        args["target"] = "win32";
        auto call = [&](const Str &name) {
            auto response = client.request("tools/call", {{"name", "eyuyan_" + name}, {"arguments", args}});
            return response["structuredContent"].toObject();
        };
        auto check = call("check");
        args["output"] = QFileInfo(temp.path()).fileName() + "/module.obj";
        args["kind"] = "object";
        auto build = call("build");
        client.finish();
        QTextStream(stdout) << file.fileName() << Str(" Windows-x86  源码 ")
                            << info["sources"].toArray().size() << Str("  检查错误 ")
                            << check["locatedErrors"].toInt() << Str("  目标文件字节数 ")
                            << build["bytes"].toInt() << Qt::endl;
        require(check["ok"] == true && build["ok"] == true,
                check["error"].toString() + "\n" + build["error"].toString());
        require(readFile(temp.filePath("module.obj")).left(2).toHex() == "4c01",
                "完整易模块未生成 Windows x86 目标文件");
    }
    // Exercise the installed binaries together, with no IDE in this process
    // and no assumption that its working directory contains the compiler.
    static void installed(const Str &program, const Str &sample) {
        QTemporaryDir root(QDir::tempPath() + "/工具链 MCP XXXXXX");
        require(root.isValid(), "安装测试目录");
        const auto path = root.filePath(entry);
        e::open(sample).write(path);
        const auto name = QUuid::createUuid().toString(QUuid::Id128);
        QProcess window;
        const auto kit = QFileInfo(program).absolutePath();
        require(readFile(kit + "/MCP.md").contains("eyuyan_projects"), "缺少配套的 MCP 指南");
        window.start(program, {"--mcp", name, "--mcp-write", path});
        require(window.waitForStarted(5000), "启动已安装的 IDE");
        Client c({"--ide", name, "--root", root.path(), "--write", "--build"}, kit);
        c.initialize();
        QElapsedTimer timer;
        timer.start();
        while (c.tool("projects").contains("ideError")) {
            require(timer.elapsed() < 20000 && window.state() == QProcess::Running,
                    "未连接到安装目录的 IDE " + Str::fromUtf8(window.readAllStandardError()));
            QTest::qWait(50);
        }
        auto read = c.live("read", {{"file", mainFile}});
        auto changed = c.live(
            "edit",
            {{"file", mainFile}, {"version", read["version"]}, {"oldText", ", 11}"}, {"newText", ", 13}"}});
        c.live("check", {{"target", "win32"}});
        c.live("build", {{"kind", "object"}, {"target", "win32"}, {"output", "安装测试.obj"}});
        c.live("save", {{"revision", changed["revision"]}});
        require(readFile(root.filePath(mainFile)).contains(", 13}"), "从安装目录保存编辑");
        c.finish();
        window.terminate();
        if (!window.waitForFinished(3000)) {
            window.kill();
            window.waitForFinished(3000);
        }
        QLocalServer::removeServer(mcp::channel(name));
    }
    static void run() {
        QTemporaryDir staging(QDir::tempPath() + "/易语言 MCP XXXXXX");
        require(staging.isValid(), "创建测试工作目录");
        auto root = staging.path();
        e::open("examples/循环求和/" + entry).write(root + "/" + entry);
        protocol(root);
        files(root);
        module(root);
        live(root);
    }
};
} // namespace e::ide

int main(int argc, char **argv) {
    e::configureDisplay();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    e::ide::Application app(argc, argv);
    e::ide::classicStyle(app);
    try {
        const auto args = app.arguments();
        if (args.size() == 3 && args[1] == "--module-x86") {
            e::ide::McpTest::moduleX86(args[2]);
            return 0;
        }
        if (args.size() == 4 && args[1] == "--installed-kit")
            e::ide::McpTest::installed(args[2], args[3]);
        else
            e::ide::McpTest::run();
        std::puts("MCP 工程与 IDE 连接、版本校验、编辑和构建通过");
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
