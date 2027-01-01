// Native WEDB sessions coordinate using byte ranges beyond the maximum
// table size. Locking never grows a file and needs no lock sidecar. The
// ranges belong to the open file description and disappear on process exit.
int lockTimeout = 0;
class TableAccess {
    enum Range {
        Readers = maxFile + 1,
        Writers,
        Transfer,
        Database,
        Count,
        Record,
        Extent = Record + maxRecords - Database
    };
    DiskFile file;
    bool whole = false, append = false;
    QSet<int> records;
    quint64 stamp = 0;
    bool region(int offset, int length, bool set, bool exclusive) {
        QElapsedTimer timer;
        timer.start();
        for (;;) {
#ifdef Q_OS_WIN
            auto handle = file.handle();
            OVERLAPPED op{};
            op.Offset = DWORD(offset);
            DWORD flags = LOCKFILE_FAIL_IMMEDIATELY | (exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0);
            BOOL done = set ? LockFileEx(handle, flags, 0, DWORD(length), 0, &op)
                            : UnlockFileEx(handle, 0, DWORD(length), 0, &op);
            if (done)
                return true;
            if (!set || GetLastError() != ERROR_LOCK_VIOLATION)
                return false;
#else
            struct flock lock{};
            lock.l_type = set ? (exclusive ? F_WRLCK : F_RDLCK) : F_UNLCK;
            lock.l_whence = SEEK_SET;
            lock.l_start = offset;
            lock.l_len = length;
#ifdef F_OFD_SETLK
            int result = ::fcntl(file.handle(), F_OFD_SETLK, &lock);
#else
            int result = ::fcntl(file.handle(), F_SETLK, &lock);
#endif
            if (result == 0)
                return true;
            if (errno == EINTR)
                continue;
            if (!set || (errno != EACCES && errno != EAGAIN))
                return false;
#endif
            if (lockTimeout >= 0 && timer.elapsed() >= qint64(lockTimeout) * 1000)
                return false;
            QThread::msleep(5);
        }
    }
    void acquire(int offset, int length, bool exclusive) {
        if (!region(offset, length, true, exclusive))
            fail("数据库或记录已被锁定，或文件系统不支持所需的加锁方式");
    }
    void unlock(int offset, int length) {
        if (!region(offset, length, false, false))
            fail("解除数据库锁失败");
    }
    void test(int at, int length = 1) {
        if (!whole) {
            acquire(at, length, false);
            unlock(at, length);
        }
    }
    quint64 modified() {
#ifdef Q_OS_WIN
        FILETIME changed;
        auto handle = file.handle();
        if (!GetFileTime(handle, nullptr, nullptr, &changed))
            fail("无法读取数据库修改时间");
        return (quint64(changed.dwHighDateTime) << 32) | changed.dwLowDateTime;
#else
        struct stat info{}, current{};
        if (::fstat(file.handle(), &info) != 0 ||
            ::stat(QFile::encodeName(file.fileName()).constData(), &current) != 0 ||
            info.st_ino != current.st_ino || info.st_dev != current.st_dev)
            fail("数据库已被替换，请重新打开");
#ifdef Q_OS_MACOS
        auto time = info.st_mtimespec;
#else
        auto time = info.st_mtim;
#endif
        return quint64(time.tv_sec) * 1000000000 + quint64(time.tv_nsec);
#endif
    }

public:
    // A writer reserves affected rows before serializing the actual I/O.
    // A waiting writer must never block the current lock owner from saving
    // its changes and then releasing the lock.
    class Guard {
        TableAccess *owner;
        QVector<QPair<int, int>> held;
        void reserve(int at, int length, bool write = false) {
            owner->acquire(at, length, write);
            held.append({at, length});
        }

