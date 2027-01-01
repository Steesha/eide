#pragma once

#include "mcp_common.hpp"

namespace e::mcp {
enum class Client { Codex, Generic, VSCode, ClaudeCode, Cursor, Gemini, CodexCLI };
struct Preset {
    Client client;
    Str id;
    Str label;
    Str help;
};
const QVector<Preset> &presets();
Str executable();

struct ClientConfig {
    Str command;
    Str name;
    bool write = false;
    Str root;
    bool build = false;
    Str url;
    QStringList arguments() const;
    Str render(Client client) const;
};
} // namespace e::mcp
