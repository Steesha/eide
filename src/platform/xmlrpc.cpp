#include "../rt_array.hpp"
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

using namespace e::rt;
namespace {
// Exmlrpc exposes one text or binary argument and one result. Use standard
// XML-RPC string/base64 values over HTTP POST, without a private wire header.
constexpr int maxData = 4 * 1024 * 1024, maxBody = 8 * 1024 * 1024, maxHeader = 16 * 1024,
              maxQueued = 32 * 1024 * 1024;
constexpr int maxCalls = 128, maxClients = 128;
using Callback = void (*)(i32);
struct Value {
    QByteArray data;
    bool binary = false;
};
bool methodName(const QString &name) {
    static const QRegularExpression pattern(R"(\A[A-Za-z0-9_./:]{1,256}\z)");
    return pattern.match(name).hasMatch();
}
QByteArray encode(const Value &value, const QString &method = {}) {
    if (value.data.size() > maxData || (!method.isEmpty() && !methodName(method)))
        return {};
    QByteArray data;
    QXmlStreamWriter xml(&data);
    xml.writeStartDocument();
    xml.writeStartElement(method.isEmpty() ? "methodResponse" : "methodCall");
    if (!method.isEmpty())
        xml.writeTextElement("methodName", method);
    xml.writeStartElement("params");
    xml.writeStartElement("param");
    xml.writeStartElement("value");
    if (value.binary)
        xml.writeTextElement("base64", QString::fromLatin1(value.data.toBase64()));
    else {
        auto s = QString::fromUtf8(value.data);
        if (s.toUtf8() != value.data)
            return {};
        xml.writeTextElement("string", s);
    }
    xml.writeEndDocument();
    if (xml.hasError() || data.size() > maxBody)
        return {};
    // XML 1.0 normalizes literal CR before parsing, even inside a string.
    data.replace("\r", "&#13;");
    return data.size() <= maxBody ? data : QByteArray{};
}
class Decoder {
    using X = QXmlStreamReader;
    X xml;
    X::TokenType next(bool skipSpace = true) {
        while (!xml.atEnd()) {
            auto t = xml.readNext();
            if (t == X::Comment || (skipSpace && t == X::Characters && xml.isWhitespace()))
                continue;
            if (t == X::StartElement &&
                (!xml.attributes().isEmpty() || !xml.namespaceDeclarations().isEmpty() ||
                 !xml.namespaceUri().isEmpty()))
                return X::Invalid;
            // A DTD, processing instruction or entity reference is never a
            // valid step in this grammar. Do not skip over them.
            return t;
        }
        return X::Invalid;
    }
    bool tag(const char *name, X::TokenType kind = X::StartElement) {
        return next() == kind && xml.name() == QLatin1String(name);
    }
    X::TokenType content(QString &out) {
        for (;;) {
            auto t = next(false);
            if (t != X::Characters)
                return t;
            out += xml.text();
        }
    }

public:
    explicit Decoder(const QByteArray &data) : xml(data) { xml.setEntityExpansionLimit(0); }
    bool read(Value &value, QString *method) {
        const char *root = method ? "methodCall" : "methodResponse";
        if (next() != X::StartDocument || !tag(root))
            return false;
        if (method && (!tag("methodName") || content(*method) != X::EndElement || !methodName(*method)))
            return false;
        if (!tag("params") || !tag("param") || !tag("value"))
            return false;
        QString s;
        auto t = content(s);
        if (t == X::StartElement) {
            if (!s.trimmed().isEmpty())
                return false;
            s.clear();
            value.binary = xml.name() == QLatin1String("base64");
            if (!value.binary && xml.name() != QLatin1String("string"))
                return false;
            if (content(s) != X::EndElement || !tag("value", X::EndElement))
                return false;
        } else if (t == X::EndElement)
            value.binary = false; // implicit XML-RPC string
        else
            return false;
        if (!tag("param", X::EndElement) || !tag("params", X::EndElement) || !tag(root, X::EndElement) ||
            next() != X::EndDocument || xml.hasError())
            return false;
        if (value.binary) {
            auto result = QByteArray::fromBase64Encoding(s.simplified().remove(' ').toLatin1(),
                                                         QByteArray::AbortOnBase64DecodingErrors);
            if (!result)
                return false;
            value.data = std::move(result.decoded);
        } else
            value.data = s.toUtf8();
        return value.data.size() <= maxData;
    }
};
const QByteArray fault =
    "<?xml version=\"1.0\"?><methodResponse><fault><value><struct>"
    "<member><name>faultCode</name><value><int>-32602</int></value></member>"
    "<member><name>faultString</name><value><string>Expected one string or base64 value</string></value></member>"
    "</struct></value></fault></methodResponse>";
struct Packet {
    QByteArray body;
    bool close = false, asynchronous = false;
};
enum ReadStatus { Incomplete, Complete, Invalid };
ReadStatus packet(QByteArray &input, Packet &result, bool request) {
    int end = input.indexOf("\r\n\r\n");
    if (end < 0)
        return input.size() <= maxHeader ? Incomplete : Invalid;
    if (end > maxHeader)
        return Invalid;
    auto lines = input.left(end).split('\n');
    auto first = lines.takeFirst().trimmed().split(' ');
    auto http = first.value(request ? 2 : 0);
    if (http != "HTTP/1.1" && http != "HTTP/1.0")
        return Invalid;
    result.close = http == "HTTP/1.0";
    if (request) {
        if (first.size() != 3 || first[0] != "POST" || (first[1] != "/RPC2" && first[1] != "/"))
            return Invalid;
    } else if (first.value(1) != "200")
        return Invalid;
    int length = -1;
    for (auto &line : lines) {
        if (line.endsWith('\r'))
            line.chop(1);
        int colon = line.indexOf(':');
        if (colon < 1 || line.contains('\r') || line.contains('\0'))
            return Invalid;
        auto name = line.left(colon).toLower(), value = line.mid(colon + 1).trimmed().toLower();
        if (name.trimmed() != name || name == "transfer-encoding" || name == "upgrade" ||
            name == "content-encoding")
            return Invalid;
        if (name == "content-length") {
            if (length >= 0 || value.isEmpty() || value.size() > 8)
                return Invalid;
            length = 0;
            for (char digit : value) {
                if (digit < '0' || digit > '9')
                    return Invalid;
                length = length * 10 + (digit - '0');
            }
            if (length == 0 || length > maxBody)
                return Invalid;
        } else if (name == "content-type") {
            auto mime = value.split(';').first().trimmed();
            if (mime != "text/xml" && mime != "application/xml")
                return Invalid;
        } else if (name == "connection")
            result.close = value != "keep-alive";
        else if (name == "x-exmlrpc-async")
            result.asynchronous = value == "1";
    }
    if (length < 0)
        return Invalid;
    if (input.size() < end + 4 + length)
        return Incomplete;
    result.body = input.mid(end + 4, length);
    input.remove(0, end + 4 + length);
    return Complete;
}
bool writePacket(QTcpSocket *socket, const QByteArray &body, bool close = false, bool request = false,
                 bool async = false) {
    if (!socket || socket->state() != QTcpSocket::ConnectedState || body.isEmpty() ||
        socket->bytesToWrite() > maxBody)
        return false;
    QByteArray header = "HTTP/1.1 200 OK\r\n";
    if (request) {
        header = "POST /RPC2 HTTP/1.1\r\nHost: 127.0.0.1:" + QByteArray::number(socket->peerPort()) +
                 "\r\nUser-Agent: EasyLanguage-Exmlrpc/2.0\r\n";
        // Opt in to SDK handle-based replies for the outstanding request.
        if (async)
            header += "X-Exmlrpc-Async: 1\r\n";
    }
    header += close ? "Connection: close\r\n" : "Connection: keep-alive\r\n";
    header +=
        "Content-Type: text/xml; charset=utf-8\r\nContent-Length: " + QByteArray::number(body.size()) +
        "\r\n\r\n";
    return socket->write(header) == header.size() && socket->write(body) == body.size();
}

// Console applications don't run a GUI event loop. All sockets live on one
// dispatcher while user callbacks run outside it, including during sync calls.
struct Network {
    QThread thread;
    QObject *root = new QObject;
    Network() {
        root->moveToThread(&thread);
        QObject::connect(&thread, &QThread::finished, root, &QObject::deleteLater);
        thread.start();
    }
    ~Network() {
        thread.quit();
        thread.wait();
    }
    template <class F> void run(F f) {
        if (QThread::currentThread() == &thread)
            f();
        else
            QMetaObject::invokeMethod(root, f, Qt::BlockingQueuedConnection);
    }
};
std::shared_ptr<Network> network() {
    static auto instance = std::make_shared<Network>();
    return instance;
}
i32 number() {
    // Never pass an address to a 32-bit SDK slot.
    static std::atomic<quint32> serial{0};
    quint32 n;
    do
        n = ++serial & 0x7fffffffu;
    while (!n);
    return i32(n);
}
struct Message {
    i32 owner, id = number(), kind = -1, peer = 0;
    QString method, code;
    Value value;
    Message(i32 owner, i32 kind, i32 peer = 0) : owner(owner), kind(kind), peer(peer) {}
};
thread_local const Message *current = nullptr;

// Each endpoint owns the queue that invokes its procedure. A message is
// visible only to the current invocation on this thread and only by its id.
class Callbacks : public std::enable_shared_from_this<Callbacks> {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Message> queue;
    std::vector<std::thread> threads;
    size_t active = 0, limit;
    int size = 0;
    bool stopping = false;
    Callback invoke;
    void run() {
        std::unique_lock lock(mutex);
        for (;;) {
            changed.wait(lock, [&] { return stopping || !queue.empty(); });
            if (stopping)
                return;
            auto event = std::move(queue.front());
            queue.pop_front();
            ++active;
            lock.unlock();
            current = &event;
            invoke(event.id);
            current = nullptr;
            lock.lock();
            size -= event.value.data.size();
            --active;
        }
    }
    bool addThread() {
        try {
            threads.emplace_back([self = shared_from_this()] { self->run(); });
        } catch (const std::system_error &) {
            return false;
        }
        return true;
    }

public:
    Callbacks(Callback invoke, int maximum) : limit(size_t(maximum)), invoke(invoke) {}
    static std::shared_ptr<Callbacks> start(Callback invoke, int minimum = 1, int maximum = 1) {
        auto pool = std::make_shared<Callbacks>(invoke, maximum);
        for (int i = 0; i < minimum; ++i)
            if (!pool->addThread()) {
                pool->stop();
                return {};
            }
        return pool;
    }
    bool push(Message event) {
        std::lock_guard lock(mutex);
        if (stopping || queue.size() >= maxCalls || event.value.data.size() > maxQueued - size)
            return false;
        size += event.value.data.size();
        queue.emplace_back(std::move(event));
        if (threads.size() < limit && queue.size() + active > threads.size())
            addThread();
        changed.notify_one();
        return true;
    }
    void stop() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
            queue.clear();
        }
        changed.notify_all();
        for (auto &thread : threads) {
            if (thread.get_id() == std::this_thread::get_id())
                thread.detach();
            else
                thread.join();
        }
    }
};

