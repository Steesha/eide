#include "mcp_server.hpp"
#include <QFileInfo>
#include <QTextStream>
#include <cerrno>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace e::mcp {
namespace {
const Str modern = "2026-07-28";
const QStringList legacy{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
const Json identity{{"name", "eyuyan"}, {"version", "1.0.0"}, {"title", "易语言"}};
const Json capabilities{{"tools", Json{}}};
const Str versionKey = "io.modelcontextprotocol/protocolVersion";
const Str capabilitiesKey = "io.modelcontextprotocol/clientCapabilities";

struct Call {
    QJsonValue id;
    Str protocol, name;
    Json args;
    bool cancelled = false;
};
class Server {
    Tools tools;
    Str negotiated;
    std::mutex output, lock;
    std::condition_variable available;
    std::deque<Call> work;
    bool stopping = false;
    std::thread worker;

    void send(Json message) {
        message["jsonrpc"] = "2.0";
        auto bytes = compact(message) + '\n';
        std::lock_guard<std::mutex> guard(output);
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        std::fflush(stdout);
    }
    void failRequest(const QJsonValue &id, int code, const Str &message, const Json &data = {}) {
        Json error{{"code", code}, {"message", message}};
        if (!data.isEmpty())
            error["data"] = data;
        send({{"id", id}, {"error", error}});
    }
    void reply(const QJsonValue &id, const Str &protocol, Json value) {
        if (protocol == modern)
            value["resultType"] = "complete";
        send({{"id", id}, {"result", value}});
    }
    void process() {
        // Serialize project and compiler access. The reader remains available
        // for ping and cancellation, including during a long link.
        std::unique_lock<std::mutex> guard(lock);
        for (;;) {
            available.wait(guard, [&] { return stopping || !work.empty(); });
            if (work.empty())
                return;
            if (work.front().cancelled) {
                work.pop_front();
                continue;
            }
            const auto task = work.front();
            guard.unlock();
            Json result;
            try {
                result = tools.call(task.name, task.args);
            } catch (const std::exception &error) {
                result = {{"ok", false}, {"error", Str::fromUtf8(error.what())}};
            }
            const bool failed = !result.value("ok").toBool(true);
            Json response{
                {"content", List{Json{{"type", "text"}, {"text", Str::fromUtf8(compact(result))}}}},
                {"isError", failed}};
            if (task.protocol >= "2025-06-18")
                response["structuredContent"] = result;
            guard.lock();
            const bool cancelled = work.front().cancelled;
            work.pop_front();
            guard.unlock();
            if (!cancelled)
                reply(task.id, task.protocol, response);
            guard.lock();
        }
    }
    void enqueue(const QJsonValue &id, const Str &protocol, const Json &params) {
        const auto name = params["name"].toString();
        const auto arguments = params.value("arguments");
        if (name.isEmpty() || (!arguments.isUndefined() && !arguments.isObject()))
            return failRequest(id, -32602, "工具调用需要 name 和对象类型的 arguments");
        bool known = false;
        for (const auto &tool : std::as_const(tools.definitions))
            if (tool.toObject()["name"] == name) {
                known = true;
                break;
            }
        if (!known)
            return failRequest(id, -32602, "未启用或不存在的工具 " + name);
        std::lock_guard<std::mutex> guard(lock);
        if (work.size() >= 32)
            return failRequest(id, -32000, "请求过多，请稍后重试");
        for (const auto &task : work)
            if (task.id == id)
                return failRequest(id, -32600, "重复的请求编号");
        work.push_back({id, protocol, name, arguments.toObject()});
        available.notify_one();
    }

public:
    explicit Server(Config config) : tools(std::move(config)), worker([this] { process(); }) {}
    ~Server() {
        {
            std::lock_guard<std::mutex> guard(lock);
            stopping = true;
        }
        available.notify_one();
        worker.join();
    }
    void receive(const Bytes &line) {
        const QJsonValue null(QJsonValue::Null);
        if (line.size() > requestLimit)
            return failRequest(null, -32600, "单条 MCP 请求不得超过 4 MiB");
        QJsonParseError error;
        auto doc = QJsonDocument::fromJson(line, &error);
        if (error.error != QJsonParseError::NoError || Str::fromUtf8(line).toUtf8() != line)
            return failRequest(null, -32700, "无法解析 UTF-8 JSON");
        const auto req = doc.object();
        const auto id = req.value("id");
        const auto method = req.value("method").toString();
        if (!doc.isObject() || method.isEmpty() || req.value("jsonrpc") != "2.0" ||
            !(id.isUndefined() || id.isString() ||
              (id.isDouble() && std::trunc(id.toDouble()) == id.toDouble())))
            return failRequest(null, -32600, "无效的 JSON-RPC 2.0 请求");
        const auto params = req.value("params").toObject();
        if (id.isUndefined()) {
            if (method == "notifications/cancelled" && params.contains("requestId")) {
                std::lock_guard<std::mutex> guard(lock);
                for (auto &task : work)
                    if (task.id == params["requestId"])
                        task.cancelled = true;
            }
            return;
        }
        if (req.contains("params") && !req.value("params").isObject())
            return failRequest(id, -32602, "params 必须是对象");
        if (method == "initialize") {
            const auto requested = params.value("protocolVersion").toString();
            if (requested.isEmpty())
                return failRequest(id, -32602, "缺少 protocolVersion");
            if (!negotiated.isEmpty())
                return failRequest(id, -32600, "连接已初始化");
            negotiated = legacy.contains(requested) ? requested : legacy.first();
            return reply(
                id, negotiated,
                {{"protocolVersion", negotiated},
                 {"capabilities", capabilities},
                 {"serverInfo", identity},
                 {"instructions",
                  "先用 eyuyan_projects 列出工程。project 使用相对路径或 @ide。行列从 1 开始，列按 UTF-16 计。"}});
        }
        const auto meta = params.value("_meta").toObject();
        Str protocol = negotiated;
        if (meta.contains(versionKey) || meta.contains(capabilitiesKey) || method == "server/discover") {
            protocol = meta.value(versionKey).toString();
            if (protocol.isEmpty() || !meta.value(capabilitiesKey).isObject())
                return failRequest(id, -32602, "缺少协议版本或客户端能力元数据");
            if (protocol != modern)
                return failRequest(id, -32022, "Unsupported protocol version",
                                   {{"supported", List::fromStringList(QStringList{modern} + legacy)},
                                    {"requested", protocol}});
        }
        if (method == "ping")
            return reply(id, protocol, {});
        if (protocol.isEmpty())
            return failRequest(id, -32602, "请先 initialize 或在每个请求中提供协议元数据");
        if (method == "server/discover")
            return reply(id, protocol,
                         {{"supportedVersions", List::fromStringList(QStringList{modern} + legacy)},
                          {"cacheScope", "private"},
                          {"ttlMs", 0},
                          {"capabilities", capabilities},
                          {"_meta", Json{{"io.modelcontextprotocol/serverInfo", identity}}}});
        if (method == "tools/list") {
            if (params.contains("cursor") && !params["cursor"].isNull())
                return failRequest(id, -32602, "无效的工具列表游标");
            Json result{{"tools", tools.definitions}};
            if (protocol == modern) {
                result["cacheScope"] = "private";
                result["ttlMs"] = 0;
            }
            return reply(id, protocol, result);
        }
        if (method == "tools/call")
            return enqueue(id, protocol, params);
        failRequest(id, -32601, "Method not found");
    }
};
} // namespace
int serve(const QStringList &args) {
    Config config;
    for (int i = 0; i < args.size(); ++i) {
        const auto arg = args.at(i);
        if (arg == "--help" || arg == "-h") {
            QTextStream out(stdout);
            out.setCodec("UTF-8");
            out << Str(
                "ecc mcp [--root 工作目录] [--ide 连接名] [--write] [--build]\n"
                "通过标准输入输出连接。默认只读当前目录。--ide 可单独或与 --root 一起使用。\n"
                "--write 允许编辑源码。IDE 写入另需在工具菜单授权。--build 允许在工作目录生成新产物。\n");
            return 0;
        }
        if (arg == "--write")
            config.write = true;
        else if (arg == "--build")
            config.build = true;
        else if (arg == "--root" || arg == "--ide") {
            require(++i < args.size() && !args.at(i).isEmpty() && !args.at(i).startsWith("--"),
                    arg + " 缺少参数");
            auto &value = arg == "--root" ? config.root : config.ide;
            require(value.isEmpty(), "重复指定 " + arg);
            value = args.at(i);
        } else
            fail("不支持的 MCP 选项 " + arg);
    }
    if (!config.ide.isEmpty())
        channel(config.ide);
    if (config.root.isEmpty() && config.ide.isEmpty())
        config.root = QDir::currentPath();
    if (!config.root.isEmpty()) {
        const QFileInfo dir(config.root);
        config.root = dir.canonicalFilePath();
        require(dir.isDir() && !config.root.isEmpty(), "MCP 工作目录不存在");
    }
    require(!config.build || !config.root.isEmpty(), "--build 需要指定产物所在的 --root 目录");
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    Server server(std::move(config));
    Bytes line;
    for (;;) {
        const int c = std::fgetc(stdin);
        if (c == EOF) {
            // On macOS the exit of the worker's linker can interrupt the
            // reader (SIGCHLD). The client still owns the same open pipe.
            if (std::ferror(stdin) && errno == EINTR) {
                std::clearerr(stdin);
                continue;
            }
            break;
        }
        if (c == '\n') {
            if (!line.isEmpty() && line != "\r")
                server.receive(line);
            line.clear();
        } else if (line.size() <= requestLimit)
            line += char(c);
    }
    if (!line.isEmpty())
        server.receive(line);
    return std::ferror(stdin) ? 1 : 0;
}
} // namespace e::mcp
