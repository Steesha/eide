#include "mcp/protocol.hpp"
#include "mcp/client_config.hpp"
#include <QCoreApplication>
#include <QFileInfo>
#include <QTextStream>
#include <cerrno>
#include <cstdio>
#include <mutex>
#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace e::mcp {
namespace {
Str clients() {
    QStringList names;
    for (const auto &preset : presets())
        names << preset.id;
    return names.join("、");
}
Config parse(const QStringList &args, bool generating) {
    Config config;
    for (int i = 0; i < args.size(); ++i) {
        const auto arg = args.at(i);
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
    if (config.root.isEmpty() && config.ide.isEmpty()) {
        if (generating)
            config.ide = "default";
        else
            config.root = QDir::currentPath();
    }
    if (!config.ide.isEmpty())
        channel(config.ide);
    if (!config.root.isEmpty()) {
        const QFileInfo dir(config.root);
        config.root = dir.canonicalFilePath();
        require(dir.isDir() && !config.root.isEmpty(), "MCP 工作目录不存在");
    }
    require(!config.build || !config.root.isEmpty(), "--build 需要指定产物所在的 --root 目录");
    return config;
}

Str generate(const QStringList &args) {
    for (const auto &preset : presets()) {
        if (preset.id != args.value(1))
            continue;
        const auto options = parse(args.mid(2), true);
        ClientConfig config;
        config.command = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        config.name = options.ide;
        config.write = options.write;
        config.root = QDir::toNativeSeparators(options.root);
        config.build = options.build;
        return config.render(preset.client);
    }
    fail("请选择客户端  " + clients());
}

int serveStdio(Config config) {
    std::mutex output;
    Protocol server(std::move(config));
    const auto send = [&](Json message) {
        auto bytes = compact(message) + '\n';
        std::lock_guard<std::mutex> guard(output);
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        std::fflush(stdout);
    };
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
                server.receive(line, send);
            line.clear();
        } else if (line.size() <= requestLimit)
            line += char(c);
    }
    if (!line.isEmpty())
        server.receive(line, send);
    return std::ferror(stdin) ? 1 : 0;
}
} // namespace

int serve(const QStringList &args) {
    if (args.contains("--help") || args.contains("-h")) {
        QTextStream out(stdout);
        out.setCodec("UTF-8");
        out << QStringLiteral("ecc mcp config 客户端 [--root 工作目录] [--ide 连接名] [--write] [--build]\n"
                              "输出注册命令或配置，默认连接 --ide default。可选客户端  ")
            << clients() << QStringLiteral(R"(
  ecc mcp config vscode --root .     让 VS Code 按需启动服务，读取当前目录
  ecc mcp config json --ide default  生成连接 IDE 的通用配置
在 IDE 的“工具 → MCP 连接”开启共享，也可直接复制本机 HTTP 地址。

ecc mcp [--root 工作目录] [--ide 连接名] [--write] [--build]
通过标准输入输出连接。默认只读当前目录。--ide 可单独或与 --root 一起使用。
--write 允许编辑源码，IDE 写入另需在窗口授权。--build 允许在 --root 目录生成新产物。
)");
        return 0;
    }
    if (args.value(0) == "config") {
        QTextStream out(stdout);
        out.setCodec("UTF-8");
        out << generate(args).trimmed() << Qt::endl;
        return 0;
    }
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    if (args == QStringList{"--http-bridge"}) {
        try {
            char setup[1024];
            require(std::fgets(setup, sizeof(setup), stdin) != nullptr, "缺少 IDE 连接参数");
            return serveHttp(setup);
        } catch (const Error &error) {
            // Report startup failures on the same pipe as "ready". In
            // particular, Windows can signal EOF before stderr is drained.
            const auto reply = compact({{"error", error.message}}) + '\n';
            std::fwrite(reply.constData(), 1, reply.size(), stdout);
            std::fflush(stdout);
            return 1;
        }
    }
    return serveStdio(parse(args, false));
}
} // namespace e::mcp