void retire(QTcpSocket *socket, bool flush = false) {
    QObject::disconnect(socket, nullptr, nullptr, nullptr);
    if (flush && socket->state() == QTcpSocket::ConnectedState) {
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        QTimer::singleShot(5000, socket, &QObject::deleteLater);
        socket->disconnectFromHost();
    } else {
        socket->abort();
        socket->deleteLater();
    }
}
struct Endpoint {
    const i32 owner = number();
    std::shared_ptr<Network> io = network();
    std::shared_ptr<Callbacks> callbacks;
    const Message *message(i32 id) const {
        return current && current->owner == owner && current->id == id ? current : nullptr;
    }
    template <class F> i32 call(F f) {
        i32 answer = 0;
        io->run([&] { answer = f(); });
        return answer;
    }
};
struct Server : Endpoint {
    struct Peer {
        QTcpSocket *socket = nullptr;
        QTimer *deadline = nullptr;
        QByteArray input;
        QString code;
        bool asynchronous = false, close = false;
    };
    QTcpServer *listener = nullptr;
    QMap<i32, Peer> peers;
    int minimum = 5, maximum = 20;
    ~Server() { stop(); }
    void drop(i32 handle, bool notify = true, bool flush = false) {
        auto peer = peers.take(handle);
        if (!peer.socket)
            return;
        peer.deadline->stop();
        retire(peer.socket, flush);
        if (notify)
            callbacks->push({owner, 1, handle});
    }
    void receive(i32 handle) {
        auto it = peers.find(handle);
        if (it == peers.end() || !it->code.isEmpty())
            return;
        auto &peer = it.value();
        peer.input += peer.socket->read(maxHeader + 4 + maxBody - peer.input.size());
        Packet frame;
        auto status = packet(peer.input, frame, true);
        if (status == Invalid)
            return drop(handle);
        if (status == Incomplete) {
            if (!peer.input.isEmpty() && !peer.deadline->isActive())
                peer.deadline->start(30000);
            return;
        }
        Message request(owner, 2, handle);
        if (!Decoder(frame.body).read(request.value, &request.method)) {
            writePacket(peer.socket, fault, true);
            return drop(handle, true, true);
        }
        peer.code = request.code = "rpc-" + QString::number(request.id);
        peer.asynchronous = frame.asynchronous;
        peer.close = frame.close;
        peer.deadline->start(30000);
        if (!callbacks->push(std::move(request)))
            drop(handle);
    }
    void accept() {
        while (listener->hasPendingConnections()) {
            auto socket = listener->nextPendingConnection();
            if (!socket)
                break;
            if (!socket->peerAddress().isLoopback() || peers.size() >= maxClients) {
                retire(socket);
                continue;
            }
            socket->setParent(io->root);
            socket->setReadBufferSize(maxHeader + 4 + maxBody);
            socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            auto handle = number();
            auto &peer = peers[handle];
            peer.socket = socket;
            peer.deadline = new QTimer(socket);
            peer.deadline->setSingleShot(true);
            QObject::connect(peer.deadline, &QTimer::timeout, socket, [this, handle] { drop(handle); });
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, handle] { receive(handle); });
            QObject::connect(socket, &QTcpSocket::disconnected, socket, [this, handle] { drop(handle); });
            if (!callbacks->push({owner, 0, handle})) {
                drop(handle, false);
                continue;
            }
            receive(handle);
        }
    }
    bool start(i32 port, Callback entry, bool serial) {
        if (listener || port < 0 || port > 65535 || !entry)
            return false;
        auto server = std::make_unique<QTcpServer>(io->root);
        server->setProxy(QNetworkProxy::NoProxy);
        if (!server->listen(QHostAddress::LocalHost, quint16(port)))
            return false;
        callbacks = Callbacks::start(entry, serial ? 1 : minimum, serial ? 1 : maximum);
        if (!callbacks)
            return false;
        listener = server.release();
        QObject::connect(listener, &QTcpServer::newConnection, listener, [this] { accept(); });
        return true;
    }
    void stop() {
        std::shared_ptr<Callbacks> jobs;
        io->run([&] {
            if (!listener)
                return;
            listener->close();
            delete listener;
            listener = nullptr;
            while (!peers.isEmpty())
                drop(peers.firstKey(), false);
            jobs = std::move(callbacks);
        });
        // A callback may itself be making an RPC call. Never join it on
        // the socket dispatcher, or while holding a lock it needs.
        if (jobs)
            jobs->stop();
    }
    bool reply(const QString &destination, const QByteArray &body, const Message *caller) {
        if (destination.isEmpty() || body.isEmpty())
            return false;
        bool byHandle = false;
        int key = destination.toInt(&byHandle);
        for (auto it = peers.begin(); it != peers.end(); ++it) {
            if (it->code.isEmpty())
                continue;
            if (byHandle) {
                if (it.key() != key || !it->asynchronous)
                    continue;
                if (caller && caller->owner == owner && caller->kind == 2 && caller->peer == key &&
                    caller->code != it->code)
                    return false;
            } else if (it->code != destination)
                continue;
            key = it.key();
            bool ok = writePacket(it->socket, body, it->close);
            if (!ok || it->close)
                drop(key, true, ok);
            else {
                it->code.clear();
                it->deadline->stop();
                // Keep HTTP responses ordered even with parallel callbacks
                // for different clients and pipelined requests on one socket.
                receive(key);
            }
            return ok;
        }
        return false;
    }
};

