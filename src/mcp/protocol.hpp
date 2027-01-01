#pragma once

#include "mcp_server.hpp"
#include <functional>
#include <memory>

namespace e::mcp {
// A stdio stream negotiates once. Each HTTP request has its own reply channel
// and protocol metadata, even when clients use identical JSON-RPC ids.
struct HttpMetadata {
    Str version;
    Str method;
    Str name;
};
using Send = std::function<void(Json)>;
struct Reply {
    Send send;
    QJsonValue id = QJsonValue::Null;
    Str protocol;
    void error(int code, const Str &message, const Json &data = {}) const;
    void success(Json result) const;
};

class CallQueue;
class Protocol {
    std::unique_ptr<CallQueue> queue;
    Str negotiated;
    void dispatch(Reply reply, const Json &request, const HttpMetadata *headers);

public:
    explicit Protocol(Config config);
    ~Protocol();
    void receive(const Bytes &line, Send send, const HttpMetadata *headers = nullptr);
};

int serveHttp(const Bytes &setup);
} // namespace e::mcp
