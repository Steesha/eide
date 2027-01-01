#include "../rt_array.hpp"
#include "dates.hpp"
#include "diskfile.hpp"
#include <QtEndian>
#include <climits>
#include <memory>
#include <cstring>
#include <cerrno>
#include <fcntl.h>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace e::rt;
namespace {
constexpr qint64 limit = 512LL * 1024 * 1024;
QString path(Object *file) {
    return str(file).replace('\\', '/');
}
QString root(Object *file) {
    auto name = path(file);
#ifdef Q_OS_WIN
    if (!name.isEmpty() && name.front().isLetter())
        return name.left(1).toUpper() + ":/";
#endif
    return name.isEmpty() ? QDir::currentPath() : name;
}
int attributes(const QFileInfo &f) {
    if (!f.exists())
        return -1;
#ifdef Q_OS_WIN
    DWORD attr = GetFileAttributesW(reinterpret_cast<const wchar_t *>(f.absoluteFilePath().utf16()));
    return attr == INVALID_FILE_ATTRIBUTES ? -1 : int(attr & 55);
#else
    auto mode = f.permissions();
    return (f.isDir() ? 16 : 32) | (f.isHidden() ? 2 : 0) | ((mode & QFileDevice::WriteOwner) ? 0 : 1);
#endif
}
bool setAttributes(const QString &file, int attrs) {
    QFileInfo f(file);
    if (!f.exists())
        return false;
#ifdef Q_OS_WIN
    return SetFileAttributesW(reinterpret_cast<const wchar_t *>(file.utf16()),
                              (attrs & 39) ? DWORD(attrs & 39) : FILE_ATTRIBUTE_NORMAL);
#else
    auto mode = f.permissions();
    if ((attrs & 4) || bool(attrs & 2) != f.isHidden())
        return false;
    auto writable = QFileDevice::WriteOwner | QFileDevice::WriteGroup | QFileDevice::WriteOther |
                    QFileDevice::WriteUser;
    return QFile::setPermissions(file, attrs & 1 ? mode & ~writable
                                                 : mode | QFileDevice::WriteOwner | QFileDevice::WriteUser);
#endif
}
class Search final : public Object {
public:
    QStringList names;
    int index = 0;
    Search(const QString &pattern, int attrs) {
        QFileInfo f(pattern);
        QString mask = f.fileName();
        if (mask == "*.*")
            mask = "*";
        if (mask.isEmpty())
            return;
        auto filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
        for (auto &item : f.dir().entryInfoList({mask}, filters, QDir::Name | QDir::IgnoreCase)) {
            if (!item.exists())
                continue;
            if (attrs < 0) {
                if (!item.isFile())
                    continue;
            } else {
                const auto a = attributes(item);
                if (a < 0 || (attrs == 0 ? (a & 23) != 0 : (a & attrs) == 0))
                    continue;
            }
            names << item.fileName();
        }
    }
};
struct Stream {
    DiskFile disk;
    QByteArray buffer;
    QString name;
    int access = 3, denied = 0;
    qint64 at = 0;
    QVector<QPair<i32, i32>> locked;
    bool memory() const { return name.isEmpty(); }
    qint64 size() const { return memory() ? buffer.size() : disk.size(); }
    bool seek(qint64 position) {
        if (position < 0 || position > INT_MAX)
            return false;
        if (!memory() && !disk.seek(position))
            return false;
        at = position;
        return true;
    }
    QByteArray read(qint64 n) {
        if (n < 0 || n > limit || !(access & 1))
            return {};
        auto count = qMin(n, size() - at);
        if (count <= 0)
            return {};
        auto value = memory() ? buffer.mid(int(at), int(count)) : disk.read(count);
        at += value.size();
        return value;
    }
    bool write(const QByteArray &data) {
        if (!(access & 2) || at + data.size() > INT_MAX)
            return false;
        if (data.isEmpty())
            return true;
        if (memory()) {
            if (at + data.size() > limit)
                return false;
            if (at > buffer.size())
                buffer.append(QByteArray(int(at) - buffer.size(), 0));
            buffer.replace(int(at), data.size(), data);
        } else if (disk.write(data) != data.size()) {
            at = disk.pos();
            return false;
        }
        at += data.size();
        return true;
    }
    bool edit(const QByteArray &data, qint64 remove) {
        if (access != 3)
            return false;
        if (remove <= 0 && data.isEmpty())
            return true;
        const auto start = at, length = size();
        if (length < 0 || length > INT_MAX)
            return false;
        if (start >= length)
            return data.isEmpty() || write(data);
        const auto tailSize = length - start;
        remove = qBound<qint64>(0, remove, tailSize);
        const auto resultSize = length - remove + data.size();
        if (resultSize > INT_MAX || tailSize > limit || (memory() && resultSize > limit))
            return false;
        if (memory()) {
            buffer.replace(int(start), int(remove), data);
        } else {
            // Keep the suffix until the new bytes and the final length are
            // committed. A short read must not truncate the original file.
            const auto backup = read(tailSize);
            if (backup.size() != tailSize || !seek(start)) {
                seek(start);
                return false;
            }
            if (!write(data) || !write(backup.mid(int(remove))) || (remove && !disk.resize(resultSize))) {
                if (seek(start) && write(backup))
                    disk.resize(length);
                seek(start);
                return false;
            }
        }
        // Legacy deletion leaves the cursor at EOF. Insertions leave it
        // just past the new bytes and before the original suffix.
        return seek(remove ? resultSize : start + data.size());
    }
    bool eof(bool asText) {
        if (at >= size() || !(access & 1))
            return true;
        if (!asText)
            return false;
        char c = 0;
        if (memory())
            c = buffer.at(int(at));
        else if (disk.peek(&c, 1) != 1)
            return true;
        return c == 0 || c == 26;
    }
    QByteArray readText(qint64 n, bool line, bool field = false, bool *complete = nullptr) {
        QByteArray result;
        if (n < 0)
            n = limit;
        if (complete)
            *complete = false;
        while (n > 0 && at < size() && result.size() < limit) {
            const auto part = read(qMin<qint64>(8192, n));
            if (part.isEmpty())
                break;
            int i = 0;
            for (; i < part.size(); ++i)
                if (!part[i] || (!field && (part[i] == 26 || (line && part[i] == '\n'))))
                    break;
            result.append(part.constData(), i);
            if (i < part.size()) {
                bool consume = field || part[i] == '\n';
                if (line && result.endsWith('\r') && part[i] == '\n')
                    result.chop(1);
                seek(at - part.size() + i + int(consume));
                if (complete)
                    *complete = true;
                break;
            }
            n -= i;
        }
        return result;
    }
    bool open(int mode, int sharing) {
        static const int rights[] = {0, 1, 2, 3, 2, 2, 3};
        if (mode < 1 || mode > 6 || sharing < 1 || sharing > 4)
            return false;
        access = rights[mode];
        denied = sharing - 1;
#ifdef Q_OS_WIN
        return disk.open(name, mode, access, denied);
#else
        int flags = (access == 1 ? O_RDONLY : access == 2 ? O_WRONLY : O_RDWR) | O_CLOEXEC;
        if (mode >= 4)
            flags |= O_CREAT;
        if (mode == 4)
            flags |= O_TRUNC;
        int fd = ::open(QFile::encodeName(name).constData(), flags, 0666);
        if (fd < 0)
            return false;
        auto io = access == 1   ? QIODevice::ReadOnly
                  : access == 2 ? QIODevice::WriteOnly
                                : QIODevice::ReadWrite;
        if (disk.open(fd, io | QIODevice::Unbuffered, QFileDevice::AutoCloseHandle))
            return true;
        ::close(fd);
        return false;
#endif
    }
    bool lock(bool set, i32 pos, i32 length, i32 timeout) {
        if (memory() || pos < 0 || length <= 0)
            return false;
        auto area = qMakePair(pos, length);
        if (!set && !locked.contains(area))
            return false;
        if (set && locked.contains(area))
            return false;
        QElapsedTimer elapsed;
        elapsed.start();
        for (;;) {
#ifdef Q_OS_WIN
            auto handle = disk.handle();
            OVERLAPPED ov{};
            ov.Offset = DWORD(pos);
            bool done = set ? LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0,
                                         DWORD(length), 0, &ov)
                            : UnlockFileEx(handle, 0, DWORD(length), 0, &ov);
            if (!done && GetLastError() != ERROR_LOCK_VIOLATION)
                return false;
#else
            struct flock region{};
            region.l_type = set ? ((access & 2) ? F_WRLCK : F_RDLCK) : F_UNLCK;
            region.l_whence = SEEK_SET;
            region.l_start = pos;
            region.l_len = length;
            bool done = fcntl(disk.handle(), F_SETLK, &region) == 0;
            if (!done && errno != EAGAIN && errno != EACCES)
                return false;
#endif
            if (done) {
                if (set)
                    locked.append(area);
                else
                    locked.removeOne(area);
                return true;
            }
            if (!set || (timeout >= 0 && elapsed.elapsed() >= timeout))
                return false;
            QThread::msleep(1);
        }
    }
};
// Easy programs use signed 32-bit file numbers. A native pointer is never
// truncated to obtain one, even when the application is built for Windows x64.
thread_local QMap<i32, std::shared_ptr<Stream>> streams;
thread_local i32 nextId = 1;
i32 openStream(Object *file, int mode, int share) {
    auto stream = std::make_shared<Stream>();
    if (file) {
        auto filename = path(file);
        if (filename.isEmpty())
            return 0;
        QFileInfo info(filename);
        if (info.exists() && !info.isFile())
            return 0;
        stream->name = info.exists() ? info.canonicalFilePath() : info.absoluteFilePath();
        if (stream->name.isEmpty())
            return 0;
        int access = mode == 1 ? 1 : (mode == 3 || mode == 6) ? 3 : 2;
        for (auto &other : streams)
            if (other->name == stream->name && ((other->denied & access) || ((share - 1) & other->access)))
                return 0;
        if (!stream->open(mode, share))
            return 0;
    }
    i32 id;
    do {
        id = nextId;
        nextId = nextId == INT_MAX ? 1 : nextId + 1;
    } while (streams.contains(id));
    streams[id] = stream;
    return id;
}
bool formatValue(Stream &stream, void *slot, int kind, bool input) {
    if (kind == 10 || kind == 11) {
        auto value = static_cast<Object **>(slot);
        if (!input) {
            if (kind == 10)
                return stream.write(ansiBytes(*value) + '\0');
            auto b = bytes(*value);
            auto n = qToLittleEndian<quint32>(quint32(b.size()));
            return stream.write(QByteArray(reinterpret_cast<const char *>(&n), 4)) && stream.write(b);
        }
        Object *item;
        if (kind == 10) {
            bool ok;
            auto raw = stream.readText(-1, false, true, &ok);
            if (!ok)
                return false;
            item = fromAnsi(raw);
        } else {
            auto head = stream.read(4);
            if (head.size() != 4)
                return false;
            quint32 length = qFromLittleEndian<quint32>(head.constData());
            if (length > limit || length > stream.size() - stream.at)
                return false;
            auto body = stream.read(length);
            if (body.size() != int(length))
                return false;
            item = new Text(std::move(body));
        }
        release(*value);
        *value = item;
        return true;
    }
    int width = kind == 9 ? 4 : kind;
    if (width != 1 && width != 2 && width != 4 && width != 8)
        return false;
    if (input) {
        auto b = stream.read(width);
        if (b.size() != width)
            return false;
        if (kind == 9)
            *static_cast<unsigned char *>(slot) = qFromLittleEndian<quint32>(b.constData()) != 0;
        else {
#if Q_BYTE_ORDER == Q_BIG_ENDIAN
            std::reverse(b.begin(), b.end());
#endif
            std::memcpy(slot, b.constData(), size_t(width));
        }
        return true;
    }
    if (kind == 9) {
        QByteArray b(4, 0);
        b[0] = (*static_cast<unsigned char *>(slot) & 1) ? 1 : 0;
        return stream.write(b);
    }
    QByteArray b(static_cast<const char *>(slot), width);
#if Q_BYTE_ORDER == Q_BIG_ENDIAN
    std::reverse(b.begin(), b.end());
#endif
    return stream.write(b);
}
} // namespace

