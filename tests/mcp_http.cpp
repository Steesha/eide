#include "workbench.hpp"
#include "mcp/client_config.hpp"
#include "mcp/sharing.hpp"
#include "platform/display.hpp"
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest/QTest>
#include <cstdio>

namespace e::ide {
namespace {
const Str entry = "循环求和.eproj";
const Str file = "源码/程序集1.ecc";
const Bytes current = "MCP-Protocol-Version: 2025-11-25\r\n";
using Endpoint = mcp::HttpEndpoint;

Json rpc(const Str &method, const Json &params = {}) {
    return {{"jsonrpc", "2.0"}, {"id", 11}, {"method", method}, {"params", params}};
}
Json call(const Str &name, const Json &args = {}) {
    return rpc("tools/call", {{"name", "eyuyan_" + name}, {"arguments", args}});
}
Bytes request(const Endpoint &endpoint, const Bytes &body, Bytes headers = current,
              const Bytes &method = "POST", bool chunked = false) {
    Bytes start =
        method + ' ' + endpoint.path().toLatin1() + " HTTP/1.1\r\nHost: " + endpoint.host().toLatin1() +
        "\r\nContent-Type: application/json; charset=utf-8\r\nAccept: application/json, text/event-stream\r\n" +
        headers;
    if (!chunked)
        return start + "Content-Length: " + Bytes::number(body.size()) + "\r\n\r\n" + body;
    auto chunk = [](const Bytes &bytes) {
        return Bytes::number(bytes.size(), 16) + "\r\n" + bytes + "\r\n";
    };
    return start + "Transfer-Encoding: chunked\r\n\r\n" + chunk(body.left(3)) + chunk(body.mid(3)) +
           "0\r\n\r\n";
}

class Exchange {
    QTcpSocket socket;

public:
    Exchange(const Endpoint &endpoint, const Bytes &message, bool fragmented = false) {
        socket.setProxy(QNetworkProxy::NoProxy);
        socket.connectToHost(QHostAddress::LocalHost, quint16(endpoint.port));
        require(socket.waitForConnected(3000), "未能连接 IDE 的本机端口");
        if (fragmented) {
            for (int at = 0; at < message.size(); at += 7) {
                socket.write(message.mid(at, 7));
                socket.flush();
                QTest::qWait(1);
            }
        } else
            socket.write(message);
        socket.flush();
    }
    Json receive(int expected = 200) {
        QElapsedTimer timer;
        timer.start();
        while (socket.state() != QAbstractSocket::UnconnectedState && timer.elapsed() < 12000)
            QTest::qWait(2);
        const auto message = socket.readAll();
        const auto split = message.indexOf("\r\n\r\n");
        require(split >= 0 && message.startsWith("HTTP/1.1 " + Bytes::number(expected) + " "),
                "HTTP 状态应为 " + Str::number(expected) + "，实际 " + Str::fromLatin1(message.left(48)));
        const auto body = message.mid(split + 4);
        require(message.contains("Content-Length: " + Bytes::number(body.size()) + "\r\n"), "应答长度");
        if (expected == 405)
            require(message.contains("Allow: POST"), "只支持 POST");
        if (expected == 202)
            require(body.isEmpty(), "通知没有应答体");
        return body.isEmpty() ? Json{} : json(body);
    }
};
Json send(const Endpoint &endpoint, const Json &message, int code = 200, const Bytes &headers = current) {
    return Exchange(endpoint, request(endpoint, mcp::compact(message), headers)).receive(code);
}
Json content(const Json &reply) {
    const auto result = reply["result"].toObject();
    require(reply["id"] == 11 && result["structuredContent"].isObject(), "应答编号和工具内容");
    return result["structuredContent"].toObject();
}
void stopped(const Endpoint &endpoint) {
    // A local proxy can accept a connect() even without a listener. Rebinding
    // verifies that the next IDE window can use the exact same port.
    QTcpServer probe;
    probe.setProxy(QNetworkProxy::NoProxy);
    require(probe.listen(QHostAddress::LocalHost, quint16(endpoint.port)), "停止共享应释放端口");
}

void testCommandLine() {
    auto run = [](QStringList args, bool valid = true) {
        QProcess process;
        process.start(mcp::executable(), QStringList{"mcp", "config"} + args);
        require(process.waitForFinished(7000), "生成客户端配置时不应等待协议输入");
        const auto text = mcp::sourceText(process.readAllStandardOutput()).trimmed();
        require(valid ? process.exitCode() == 0 && !text.isEmpty()
                      : process.exitCode() != 0 && text.isEmpty(),
                "配置生成退出状态 " + args.join(' '));
        return text;
    };
    mcp::ClientConfig config;
    config.command = mcp::executable();
    config.name = "default";
    for (const auto &item : mcp::presets())
        require(run({item.id}) == config.render(item.client).trimmed(),
                "命令行和 IDE 使用相同配置 " + item.id);
    QTemporaryDir root(QDir::tempPath() + "/工程 A-XXXXXX");
    require(root.isValid(), "创建带空格的工程目录");
    const auto server = json(run({"json", "--root", root.path(), "--build"}).toUtf8())["mcpServers"]
                            .toObject()["eyuyan"]
                            .toObject();
    require(server["args"].toArray() ==
                List{"mcp", "--root", QDir::toNativeSeparators(QFileInfo(root.path()).canonicalFilePath()),
                     "--build"},
            "目录模式不应隐式授权 IDE 或写入");
    run({"not-a-client"}, false);
    run({"json", "--build"}, false);
    run({"json", "--ide", "缺 空格"}, false);
    run({"json", "--root", root.filePath("missing")}, false);
}
void testConfig() {
    mcp::ClientConfig config;
    config.command = "/本机/O'Brien 目录/ecc";
    config.name = "窗口_1";
    config.root = "D:\\项目 1";
    config.write = config.build = true;
    require(config.arguments() ==
                QStringList{"mcp", "--ide", config.name, "--write", "--root", config.root, "--build"},
            "stdio 命令参数");
    using Client = mcp::Client;
    auto server = [&](Client client) {
        const auto value = json(config.render(client).toUtf8());
        return value[client == Client::VSCode ? "servers" : "mcpServers"].toObject()["eyuyan"].toObject();
    };
    for (auto client : {Client::VSCode, Client::Generic, Client::Gemini, Client::Cursor}) {
        auto value = server(client);
        require(value["command"] == config.command &&
                    value["args"].toArray() == List::fromStringList(config.arguments()),
                "含空格和引号的配置");
    }
    require(server(Client::VSCode)["type"] == "stdio" &&
                config.render(Client::Codex).contains("D:\\\\项目 1"),
            "VS Code 和 TOML 路径");
#ifdef Q_OS_WIN
    const Str quoted = "O''Brien";
#else
    const Str quoted = "O'\\''Brien";
#endif
    require(config.render(Client::ClaudeCode).contains(quoted) &&
                config.render(Client::CodexCLI).contains(quoted),
            "终端注册命令引用路径");
    config.url = "http://127.0.0.1:37821/example";
    for (const auto &item : mcp::presets()) {
        auto output = config.render(item.client);
        require(output.contains(config.url) && !output.contains("--write") && !output.contains("command") &&
                    !output.contains(config.root),
                "HTTP 配置只包含地址");
    }
    require(server(Client::VSCode)["type"] == "http" && server(Client::Gemini)["httpUrl"] == config.url &&
                server(Client::Cursor)["url"] == config.url &&
                config.render(Client::CodexCLI).contains("--url") &&
                config.render(Client::ClaudeCode).contains("--transport http"),
            "客户端 HTTP 字段");
}

void testProtocol(const Endpoint &endpoint) {
    const auto init = rpc("initialize", {{"protocolVersion", "2025-11-25"}, {"capabilities", Json{}}});
    for (int i = 0; i < 2; ++i)
        require(send(endpoint, init, 200, {})["result"].toObject()["protocolVersion"] == "2025-11-25",
                "允许多个独立客户端协商协议");
    send(endpoint, {{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}, 202);
    const auto list = rpc("tools/list");
    const auto post = request(endpoint, mcp::compact(list));
    auto tools = Exchange(endpoint, request(endpoint, mcp::compact(list), current, "POST", true), true)
                     .receive()["result"]
                     .toObject()["tools"]
                     .toArray();
    QSet<Str> names;
    for (auto tool : tools)
        names.insert(tool.toObject()["name"].toString());
    require(names.contains("eyuyan_read") && names.contains("eyuyan_check") &&
                !names.contains("eyuyan_build") && !names.contains("eyuyan_edit") &&
                !names.contains("eyuyan_save") && !names.contains("eyuyan_navigate"),
            "本机地址只注册只读工具");
    require(send(endpoint, call("edit"))["error"].toObject()["code"] == -32602, "禁用编辑工具");
    require(send(endpoint, call("project", {{"project", entry}}))["result"].toObject()["isError"] == true,
            "只允许读取共享窗口");
    Exchange(endpoint, request(endpoint, {}, {}, "GET")).receive(405);
    Exchange(endpoint, request(endpoint, {}, {}, "DELETE")).receive(405);
    Exchange(endpoint, Bytes(post).replace(endpoint.token.toLatin1(), Bytes(32, 'x'))).receive(404);
    Exchange(endpoint, Bytes(post).replace(endpoint.host().toLatin1(), "untrusted.invalid")).receive(403);
    send(endpoint, list, 403, "Origin: https://untrusted.invalid\r\n");
    send(endpoint, list, 403, "Origin: null\r\n");
    send(endpoint, list, 400, "Content-Length: 5\r\n");
    send(endpoint, list, 400, "Transfer-Encoding: chunked\r\n");
    Exchange(endpoint, Bytes(post).replace("application/json; charset=utf-8", "text/plain")).receive(415);
    Exchange(endpoint, request(endpoint, "{")).receive(400);
    Exchange(endpoint, request(endpoint, "", {}).replace("Content-Length: 0", "Content-Length: 4194305"))
        .receive(413);
    require(send(endpoint, list, 400, "MCP-Protocol-Version: unknown\r\n")["error"].toObject()["code"] ==
                -32022,
            "拒绝不支持的协议版本");

    const Json meta{{"io.modelcontextprotocol/protocolVersion", "2026-07-28"},
                    {"io.modelcontextprotocol/clientCapabilities", Json{}}};
    const auto discover = rpc("server/discover", {{"_meta", meta}});
    const Bytes protocol = "MCP-Protocol-Version: 2026-07-28\r\n";
    require(send(endpoint, discover, 400, protocol)["error"].toObject()["code"] == -32020, "请求头缺失");
    require(send(endpoint, discover, 200, protocol + "Mcp-Method: server/discover\r\n")["result"]
                    .toObject()["resultType"] == "complete",
            "按请求发现服务");
    auto modern = rpc("tools/call", {{"name", "eyuyan_projects"}, {"_meta", meta}});
    auto headers = protocol + "Mcp-Method: tools/call\r\n";
    send(endpoint, modern, 400, headers + "Mcp-Name: eyuyan_read\r\n");
    require(content(send(endpoint, modern, 200, headers + "Mcp-Name: eyuyan_projects\r\n"))["items"]
                    .toArray()
                    .size() == 1,
            "请求头匹配");
    send(endpoint, rpc("example/unknown", {{"_meta", meta}}), 404,
         protocol + "Mcp-Method: example/unknown\r\n");
}
} // namespace

namespace {
void interact(Workbench &window, const Str &action, const std::function<void(QDialog &)> &run) {
    auto command = window.findChild<QAction *>(action);
    require(command && command->isEnabled(), "菜单未启用 " + action);
    bool visited = false;
    Str error;
    QTimer::singleShot(0, &window, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        visited = true;
        try {
            run(*dialog);
        } catch (const std::exception &e) {
            error = Str::fromUtf8(e.what());
        }
        if (dialog->isVisible())
            dialog->reject();
    });
    command->trigger();
    require(visited && error.isEmpty(), error.isEmpty() ? "找不到 " + action : error);
}

Endpoint enableHttp(Workbench &window, int port) {
    Endpoint endpoint;
    interact(window, "mcpConnection", [&](QDialog &dialog) {
        auto http = dialog.findChild<QRadioButton *>("mcpHttp");
        auto edit = dialog.findChild<QCheckBox *>("mcpWrite");
        auto disk = dialog.findChild<QCheckBox *>("mcpDisk");
        auto build = dialog.findChild<QCheckBox *>("mcpBuild");
        auto remember = dialog.findChild<QCheckBox *>("mcpRemember");
        require(http && !http->isChecked() && edit && disk && build && remember && !remember->isChecked(),
                "新工程默认使用 stdio 且不自动共享");
        edit->setChecked(true);
        disk->setChecked(true);
        build->setChecked(true);
        require(!remember->isEnabled(), "写入不能自动授权");
        http->click();
        require(!disk->isEnabled() && !edit->isEnabled() && !build->isEnabled() && remember->isEnabled(),
                "HTTP 禁止写入、磁盘和构建");
        remember->setChecked(true);
        dialog.findChild<QSpinBox *>("mcpPort")->setValue(port);
        require(dialog.findChild<QComboBox *>("mcpPreset")->currentData() == "json", "默认生成通用 JSON");
        const auto config = dialog.findChild<QPlainTextEdit *>("mcpConfig")->toPlainText();
        const auto server = json(config.toUtf8())["mcpServers"].toObject()["eyuyan"].toObject();
        const auto url = server["url"].toString();
        endpoint = Endpoint{port, url.section('/', -1)};
        require(endpoint.valid() && endpoint.url() == url && server.size() == 1 &&
                    dialog.findChild<QLineEdit *>("mcpUrl")->text() == url,
                "预览中的地址");
        if (QGuiApplication::platformName() == "offscreen") {
            dialog.findChild<QPushButton *>("mcpCopyAddress")->click();
            require(QGuiApplication::clipboard()->text() == url, "开启并复制完整地址");
        } else {
            dialog.accept();
        }
        require(dialog.result() == QDialog::Accepted, dialog.findChild<QLabel *>("mcpNotice")->text());
    });
    return endpoint;
}

void testSnapshots(Workbench &window, const Endpoint &endpoint, const Str &root) {
    window.activate(file);
    window.codeView(true);
    const auto original = readFile(root + "/" + file);
    QPlainTextEdit *source = nullptr;
    for (auto editor : window.findChildren<QPlainTextEdit *>())
        if (editor->toPlainText().contains("5, 7, 11}")) {
            source = editor;
            break;
        }
    require(source, "切换到源码编辑器");
    auto cursor = source->document()->find("11}");
    require(!cursor.isNull(), "定位待编辑文本");
    cursor.insertText("缺少变量}");
    const Json args{{"project", "@ide"}};
    Exchange read(endpoint, request(endpoint, mcp::compact(call("read", args))));
    Exchange check(
        endpoint,
        request(endpoint, mcp::compact(call("check", {{"project", "@ide"}, {"target", "win32"}}))));
    const auto result = content(check.receive());
    const auto page = content(read.receive());
    require(
        result["ok"] == false &&
            result["diagnostics"].toArray().first().toObject()["message"].toString().contains("缺少变量"),
        "相同请求编号的独立客户端可检查未保存源码");
    require(page["text"].toString().contains("缺少变量") && page["writable"] == false &&
                readFile(root + "/" + file) == original,
            "共享当前缓冲区且不写入磁盘");
    source->undo();
    require(content(send(endpoint, call("check", args)))["ok"] == true, "撤销后重新检查最新快照");
}

void testWindow(const Str &sampleFile) {
    QTemporaryDir dir;
    require(dir.isValid(), "临时工程");
    const auto project = dir.filePath(entry);
    const auto other = dir.filePath("另一个工程/" + entry);
    auto sample = e::open(sampleFile);
    sample.write(project);
    sample.write(other);
    struct Forget {
        Str path;
        ~Forget() { Sharing{}.save(path); }
    } forget{project};
    Workbench w;
    w.show();
    interact(w, "mcpHelp", [](QDialog &dialog) {
        const auto browser = dialog.findChild<QTextBrowser *>();
        require(browser && browser->toPlainText().contains("eyuyan_projects") &&
                    browser->toPlainText().contains("Claude Code"),
                "未打开工程时可读离线说明");
    });
    require(w.open(project, false), "打开测试工程");
    QTcpServer reserved;
    reserved.setProxy(QNetworkProxy::NoProxy);
    require(reserved.listen(QHostAddress::LocalHost), "临时分配一个端口");
    const int port = reserved.serverPort();
    interact(w, "mcpConnection", [&](QDialog &dialog) {
        dialog.findChild<QRadioButton *>("mcpHttp")->click();
        dialog.findChild<QSpinBox *>("mcpPort")->setValue(port);
        dialog.accept();
        const auto notice = dialog.findChild<QLabel *>("mcpNotice")->text();
        require(dialog.isVisible() && notice.contains("端口") && notice.contains(Str::number(port)) &&
                    dialog.findChild<QSpinBox *>("mcpPort")->value() == port,
                "端口冲突时说明原因且不擅自换端口，实际提示为 " + notice);
    });
    require(!Sharing::load(project), "未成功监听不保存设置");
    reserved.close();
    const auto endpoint = enableHttp(w, port);
    auto indicator = w.findChild<QToolButton *>("mcpIndicator");
    require(indicator && indicator->isVisible() && indicator->text().contains("HTTP"), "共享状态可见");
    testProtocol(endpoint);
    require(w.open(other, false), "切换到未授权工程");
    require(indicator->isHidden() && !Sharing::load(other), "授权限定到单一工程");
    stopped(endpoint);
    require(w.open(project, false, false), "预览不应自动开启共享");
    stopped(endpoint);
    w.findChild<QAction *>("closeProject")->trigger();
    require(w.open(project, false) && indicator->isVisible(), "重开同一工程自动只读共享");
    auto projectInfo = content(send(endpoint, call("project", {{"project", "@ide"}})));
    require(projectInfo["writable"] == false && projectInfo["project"] == "@ide", "恢复原地址和只读权限");
    testSnapshots(w, endpoint, dir.path());
    interact(w, "mcpConnection", [](QDialog &dialog) {
        auto stop = dialog.findChild<QPushButton *>("mcpStop");
        require(stop, "找不到停止共享按钮");
        stop->click();
    });
    stopped(endpoint);
    require(!Sharing::load(project), "停止共享同时清除自动授权");
    const auto next = enableHttp(w, port);
    require(next.token != endpoint.token, "重新开启时更新地址");
    send(endpoint, rpc("ping"), 404);
    require(send(next, rpc("ping"))["result"].isObject(), "新地址可用");
    interact(w, "mcpConnection",
             [](QDialog &dialog) { dialog.findChild<QPushButton *>("mcpStop")->click(); });
    stopped(next);
}
} // namespace
} // namespace e::ide

int main(int argc, char **argv) {
    e::configureDisplay();
    e::ide::Application app(argc, argv);
    e::ide::classicStyle(app);
    try {
        e::ide::testCommandLine();
        e::ide::testConfig();
        e::ide::testWindow(app.arguments().value(1, "examples/循环求和/循环求和.eproj"));
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
