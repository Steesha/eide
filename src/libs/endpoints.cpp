#include "endpoints.hpp"
#include "../platform/transport_socket.hpp"
#include <QtEndian>
#include <memory>

namespace e::rt {
namespace {
using namespace transport;
enum class Kind { Client, Server, Datagram };
constexpr int defaultPort = 19730;
constexpr int streamChunk = 65536;

int initialPort(const QJsonObject &settings) {
    if (settings.contains("端口")) {
        bool valid = false;
        auto value = settings.value("端口").toVariant().toInt(&valid);
        return valid ? value : -1;
    }
    auto raw = QByteArray::fromBase64(settings.value("原属性").toString().toLatin1());
    if (raw.size() >= 8 && qFromLittleEndian<quint32>(raw.constData()) == 1)
        return qFromLittleEndian<qint32>(raw.constData() + 4);
    return defaultPort;
}

class Endpoint final : public QWidget {
    struct Event {
        QString peer;
        QByteArray data;
    };
    QVector<Event> events;
    QHash<QString, EventHandler> handlers;
    QHash<int, QString> peers;
    QQueue<QByteArray> packets;
    int queuedBytes = 0;
    bool scheduled = false;
    std::unique_ptr<Server> server;
    std::unique_ptr<Client> client;
    std::unique_ptr<Datagram> udp;
    quint64 generation = 0;
    int pending = -1;

