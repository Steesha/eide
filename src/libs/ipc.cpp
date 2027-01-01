#include "../rt.hpp"
#include <QLocalServer>
#include <QLocalSocket>
#include <QtEndian>
#include <cerrno>
#include <cstring>
#include <limits>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace e::rt;
namespace {
// The caller supplies a logical name, never a socket path, host or address.
// Only the fixed-length, per-user name reaches the OS.
QString ipcName(const QString &name, char kind) {
    if (name.isEmpty() || name.contains(QChar::Null) || name.contains('/') || name.contains('\\'))
        return {};
#ifdef Q_OS_WIN
    auto owner = QDir::homePath().toCaseFolded().toUtf8();
#else
    auto owner = QByteArray::number(qulonglong(geteuid()));
#endif
    auto key =
        owner + ':' + kind + ':' + name.normalized(QString::NormalizationForm_C).toCaseFolded().toUtf8();
    return "ecc-" +
           QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).toHex().left(32));
}
QString socketPath(const QString &name, bool mail) {
    auto key = ipcName(name, mail ? 'm' : 'p');
    if (key.isEmpty())
        return {};
#ifdef Q_OS_WIN
    return key;
#else
    // A short parent path also fits Darwin's sockaddr_un. Reject symlinks
    // and directories accessible to other accounts.
    auto dir = QString("/tmp/ecc-%1").arg(qulonglong(geteuid()));
    auto path = QFile::encodeName(dir);
    struct stat info{};
    if ((mkdir(path.constData(), 0700) && errno != EEXIST) || lstat(path.constData(), &info) ||
        !S_ISDIR(info.st_mode) || info.st_uid != geteuid() || (info.st_mode & 0077))
        return {};
    return dir + '/' + key;
#endif
}
void output(Object **out, QByteArray bytes) {
    auto next = new Text(std::move(bytes));
    release(*out);
    *out = next;
}

