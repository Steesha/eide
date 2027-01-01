#pragma once
#include <QtCore>

namespace e::rt {
// OPC package members are always read into memory. The caller chooses one
// local archive file, never a destination directory for individual entries.
using PackageParts = QMap<QString, QByteArray>;
constexpr int maxPartBytes = 16 * 1024 * 1024;
constexpr int maxPackageBytes = 64 * 1024 * 1024;
constexpr int maxPackageItems = 4096;
bool localDocumentPath(const QString &path);
bool readPackage(const QString &path, PackageParts &parts);
bool writePackage(const QString &path, const PackageParts &parts);
} // namespace e::rt
