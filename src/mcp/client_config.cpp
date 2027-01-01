#include "mcp/client_config.hpp"
#include <QCoreApplication>

namespace e::mcp {
const QVector<Preset> &presets() {
    static const QVector<Preset> items{
        {Client::Codex, "codex", "Codex (TOML)", "合并到 Codex 的 config.toml，已有 eyuyan 时替换这一节。"},
        {Client::Generic, "json", "通用 (JSON)", "将 eyuyan 合并到客户端的 mcpServers 中，保留其他服务。"},
        {Client::VSCode, "vscode", "VS Code",
         "执行 MCP: Open User Configuration，将 eyuyan 合并到 servers。"},
        {Client::ClaudeCode, "claude", "Claude Code",
         "在终端执行一次。已有同名服务时先在 Claude Code 中移除。"},
        {Client::Cursor, "cursor", "Cursor", "将 eyuyan 合并到 Cursor 的 mcp.json 中的 mcpServers。"},
        {Client::Gemini, "gemini", "Gemini CLI",
         "将 eyuyan 合并到 Gemini CLI 的 settings.json 中的 mcpServers。"},
        {Client::CodexCLI, "codex-cli", "Codex CLI", "在终端执行一次，重新连接后生效。"}};
    return items;
}
Str executable() {
    auto path = QCoreApplication::applicationDirPath() + "/ecc";
#ifdef Q_OS_WIN
    path += ".exe";
#endif
    return QDir::toNativeSeparators(path);
}
QStringList ClientConfig::arguments() const {
    QStringList args{"mcp"};
    if (!name.isEmpty())
        args << "--ide" << name;
    if (write)
        args << "--write";
    if (!root.isEmpty()) {
        args << "--root" << root;
        if (build)
            args << "--build";
    }
    return args;
}

namespace {
Str shellQuote(Str value) {
#ifdef Q_OS_WIN
    // Windows commands in the dialog are intended for PowerShell.
    return "'" + value.replace("'", "''") + "'";
#else
    return "'" + value.replace("'", "'\\''") + "'";
#endif
}
Str tomlString(const Str &value) {
    auto array = QJsonDocument(List{value}).toJson(QJsonDocument::Compact);
    return Str::fromUtf8(array.mid(1, array.size() - 2)).replace(QChar(0x7f), "\\u007f");
}
} // namespace

Str ClientConfig::render(Client client) const {
    const auto args = arguments();
    const auto http = !url.isEmpty();
    if (client == Client::Codex) {
        const Str section = "[mcp_servers.eyuyan]\n";
        if (http)
            return section + "url = " + tomlString(url);
        QStringList quoted;
        for (auto arg : args)
            quoted << tomlString(arg);
        return section + "command = " + tomlString(command) + "\nargs = [" + quoted.join(", ") + "]";
    }
    if (client == Client::ClaudeCode || client == Client::CodexCLI) {
        const bool claude = client == Client::ClaudeCode;
        if (http)
            return (claude ? "claude mcp add --transport http --scope user eyuyan "
                           : "codex mcp add eyuyan --url ") +
                   shellQuote(url);
        QStringList commandLine{claude ? "claude mcp add --transport stdio --scope user eyuyan --"
                                       : "codex mcp add eyuyan --",
                                shellQuote(command)};
        for (const auto &arg : args)
            commandLine << shellQuote(arg);
        return commandLine.join(" ");
    }
    Json server;
    if (http)
        server[client == Client::Gemini ? "httpUrl" : "url"] = url;
    else
        server = {{"command", command}, {"args", List::fromStringList(args)}};
    if (client == Client::VSCode)
        server["type"] = http ? "http" : "stdio";
    return Str::fromUtf8(
        dump({{client == Client::VSCode ? "servers" : "mcpServers", Json{{"eyuyan", server}}}}));
}
} // namespace e::mcp
