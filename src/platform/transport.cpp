#include "transport_socket.hpp"
#include "../libs/variant.hpp"
#include <QtCore/QDeadlineTimer>
#include <QtCore/QtEndian>
#include <QtNetwork/QNetworkProxy>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <optional>

namespace e::rt::transport {
namespace {
constexpr int maxQueued = 16 * 1024 * 1024, readWindow = 2 * 1024 * 1024, maxClients = 256;

// Translate SDK waits only once, retaining a single deadline for the whole
// operation. Qt uses -1 for an infinite wait and 0 for an immediate poll.
int timeout(int wait) {
    return wait == 0 ? -1 : wait == -1 ? 0 : wait;
}
bool validPort(int port, bool allowZero = false) {
    return port >= (allowZero ? 0 : 1) && port <= 65535;
}
bool current(const QObject *o) {
    return o && o->thread() == QThread::currentThread();
}

QHostAddress destination(const QString &source) {
    QString address = source.trimmed();
    if (address.compare("localhost", Qt::CaseInsensitive) == 0)
        return QHostAddress::LocalHost;
    QHostAddress result;
    if (address.isEmpty() || address.contains('%') || address.contains(QChar::Null) ||
        !result.setAddress(address) || result.isNull() || result.isMulticast() ||
        result == QHostAddress::AnyIPv6 || result == QHostAddress::AnyIPv4 ||
        result == QHostAddress::Broadcast)
        return {};
    return result;
}
int nextClient() {
    // This is an opaque application id, never an OS descriptor or pointer.
    static std::atomic<quint32> sequence{1};
    int id = 0;
    while (!id)
        id = int(sequence.fetch_add(1, std::memory_order_relaxed) & 0x7fffffffu);
    return id;
}
bool online(const QTcpSocket *socket) {
    return current(socket) && socket->state() == QAbstractSocket::ConnectedState;
}
void setup(QTcpSocket *socket) {
    socket->setReadBufferSize(readWindow);
    socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
}
void retire(QTcpSocket *socket) {
    if (!socket)
        return;
    socket->disconnectFromHost();
    // The event loop may still be delivering readyRead/disconnected. In a
    // non-GUI console program there is no event loop to run a deferred delete.
    if (QThread::currentThread()->loopLevel())
        socket->deleteLater();
    else
        delete socket;
}
Packet readTcp(QTcpSocket *socket, int wait, int limit) {
    if (!current(socket) || wait < -1 || limit <= 0 || limit > maxQueued)
        return {};
    if (socket->bytesAvailable() == 0 && (!online(socket) || !socket->waitForReadyRead(timeout(wait))))
        return {};
    auto data = socket->read(limit);
    if (data.isEmpty())
        return {};
    return {std::move(data), socket->peerAddress().toString(), socket->peerPort(), true};
}
bool flush(QAbstractSocket *socket, int wait) {
    socket->flush();
    if (wait == -1)
        return socket->state() != QAbstractSocket::UnconnectedState;
    const QDeadlineTimer deadline(timeout(wait), Qt::PreciseTimer);
    while (socket->bytesToWrite() > 0) {
        int left = int(deadline.remainingTime());
        if (!left || !socket->waitForBytesWritten(left))
            return false;
    }
    return true;
}
bool writeTcp(QTcpSocket *socket, const QByteArray &data, int wait) {
    if (!online(socket) || wait < -1 || data.size() > maxQueued ||
        socket->bytesToWrite() > maxQueued - data.size())
        return false;
    if (data.isEmpty())
        return true;
    return socket->write(data) == data.size() && flush(socket, wait);
}
template <class T> QByteArray scalar(T value) {
    QByteArray data(sizeof(T), Qt::Uninitialized);
    std::memcpy(data.data(), &value, sizeof(value));
#if Q_BYTE_ORDER == Q_BIG_ENDIAN
    std::reverse(data.begin(), data.end());
#endif
    return data;
}
} // namespace

// Match 到字节集 for the native scalar types. No string terminator, length
// prefix, type tag or other private framing is inserted on the wire.
QByteArray payload(const QVariant &value, bool *ok) {
    if (ok)
        *ok = true;
    switch (value.userType()) {
        case QMetaType::QByteArray:
            return value.toByteArray();
        case QMetaType::QString:
            return ansi(value.toString());
        case QMetaType::Bool:
            return scalar(qint32(value.toBool()));
        case QMetaType::Char:
        case QMetaType::UChar:
            return scalar(quint8(value.toUInt()));
        case QMetaType::Short:
        case QMetaType::UShort:
            return scalar(quint16(value.toInt()));
        case QMetaType::Int:
            return scalar(qint32(value.toInt()));
        case QMetaType::UInt:
            return scalar(value.toUInt());
        case QMetaType::LongLong:
            return scalar(value.toLongLong());
        case QMetaType::ULongLong:
            return scalar(value.toULongLong());
        case QMetaType::Float:
            return scalar(value.toFloat());
        case QMetaType::Double:
            return scalar(value.toDouble());
        case QMetaType::QDateTime: {
            auto dt = value.toDateTime();
            if (dt.isValid())
                return scalar(serial(dt.date(), dt.time()));
            break;
        }
        default:
            break;
    }
    if (ok)
        *ok = false;
    return {};
}

Server::Server() {
    listener_.setProxy(QNetworkProxy::NoProxy);
    listener_.setMaxPendingConnections(64);
}
Server::~Server() {
    stop();
}
bool Server::start(int port) {
    if (!current(&listener_) || listener_.isListening() || !validPort(port, true))
        return false;
    return listener_.listen(QHostAddress::LocalHost, quint16(port));
}
bool Server::stop() {
    if (!current(&listener_) || !listener_.isListening())
        return false;
    listener_.close();
    auto clients = std::move(clients_);
    clients_.clear();
    for (auto socket : clients)
        retire(socket.data());
    return true;
}
int Server::localPort() const {
    return current(&listener_) && listener_.isListening() ? listener_.serverPort() : -1;
}
QTcpSocket *Server::peer(int id) const {
    return current(&listener_) ? clients_.value(id).data() : nullptr;
}
void Server::prune() {
    for (auto id : clients_.keys()) {
        auto *socket = peer(id);
        if (!socket || (!online(socket) && !socket->bytesAvailable()))
            close(id);
    }
}
int Server::accept(int wait) {
    if (localPort() < 0 || wait < -1)
        return -1;
    prune();
    if (clients_.size() >= maxClients)
        return -1;
    if (!listener_.hasPendingConnections()) {
        bool timedOut = false;
        if (!listener_.waitForNewConnection(timeout(wait), &timedOut))
            return timedOut ? 0 : -1;
    }
    auto *socket = listener_.nextPendingConnection();
    if (!socket)
        return 0;
    if (!socket->peerAddress().isLoopback()) {
        retire(socket);
        return -1;
    }
    setup(socket);
    int id = nextClient();
    while (clients_.contains(id))
        id = nextClient();
    clients_.insert(id, socket);
    return id;
}
Packet Server::read(int id, int wait, int limit) {
    return readTcp(peer(id), wait, limit);
}
bool Server::write(int id, const QByteArray &data, int wait) {
    return writeTcp(peer(id), data, wait);
}
bool Server::close(int id) {
    if (!current(&listener_))
        return false;
    auto *socket = clients_.take(id).data();
    if (!socket)
        return false;
    retire(socket);
    return true;
}
QString Server::peerAddress(int id) const {
    auto *socket = peer(id);
    return online(socket) ? socket->peerAddress().toString() : QString{};
}
int Server::peerPort(int id) const {
    auto *socket = peer(id);
    return online(socket) ? socket->peerPort() : -1;
}

Client::Client() {
    socket_.setReadBufferSize(readWindow);
    QObject::connect(&socket_, &QTcpSocket::connected, &socket_, [this] { setup(&socket_); });
}
bool Client::connect(const QString &address, int port, int timeoutMs) {
    if (!current(&socket_) || socket_.state() != QAbstractSocket::UnconnectedState || !validPort(port) ||
        timeoutMs < 0)
        return false;
    auto remote = destination(address);
    if (remote.isNull())
        return false;
    // Accept only a literal IP or the local alias, with no name lookups.
    socket_.setProxy(remote.isLoopback() ? QNetworkProxy::NoProxy : QNetworkProxy::DefaultProxy);
    socket_.connectToHost(remote, quint16(port));
    if (timeoutMs == 0)
        return socket_.state() != QAbstractSocket::UnconnectedState;
    if (!socket_.waitForConnected(timeoutMs)) {
        socket_.abort();
        return false;
    }
    return true;
}
bool Client::close() {
    if (!current(&socket_) || socket_.state() == QAbstractSocket::UnconnectedState)
        return false;
    socket_.disconnectFromHost();
    return true;
}
int Client::localPort() const {
    return online(&socket_) ? socket_.localPort() : -1;
}
Packet Client::read(int wait, int limit) {
    return readTcp(&socket_, wait, limit);
}
bool Client::write(const QByteArray &data, int wait) {
    return writeTcp(&socket_, data, wait);
}

Datagram::Datagram() {
    socket_.setProxy(QNetworkProxy::NoProxy);
}
bool Datagram::open(int port) {
    return current(&socket_) && socket_.state() == QAbstractSocket::UnconnectedState &&
           validPort(port, true) &&
           socket_.bind(QHostAddress::LocalHost, quint16(port), QUdpSocket::DontShareAddress);
}
bool Datagram::close() {
    if (localPort() < 0)
        return false;
    socket_.close();
    return true;
}
int Datagram::localPort() const {
    return current(&socket_) && socket_.state() == QAbstractSocket::BoundState ? socket_.localPort() : -1;
}
Packet Datagram::read(int wait, int limit) {
    if (localPort() < 0 || wait < -1 || limit <= 0 || limit > maxQueued)
        return {};
    if (!socket_.hasPendingDatagrams() && !socket_.waitForReadyRead(timeout(wait)))
        return {};
    auto size = socket_.pendingDatagramSize();
    if (size < 0)
        return {};
    if (size > limit) {
        // Discard a single oversized message, without returning a truncated
        // payload or consuming the next datagram.
        char byte;
        socket_.readDatagram(&byte, 1);
        return {};
    }
    QByteArray data(qMax(1, int(size)), Qt::Uninitialized);
    QHostAddress address;
    quint16 port = 0;
    if (socket_.readDatagram(data.data(), data.size(), &address, &port) != size || !address.isLoopback())
        return {};
    data.resize(int(size));
    return {std::move(data), address.toString(), port, true};
}
bool Datagram::write(const QString &address, int port, const QByteArray &data, int wait) {
    if (localPort() < 0 || !validPort(port) || wait < -1 || data.size() > 65507)
        return false;
    auto remote = destination(address);
    if (remote.protocol() != QAbstractSocket::IPv4Protocol || !remote.isLoopback())
        return false;
    return socket_.writeDatagram(data, remote, quint16(port)) == data.size() && flush(&socket_, wait);
}
} // namespace e::rt::transport

