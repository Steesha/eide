#include "mcp/sharing.hpp"
#include "mcp/client_config.hpp"
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSettings>

namespace e::ide {
namespace {
Str key(const Str &project) {
    if (project.isEmpty())
        return {};
    const QFileInfo entry(project);
    auto file = entry.canonicalFilePath();
    if (file.isEmpty()) {
        // The user may delete the entry before choosing “停止共享”.
        const auto folder = entry.dir().canonicalPath();
        file = folder.isEmpty() ? entry.absoluteFilePath() : QDir(folder).filePath(entry.fileName());
    }
    return "MCP/Projects/" + mcp::version(file.toUtf8());
}
} // namespace

std::optional<Sharing> Sharing::load(const Str &project) {
    const auto path = key(project);
    if (path.isEmpty())
        return {};
    QSettings settings("ECC", "EasyIDE");
    settings.setFallbacksEnabled(false);
    const auto value = settings.value(path).toMap();
    Sharing share;
    if (value.contains("port")) {
        share.http = mcp::HttpEndpoint{value.value("port").toInt(), value.value("token").toString()};
        if (!share.http->valid())
            return {};
    } else {
        share.name = value.value("name").toString();
        if (!mcp::connectionName().match(share.name).hasMatch())
            return {};
    }
    share.remember = true;
    return share;
}

void Sharing::save(const Str &project) const {
    const auto path = key(project);
    if (path.isEmpty())
        return;
    QSettings settings("ECC", "EasyIDE");
    settings.setFallbacksEnabled(false);
    // Never persist consent to write, build, or read a directory.
    if (!remember || writable) {
        if (settings.contains(path))
            settings.remove(path);
    } else if (http) {
        settings.setValue(path, QVariantMap{{"port", http->port}, {"token", http->token}});
    } else {
        settings.setValue(path, QVariantMap{{"name", name}});
    }
    settings.sync();
    require(settings.status() == QSettings::NoError, "无法保存本机 MCP 共享设置");
}

void HttpChild::start(const mcp::HttpEndpoint &endpoint, const Str &ipcName, QObject *owner,
                      const std::function<void()> &onExit) {
    process.start(mcp::executable(), {"mcp", "--http-bridge"});
    require(process.waitForStarted(3000), "无法启动随 IDE 安装的 ecc，请检查安装目录");
    process.write(mcp::compact({{"port", endpoint.port}, {"token", endpoint.token}, {"ide", ipcName}}) +
                  '\n');
    QElapsedTimer elapsed;
    elapsed.start();
    while (!process.canReadLine() && process.state() != QProcess::NotRunning) {
        const auto remaining = 4000 - elapsed.elapsed();
        if (remaining <= 0 || !process.waitForReadyRead(int(remaining)))
            break;
    }
    const auto result = process.readLine().trimmed();
    if (result != "ready") {
        const auto error = QJsonDocument::fromJson(result).object().value("error").toString();
        fail(error.isEmpty() ? "本机 MCP 服务未就绪，请检查 ecc 版本" : error);
    }
    QObject::connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), owner, onExit,
                     Qt::QueuedConnection);
}

HttpChild::~HttpChild() {
    if (process.state() == QProcess::NotRunning)
        return;
    process.closeWriteChannel();
    if (!process.waitForFinished(500)) {
        process.kill();
        process.waitForFinished(1000);
    }
}
} // namespace e::ide
