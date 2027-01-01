#include "mcp/calls.hpp"
#include <cmath>

namespace e::mcp {
namespace {
const Str modern = "2026-07-28";
const QStringList legacy{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
const Json identity{{"name", "eyuyan"}, {"version", "1.0.0"}, {"title", "易语言"}};
const Json capabilities{{"tools", Json{}}};
const Str versionKey = "io.modelcontextprotocol/protocolVersion";
const Str capabilitiesKey = "io.modelcontextprotocol/clientCapabilities";

List versions() {
    return List::fromStringList(QStringList{modern} + legacy);
}

bool validId(const QJsonValue &id) {
    return id.isUndefined() || id.isString() ||
           (id.isDouble() && std::trunc(id.toDouble()) == id.toDouble());
}
} // namespace

void Reply::error(int code, const Str &message, const Json &data) const {
    Json problem{{"code", code}, {"message", message}};
    if (!data.isEmpty())
        problem["data"] = data;
    send({{"jsonrpc", "2.0"}, {"id", id}, {"error", problem}});
}

void Reply::success(Json result) const {
    if (protocol == modern)
        result["resultType"] = "complete";
    send({{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
}

Protocol::Protocol(Config config) : queue(std::make_unique<CallQueue>(std::move(config))) {
}
Protocol::~Protocol() = default;

void Protocol::receive(const Bytes &line, Send send, const HttpMetadata *headers) {
    Reply reply{std::move(send), QJsonValue::Null, {}};
    if (line.size() > requestLimit)
        return reply.error(-32600, "单条 MCP 请求不得超过 4 MiB");
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(line, &error);
    if (error.error != QJsonParseError::NoError || Str::fromUtf8(line).toUtf8() != line)
        return reply.error(-32700, "无法解析 UTF-8 JSON");
    const auto req = doc.object();
    const auto id = req.value("id");
    if (!doc.isObject() || req.value("method").toString().isEmpty() || req.value("jsonrpc") != "2.0" ||
        !validId(id))
        return reply.error(-32600, "无效的 JSON-RPC 2.0 请求");
    if (!id.isUndefined())
        reply.id = id;
    dispatch(std::move(reply), req, headers);
}

void Protocol::dispatch(Reply reply, const Json &request, const HttpMetadata *headers) {
    const auto method = request.value("method").toString();
    const auto params = request.value("params").toObject();
    const auto meta = params.value("_meta").toObject();
    const auto declared = meta.value(versionKey).toString();
    const bool hasMeta = meta.contains(versionKey) || meta.contains(capabilitiesKey);
    if (headers) {
        const auto &version = headers->version;
        if (version == modern || hasMeta || method == "server/discover") {
            if (version.isEmpty() || version != declared || headers->method != method ||
                (method == "tools/call" &&
                 (headers->name.isEmpty() || headers->name != params["name"].toString())))
                return reply.error(-32020, "MCP 请求头和请求体不一致");
        }
        if (!legacy.contains(version) && version != modern)
            return reply.error(-32022, "Unsupported protocol version",
                               {{"supported", versions()}, {"requested", version}});
        reply.protocol = version;
    } else {
        reply.protocol = negotiated;
    }
    if (reply.id.isNull()) {
        if (!headers && method == "notifications/cancelled" && params.contains("requestId"))
            queue->cancel(params["requestId"]);
        // A notification has no JSON-RPC response. HTTP still acknowledges the POST.
        if (headers)
            reply.send({});
        return;
    }
    if (request.contains("params") && !request.value("params").isObject())
        return reply.error(-32602, "params 必须是对象");
    if (method == "initialize" && !hasMeta) {
        const auto requested = params.value("protocolVersion").toString();
        if (requested.isEmpty())
            return reply.error(-32602, "缺少 protocolVersion");
        if (!headers && !negotiated.isEmpty())
            return reply.error(-32600, "连接已初始化");
        reply.protocol = legacy.contains(requested) ? requested : legacy.first();
        if (!headers)
            negotiated = reply.protocol;
        return reply.success(
            {{"protocolVersion", reply.protocol},
             {"capabilities", capabilities},
             {"serverInfo", identity},
             {"instructions",
              "先用 eyuyan_projects 列出工程。project 使用相对路径或 @ide。行列从 1 开始，列按 UTF-16 计。"}});
    }
    if (hasMeta || method == "server/discover") {
        if (declared.isEmpty() || !meta.value(capabilitiesKey).isObject())
            return reply.error(-32602, "缺少协议版本或客户端能力元数据");
        if (declared != modern)
            return reply.error(-32022, "Unsupported protocol version",
                               {{"supported", versions()}, {"requested", declared}});
        reply.protocol = declared;
    }
    if (method == "ping")
        return reply.success({});
    if (reply.protocol.isEmpty())
        return reply.error(-32602, "请先 initialize 或在每个请求中提供协议元数据");
    if (method == "server/discover")
        return reply.success({{"supportedVersions", versions()},
                              {"cacheScope", "private"},
                              {"ttlMs", 0},
                              {"capabilities", capabilities},
                              {"_meta", Json{{"io.modelcontextprotocol/serverInfo", identity}}}});
    if (method == "tools/list") {
        if (params.contains("cursor") && !params["cursor"].isNull())
            return reply.error(-32602, "无效的工具列表游标");
        Json result{{"tools", queue->definitions()}};
        if (reply.protocol == modern) {
            result["cacheScope"] = "private";
            result["ttlMs"] = 0;
        }
        return reply.success(result);
    }
    if (method == "tools/call")
        return queue->enqueue(reply, params);
    reply.error(-32601, "Method not found");
}
} // namespace e::mcp
