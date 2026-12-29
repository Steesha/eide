#pragma once
#include "port_test.hpp"
#include <QTcpServer>
#include <QTcpSocket>
#include <QSemaphore>
#include <QThread>
#include <atomic>

namespace e::test {
// Synthetic data served on an ephemeral IPv4 loopback port. No external host,
// filesystem path, credentials or uploaded request body is used by this fixture.
class LocalOrigin final:public QThread {
    QSemaphore ready;
    quint16 port=0;
    QMap<Bytes,int> requests;
    void respond(QTcpSocket *socket,const Bytes &request) {
        auto path=request.split(' ').value(1);
        const int visit=++requests[path];
        Bytes data=Bytes("abcdefgh").repeated(1024);
        int offset=0;
        for(auto line:request.toLower().split('\n')) {
            line=line.trimmed();
            if(line.startsWith("range: bytes=")) offset=line.mid(13).split('-').value(0).toInt();
        }
        Bytes status="200 OK",headers;
        if(path=="/bytes") data=Bytes::fromHex("410042ff");
        if(path=="/empty") {status="204 No Content";data.clear();}
        if(path=="/fail") {status="404 Not Found";data="error";}
        if(path=="/redirect") {status="302 Found";headers+="Location: /bytes\r\n";data.clear();}
        if(path=="/retry" && visit==1) {status="503 Service Unavailable";data.clear();}
        if(path=="/changed" && visit>1) data[0]='X';
        if(path!="/changed") headers+=path=="/etag" && visit>1?"ETag: \"second\"\r\n":"ETag: \"first\"\r\n";
        if(offset>0 && offset<data.size()) {
            ++ranges;
            status="206 Partial Content";
            headers+="Content-Range: bytes "+Bytes::number(path=="/invalid"?offset+1:offset)+"-8191/8192\r\n";
            data.remove(0,offset);
        }
        Bytes response="HTTP/1.1 "+status+"\r\n"+headers+"Connection: close\r\nContent-Length: "+
            Bytes::number(data.size())+"\r\n\r\n";
        if(path=="/short") data.truncate(8);
        socket->write(response+data);
        socket->disconnectFromHost();
    }
    void run() override {
        QTcpServer server;
        if(server.listen(QHostAddress::LocalHost,0)) port=server.serverPort();
        connect(&server,&QTcpServer::newConnection,&server,[&] {
            while(auto socket=server.nextPendingConnection()) {
                connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
                auto receive=[this,socket] {
                    if(socket->bytesAvailable()>16384) {socket->abort();return;}
                    auto header=socket->peek(16384);
                    if(header.contains("\r\n\r\n")) respond(socket,socket->readAll());
                };
                connect(socket,&QTcpSocket::readyRead,socket,receive);
                receive();
            }
        });
        ready.release();
        if(port) exec();
    }
public:
    std::atomic<int> ranges{0};
    LocalOrigin(){start();ready.acquire();}
    ~LocalOrigin() override {quit();wait();}
    Str address() const {
        require(port>0,"无法建立合成下载回环源");
        return "http://127.0.0.1:"+Str::number(port);
    }
};
} // namespace e::test