struct Pending {
    QSemaphore ready;
    Value result;
    bool ok = false;
};
struct Client : Endpoint {
    QTcpSocket *socket = nullptr;
    std::shared_ptr<Pending> waiting;
    int outstanding = 0;
    QByteArray input;
    QString method;
    ~Client() { stop(); }
    void close(bool notify) {
        if (!socket)
            return;
        retire(socket);
        socket = nullptr;
        input.clear();
        outstanding = 0;
        if (waiting) {
            waiting->ready.release();
            waiting.reset();
        }
        if (notify && callbacks)
            callbacks->push({owner, 0});
    }
    void stop() {
        std::shared_ptr<Callbacks> jobs;
        io->run([&] {
            close(false);
            jobs = std::move(callbacks);
        });
        if (jobs)
            jobs->stop();
    }
    void receive() {
        while (socket) {
            input += socket->read(maxHeader + 4 + maxBody - input.size());
            Packet frame;
            auto status = packet(input, frame, false);
            if (status == Incomplete)
                return;
            Value value;
            if (status == Invalid || (!waiting && !outstanding) ||
                !Decoder(frame.body).read(value, nullptr))
                return close(true);
            if (waiting) {
                waiting->result = std::move(value);
                waiting->ok = true;
                waiting->ready.release();
                waiting.reset();
            } else {
                --outstanding;
                Message result(owner, 1);
                result.value = std::move(value);
                if (!callbacks->push(std::move(result)))
                    return close(true);
            }
            if (frame.close)
                return close(true);
        }
    }
    bool start(i32 port, const QString &address, bool sync, Callback entry) {
        if (port < 1 || port > 65535 || (!sync && !entry) ||
            (address != "127.0.0.1" && address.compare("localhost", Qt::CaseInsensitive)))
            return false;
        std::shared_ptr<Callbacks> previous;
        auto ok = call([&] {
            if (socket)
                return false;
            previous = std::move(callbacks);
            auto peer = std::make_unique<QTcpSocket>(io->root);
            peer->setProxy(QNetworkProxy::NoProxy);
            peer->connectToHost(QHostAddress::LocalHost, quint16(port));
            if (!peer->waitForConnected(2000))
                return false;
            if (!sync && !(callbacks = Callbacks::start(entry)))
                return false;
            socket = peer.release();
            socket->setReadBufferSize(maxHeader + 4 + maxBody);
            socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this] { receive(); });
            QObject::connect(socket, &QTcpSocket::disconnected, socket, [this] { close(true); });
            return true;
        });
        if (previous)
            previous->stop();
        return ok;
    }
    bool request(const Value &value, const std::shared_ptr<Pending> &sync = {}) {
        return call([&] {
            if (!socket || waiting || bool(callbacks) == bool(sync) || outstanding >= maxCalls)
                return false;
            auto name = method.isEmpty() ? (value.binary ? QStringLiteral("Exmlrpc.binary")
                                                         : QStringLiteral("Exmlrpc.text"))
                                         : method;
            auto body = encode(value, name);
            if (body.isEmpty())
                return false;
            if (!writePacket(socket, body, false, true, !sync)) {
                close(true);
                return false;
            }
            if (sync)
                waiting = sync;
            else
                ++outstanding;
            return true;
        });
    }
    i32 send(const Value &value, Object **result, i32 timeout) {
        if (!result || timeout < 0)
            return -1;
        auto sync = std::make_shared<Pending>();
        if (!request(value, sync))
            return -1;
        if (!sync->ready.tryAcquire(1, timeout)) {
            // Never match a late response with the next request.
            io->run([&] {
                if (waiting == sync)
                    close(false);
            });
            return 0;
        }
        if (!sync->ok || sync->result.binary != value.binary)
            return -1;
        auto next = new Text(std::move(sync->result.data));
        release(*result);
        *result = next;
        return 1;
    }
};