// Keep all Qt local-socket operations on one event loop. Listening and
// reading may block the caller, including a console app with no main loop.
// The worker never waits for another endpoint to read.
struct Worker {
    QThread thread;
    QObject *context = new QObject;
    Worker() {
        context->moveToThread(&thread);
        QObject::connect(&thread, &QThread::finished, context, &QObject::deleteLater);
        thread.start();
    }
    ~Worker() {
        thread.quit();
        thread.wait();
    }
    template <class F> void run(F f) {
        if (QThread::currentThread() == &thread)
            f();
        else
            QMetaObject::invokeMethod(context, f, Qt::BlockingQueuedConnection);
    }
};
std::shared_ptr<Worker> worker() {
    static auto instance = std::make_shared<Worker>();
    return instance;
}
constexpr int mailLimit = 424;
struct Channel {
    const bool mail, server;
    std::shared_ptr<Worker> io = worker();
    // The following three Qt objects are accessed on the worker only.
    QObject *context = nullptr;
    QLocalServer *listener = nullptr;
    QLocalSocket *peer = nullptr;
    QMutex mutex;
    QWaitCondition changed;
    QQueue<QByteArray> packets;
    bool connected = false, closed = false, writing = false;
    explicit Channel(bool mail, bool server) : mail(mail), server(server) {
        io->run([&] { context = new QObject(io->context); });
    }
    ~Channel() { close(); }
    void close() {
        {
            QMutexLocker lock(&mutex);
            if (closed)
                return;
            closed = true;
            changed.wakeAll();
        }
        io->run([&] {
            if (listener)
                listener->close();
            delete context;
            context = nullptr;
            listener = nullptr;
            peer = nullptr;
        });
    }
    void disconnect() {
        io->run([&] {
            auto socket = peer;
            peer = nullptr;
            if (socket) {
                socket->abort();
                socket->deleteLater();
            }
            QMutexLocker lock(&mutex);
            connected = writing = false;
            packets.clear();
            changed.wakeAll();
        });
    }
    // A length prefix preserves a separate datagram per SDK write even
    // when the OS combines writes or splits a large message across reads.
    void receive(QLocalSocket *socket) {
        while (socket->bytesAvailable() >= 4) {
            auto header = socket->peek(4);
            if (header.size() != 4)
                break;
            quint32 size = qFromLittleEndian<quint32>(header.constData());
            if (size > quint32(std::numeric_limits<int>::max() - 4) || (mail && size >= mailLimit)) {
                socket->abort();
                return;
            }
            if (socket->bytesAvailable() < qint64(size) + 4)
                break;
            socket->read(4);
            auto packet = socket->read(size);
            if (quint32(packet.size()) != size) {
                socket->abort();
                return;
            }
            QMutexLocker lock(&mutex);
            packets.enqueue(std::move(packet));
            changed.wakeAll();
        }
    }
    void attach(QLocalSocket *socket) {
        socket->setParent(context);
        bool single = !mail || !server;
        if (single && peer) {
            socket->abort();
            socket->deleteLater();
            return;
        }
        if (single)
            peer = socket;
        QObject::connect(socket, &QLocalSocket::readyRead, context, [this, socket] { receive(socket); });
        QObject::connect(socket, &QLocalSocket::bytesWritten, context, [this, socket](qint64) {
            if (peer != socket || socket->bytesToWrite())
                return;
            QMutexLocker lock(&mutex);
            writing = false;
            changed.wakeAll();
        });
        QObject::connect(socket, &QLocalSocket::disconnected, context, [this, socket] {
            if (peer == socket) {
                peer = nullptr;
                QMutexLocker lock(&mutex);
                connected = writing = false;
                changed.wakeAll();
            }
            socket->deleteLater();
        });
        if (single) {
            QMutexLocker lock(&mutex);
            connected = true;
            changed.wakeAll();
        }
        receive(socket);
    }
    bool start(const QString &path) {
        bool ok = false;
        io->run([&] {
            listener = new QLocalServer(context);
#ifdef Q_OS_WIN
            listener->setSocketOptions(QLocalServer::UserAccessOption);
#else
            // In a private directory bind must fail if another server
            // already owns this name. Do not unlink a live socket.
            listener->setSocketOptions(QLocalServer::NoOptions);
#endif
            QObject::connect(listener, &QLocalServer::newConnection, context, [this] {
                while (auto socket = listener->nextPendingConnection())
                    attach(socket);
            });
            ok = listener->listen(path);
        });
        return ok;
    }
    bool connect(const QString &path, i32 timeout) {
        QElapsedTimer elapsed;
        elapsed.start();
        do {
            bool ok = false;
            io->run([&] {
                auto socket = new QLocalSocket(context);
                socket->connectToServer(path);
                if (socket->state() == QLocalSocket::ConnectedState ||
                    (socket->state() == QLocalSocket::ConnectingState && socket->waitForConnected(0))) {
                    attach(socket);
                    ok = true;
                } else
                    delete socket;
            });
            if (ok)
                return true;
            auto left = timeout - elapsed.elapsed();
            if (timeout >= 0 && left <= 0)
                break;
            QThread::msleep(timeout < 0 ? 10 : qMin<qint64>(10, left));
        } while (true);
        return false;
    }
    bool listen() {
        QMutexLocker lock(&mutex);
        if (!server)
            return false;
        while (!closed && !connected && packets.isEmpty())
            changed.wait(&mutex);
        return !closed;
    }
    bool read(Object **out) {
        QMutexLocker lock(&mutex);
        while (!closed && packets.isEmpty()) {
            if (mail) {
                if (!changed.wait(&mutex, 100))
                    return false;
            } else {
                if (!connected)
                    return false;
                changed.wait(&mutex);
            }
        }
        if (closed)
            return false;
        output(out, packets.dequeue());
        return true;
    }
    bool write(const QByteArray &bytes) {
        if (bytes.size() > std::numeric_limits<int>::max() - 4 || (mail && bytes.size() >= mailLimit))
            return false;
        QByteArray frame(4, Qt::Uninitialized);
        qToLittleEndian<quint32>(bytes.size(), frame.data());
        frame += bytes;
        bool ok = false;
        io->run([&] {
            auto socket = peer;
            if (!socket || socket->state() != QLocalSocket::ConnectedState)
                return;
            if (socket->write(frame) != frame.size())
                return;
            socket->flush();
            QMutexLocker lock(&mutex);
            writing = socket->bytesToWrite() > 0;
            ok = true;
        });
        QMutexLocker lock(&mutex);
        while (ok && writing && connected && !closed)
            changed.wait(&mutex);
        return ok && !closed && connected;
    }
};

