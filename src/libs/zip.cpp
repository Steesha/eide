#include "zip.hpp"
#include "../rt.hpp"
#include <QtEndian>
#include <boost/beast/zlib/deflate_stream.hpp>
#include <boost/beast/zlib/inflate_stream.hpp>
#include <boost/crc.hpp>
#include <algorithm>
#include <atomic>
#include <type_traits>

using namespace e::rt;
namespace {
namespace z = boost::beast::zlib;
std::atomic<bool> utf8Names{false};
constexpr quint32 localHeader = 0x04034b50, centralHeader = 0x02014b50, endRecord = 0x06054b50;
constexpr quint16 utf8Bit = 0x0800, descriptorBit = 8;
constexpr int blockSize = 65536, maxItems = 16384, maxPathBytes = 4096, maxDepth = 64;
constexpr qint64 maxFile = 512LL * 1024 * 1024, maxExpanded = 2 * maxFile, maxArchive = 2 * maxExpanded;
constexpr int maxNames = 4 * 1024 * 1024;

struct Zip : NativeObject {
    QString message;
    bool active = false;
    Zip *clone() const override {
        auto copy = new Zip(*this);
        copy->active = false;
        return copy;
    }
};

struct Progress {
    Zip &zip;
    QString event;
    qint64 total, done = 0;
    int previous = -1;
    bool advance(qint64 amount, bool force = false) {
        done += amount;
        int percent = total ? int(done * 100 / total) : 100;
        if (!force && percent == previous)
            return true;
        previous = percent;
        return zip.notify(event, {percent}) != 0;
    }
    bool begin(const QString &name) {
        zip.message = name;
        return advance(0, true);
    }
};

struct Entry {
    QString name, source;
    QByteArray encoded;
    bool directory = false;
    quint16 method = 0, flags = 0;
    quint32 stamp = 0, crc = 0, compressed = 0, size = 0, offset = 0;
    qint64 dataOffset = 0;
};

bool link(const QFileInfo &info) {
    return info.isSymLink() || info.isJunction();
}

bool safeName(const QString &name) {
    // Treat both separator conventions alike. Reject Windows device names,
    // alternate streams and names which would change when Windows trims them.
    static const QRegularExpression forbidden(R"([<>:"|?*\x00-\x1f])");
    static const QRegularExpression reserved(
        R"(^(?:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|(?:COM|LPT)[1-9¹²³]) *(?:\.|$))",
        QRegularExpression::CaseInsensitiveOption);
    if (name.isEmpty() || name.size() > maxPathBytes || name.contains('\\') ||
        name.count('/') >= maxDepth || name.contains(forbidden))
        return false;
    for (const auto &part : name.split('/')) {
        if (part.isEmpty() || part == "." || part == ".." || part.endsWith('.') || part.endsWith(' ') ||
            part.contains(reserved))
            return false;
    }
    return true;
}

QString key(const QString &name) {
    return name.normalized(QString::NormalizationForm_C).toCaseFolded();
}

struct Archive {
    QVector<Entry> entries;
    QSet<QString> files, paths;
    bool utf8 = utf8Names.load();
    qint64 total = 0;
    int names = 0;

    bool add(Entry entry) {
        if (entries.size() >= maxItems || entry.encoded.size() > maxPathBytes || entry.size > maxFile ||
            !safeName(entry.name) || (entry.directory && entry.size))
            return false;
        names += entry.encoded.size();
        total += qMax(1u, entry.size);
        if (names > maxNames || total > maxExpanded)
            return false;
        auto folded = key(entry.name);
        if (paths.contains(folded))
            return false;
        paths.insert(folded);
        if (!entry.directory)
            files.insert(folded);
        entries.append(std::move(entry));
        return true;
    }

    bool validPaths() const {
        for (const auto &path : paths) {
            for (int i = path.indexOf('/'); i >= 0; i = path.indexOf('/', i + 1))
                if (files.contains(path.left(i)))
                    return false;
        }
        return true;
    }