template <class T> struct Device : NativeObject {
    std::shared_ptr<T> state = std::make_shared<T>();
    Device *clone() const override { return new Device(*this); }
};
using Service = Device<Server>;
using Caller = Device<Client>;

bool readResult(const Endpoint &endpoint, i32 id, Object **data, bool binary, Object **code = nullptr) {
    auto message = endpoint.message(id);
    if (!message || !data || message->kind != (code ? 2 : 1) || message->value.binary != binary)
        return false;
    if (code)
        replace(code, message->code);
    auto next = new Text(message->value.data);
    release(*data);
    *data = next;
    return true;
}
} // namespace

extern "C" {
Object *e_os_rpc_server_new() {
    return new Service;
}
Object *e_os_rpc_client_new() {
    return new Caller;
}
i32 e_os_rpc_listen(Service *o, i32 port, Callback callback, i32 serial) {
    auto &s = *o->state;
    return s.call([&] { return s.start(port, callback, serial); });
}
void e_os_rpc_stop(Service *o) {
    o->state->stop();
}
i32 e_os_rpc_pool(Service *o, i32 minimum, i32 maximum) {
    auto &s = *o->state;
    return s.call([&] {
        if (s.listener || minimum < 1 || maximum < minimum || maximum > 64)
            return false;
        s.minimum = minimum;
        s.maximum = maximum;
        return true;
    });
}
i32 e_os_rpc_request_text(Service *o, i32 id, Object **code, Object **data) {
    return code && readResult(*o->state, id, data, false, code);
}
i32 e_os_rpc_request_binary(Service *o, i32 id, Object **code, Object **data) {
    return code && readResult(*o->state, id, data, true, code);
}
i32 e_os_rpc_reply(Service *o, Object *to, Object *value, i32 binary) {
    auto &s = *o->state;
    auto body = encode({bytes(value), bool(binary)});
    auto target = str(to);
    auto caller = current;
    return s.call([&] { return s.reply(target, body, caller); });
}
i32 e_os_rpc_peer(Service *o, i32 id, i32 *out) {
    auto event = o->state->message(id);
    if (!event || !out)
        return 0;
    *out = event->peer;
    return 1;
}
i32 e_os_rpc_peer_ip(Service *o, i32 handle, Object **out) {
    auto &s = *o->state;
    if (!out || (!s.call([&] { return s.peers.contains(handle); }) &&
                 !(current && current->owner == s.owner && current->peer == handle)))
        return 0;
    replace(out, QStringLiteral("127.0.0.1"));
    return 1;
}
i32 e_os_rpc_count(Service *o) {
    auto &s = *o->state;
    return s.call([&] { return s.peers.size(); });
}
i32 e_os_rpc_peers(Service *o, Array *out) {
    if (!out || out->managed)
        return 0;
    auto &s = *o->state;
    return s.call([&] {
        i32 count = s.peers.size();
        out->resize(false, 1, &count);
        size_t i = 0;
        for (auto it = s.peers.cbegin(); it != s.peers.cend(); ++it)
            out->data[i++].value = it.key();
        return s.listener != nullptr;
    });
}
void e_os_rpc_drop(Service *o, i32 handle) {
    auto &s = *o->state;
    s.io->run([&] { s.drop(handle); });
}
i32 e_os_rpc_server_kind(Service *o, i32 id) {
    auto e = o->state->message(id);
    return e ? e->kind : -1;
}
i32 e_os_rpc_port(Service *o) {
    auto &s = *o->state;
    return s.call([&] { return s.listener ? s.listener->serverPort() : 0; });
}
Object *e_os_rpc_method(Service *o, i32 id) {
    auto event = o->state->message(id);
    return text(event ? event->method : QString{});
}
i32 e_os_rpc_connect(Caller *o, i32 port, Object *address, i32 sync, Callback entry) {
    return o->state->start(port, str(address), sync, entry);
}
void e_os_rpc_disconnect(Caller *o) {
    o->state->stop();
}
i32 e_os_rpc_sync_text(Caller *o, Object *data, Object **result, i32 timeout) {
    return o->state->send({bytes(data), false}, result, timeout);
}
i32 e_os_rpc_sync_binary(Caller *o, Object *data, Object **result, i32 timeout) {
    return o->state->send({bytes(data), true}, result, timeout);
}
i32 e_os_rpc_async(Caller *o, Object *data, i32 binary) {
    return o->state->request({bytes(data), bool(binary)});
}
i32 e_os_rpc_result_text(Caller *o, i32 id, Object **out) {
    return readResult(*o->state, id, out, false);
}
i32 e_os_rpc_result_binary(Caller *o, i32 id, Object **out) {
    return readResult(*o->state, id, out, true);
}
i32 e_os_rpc_client_kind(Caller *o, i32 id) {
    auto event = o->state->message(id);
    return event ? event->kind : -1;
}
i32 e_os_rpc_set_method(Caller *o, Object *name) {
    auto method = str(name);
    if (!method.isEmpty() && !methodName(method))
        return 0;
    auto &s = *o->state;
    s.io->run([&] { s.method = method; });
    return 1;
}
} // extern "C"