    public:
        explicit Guard(TableAccess *access) : owner(access) {}
        Guard(const Guard &) = delete;
        Guard &operator=(const Guard &) = delete;
        ~Guard() {
            for (int i = held.size() - 1; i >= 0; --i)
                owner->region(held.at(i).first, held.at(i).second, false, false);
        }
        void transfer(bool write) {
            if (!owner)
                return;
            if (!owner->whole)
                reserve(Database, 1);
            reserve(Transfer, 1, write);
        }
        void count() {
            if (owner && !owner->whole && !owner->append)
                reserve(Count, 1);
        }
        void rows(int first, int last) {
            if (!owner || owner->whole || first > last)
                return;
            int start = first;
            if (!owner->records.isEmpty()) {
                for (int row = first; row <= last; ++row)
                    if (owner->records.contains(row)) {
                        if (start < row)
                            reserve(Record + start - 1, row - start);
                        start = row + 1;
                    }
            }
            if (start <= last)
                reserve(Record + start - 1, last - start + 1);
        }
    };
    TableAccess(const QString &path, bool readOnly, int share) {
        if (share < 1 || share > 4)
            fail("数据库共享方式无效");
        if (!QFileInfo(path).isFile())
            fail("无法打开数据库文件 " + path);
        const bool read = readOnly && share == 1;
#ifdef Q_OS_WIN
        if (!file.open(path, 3, read ? 1 : 3, 0))
            fail("无法打开数据库文件 " + path);
#else
        file.setFileName(path);
        auto options = QIODevice::ExistingOnly | QIODevice::Unbuffered;
        if (!file.open((read ? QIODevice::ReadOnly : QIODevice::ReadWrite) | options))
            fail("无法打开数据库文件 " + path);
#endif
        acquire(Readers, 1, share == 2 || share == 4);
        if (!readOnly || share == 3)
            acquire(Writers, 1, share == 3 || share == 4);
    }
    void close() { file.close(); }
    void remember() { stamp = modified(); }
    bool changed(const QByteArray &previous) {
        if (modified() != stamp || file.size() != previous.size())
            return true;
#ifdef Q_OS_WIN
        // Windows may defer the visible last-write timestamp until all
        // writing handles close. Long-lived sessions must still see edits.
        return snapshot() != previous;
#else
        return false;
#endif
    }
    QByteArray snapshot() {
        qint64 size = file.size();
        if (size < 0 || size > maxFile || !file.seek(0))
            fail("无法读取数据库文件");
        auto bytes = file.read(size + 1);
        if (bytes.size() != size || file.size() != size)
            fail("读取数据库文件失败");
        return bytes;
    }
    void writeTable(const QByteArray &before, const QByteArray &after) {
        // Replacing the inode would detach other users' locks. Rewrite only
        // changed bytes, and roll back a short write before releasing Transfer.
        int begin = 0, end = after.size(), limit = qMin(before.size(), after.size());
        while (begin < limit && before.at(begin) == after.at(begin))
            ++begin;
        if (after.size() == before.size())
            while (end > begin && before.at(end - 1) == after.at(end - 1))
                --end;
        auto put = [&](const QByteArray &data, int stop) {
#ifndef Q_OS_WIN
            file.unsetError();
#endif
            return file.seek(begin) &&
                   (stop == begin || file.write(data.constData() + begin, stop - begin) == stop - begin) &&
                   (file.size() == data.size() || file.resize(data.size())) && file.flush();
        };
        if (!put(after, end)) {
            if (!put(before, before.size()))
                fail("数据库写入与回滚均失败");
            fail("数据库写入失败，已回滚");
        }
        remember();
    }
    void checkRecord(int row) {
        if (row > 0 && row <= maxRecords && !records.contains(row))
            test(Record + row - 1);
    }
    void checkAll(int first, int last) { Guard(this).rows(first, last); }
    void lockTable(bool set) {
        if (whole == set)
            return;
        if (set) {
            if (append || !records.isEmpty())
                fail("请先解除已有的增删锁或记录锁");
            acquire(Database, Extent, true);
        } else
            unlock(Database, Extent);
        whole = set;
    }
    void lockCount(bool set) {
        if (append == set)
            return;
        if (set) {
            if (whole)
                fail("当前数据库已整体锁定");
            acquire(Count, 1, true);
        } else
            unlock(Count, 1);
        append = set;
    }
    void lockRows(QVector<int> numbers, bool set) {
        if (whole)
            fail("当前数据库已整体锁定");
        std::sort(numbers.begin(), numbers.end());
        if (!set) {
            for (int r : numbers)
                if (records.contains(r)) {
                    unlock(Record + r - 1, 1);
                    records.remove(r);
                }
            return;
        }
        QVector<int> added;
        try {
            for (int r : numbers)
                if (!records.contains(r)) {
                    acquire(Record + r - 1, 1, true);
                    records.insert(r);
                    added.append(r);
                }
        } catch (const Failure &) {
            for (int r : added) {
                unlock(Record + r - 1, 1);
                records.remove(r);
            }
            throw;
        }
    }
    void unlockAll() {
        lockTable(false);
        lockCount(false);
        lockRows(records.values().toVector(), false);
    }
};
