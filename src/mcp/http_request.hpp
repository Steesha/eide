#pragma once
#include "mcp/protocol.hpp"

namespace e::mcp {
// One POST per connection. Read headers, length-delimited or chunked content
// incrementally; cap framing overhead separately from the JSON body.
class HttpRequest {
    static constexpr int headerLimit = 16 * 1024;
    static constexpr int framingLimit = 64 * 1024;
    enum State { Headers, Body, ChunkSize, Chunk, Trailer, Done } state = Headers;
    Bytes pending;
    int remaining = 0;
    int overhead = 0;

    int parseHeaders(const Bytes &block, const HttpEndpoint &endpoint);
    int consumeChunks();

public:
    Bytes body;
    HttpMetadata metadata;
    // Zero needs more bytes. 200 means the JSON is ready for dispatch.
    int append(const Bytes &bytes, const HttpEndpoint &endpoint);
};
} // namespace e::mcp
