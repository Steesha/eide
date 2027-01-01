#pragma once
#include <QtCore>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace e::rt {
#ifdef Q_OS_WIN
// The LLVM distribution can require a static CRT while Qt uses the DLL CRT.
// File descriptors are private to a CRT. Keep the HANDLE in the same layer
// that opens it, including for reads, writes and byte-range locks.
class DiskFile {
    HANDLE file = INVALID_HANDLE_VALUE;

public:
    DiskFile() = default;
    DiskFile(const DiskFile &) = delete;
    DiskFile &operator=(const DiskFile &) = delete;
    ~DiskFile() { close(); }
    void close() {
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }
    bool flush() { return FlushFileBuffers(file); }
    HANDLE handle() const { return file; }
    bool open(const QString &name, int mode, int access, int denied) {
        close();
        auto path = QDir::toNativeSeparators(name);
        DWORD rights = (access & 1 ? GENERIC_READ : 0) | (access & 2 ? GENERIC_WRITE : 0);
        DWORD shared = (denied & 1 ? 0 : FILE_SHARE_READ) | (denied & 2 ? 0 : FILE_SHARE_WRITE);
        DWORD create = mode == 4 ? CREATE_ALWAYS : mode >= 5 ? OPEN_ALWAYS : OPEN_EXISTING;
        file = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), rights, shared, nullptr, create,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        return file != INVALID_HANDLE_VALUE;
    }
    qint64 size() const {
        LARGE_INTEGER n{};
        return GetFileSizeEx(file, &n) ? n.QuadPart : -1;
    }
    qint64 pos() const {
        LARGE_INTEGER n{};
        return SetFilePointerEx(file, {}, &n, FILE_CURRENT) ? n.QuadPart : -1;
    }
    bool seek(qint64 offset) {
        LARGE_INTEGER n{};
        n.QuadPart = offset;
        return SetFilePointerEx(file, n, nullptr, FILE_BEGIN);
    }
    bool resize(qint64 length) { return seek(length) && SetEndOfFile(file); }
    QByteArray read(qint64 count) {
        QByteArray value(int(count), Qt::Uninitialized);
        DWORD n = 0;
        if (!ReadFile(file, value.data(), DWORD(count), &n, nullptr))
            return {};
        value.resize(int(n));
        return value;
    }
    qint64 peek(char *data, int count) {
        DWORD n = 0;
        auto offset = pos();
        if (offset < 0 || !ReadFile(file, data, DWORD(count), &n, nullptr) || !seek(offset))
            return -1;
        return n;
    }
    qint64 write(const QByteArray &data) { return write(data.constData(), data.size()); }
    qint64 write(const char *data, int length) {
        DWORD n = 0;
        if (!WriteFile(file, data, DWORD(length), &n, nullptr))
            return -1;
        return n;
    }
};
#else
using DiskFile = QFile;
#endif
} // namespace e::rt