    bool append(const QString &name, const QString &source, bool directory, qint64 size,
                const QDateTime &modified) {
        if (size < 0 || size > maxFile)
            return false;
        Entry entry;
        entry.name = name;
        entry.source = source;
        entry.directory = directory;
        entry.size = quint32(size);
        entry.method = size ? 8 : 0;
        entry.flags = utf8 ? utf8Bit : 0;
        entry.encoded = utf8 ? name.toUtf8() : ansi(name);
        if (directory)
            entry.encoded += '/';
        auto date = modified.date();
        auto time = modified.time();
        entry.stamp = quint32(qBound(1980, date.year(), 2107) - 1980) << 25 | quint32(date.month()) << 21 |
                      quint32(date.day()) << 16 | quint32(time.hour()) << 11 | quint32(time.minute()) << 5 |
                      quint32(time.second() / 2);
        return add(std::move(entry));
    }

    bool collect(const QFileInfo &input, const QString &name, const QFileInfo &output) {
        if (link(input) || !input.isReadable() || input == output)
            return false;
        if (input.isFile())
            return append(name, input.absoluteFilePath(), false, input.size(), input.lastModified());
        if (!input.isDir())
            return false;
        if (!name.isEmpty() && !append(name, input.absoluteFilePath(), true, 0, input.lastModified()))
            return false;
        QDirIterator it(input.filePath(),
                        QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot);
        while (it.hasNext()) {
            it.next();
            if (it.fileInfo() == output)
                continue;
            auto subpath = name.isEmpty() ? it.fileName() : name + '/' + it.fileName();
            if (!collect(it.fileInfo(), subpath, output))
                return false;
        }
        return true;
    }
};

// ZIP method 8 uses raw DEFLATE. Keeping the input/output buffers fixed
// also lets us stop as soon as actual output exceeds the declared size.
template <bool compress> bool transfer(QIODevice &src, QIODevice *dst, Entry &entry, Progress &progress) {
    std::conditional_t<compress, z::deflate_stream, z::inflate_stream> codec;
    z::z_params stream{};
    boost::crc_32_type crc;
    QByteArray input(blockSize + 1, Qt::Uninitialized), output(blockSize, Qt::Uninitialized);
    qint64 remaining = compress ? entry.size : entry.compressed;
    qint64 expanded = 0;
    // Beast can look ahead one byte when the final Huffman code is shorter
    // than its lookup table. Verify that the byte was entirely unused at EOF.
    bool lookahead = !compress && entry.method == 8;
    if (lookahead && !remaining)
        return false;
    for (;;) {
        if (!stream.avail_in && remaining) {
            auto count = src.read(input.data(), qMin<qint64>(remaining, blockSize));
            if (count <= 0)
                return false;
            remaining -= count;
            stream.next_in = input.constData();
            stream.avail_in = size_t(count);
            if (lookahead && !remaining)
                input[int(stream.avail_in++)] = 0;
            if (compress)
                crc.process_bytes(input.constData(), size_t(count));
        }
        int available = int(stream.avail_in);
        int produced = available;
        bool finished = !remaining;
        if (entry.method == 8) {
            boost::beast::error_code error;
            stream.next_out = output.data();
            stream.avail_out = blockSize;
            codec.write(stream, compress && !remaining ? z::Flush::finish : z::Flush::none, error);
            finished = error == z::error::end_of_stream;
            if (error && !finished && error != z::error::need_buffers)
                return false;
            produced = blockSize - int(stream.avail_out);
        } else
            stream.avail_in = 0;

        int consumed = available - int(stream.avail_in);
        if (!produced && !consumed && !finished)
            return false;
        const char *data = entry.method == 8 ? output.constData() : input.constData();
        expanded += compress ? consumed : produced;
        if (expanded > entry.size)
            return false;
        if (!compress)
            crc.process_bytes(data, size_t(produced));
        if (produced && (!dst || dst->write(data, produced) != produced))
            return false;
        if (!progress.advance(compress ? consumed : produced))
            return false;
        if (finished)
            break;
    }
    auto unused = stream.avail_in + (lookahead ? (stream.data_type & 63) / 8 : 0);
    if (remaining || unused != size_t(lookahead) || expanded != entry.size)
        return false;
    if (compress)
        entry.crc = crc.checksum();
    else if (entry.crc != crc.checksum())
        return false;
    return entry.size || progress.advance(1);
}