extern "C" {
i32 e_file_action(i32 op, Object *first, Object *second, i32 n) {
    auto a = path(first), b = path(second);
    if (op == 134 || op == 135) {
        QStorageInfo info(root(first));
        if (!info.isValid() || !info.isReady())
            return -1;
        return i32(qMin<qint64>(INT_MAX, (op == 134 ? info.bytesTotal() : info.bytesAvailable()) / 1024));
    }
    if (op == 137) {
#ifdef Q_OS_WIN
        auto folder = QDir::toNativeSeparators(root(first));
        return SetVolumeLabelW(reinterpret_cast<const wchar_t *>(folder.utf16()),
                               reinterpret_cast<const wchar_t *>(b.utf16()));
#else
        return false;
#endif
    }
    if (a.isEmpty())
        return op == 150 || op == 151 ? -1 : 0;
    switch (op) {
        case 138:
            return QDir::setCurrent(root(first));
        case 139:
            return QDir::setCurrent(a);
        case 141:
            return QDir().mkpath(a);
        case 142: {
            QFileInfo dir(a);
            return dir.isDir() && !dir.isSymLink() && !dir.isRoot() && QDir(a).removeRecursively();
        }
        case 143:
            return QFile::copy(a, b);
        case 144:
        case 146:
            return QDir().rename(a, b);
        case 145:
            return QFile::remove(a);
        case 147:
            return QFileInfo::exists(a);
        case 150: {
            QFileInfo f(a);
            return !f.exists() ? -1 : f.isDir() ? 0 : i32(f.size());
        }
        case 151:
            return attributes(QFileInfo(a));
        case 152:
            return setAttributes(a, n);
    }
    return false;
}
double e_file_time(Object *file) {
    QFileInfo info(path(file));
    if (!info.exists())
        return -657434.;
    auto stamp = info.lastModified().toLocalTime();
    return serial(stamp.date(), QTime(stamp.time().hour(), stamp.time().minute(), stamp.time().second()));
}
Object *e_volume(Object *file) {
    return text(QStorageInfo(root(file)).name());
}
Object *e_temp_name(Object *location) {
    auto folder = path(location);
    QDir dir(folder.isEmpty() ? QDir::tempPath() : folder);
    if (!dir.exists())
        return text("");
    for (int i = 0; i < 100; ++i) {
        auto name = dir.absoluteFilePath(
            "E" + QUuid::createUuid().toString(QUuid::Id128).left(12).toUpper() + ".TMP");
        if (!QFileInfo::exists(name))
            return text(QDir::toNativeSeparators(name));
    }
    return text("");
}
Object *e_find_file(Object **cursor, Object *pattern, i32 attributes) {
    if (!path(pattern).isEmpty()) {
        release(*cursor);
        *cursor = new Search(path(pattern), attributes);
    }
    auto search = static_cast<Search *>(*cursor);
    if (!search || search->index >= search->names.size())
        return text("");
    return text(search->names.at(search->index++));
}
i32 e_open(Object *path, i32 mode, i32 share, i32 memory) {
    if (!memory && !path)
        return 0;
    return openStream(memory ? nullptr : path, mode, share);
}
i32 e_stream(i32 id, i32 op, i32 a, i32 b, i32 c) {
    if (op == 159) {
        streams.clear();
        return 0;
    }
    auto f = streams.value(id);
    if (!f)
        return op == 174 || op == 175 ? -1 : op == 173;
    switch (op) {
        case 158:
            streams.remove(id);
            return 0;
        case 160:
        case 161:
            return f->lock(op == 160, a, b, c);
        case 162:
            if (a < 1 || a > 3)
                return false;
            return f->seek((a == 1 ? 0 : a == 2 ? f->size() : f->at) + b);
        case 163:
            return f->seek(0);
        case 164:
            return f->seek(f->size());
        case 173:
            return f->eof(a != 0);
        case 174:
            return int(f->at);
        case 175:
            return int(f->size());
    }
    return false;
}
Object *e_stream_read(i32 id, i32 op, i32 length) {
    auto f = streams.value(id);
    if (!f)
        return new Text({});
    if (op == 165)
        return new Text(f->read(length));
    return fromAnsi(f->readText(length, op == 169));
}
i32 e_stream_write(i32 id, i32 op, Object *value) {
    auto f = streams.value(id);
    if (!f)
        return false;
    if (op == 166)
        return f->write(bytes(value));
    auto data = ansiBytes(value);
    if (op == 170)
        data.append("\r\n");
    return f->write(data);
}
i32 e_stream_insert(i32 id, i32 op, Object *value) {
    auto f = streams.value(id);
    if (!f)
        return false;
    auto data = op == 418 ? bytes(value) : ansiBytes(value);
    if (op == 420)
        data.append("\r\n");
    return f->edit(data, 0);
}
i32 e_stream_remove(i32 id, i32 count) {
    auto f = streams.value(id);
    return f && f->edit({}, count);
}
i32 e_stream_value(i32 id, i32 input, i32 kind, i32 array, void *slot) {
    auto f = streams.value(id);
    if (!f)
        return false;
    if (!array)
        return formatValue(*f, slot, kind, input != 0);
    auto value = dynamic_cast<Array *>(*static_cast<Object **>(slot));
    if (!value || value->managed != (kind == 10 || kind == 11))
        return false;
    for (auto &member : value->data)
        if (!formatValue(*f, &member, kind, input != 0))
            return false;
    return true;
}
}
