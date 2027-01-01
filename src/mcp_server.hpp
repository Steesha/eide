#pragma once
#include "mcp_common.hpp"

namespace e::mcp {
struct Config {
    Str root, ide;
    bool write = false, build = false, http = false;
};
struct Tools {
    Config config;
    List definitions;
    Str cachedRevision;
    Project cachedProject;
    explicit Tools(Config c);
    Json call(const Str &tool, const Json &args);
    Json live(const Json &request, bool allowOffline = false) const;
    bool shared(const Str &path) const;
};
int serve(const QStringList &args);
} // namespace e::mcp