bool writeArchive(Zip &zip, Archive &archive, const QString &path, QIODevice *memory = nullptr,
                  const PackageParts *parts = nullptr) {
    if (!archive.validPaths() || link(QFileInfo(path)))
        return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    Progress progress{zip, "压缩进度", archive.total};
    for (auto &entry : archive.entries) {
        if (!progress.begin(memory || parts ? entry.name : entry.source))
            return false;
        entry.offset = quint32(file.pos());
        out << localHeader << quint16(20) << entry.flags << entry.method << entry.stamp << quint32(0)
            << quint32(0) << entry.size << quint16(entry.encoded.size()) << quint16(0);
        out.writeRawData(entry.encoded.constData(), entry.encoded.size());
        entry.dataOffset = file.pos();
        if (entry.directory) {
            if (!progress.advance(1))
                return false;
        } else if (parts) {
            auto data = parts->value(entry.name);
            QBuffer source(&data);
            if (!source.open(QIODevice::ReadOnly) || !transfer<true>(source, &file, entry, progress))
                return false;
        } else {
            QFile source(entry.source);
            if (!memory && (link(QFileInfo(source)) || !source.open(QIODevice::ReadOnly) ||
                            source.size() != entry.size))
                return false;
            if (!transfer<true>(memory ? *memory : source, &file, entry, progress))
                return false;
        }
        auto end = file.pos();
        if (end > maxArchive || out.status() != QDataStream::Ok || !file.seek(entry.offset + 14))
            return false;
        entry.compressed = quint32(end - entry.dataOffset);
        out << entry.crc << entry.compressed;
        if (!file.seek(end))
            return false;
    }
    auto start = quint32(file.pos());
    for (const auto &entry : archive.entries) {
        out << centralHeader << quint16(20) << quint16(20) << entry.flags << entry.method << entry.stamp
            << entry.crc << entry.compressed << entry.size << quint16(entry.encoded.size()) << quint16(0)
            << quint16(0) << quint16(0) << quint16(0) << quint32(entry.directory ? 0x10 : 0x20)
            << entry.offset;
        out.writeRawData(entry.encoded.constData(), entry.encoded.size());
    }
    auto length = quint32(file.pos() - start);
    auto count = quint16(archive.entries.size());
    out << endRecord << quint16(0) << quint16(0) << count << count << length << start << quint16(0);
    return out.status() == QDataStream::Ok && progress.advance(0) && file.commit();
}

quint16 word(const QByteArray &bytes, int pos) {
    return qFromLittleEndian<quint16>(bytes.constData() + pos);
}
quint32 dword(const QByteArray &bytes, int pos) {
    return qFromLittleEndian<quint32>(bytes.constData() + pos);
}

QString decodeName(const QByteArray &raw, bool utf8) {
    QTextCodec::ConverterState state(QTextCodec::IgnoreHeader);
    auto codec = QTextCodec::codecForName(utf8 ? "UTF-8" : "GB18030");
    auto name = codec->toUnicode(raw.constData(), raw.size(), &state);
    if (state.invalidChars || state.remainingChars)
        return {};
    return name.replace('\\', '/');
}

bool readName(Entry &entry, const QByteArray &extra, bool utf8, quint32 attributes) {
    // Reject Unix symlinks and special files, DOS reparse points and devices.
    auto mode = (attributes >> 16) & 0170000;
    if ((mode && mode != 0100000 && mode != 0040000) || (attributes & 0x448))
        return false;
    entry.name = decodeName(entry.encoded, utf8 || (entry.flags & utf8Bit));
    for (int pos = 0; pos < extra.size();) {
        if (pos + 4 > extra.size())
            return false;
        auto id = word(extra, pos);
        int size = word(extra, pos + 2);
        pos += 4;
        if (pos + size > extra.size() || id == 1)
            return false;                                   // ZIP64
        if (id == 0x7075 && size >= 5 && extra[pos] == 1) { // Info-ZIP Unicode path
            boost::crc_32_type crc;
            crc.process_bytes(entry.encoded.constData(), size_t(entry.encoded.size()));
            if (dword(extra, pos + 1) == crc.checksum())
                entry.name = decodeName(extra.mid(pos + 5, size - 5), true);
        }
        pos += size;
    }
    entry.directory = entry.name.endsWith('/') || mode == 0040000 || (attributes & 0x10);
    if (entry.name.endsWith('/'))
        entry.name.chop(1);
    return !entry.name.isEmpty();
}