using namespace e::rt;
using namespace e::rt::transport;
extern "C" i32 e_thread_stopping();

namespace {
// An SDK object may be shared by copies of a variable and used by different
// EThread workers. A single Qt dispatcher owns these sockets. It never waits
// on a peer: a blocking SDK call sleeps on the caller's thread instead.
class Dispatcher {
    QThread thread;
    QObject *root = new QObject;
    Dispatcher() {
        root->moveToThread(&thread);
        QObject::connect(&thread, &QThread::finished, root, &QObject::deleteLater);
        thread.start();
    }

public:
    static Dispatcher &instance() {
        static Dispatcher dispatcher;
        return dispatcher;
    }
    ~Dispatcher() {
        thread.quit();
        thread.wait();
    }
    template <class F> void run(F task) {
        if (QThread::currentThread() == &thread)
            task();
        else
            QMetaObject::invokeMethod(root, std::move(task), Qt::BlockingQueuedConnection);
    }
};

class Wakeup {
    QMutex mutex;
    QWaitCondition changed;
    quint64 revision = 0;

public:
    quint64 stamp() {
        QMutexLocker lock(&mutex);
        return revision;
    }
    void notify() {
        QMutexLocker lock(&mutex);
        ++revision;
        changed.wakeAll();
    }
    bool wait(quint64 previous, const QDeadlineTimer &deadline) {
        QMutexLocker lock(&mutex);
        while (revision == previous) {
            auto remaining = deadline.remainingTime();
            if (!remaining || e_thread_stopping())
                return false;
            // Cooperative cancellation must also interrupt an infinite wait.
            // Also recheck Qt's pending read state if a readiness signal
            // was coalesced with a previous one.
            if (!changed.wait(&mutex, remaining < 0 ? 100 : qMin<qint64>(remaining, 100)))
                break;
        }
        return !e_thread_stopping();
    }
};
struct Port : NativeObject {
    virtual int localPort() = 0;
};

template <class T> class State {
    Dispatcher &io = Dispatcher::instance();
    Wakeup event;
    std::unique_ptr<T> endpoint;
    quint64 epoch = 0;
    void watch(QAbstractSocket *socket) {
        QObject::connect(socket, &QAbstractSocket::readyRead, socket, [this] { event.notify(); });
        QObject::connect(socket, &QAbstractSocket::stateChanged, socket, [this] { event.notify(); });
        QObject::connect(socket, &QAbstractSocket::bytesWritten, socket, [this] { event.notify(); });
    }

public:
    State() {
        io.run([&] {
            endpoint = std::make_unique<T>();
            if constexpr (std::is_same_v<T, Server>) {
                auto *s = endpoint->listener();
                QObject::connect(s, &QTcpServer::newConnection, s, [this] { event.notify(); });
                QObject::connect(s, &QTcpServer::acceptError, s, [this] { event.notify(); });
            } else
                watch(endpoint->socket());
        });
    }
    ~State() {
        io.run([&] { endpoint.reset(); });
    }
    template <class F> auto call(F fn) {
        decltype(fn(*endpoint)) result{};
        io.run([&] { result = fn(*endpoint); });
        return result;
    }
    template <class F> bool change(F fn) {
        return call([&](T &object) {
            if (!fn(object))
                return false;
            ++epoch;
            event.notify();
            return true;
        });
    }
    template <class R, class F> R poll(int wait, R fallback, F test, R closed = {}) {
        if (wait < -1)
            return fallback;
        const QDeadlineTimer deadline(wait == 0 ? -1 : wait == -1 ? 0 : wait, Qt::PreciseTimer);
        quint64 session = 0;
        bool first = true;
        for (;;) {
            auto stamp = event.stamp();
            auto value = call([&](T &object) -> std::optional<R> {
                if (first) {
                    first = false;
                    session = epoch;
                }
                // A socket closed and re-opened by another worker must not
                // satisfy a read belonging to the previous connection.
                if (epoch != session)
                    return closed;
                return test(object);
            });
            if (value)
                return std::move(*value);
            if (wait == -1 || deadline.hasExpired() || !event.wait(stamp, deadline))
                return fallback;
        }
    }
    int accept(int wait) {
        if (wait < -1)
            return -1;
        return poll(
            wait, 0,
            [&](Server &server) -> std::optional<int> {
                auto id = server.accept(-1);
                if (!id)
                    return {};
                if (id > 0)
                    watch(server.peer(id));
                return id;
            },
            -1);
    }
    bool connect(const QString &address, int port) {
        auto own = call([&](Client &client) -> quint64 {
            if (!client.connect(address, port, 0))
                return 0;
            ++epoch;
            event.notify();
            return epoch;
        });
        if (!own)
            return false;
        bool success = poll(30000, false, [&](Client &client) -> std::optional<bool> {
            if (epoch != own)
                return false;
            auto state = client.socket()->state();
            if (state == QAbstractSocket::ConnectedState)
                return true;
            if (state == QAbstractSocket::UnconnectedState)
                return false;
            return {};
        });
        if (!success)
            change([&](Client &client) { return epoch == own && client.close(); });
        return success;
    }
    Packet read(int id, int wait, int limit) {
        return poll(wait, Packet{}, [&](T &object) -> std::optional<Packet> {
            if constexpr (std::is_same_v<T, Datagram>) {
                if (object.localPort() < 0)
                    return Packet{};
                if (!object.socket()->hasPendingDatagrams())
                    return {};
                return object.read(-1, limit);
            } else {
                QTcpSocket *socket = nullptr;
                if constexpr (std::is_same_v<T, Server>)
                    socket = object.peer(id);
                else
                    socket = object.socket();
                if (!socket)
                    return Packet{};
                if (!socket->bytesAvailable() && socket->state() == QAbstractSocket::ConnectedState)
                    return {};
                if constexpr (std::is_same_v<T, Server>)
                    return object.read(id, -1, limit);
                else
                    return object.read(-1, limit);
            }
        });
    }
    bool write(int id, const QByteArray &data, int wait) {
        bool queued = false;
        return poll(wait, false, [&](T &object) -> std::optional<bool> {
            QTcpSocket *socket = nullptr;
            if constexpr (std::is_same_v<T, Server>)
                socket = object.peer(id);
            else
                socket = object.socket();
            if (!socket || socket->state() != QAbstractSocket::ConnectedState)
                return false;
            if (!queued) {
                if constexpr (std::is_same_v<T, Server>)
                    queued = object.write(id, data);
                else
                    queued = object.write(data);
                if (!queued)
                    return false;
            }
            if (wait == -1 || !socket->bytesToWrite())
                return true;
            return {};
        });
    }
};

template <class T> struct Device final : Port {
    std::shared_ptr<State<T>> state = std::make_shared<State<T>>();
    Device *clone() const override { return new Device(*this); }
    int localPort() override {
        return state->call([](T &s) { return s.localPort(); });
    }
};
using Listener = Device<Server>;
using Connection = Device<Client>;
using Channel = Device<Datagram>;

// Shared SDK members may deliver either endpoint in a registered family.
// Validate the dynamic type at every native boundary and hold a reference
// until the operation completes, including across a blocking read.
template <class T> std::shared_ptr<State<T>> state(Object *object) {
    auto *device = dynamic_cast<Device<T> *>(object);
    return device ? device->state : nullptr;
}
Object *received(Packet result, quint8 *ok) {
    if (ok)
        *ok = quint8(result.ok);
    return new Text(std::move(result.data));
}
} // namespace

