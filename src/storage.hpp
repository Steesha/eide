#pragma once
#include "base.hpp"
#include <QDir>
#include <QTemporaryDir>

namespace e {
inline constexpr qint64 maxProjectBytes = 512 * 1024 * 1024;

// A project member is a normalized, relative path below a trusted root.
// Reject symlinks at every level, even when the final file does not exist.
Str memberPath(const Str &root, const Str &file);
class BuildDirectory : public QTemporaryDir {
public:
    using QTemporaryDir::QTemporaryDir;
    ~BuildDirectory();
};

Bytes readFile(const Str &path);
void saveFile(const Str &path, const Bytes &bytes);
Str utf8(const Bytes &bytes);
Json json(const Bytes &bytes);
Bytes dump(const Json &j);
} // namespace e