bool readLocal(QFile &file, Entry &entry, qint64 limit) {
    if (entry.offset + 30LL > limit || !file.seek(entry.offset))
        return false;
    auto header = file.read(30);
    if (header.size() != 30 || dword(header, 0) != localHeader || word(header, 6) != entry.flags ||
        word(header, 8) != entry.method || word(header, 26) != entry.encoded.size())
        return false;
    entry.dataOffset = entry.offset + 30LL + word(header, 26) + word(header, 28);
    if (entry.dataOffset + entry.compressed > limit || file.read(entry.encoded.size()) != entry.encoded)
        return false;
    if (!(entry.flags & descriptorBit) &&
        (dword(header, 14) != entry.crc || dword(header, 18) != entry.compressed ||
         dword(header, 22) != entry.size))
        return false;
    return true;
}

bool readArchive(QFile &file, Archive &archive) {
    auto fileSize = file.size();
    if (fileSize < 22 || fileSize > maxArchive)
        return false;
    auto tailStart = qMax<qint64>(0, fileSize - 65535 - 22);
    if (!file.seek(tailStart))
        return false;
    auto tail = file.read(fileSize - tailStart);
    int pos = tail.size() - 22;
    while (pos >= 0 && (dword(tail, pos) != endRecord || pos + 22 + word(tail, pos + 20) != tail.size()))
        --pos;
    if (pos < 0 || dword(tail, pos + 4) != 0)
        return false;
    int count = word(tail, pos + 10);
    qint64 start = dword(tail, pos + 16), end = tailStart + pos;
    if (count != word(tail, pos + 8) || count > maxItems || start + dword(tail, pos + 12) != end)
        return false;

    qint64 cursor = start;
    QVector<QPair<qint64, qint64>> ranges;
    for (int i = 0; i < count; ++i) {
        if (cursor + 46 > end || !file.seek(cursor))
            return false;
        auto header = file.read(46);
        if (header.size() != 46 || dword(header, 0) != centralHeader || word(header, 34) != 0)
            return false;
        Entry entry;
        entry.flags = word(header, 8);
        entry.method = word(header, 10);
        entry.stamp = dword(header, 12);
        entry.crc = dword(header, 16);
        entry.compressed = dword(header, 20);
        entry.size = dword(header, 24);
        entry.offset = dword(header, 42);
        int length = word(header, 28), extraLength = word(header, 30);
        cursor += 46 + length + extraLength + word(header, 32);
        if (cursor > end || !length || length > maxPathBytes ||
            (entry.flags & ~(utf8Bit | descriptorBit | 6)) || (entry.method != 0 && entry.method != 8) ||
            (entry.method == 0 && entry.compressed != entry.size))
            return false;
        entry.encoded = file.read(length);
        auto extra = file.read(extraLength);
        if (entry.encoded.size() != length || extra.size() != extraLength ||
            !readName(entry, extra, archive.utf8, dword(header, 38)) || !readLocal(file, entry, start))
            return false;
        ranges.append({entry.offset, entry.dataOffset + entry.compressed});
        if (!archive.add(std::move(entry)))
            return false;
    }
    std::sort(ranges.begin(), ranges.end());
    for (int i = 1; i < ranges.size(); ++i)
        if (ranges[i].first < ranges[i - 1].second)
            return false;
    return cursor == end && archive.validPaths();
}