std::shared_ptr<Channel> makeChannel(const QString &name, bool mail, bool server, i32 timeout = 0) {
    auto path = socketPath(name, mail);
    if (path.isEmpty() || timeout < -1)
        return {};
    auto channel = std::make_shared<Channel>(mail, server);
    if (server ? channel->start(path) : channel->connect(path, timeout))
        return channel;
    return {};
}
struct Pipes {
    QMutex mutex;
    QHash<i32, std::shared_ptr<Channel>> channels;
    i32 next = 0;
    i32 add(std::shared_ptr<Channel> channel) {
        if (!channel)
            return 0;
        QMutexLocker lock(&mutex);
        do {
            if (next == std::numeric_limits<i32>::max())
                next = 0;
            ++next;
        } while (channels.contains(next));
        channels.insert(next, std::move(channel));
        return next;
    }
    std::shared_ptr<Channel> get(i32 handle, bool take = false) {
        QMutexLocker lock(&mutex);
        return take ? channels.take(handle) : channels.value(handle);
    }
};
Pipes &pipes() {
    static Pipes instances;
    return instances;
}
struct Mail : NativeObject {
    std::shared_ptr<Channel> channel;
    Mail *clone() const override {
        auto copy = new Mail;
        copy->channel = std::atomic_load(&channel);
        return copy;
    }
};

