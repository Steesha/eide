#pragma once
#include <QtCore>
#include <memory>
#include <qt_windows.h>

namespace e::rt::winfile {
// Qt 5 may resolve even a missing or malformed .lnk during QFileInfo queries.
// Validate each component with Win32 and never query attributes of the target
// named inside a shortcut. Only ordinary files on local drives are accepted.
inline QString localPath(QString value, bool allowNew = false) {
    value = QDir::fromNativeSeparators(value);
    if (value.isEmpty() || value.contains(QChar::Null) || value.contains("://") || value.startsWith(':') ||
        value.startsWith("//"))
        return {};
    const auto path = QDir::cleanPath(QDir::current().absoluteFilePath(value));
    if (path.size() < 4 || path.mid(1, 2) != ":/" || path.indexOf(':', 2) >= 0)
        return {};
    auto root = QDir::toNativeSeparators(path.left(3)).toStdWString();
    auto kind = GetDriveTypeW(root.c_str());
    if (kind != DRIVE_FIXED && kind != DRIVE_REMOVABLE && kind != DRIVE_RAMDISK)
        return {};
    for (int start = 3;;) {
        int slash = path.indexOf('/', start);
        auto segment = QDir::toNativeSeparators(path.left(slash)).toStdWString();
        DWORD attributes = GetFileAttributesW(segment.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            if (slash < 0 && allowNew && GetLastError() == ERROR_FILE_NOT_FOUND)
                break;
            return {};
        }
        if (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))
            return {};
        if (bool(attributes & FILE_ATTRIBUTE_DIRECTORY) != (slash >= 0))
            return {};
        if (slash < 0)
            break;
        start = slash + 1;
    }
    return path;
}

inline QByteArray readLocal(const QString &path, int limit) {
    if (path.isEmpty())
        return {};
    auto native = QDir::toNativeSeparators(path).toStdWString();
    HANDLE handle = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return {};
    std::unique_ptr<void, decltype(&CloseHandle)> close(handle, &CloseHandle);
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
        info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow > DWORD(limit))
        return {};
    QByteArray data(int(info.nFileSizeLow), Qt::Uninitialized);
    DWORD count = 0;
    if (!ReadFile(handle, data.data(), info.nFileSizeLow, &count, nullptr) || count != info.nFileSizeLow)
        return {};
    return data;
}

// QSaveFile follows a Shell shortcut before opening its temporary file.
// Keep the same atomic commit semantics but replace only the .lnk itself.
inline bool saveShortcut(const QString &name, const QByteArray &data) {
    auto path = localPath(name, true);
    if (!path.endsWith(".lnk", Qt::CaseInsensitive))
        return false;
    QString temporary;
    {
        QTemporaryFile file(path.left(path.lastIndexOf('/') + 1) + ".ecc-XXXXXX.tmp");
        if (!file.open() || file.write(data) != data.size() || !file.flush())
            return false;
        temporary = file.fileName();
        // QTemporaryFile keeps its Windows handle until destruction.
        file.setAutoRemove(false);
    }
    auto source = QDir::toNativeSeparators(temporary).toStdWString();
    auto destination = QDir::toNativeSeparators(path).toStdWString();
    if (MoveFileExW(source.c_str(), destination.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(source.c_str());
    return false;
}
} // namespace e::rt::winfile