// Check every component below the chosen root, including dangling links.
// A private staging directory keeps unverified bytes away from existing files.
bool prepareTargets(const Archive &archive, const QDir &base, const QFileInfo &staging,
                    const QFileInfo &source) {
    int created = 0;
    for (const auto &entry : archive.entries) {
        auto parts = entry.name.split('/');
        auto path = base.absolutePath();
        for (int i = 0; i < parts.size(); ++i) {
            path = QDir(path).filePath(parts.at(i));
            QFileInfo info(path);
            if (link(info))
                return false;
            bool directory = entry.directory || i + 1 < parts.size();
            if (info.exists()) {
                if (info == staging || info == source || (directory ? !info.isDir() : !info.isFile()))
                    return false;
            } else if (directory && (++created > maxItems || !QDir().mkdir(path)))
                return false;
        }
    }
    return true;
}

bool installFile(const QString &staged, const QString &target) {
    QFileInfo info(target);
    if (link(info))
        return false;
    if (!info.exists())
        return QFile::rename(staged, target);
    if (!info.isFile())
        return false;
    QFile src(staged);
    QSaveFile dst(target);
    if (!src.open(QIODevice::ReadOnly) || !dst.open(QIODevice::WriteOnly))
        return false;
    while (!src.atEnd()) {
        auto block = src.read(blockSize);
        if (block.isEmpty() || dst.write(block) != block.size())
            return false;
    }
    return src.error() == QFile::NoError && dst.commit();
}

bool extract(Zip &zip, QFile &file, const QString &destination) {
    Archive archive;
    if (!readArchive(file, archive))
        return false;
    QFileInfo target(QDir::cleanPath(destination));
    if (link(target) || !QDir().mkpath(target.absoluteFilePath()))
        return false;
    target.refresh();
    auto root = target.canonicalFilePath();
    if (root.isEmpty() || !target.isDir() || link(target))
        return false;
    QDir base(root);
    QTemporaryDir staging(base.filePath(".ecompress-XXXXXX"));
    if (!staging.isValid())
        return false;
    auto temp = [&](int index) {
        return staging.filePath(QString::number(index));
    };
    Progress progress{zip, "解压缩进度", archive.total};
    for (int i = 0; i < archive.entries.size(); ++i) {
        auto &entry = archive.entries[i];
        if (!progress.begin(base.filePath(entry.name)) || !file.seek(entry.dataOffset))
            return false;
        QFile dst(temp(i));
        if (!entry.directory && !dst.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return false;
        if (!transfer<false>(file, entry.directory ? nullptr : &dst, entry, progress))
            return false;
        if (!entry.directory && !dst.flush())
            return false;
    }
    if (!progress.advance(0))
        return false;
    target.refresh();
    if (link(target) || target.canonicalFilePath() != root ||
        !prepareTargets(archive, base, QFileInfo(staging.path()), QFileInfo(file)))
        return false;
    for (int i = 0; i < archive.entries.size(); ++i) {
        const auto &entry = archive.entries.at(i);
        if (!entry.directory && !installFile(temp(i), base.filePath(entry.name)))
            return false;
    }
    return true;
}

QString path(Object *name) {
    // Replace separators as Unicode characters. A raw 0x5c replacement
    // would also alter the second byte of some GB18030 characters.
    auto value = str(name).replace('\\', '/');
    if (value.contains(QChar::Null) || value.startsWith("//") || value.startsWith(':') ||
        value.contains("://"))
        return {};
#ifdef Q_OS_WIN
    if (value.contains(':') &&
        (value.size() < 3 || value.at(1) != ':' || value.at(2) != '/' || value.mid(2).contains(':')))
        return {};
#endif
    return value;
}
} // namespace

