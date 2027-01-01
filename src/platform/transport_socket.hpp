#pragma once
#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QUdpSocket>

namespace e::rt::transport {
// All endpoints live in the creating thread. The native Qt pointers are
// borrowed by the UI layer for signal connections. Never pass them to .ecc.
// Waits use the SDK units: -1 polls, 0 waits indefinitely, >0 is milliseconds.
struct Packet {
    QByteArray data;
    QString address;
    int port = -1;
    bool ok = false;
};
QByteArray payload(const QVariant &value, bool *ok = nullptr);

class Server final {
    QTcpServer listener_;
    QHash<int, QPointer<QTcpSocket>> clients_;
    void prune();

public:
    Server();
    ~Server();
    QTcpServer *listener() { return &listener_; }
    QTcpSocket *peer(int id) const;
    bool start(int port);
    bool stop();
    int localPort() const;
    int accept(int wait = -1);
    Packet read(int id, int wait = -1, int limit = 20480);
    bool write(int id, const QByteArray &data, int wait = -1);
    bool close(int id);
    QString peerAddress(int id) const;
    int peerPort(int id) const;
};
class Client final {
    QTcpSocket socket_;

public:
    Client();
    QTcpSocket *socket() { return &socket_; }
    bool connect(const QString &address, int port, int timeout = 30000);
    bool close();
    int localPort() const;
    Packet read(int wait = -1, int limit = 20480);
    bool write(const QByteArray &data, int wait = -1);
};
class Datagram final {
    QUdpSocket socket_;

public:
    Datagram();
    QUdpSocket *socket() { return &socket_; }
    bool open(int port = 0);
    bool close();
    int localPort() const;
    Packet read(int wait = -1, int limit = 20480);
    bool write(const QString &address, int port, const QByteArray &data, int wait = -1);
};
} // namespace e::rt::transport