    // No callbacks run from a socket signal. An event may close the window,
    // change the listening port, explicitly disconnect a peer, or process a
    // nested event. Preserve the original event's data across all four cases.
    bool deliver(const QString &name, QString peer = {}, QByteArray bytes = {}) {
        auto handler = handlers.value(name);
        if (!handler || events.size() >= 64)
            return true;
        QPointer<Endpoint> guard(this);
        events.append({std::move(peer), std::move(bytes)});
        handler(nullptr);
        if (!guard)
            return false;
        events.removeLast();
        return true;
    }
    QTcpSocket *stream(int id) const {
        if (id)
            return server ? server->peer(id) : nullptr;
        return client ? client->socket() : nullptr;
    }
    bool receive(quint64 session, int id) {
        while (session == generation) {
            auto *socket = stream(id);
            if (!socket || !socket->bytesAvailable())
                break;
            auto packet = id ? server->read(id, -1, streamChunk) : client->read(-1, streamChunk);
            if (!packet.ok)
                break;
            if (!deliver("数据到达", peers.value(id), std::move(packet.data)))
                return false;
        }
        return session == generation;
    }
    void closed(quint64 session, int id) {
        if (session != generation || !receive(session, id))
            return;
        if (id) {
            auto peer = peers.take(id);
            if (peer.isEmpty())
                return;
            server->close(id);
            deliver("客户离开", peer);
        } else if (client) {
            ++generation;
            client.reset();
            deliver("连接断开");
        }
    }
    void observe(QTcpSocket *socket, int id) {
        auto session = generation;
        QObject::connect(
            socket, &QTcpSocket::readyRead, this, [this, session, id] { receive(session, id); },
            Qt::QueuedConnection);
        QObject::connect(
            socket, &QTcpSocket::disconnected, this, [this, session, id] { closed(session, id); },
            Qt::QueuedConnection);
        // A peer can send immediately, before the newConnection event runs.
        if (socket->bytesAvailable())
            QTimer::singleShot(0, this, [this, session, id] { receive(session, id); });
        if (socket->state() == QAbstractSocket::UnconnectedState)
            QTimer::singleShot(0, this, [this, session, id] { closed(session, id); });
    }
    void acceptClients(quint64 session) {
        while (session == generation && server->listener()->hasPendingConnections()) {
            int id = server->accept(-1);
            if (id <= 0)
                break;
            auto *socket = server->peer(id);
            if (!socket)
                continue;
            auto address = socket->peerAddress().toString() + ":" + QString::number(socket->peerPort());
            peers.insert(id, address);
            observe(socket, id);
            if (!deliver("客户进入", address))
                return;
        }
    }
    void dispatchPackets(quint64 session) {
        for (int i = 0; i < 64 && session == generation && !packets.isEmpty(); ++i) {
            auto data = packets.dequeue();
            queuedBytes -= data.size();
            if (!deliver("数据到达", {}, std::move(data)))
                return;
        }
        if (session != generation)
            return;
        scheduled = false;
        capturePackets(session);
    }
    void capturePackets(quint64 session) {
        // Qt 5 requires pending datagrams to be drained in the readyRead
        // signal. Waiting for a queued slot can lose future notifications on
        // macOS. Copy bounded packets now and defer all user code.
        if (session != generation)
            return;
        for (int i = 0; i < 256 && udp->socket()->hasPendingDatagrams(); ++i) {
            auto packet = udp->read(-1, 65507);
            if (!packet.ok)
                break;
            if (packets.size() >= 512 || queuedBytes > 4 * 1024 * 1024 - packet.data.size())
                continue;
            queuedBytes += packet.data.size();
            packets.enqueue(std::move(packet.data));
        }
        if (!scheduled && (!packets.isEmpty() || udp->socket()->hasPendingDatagrams())) {
            scheduled = true;
            QTimer::singleShot(0, this, [this, session] { dispatchPackets(session); });
        }
    }
    bool connectClient(const QString &address, int port) {
        if (client && client->socket()->state() != QAbstractSocket::UnconnectedState)
            return false;
        auto next = std::make_unique<Client>();
        if (!next->connect(address, port))
            return false;
        ++generation;
        client = std::move(next);
        observe(client->socket(), 0);
        return true;
    }
    int actualPort() const { return server ? server->localPort() : udp ? udp->localPort() : -1; }
    void ensurePort() {
        if (pending < 0)
            return;
        int initial = pending;
        pending = -1;
        setPort(initial);
    }

public:
    const Kind kind;
    Endpoint(Kind kind, const QJsonObject &settings, QWidget *parent) : QWidget(parent), kind(kind) {
        hide();
        setFocusPolicy(Qt::NoFocus);
        if (kind != Kind::Client && !settings.value("设计预览").toBool()) {
            // A creation handler may set the port before the first event-loop
            // turn. In that case there is no need to bind the default first.
            pending = initialPort(settings);
            QTimer::singleShot(0, this, [this] { ensurePort(); });
        }
    }
    int port() {
        ensurePort();
        return actualPort();
    }
    void setPort(int value) {
        if (kind == Kind::Client || value < 0 || value > 65535)
            return;
        if (value > 0 && value == actualPort())
            return;
        // Prepare the replacement before releasing a working listener.
        if (kind == Kind::Server) {
            auto next = std::make_unique<Server>();
            if (!next->start(value))
                return;
            auto old = peers.values();
            peers.clear();
            auto session = ++generation;
            server = std::move(next);
            QObject::connect(
                server->listener(), &QTcpServer::newConnection, this,
                [this, session] { acceptClients(session); }, Qt::QueuedConnection);
            for (const auto &key : old)
                QTimer::singleShot(0, this, [this, key] { deliver("客户离开", key); });
        } else {
            auto next = std::make_unique<Datagram>();
            if (!next->open(value))
                return;
            auto session = ++generation;
            udp = std::move(next);
            packets.clear();
            queuedBytes = 0;
            scheduled = false;
            QObject::connect(
                udp->socket(), &QUdpSocket::readyRead, this, [this, session] { capturePackets(session); },
                Qt::DirectConnection);
        }
        pending = -1;
    }
    bool bind(const QString &event, EventHandler handler) {
        bool supported = event == "数据到达" || (kind == Kind::Client && event == "连接断开") ||
                         (kind == Kind::Server && (event == "客户进入" || event == "客户离开"));
        if (supported)
            handlers.insert(event, std::move(handler));
        return supported;
    }
    std::optional<QVariant> command(int op, const QVariantList &args) {
        auto address = args.value(0).toString();
        bool valid = false;
        switch (op) {
            case 436: {
                if (kind != Kind::Datagram)
                    break;
                ensurePort();
                auto data = payload(args.value(2), &valid);
                if (address.trimmed().isEmpty())
                    address = "127.0.0.1";
                return valid && udp && udp->write(address, args.value(1).toInt(), data);
            }
            case 437:
            case 441:
            case 449:
                return events.isEmpty() ? QByteArray{} : events.last().data;
            case 438:
                return kind == Kind::Client && connectClient(address, args.value(1).toInt());
            case 439:
                if (client)
                    client->close();
                return 0;
            case 440: {
                auto data = payload(args.value(0), &valid);
                return valid && client && client->write(data);
            }
            case 447:
                return events.isEmpty() ? QString{} : events.last().peer;
            case 448: {
                if (!server)
                    return false;
                auto data = payload(args.value(1), &valid);
                int wait = args.value(2).toInt(), id = peers.key(address, 0);
                return valid && id && server->write(id, data, wait ? wait : -1);
            }
            case 452: {
                int id = peers.key(address, 0);
                if (server && id && server->close(id)) {
                    auto session = generation;
                    QTimer::singleShot(0, this, [this, session, id] { closed(session, id); });
                }
                return 0;
            }
        }
        return {};
    }
};
} // namespace

QWidget *makeEndpoints(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "客户")
        return new Endpoint(Kind::Client, settings, parent);
    if (kind == "服务器")
        return new Endpoint(Kind::Server, settings, parent);
    if (kind == "数据报" || kind == "_类型_00010024")
        return new Endpoint(Kind::Datagram, settings, parent);
    return nullptr;
}
bool bindEndpoints(QObject *object, const QString &event, EventHandler handler) {
    auto *endpoint = dynamic_cast<Endpoint *>(object);
    return endpoint && endpoint->bind(event, std::move(handler));
}
std::optional<QString> readEndpoints(QObject *object, const QString &key) {
    auto *endpoint = dynamic_cast<Endpoint *>(object);
    if (endpoint && key == "端口" && endpoint->kind != Kind::Client)
        return QString::number(endpoint->port());
    if (endpoint && key == "可视")
        return "假";
    return {};
}
bool writeEndpoints(QObject *object, const QString &key, const QString &value) {
    auto *endpoint = dynamic_cast<Endpoint *>(object);
    if (endpoint && key == "可视")
        return true;
    if (!endpoint || key != "端口" || endpoint->kind == Kind::Client)
        return false;
    bool valid = false;
    int port = value.toInt(&valid);
    if (valid)
        endpoint->setPort(port);
    return true;
}
std::optional<QVariant> endpointsCommand(QObject *object, int op, const QVariantList &args) {
    if (auto *endpoint = dynamic_cast<Endpoint *>(object))
        return endpoint->command(op, args);
    return {};
}
} // namespace e::rt