namespace e::rt {
bool localDocumentPath(const QString &name) {
    auto path = QString(name).replace('\\', '/');
    if (path.isEmpty() || path.size() > 4096 || path.contains(QChar::Null) || path.startsWith("//") ||
        path.startsWith(':') || path.contains("://"))
        return false;
#ifdef Q_OS_WIN
    if (path.contains(':') &&
        (path.size() < 3 || path.at(1) != ':' || path.at(2) != '/' || path.mid(2).contains(':')))
        return false;
#else
    if (path.contains(':'))
        return false;
#endif
    QFileInfo file(path);
    return !link(file) && (!file.exists() || file.isFile()) && file.absoluteDir().exists();
}
bool readPackage(const QString &name, PackageParts &parts) {
    auto path = QString(name).replace('\\', '/');
    if (!localDocumentPath(path))
        return false;
    QFile file(path);
    Archive archive;
    archive.utf8 = true;
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxPackageBytes || !readArchive(file, archive) ||
        archive.total > maxPackageBytes || archive.entries.size() > maxPackageItems ||
        !archive.validPaths())
        return false;
    Zip zip;
    Progress progress{zip, {}, archive.total};
    PackageParts unpacked;
    for (auto &entry : archive.entries) {
        if (entry.size > maxPartBytes || !file.seek(entry.dataOffset))
            return false;
        QBuffer out;
        if (!out.open(QIODevice::WriteOnly) || !transfer<false>(file, &out, entry, progress))
            return false;
        if (!entry.directory)
            unpacked.insert(entry.name, out.data());
    }
    if (unpacked.isEmpty())
        return false;
    parts.swap(unpacked);
    return true;
}
bool writePackage(const QString &name, const PackageParts &parts) {
    auto path = QString(name).replace('\\', '/');
    if (parts.isEmpty() || parts.size() > maxPackageItems || !localDocumentPath(path))
        return false;
    Zip zip;
    Archive archive;
    archive.utf8 = true;
    auto now = QDateTime::currentDateTime();
    for (auto it = parts.cbegin(); it != parts.cend(); ++it) {
        if (it.value().size() > maxPartBytes ||
            !archive.append(it.key(), {}, false, it.value().size(), now) || archive.total > maxPackageBytes)
            return false;
    }
    return writeArchive(zip, archive, path, nullptr, &parts);
}
} // namespace e::rt

extern "C" {
Object *e_zip_new() {
    return new Zip;
}
void e_zip_encoding(i32 enabled) {
    utf8Names.store(enabled != 0);
}
Object *e_zip_message(Zip *zip) {
    return text(zip->message);
}
i32 e_zip_prepare(Zip *zip) {
    if (!zip || zip->active)
        return 0;
    zip->message.clear();
    return 1;
}
Object *e_zip_path(Object *name, i32 member) {
    auto value = path(name);
    return text(member && !safeName(value) ? QString{} : value);
}
i32 e_zip_kind(Object *source) {
    auto input = path(source);
    if (input.isEmpty())
        return 0;
    QFileInfo info(input);
    return !info.exists() ? 0 : info.isFile() ? 1 : info.isDir() ? 2 : 3;
}

i32 e_zip_compress(Zip *zip, Object *source, Object *destination) {
    if (!e_zip_prepare(zip))
        return 0;
    QScopedValueRollback<bool> active(zip->active, true);
    auto input = path(source), output = path(destination);
    QFileInfo info(input);
    if (input.isEmpty() || output.isEmpty() || !info.exists())
        return -1;
    Archive archive;
    if (!archive.collect(info, info.isFile() ? info.fileName() : QString{}, QFileInfo(output)))
        return 0;
    return writeArchive(*zip, archive, output);
}

i32 e_zip_binary(Zip *zip, Object *data, Object *destination, Object *name) {
    if (!e_zip_prepare(zip))
        return 0;
    QScopedValueRollback<bool> active(zip->active, true);
    auto output = path(destination), entry = path(name);
    if (output.isEmpty() || !safeName(entry))
        return -1;
    auto raw = bytes(data);
    QBuffer memory(&raw);
    Archive archive;
    if (raw.isEmpty() || !memory.open(QIODevice::ReadOnly) ||
        !archive.append(entry, {}, false, raw.size(), QDateTime::currentDateTime()))
        return 0;
    bool success = writeArchive(*zip, archive, output, &memory);
    zip->message.clear();
    return success;
}

i32 e_zip_extract(Zip *zip, Object *source, Object *destination) {
    if (!e_zip_prepare(zip))
        return 0;
    QScopedValueRollback<bool> active(zip->active, true);
    auto input = path(source), output = path(destination);
    QFileInfo info(input);
    if (input.isEmpty() || output.isEmpty() || !info.isFile())
        return -1;
    QFile file(input);
    if (link(info) || !file.open(QIODevice::ReadOnly))
        return 0;
    return extract(*zip, file, output);
}
} // extern "C"
