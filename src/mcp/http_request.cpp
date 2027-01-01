#include "mcp/http_request.hpp"
#include <algorithm>

namespace e::mcp {
namespace {
bool digits(const Bytes &value, bool hex = false) {
    return !value.isEmpty() && std::all_of(value.begin(), value.end(), [hex](char c) {
        return (c >= '0' && c <= '9') || (hex && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')));
    });
}
bool fieldName(const Bytes &key) {
    return !key.isEmpty() && std::all_of(key.begin(), key.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}
Str mirroredName(const Bytes &name) {
    if (!name.startsWith("=?base64?") || !name.endsWith("?="))
        return Str::fromLatin1(name);
    const auto data = name.mid(9, name.size() - 11);
    const auto decoded = Bytes::fromBase64(data);
    return decoded.toBase64() == data ? Str::fromUtf8(decoded) : Str{};
}
} // namespace

int HttpRequest::parseHeaders(const Bytes &block, const HttpEndpoint &endpoint) {
    auto lines = block.split('\n');
    auto start = lines.takeFirst();
    if (!start.endsWith('\r'))
        return 400;
    const auto parts = start.chopped(1).split(' ');
    if (parts.size() != 3 || (parts[2] != "HTTP/1.1" && parts[2] != "HTTP/1.0"))
        return 400;
    QHash<Bytes, Bytes> fields;
    for (auto line : lines) {
        if (!line.endsWith('\r'))
            return 400;
        line.chop(1);
        const auto colon = line.indexOf(':');
        const auto key = line.left(colon).toLower();
        if (colon < 1 || !fieldName(key) || line.contains('\r') || line.contains('\0') ||
            fields.contains(key))
            return 400;
        fields.insert(key, line.mid(colon + 1).trimmed());
    }
    const auto host = endpoint.host().toLatin1();
    if (fields.value("host") != host ||
        (fields.contains("origin") && fields.value("origin") != "http://" + host))
        return 403;
    if (parts[1] != endpoint.path().toLatin1())
        return 404;
    if (parts[0] != "POST")
        return 405;
    if (fields.value("content-type").split(';').first().trimmed().toLower() != "application/json" ||
        fields.contains("content-encoding"))
        return 415;
    if (fields.contains("expect"))
        return 417;
    metadata.version = Str::fromLatin1(fields.value("mcp-protocol-version", "2025-03-26"));
    metadata.method = Str::fromLatin1(fields.value("mcp-method"));
    metadata.name = mirroredName(fields.value("mcp-name"));
    const auto length = fields.value("content-length");
    if (fields.contains("transfer-encoding")) {
        if (fields.contains("content-length") || fields.value("transfer-encoding").toLower() != "chunked")
            return 400;
        state = ChunkSize;
    } else {
        if (!digits(length))
            return 400;
        bool valid;
        remaining = length.toInt(&valid);
        if (!valid || remaining > requestLimit)
            return 413;
        state = Body;
    }
    return 0;
}

int HttpRequest::consumeChunks() {
    for (;;) {
        if (state == ChunkSize) {
            const int end = pending.indexOf("\r\n");
            if (end < 0)
                return pending.size() > 32 ? 400 : 0;
            const auto length = pending.left(end);
            if (end > 32 || !digits(length, true))
                return 400;
            overhead += end + 4;
            bool valid;
            remaining = length.toInt(&valid, 16);
            if (!valid || remaining > requestLimit - body.size() || overhead > framingLimit)
                return 413;
            pending.remove(0, end + 2);
            state = remaining ? Chunk : Trailer;
        }
        if (pending.size() < remaining + 2)
            return 0;
        if (pending.at(remaining) != '\r' || pending.at(remaining + 1) != '\n')
            return 400;
        if (state == Trailer)
            return pending.size() == 2 ? 200 : 400;
        body.append(pending.constData(), remaining);
        pending.remove(0, remaining + 2);
        state = ChunkSize;
    }
}

int HttpRequest::append(const Bytes &bytes, const HttpEndpoint &endpoint) {
    pending.append(bytes);
    if (state == Headers) {
        const int end = pending.indexOf("\r\n\r\n");
        if (end < 0)
            return pending.size() > headerLimit ? 431 : 0;
        if (end + 4 > headerLimit)
            return 431;
        if (auto error = parseHeaders(pending.left(end + 1), endpoint))
            return error;
        pending.remove(0, end + 4);
    }
    if (state == Body) {
        if (pending.size() < remaining)
            return 0;
        if (pending.size() != remaining)
            return 400;
        body.swap(pending);
        state = Done;
        return 200;
    }
    if (state == Done)
        return 400;
    const auto status = consumeChunks();
    if (status == 200)
        state = Done;
    return status;
}
} // namespace e::mcp