extern "C" {
Object *e_transport_server() {
    return new Listener;
}
Object *e_transport_client() {
    return new Connection;
}
Object *e_transport_udp() {
    return new Channel;
}
i32 e_transport_listen(Object *object, i32 port) {
    auto channel = state<Server>(object);
    return channel && channel->change([&](Server &s) { return s.start(port); });
}
i32 e_transport_stop(Object *object) {
    auto channel = state<Server>(object);
    return channel && channel->change([](Server &s) { return s.stop(); });
}
i32 e_transport_accept(Object *object, i32 wait) {
    auto channel = state<Server>(object);
    return channel ? channel->accept(wait) : -1;
}
Object *e_transport_server_read(Object *object, i32 id, i32 wait, i32 limit, quint8 *ok) {
    auto channel = state<Server>(object);
    return received(channel ? channel->read(id, wait, limit) : Packet{}, ok);
}
i32 e_transport_server_write(Object *object, i32 id, Object *data, i32 wait) {
    auto channel = state<Server>(object);
    return channel && channel->write(id, bytes(data), wait);
}
i32 e_transport_drop(Object *object, i32 id) {
    auto channel = state<Server>(object);
    return channel && channel->call([&](Server &s) { return s.close(id); });
}
Object *e_transport_peer_name(Object *object, i32 id) {
    auto channel = state<Server>(object);
    return text(channel ? channel->call([&](Server &s) { return s.peerAddress(id); }) : QString{});
}
i32 e_transport_peer_port(Object *object, i32 id) {
    auto channel = state<Server>(object);
    return channel ? channel->call([&](Server &s) { return s.peerPort(id); }) : -1;
}
i32 e_transport_connect(Object *object, Object *ip, i32 port) {
    auto channel = state<Client>(object);
    return channel && channel->connect(str(ip), port);
}
i32 e_transport_disconnect(Object *object) {
    auto channel = state<Client>(object);
    return channel && channel->change([](Client &c) { return c.close(); });
}
Object *e_transport_client_read(Object *object, i32 wait, i32 limit, quint8 *ok) {
    auto channel = state<Client>(object);
    return received(channel ? channel->read(0, wait, limit) : Packet{}, ok);
}
i32 e_transport_client_write(Object *object, Object *data, i32 wait) {
    auto channel = state<Client>(object);
    return channel && channel->write(0, bytes(data), wait);
}
i32 e_transport_bind(Object *object, i32 port) {
    auto channel = state<Datagram>(object);
    return channel && channel->change([&](Datagram &s) { return s.open(port); });
}
i32 e_transport_unbind(Object *object) {
    auto channel = state<Datagram>(object);
    return channel && channel->change([](Datagram &s) { return s.close(); });
}
Object *e_transport_udp_read(Object *object, i32 wait, i32 limit, Object **ip, i32 *port, quint8 *ok) {
    auto channel = state<Datagram>(object);
    auto result = channel ? channel->read(0, wait, limit) : Packet{};
    if (result.ok) {
        replace(ip, result.address);
        if (port)
            *port = result.port;
    }
    return received(std::move(result), ok);
}
i32 e_transport_udp_write(Object *object, Object *ip, i32 port, Object *data, i32 wait) {
    auto channel = state<Datagram>(object);
    return channel && channel->call([&](Datagram &s) { return s.write(str(ip), port, bytes(data), wait); });
}
i32 e_transport_local_port(Object *object) {
    auto *endpoint = dynamic_cast<Port *>(object);
    return endpoint ? endpoint->localPort() : -1;
}
Object *e_transport_bytes(const void *slot, i32 type, quint8 *success) {
    bool ok = false;
    auto data = payload(readValue(slot, type), &ok);
    if (success)
        *success = quint8(ok);
    return new Text(std::move(data));
}
} // extern "C"
