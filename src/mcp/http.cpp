#include "mcp/http_request.hpp"
#include <QCoreApplication>
#include <QNetworkProxy>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <cerrno>
#include <cstdio>
#include <thread>

namespace e::mcp {
namespace {
Bytes reason(int status) {
    switch (status) {
        case 200:
            return "OK";
        case 202:
            return "Accepted";
        case 403:
            return "Forbidden";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 413:
            return "Content Too Large";
        case 415:
            return "Unsupported Media Type";
        case 417:
            return "Expectation Failed";
        case 431:
            return "Request Header Fields Too Large";
        case 503:
            return "Service Unavailable";
        default:
            return "Bad Request";
    }
}

void respond(QTcpSocket *socket, int status, const Json &message = {}) {
    const auto body = message.isEmpty() ? Bytes{} : compact(message);
    Bytes head = "HTTP/1.1 " + Bytes::number(status) + " " + reason(status) +
                 "\r\nConnection: close\r\nCache-Control: no-store\r\n";
    if (!body.isEmpty())
        head += "Content-Type: application/json\r\n";
    if (status == 405)
        head += "Allow: POST\r\n";
    head += "Content-Length: " + Bytes::number(body.size()) + "\r\n\r\n";
    socket->write(head);
    if (!body.isEmpty())
        socket->write(body);
    socket->disconnectFromHost();
}
int responseCode(const Json &message) {
    if (message.isEmpty())
        return 202;
    switch (message["error"].toObject()["code"].toInt()) {
        case -32700:
        case -32600:
        case -32020:
        case -32022:
            return 400;
        case -32601:
            return 404;
        default:
            return 200;
    }
}

class Connection final : public QObject {
    QTcpSocket *socket;
    Protocol &protocol;
    HttpEndpoint endpoint;
    HttpRequest request;
    QTimer deadline;
    bool submitted = false;

    void read() {
        if (submitted)
            return;
        while (socket->bytesAvailable()) {
            const auto status = request.append(socket->read(65536), endpoint);
            if (!status)
                continue;
            submitted = true;
            if (status != 200 || socket->bytesAvailable()) {
                respond(socket, status == 200 ? 400 : status);
                return;
            }
            // The compiler can complete on another thread, after this socket
            // has closed. Only inspect the guarded socket on its own thread.
            deadline.start(180000);
            protocol.receive(
                request.body,
                [peer = QPointer<QTcpSocket>(socket)](Json message) {
                    QMetaObject::invokeMethod(
                        qApp,
                        [peer, message = std::move(message)] {
                            if (peer && peer->state() == QAbstractSocket::ConnectedState)
                                respond(peer, responseCode(message), message);
                        },
                        Qt::QueuedConnection);
                },
                &request.metadata);
            request.body.clear();
            return;
        }
    }

public:
    Connection(QTcpSocket *peer, Protocol &dispatcher, HttpEndpoint address)
        : QObject(peer), socket(peer), protocol(dispatcher), endpoint(std::move(address)) {
        socket->setReadBufferSize(65536);
        deadline.setSingleShot(true);
        deadline.start(10000);
        connect(&deadline, &QTimer::timeout, this, [peer] { peer->abort(); });
        connect(peer, &QTcpSocket::readyRead, this, [this] { read(); });
        read();
    }
};
} // namespace

int serveHttp(const Bytes &setup) {
    // Only the IDE can configure this child. The private IPC name and URL
    // capability travel through its inherited pipe, never on the command line.
    const auto settings = json(setup);
    const HttpEndpoint endpoint{settings["port"].toInt(), settings["token"].toString()};
    require(endpoint.valid(), "无效的本机 MCP 地址");
    Config config;
    config.ide = settings["ide"].toString();
    channel(config.ide);
    config.http = true;
    Protocol protocol(std::move(config));
    int active = 0;
    QTcpServer server;
    server.setProxy(QNetworkProxy::NoProxy);
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (auto peer = server.nextPendingConnection()) {
            QObject::connect(peer, &QTcpSocket::disconnected, peer, &QObject::deleteLater);
            if (!peer->peerAddress().isLoopback() || active >= 32) {
                respond(peer, 503);
                continue;
            }
            ++active;
            QObject::connect(peer, &QObject::destroyed, &server, [&] { --active; });
            new Connection(peer, protocol, endpoint);
        }
    });
    require(server.listen(QHostAddress::LocalHost, quint16(endpoint.port)),
            "无法监听 " + endpoint.host() + "，请确认端口未被占用。");
    std::fputs("ready\n", stdout);
    std::fflush(stdout);
    // EOF is the lifetime of the sharing window, including a parent crash.
    std::thread parent([] {
        while (std::fgetc(stdin) == EOF && std::ferror(stdin) && errno == EINTR)
            std::clearerr(stdin);
        QMetaObject::invokeMethod(qApp, "quit", Qt::QueuedConnection);
    });
    const int code = QCoreApplication::exec();
    parent.join();
    return code;
}
} // namespace e::mcp