#ifdef Q_OS_WIN
// A Windows QFile handle need not be a CRT descriptor. Keep one native
// handle for identity checks, extension and local file-backed views.
bool localDrive(const QString &path) {
    auto absolute = QDir::fromNativeSeparators(QFileInfo(path).absoluteFilePath());
    if (absolute.size() < 3 || absolute.mid(1, 2) != ":/" || absolute.mid(2).contains(':'))
        return false;
    auto root = QDir::toNativeSeparators(absolute.left(3)).toStdWString();
    auto kind = GetDriveTypeW(root.c_str());
    return kind == DRIVE_FIXED || kind == DRIVE_REMOVABLE || kind == DRIVE_RAMDISK;
}
struct LocalFile {
    HANDLE handle = INVALID_HANDLE_VALUE;
    LocalFile() = default;
    LocalFile(const LocalFile &) = delete;
    LocalFile &operator=(const LocalFile &) = delete;
    ~LocalFile() {
        if (handle != INVALID_HANDLE_VALUE)
            CloseHandle(handle);
    }
    bool open(const QString &path, bool create) {
        if (!localDrive(path))
            return false;
        auto native = QDir::toNativeSeparators(path).toStdWString();
        handle = CreateFileW(native.c_str(), GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             create ? OPEN_ALWAYS : OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        return handle != INVALID_HANDLE_VALUE;
    }
    i64 size() const {
        LARGE_INTEGER n{};
        return GetFileSizeEx(handle, &n) ? n.QuadPart : -1;
    }
    bool resize(i64 n) {
        LARGE_INTEGER end{};
        end.QuadPart = n;
        return SetFilePointerEx(handle, end, nullptr, FILE_BEGIN) && SetEndOfFile(handle);
    }
    uchar *map(i64 offset, i64 count) {
        if (quint64(count) > std::numeric_limits<SIZE_T>::max())
            return nullptr;
        HANDLE section = CreateFileMappingW(handle, nullptr, PAGE_READWRITE, 0, 0, nullptr);
        if (!section)
            return nullptr;
        auto data =
            MapViewOfFile(section, FILE_MAP_WRITE, DWORD(offset >> 32), DWORD(offset), SIZE_T(count));
        CloseHandle(section);
        return static_cast<uchar *>(data);
    }
    bool unmap(uchar *data) { return UnmapViewOfFile(data) != 0; }
};
#else
using LocalFile = QFile;
#endif

// Each participant maps the same local file, never another process's
// address. A short-lived shared registration carries the canonical path,
// declared extent and file identity so replacement files are rejected.
struct Backing {
    struct Header {
        quint32 version, length;
        qint64 size;
        quint64 volume, index;
    };
    static constexpr quint32 version = 1;
    static constexpr int maxPath = 128 * 1024;
    LocalFile file;
    std::unique_ptr<QSharedMemory> registration;
    i64 size = 0;
    quint64 volume = 0, index = 0;
    bool disk(const QString &path, bool create) {
        if (path.isEmpty() || path.contains(QChar::Null) || path.startsWith("//") ||
            path.startsWith("\\\\"))
            return false;
#ifdef Q_OS_WIN
        if (!file.open(path, create))
            return false;
        BY_HANDLE_FILE_INFORMATION info{};
        if (GetFileType(file.handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(file.handle, &info) ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            return false;
        volume = info.dwVolumeSerialNumber;
        index = quint64(info.nFileIndexHigh) << 32 | info.nFileIndexLow;
#else
        if (path.startsWith("/proc/") || path.startsWith("/sys/") || path.startsWith("/dev/"))
            return false;
        const int flags = O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (create ? O_CREAT : 0);
        int fd = ::open(QFile::encodeName(path).constData(), flags, 0600);
        if (fd < 0)
            return false;
        struct stat info{};
        if (fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
            !file.open(fd, QIODevice::ReadWrite, QFileDevice::AutoCloseHandle)) {
            ::close(fd);
            return false;
        }
        volume = info.st_dev;
        index = info.st_ino;
#endif
        return true;
    }
    bool create(const QString &filename, bool fresh, i64 requested, const QString &name) {
        if (filename.isEmpty() || filename.contains(QChar::Null) || filename.startsWith("//") ||
            filename.startsWith("\\\\") || requested < 0 || (fresh && !requested))
            return false;
#ifdef Q_OS_WIN
        if (!localDrive(filename))
            return false;
#endif
        QFileInfo info(filename);
        auto directory = info.dir().canonicalPath();
        if (directory.isEmpty() || info.fileName().isEmpty())
            return false;
        auto path = QDir(directory).filePath(info.fileName());
        auto encoded = path.toUtf8();
        if (!name.isEmpty()) {
            auto key = ipcName(name, 'f');
            if (key.isEmpty() || encoded.size() > maxPath)
                return false;
            registration = std::make_unique<QSharedMemory>(key);
            if (!registration->create(int(sizeof(Header)) + encoded.size()))
                return false;
        }
        if (!disk(path, fresh))
            return false;
        size = requested ? requested : file.size();
        if (size <= 0 || ((fresh || file.size() < size) && !file.resize(size)))
            return false;
        if (registration) {
            if (!registration->lock())
                return false;
            auto dst = static_cast<char *>(registration->data());
            Header header{version, quint32(encoded.size()), size, volume, index};
            std::memcpy(dst, &header, sizeof(header));
            std::memcpy(dst + sizeof(header), encoded.constData(), encoded.size());
            registration->unlock();
        }
        return true;
    }
    bool open(const QString &name) {
        auto key = ipcName(name, 'f');
        if (key.isEmpty())
            return false;
        registration = std::make_unique<QSharedMemory>(key);
        if (!registration->attach(QSharedMemory::ReadOnly) || registration->size() < int(sizeof(Header)) ||
            !registration->lock())
            return false;
        Header header{};
        const auto src = static_cast<const char *>(registration->constData());
        std::memcpy(&header, src, sizeof(header));
        QString path;
        if (header.version == version && header.size > 0 && header.length <= maxPath &&
            header.length <= registration->size() - sizeof(header))
            path = QString::fromUtf8(src + sizeof(header), int(header.length));
        registration->unlock();
        if (path.isEmpty() || !QDir::isAbsolutePath(path) || !disk(path, false) || index != header.index ||
            volume != header.volume || file.size() < header.size)
            return false;
        size = header.size;
        return true;
    }
};
struct Mapping : NativeObject {
    std::shared_ptr<Backing> backing;
    uchar *view = nullptr;
    i64 base = 0, length = 0;
    Mapping *clone() const override {
        auto other = new Mapping;
        other->backing = backing;
        if (view)
            other->map(base, length);
        return other;
    }
    ~Mapping() override { unmap(); }
    bool unmap() {
        if (!view || !backing->file.unmap(view))
            return false;
        view = nullptr;
        base = length = 0;
        return true;
    }
    void close() {
        unmap();
        backing.reset();
        view = nullptr;
        base = length = 0;
    }
    bool map(i64 offset, i64 count) {
        if (!backing || offset < 0 || offset % 65536 || offset >= backing->size || count < 0)
            return false;
        if (!count)
            count = backing->size - offset;
        if (count > backing->size - offset || backing->file.size() < offset + count)
            return false;
        auto next = backing->file.map(offset, count);
        if (!next)
            return false;
        if (view && !unmap()) {
            backing->file.unmap(next);
            return false;
        }
        view = next;
        base = offset;
        length = count;
        return true;
    }
    bool contains(i64 offset, i32 count) const {
        return view && offset >= 0 && offset <= length && count >= 0 && count <= length - offset &&
               backing->file.size() >= base + offset + count;
    }
};
} // namespace

extern "C" {
i32 e_ipc_create(Object *name) {
    return pipes().add(makeChannel(str(name), false, true));
}
i32 e_ipc_connect(Object *name, i32 timeout) {
    return pipes().add(makeChannel(str(name), false, false, timeout));
}
i32 e_ipc_listen(i32 handle) {
    auto pipe = pipes().get(handle);
    return pipe && pipe->listen();
}
i32 e_ipc_read(i32 handle, Object **out) {
    auto pipe = pipes().get(handle);
    return pipe && pipe->read(out);
}
i32 e_ipc_write(i32 handle, Object *data) {
    auto pipe = pipes().get(handle);
    auto packet = bytes(data);
    return pipe && pipe->write(packet) ? packet.size() : 0;
}
void e_ipc_close(i32 handle) {
    if (auto pipe = pipes().get(handle, true))
        pipe->close();
}
void e_ipc_disconnect(i32 handle) {
    auto pipe = pipes().get(handle);
    if (!pipe)
        return;
    if (pipe->server)
        pipe->disconnect();
    else
        e_ipc_close(handle);
}
Object *e_ipc_mail_server() {
    return new Mail;
}
Object *e_ipc_mail_client() {
    return new Mail;
}
i32 e_ipc_mail_listen(Mail *m, Object *name) {
    auto channel = makeChannel(str(name), true, true);
    if (!channel)
        return 0;
    std::atomic_store(&m->channel, std::move(channel));
    return 1;
}
i32 e_ipc_mail_connect(Mail *m, Object *host, Object *name) {
    auto server = str(host).toLower();
    if (server != "." && server != "localhost" && server != "127.0.0.1" && server != "::1")
        return 0;
    auto channel = makeChannel(str(name), true, false);
    if (!channel)
        return 0;
    std::atomic_store(&m->channel, std::move(channel));
    return 1;
}
i32 e_ipc_mail_read(Mail *m, Object **out) {
    auto channel = std::atomic_load(&m->channel);
    return channel && channel->read(out);
}
i32 e_ipc_mail_write(Mail *m, Object *data) {
    auto channel = std::atomic_load(&m->channel);
    return channel && channel->write(bytes(data));
}
void e_ipc_mail_close(Mail *m) {
    std::atomic_store(&m->channel, std::shared_ptr<Channel>{});
}
Object *e_ipc_map_new() {
    return new Mapping;
}
i32 e_ipc_map_create(Mapping *m, Object *file, i32 fresh, i64 length, Object *name) {
    auto next = std::make_shared<Backing>();
    if (!next->create(str(file), fresh, length, str(name)))
        return 0;
    m->close();
    m->backing = std::move(next);
    return 1;
}
i32 e_ipc_map_open(Mapping *m, Object *name) {
    auto next = std::make_shared<Backing>();
    if (!next->open(str(name)))
        return 0;
    m->close();
    m->backing = std::move(next);
    return 1;
}
i32 e_ipc_map_view(Mapping *m, i64 offset, i32 size) {
    return m->map(offset, size);
}
i32 e_ipc_map_read(Mapping *m, i64 offset, i32 count, Object **out) {
    if (!m->contains(offset, count))
        return 0;
    output(out, QByteArray(reinterpret_cast<const char *>(m->view + offset), count));
    return 1;
}
i32 e_ipc_map_write(Mapping *m, i64 offset, Object *data) {
    auto blob = bytes(data);
    if (!m->contains(offset, blob.size()))
        return 0;
    if (!blob.isEmpty())
        std::memcpy(m->view + offset, blob.constData(), blob.size());
    return 1;
}
i32 e_ipc_map_unmap(Mapping *m) {
    return m->unmap();
}
void e_ipc_map_close(Mapping *m) {
    m->close();
}
} // extern "C"
