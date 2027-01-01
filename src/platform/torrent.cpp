#include "torrent_bencode.hpp"
#include "playback.hpp"
#include "../libs/dates.hpp"
#include "../rt_array.hpp"

namespace e::rt::torrent {
namespace {
thread_local QString lastError;
constexpr qint64 maxInput = 1024LL * 1024 * 1024;
constexpr int maxServers = 128, maxFiles = 8192;
struct Metadata {
    QString servers, comment, creator, name, checksum;
    qint64 total = 0;
    int pieceLength = 0, pieces = 0;
    QVector<qint64> sizes;
    QStringList names;
    double created = 0;
};

bool validName(const QString &name) {
    if (name.isEmpty() || name == "." || name == ".." || name.size() > 255 || name.endsWith('.') ||
        name.endsWith(' '))
        return false;
    for (QChar c : name)
        if (c.unicode() < 32 || c == '/' || c == '\\' || c == ':')
            return false;
    const auto stem = name.section('.', 0, 0).trimmed().toUpper();
    if (stem == "CON" || stem == "PRN" || stem == "NUL" || stem == "AUX" || stem == "CONIN$" ||
        stem == "CONOUT$")
        return false;
    return !(stem.size() == 4 && (stem.startsWith("LPT") || stem.startsWith("COM")) &&
             stem.back().isNumber());
}
QString argument(Object *value, int limit = 4096) {
    auto data = bytes(value);
    if (data.size() > limit || data.contains('\0'))
        fail("文本参数过长或含空字符");
    return QString::fromUtf8(data.constData(), data.size());
}
QString localFile(QString path) {
    path.replace('\\', '/');
    if (path.isEmpty() || path.startsWith("//") || path.contains("://") || path.startsWith(':') ||
        !validName(path.section('/', -1)))
        fail("请明确指定普通本地文件名");
#ifdef Q_OS_WIN
    if (path.at(0).isLetter() && path.mid(1, 2) == ":/") {
        if (path.indexOf(':', 2) >= 0)
            fail("本地文件路径无效");
    } else if (path.contains(':'))
        fail("本地文件路径无效");
#else
    if (path.contains(':'))
        fail("本地文件路径无效");
#endif
    auto file = playback::localPath(path);
    if (file.isEmpty() || file.startsWith("//"))
        fail("请指定本地普通文件，不支持链接和共享路径");
    auto info = QFileInfo(file);
    auto directory = info.dir().canonicalPath();
    if (directory.isEmpty() || directory.startsWith("//"))
        fail("本地目录不存在或不是本机路径");
    return QDir(directory).filePath(info.fileName());
}
QByteArray readFile(const QString &path) {
    QFileInfo info(localFile(path));
    if (!info.isFile() || info.isSymLink() || info.size() < 1 || info.size() > maxMetadata)
        fail("本地发布文件不存在、为空或超过 16 MiB");
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly) || file.isSequential())
        fail("无法读取本地发布文件");
    auto raw = file.read(maxMetadata + 1);
    if (file.error() != QFile::NoError || raw.size() != info.size())
        fail("读取发布文件失败或文件已改变");
    return raw;
}

struct Names {
    QByteArray encoding;
    explicit Names(const Value &root) {
        if (auto item = root.find("encoding")) {
            if (item->kind != 's' || item->data.size() > 64 || item->data.contains('\0'))
                fail("字符编码标记无效", -2);
            encoding = item->data.toUpper().trimmed();
            if (encoding == "GBK" || encoding == "GB2312" || encoding == "CP936")
                encoding = "GB18030";
        }
    }
    QString decode(const Value &v, bool utf8 = false, int limit = 65536) const {
        if (v.kind != 's' || v.data.size() > limit || v.data.contains('\0'))
            fail("发布文件文本无效或过长", -2);
        auto convert = [&](const QByteArray &encoding, QString &result) {
            auto codec = QTextCodec::codecForName(encoding);
            if (!codec)
                return false;
            QTextCodec::ConverterState state;
            result = codec->toUnicode(v.data.constData(), v.data.size(), &state);
            return !state.invalidChars && !state.remainingChars && !result.contains(QChar::Null);
        };
        QString result;
        // Optional .utf-8 keys take precedence over the older encoding.
        if (utf8 || encoding.isEmpty()) {
            if (convert("UTF-8", result))
                return result;
            if (!utf8 && convert("GB18030", result))
                return result;
        } else if (convert(encoding, result))
            return result;
        fail("无法解码发布文件文本", -2);
    }
    QString field(const Value &parent, const QByteArray &key, bool required = false) const {
        if (auto alternate = parent.find(key + ".utf-8"))
            return decode(*alternate, true);
        if (auto original = parent.find(key))
            return decode(*original);
        if (required)
            fail("缺少发布文件名");
        return {};
    }
    QString path(const Value &entry) const {
        auto preferred = entry.find("path.utf-8");
        auto &parts = preferred ? *preferred : entry.member("path", 'l');
        if (parts.kind != 'l' || parts.list.isEmpty() || parts.list.size() > 64)
            fail("发布文件中的相对路径无效");
        QString full;
        for (const auto &item : parts.list) {
            auto name = decode(item, preferred != nullptr, 1024);
            if (!validName(name) || full.size() + name.size() + 1 > 4096)
                fail("发布文件中的路径分量无效或过长");
            full += '\\' + name;
        }
        return full;
    }
};

QString serverList(const Value &root, const Names &names) {
    // Tracker entries are labels only. Never resolve a host or open a URL.
    QString result;
    int count = 0;
    auto append = [&](const Value &item) {
        if (++count > maxServers)
            fail("服务器列表过长");
        auto label = names.decode(item, false, 2048).trimmed();
        if (label.isEmpty())
            return;
        auto server = QUrl(label.contains("://") ? label : "http://" + label, QUrl::StrictMode);
        auto host = server.host();
        if (host.isEmpty() || !server.userInfo().isEmpty())
            return;
        if (host.contains(':'))
            host = '[' + host + ']';
        result += host + ':' + QString::number(server.port(80)) + ';';
    };
    // The SDK exposes the tiers, not a lone primary announce entry.
    if (auto tiers = root.find("announce-list")) {
        if (tiers->kind != 'l' || tiers->list.size() > maxServers)
            fail("服务器列表无效");
        for (const auto &tier : tiers->list) {
            if (tier.kind == 's')
                append(tier);
            else if (tier.kind == 'l')
                for (const auto &entry : tier.list)
                    append(entry);
            else
                fail("服务器分组无效");
        }
    }
    return result;
}
Metadata parse(const QByteArray &raw) {
    auto root = Reader(raw).parse();
    const auto &info = root.member("info", 'd');
    auto single = info.find("length");
    auto files = info.find("files");
    if (bool(single) == bool(files))
        fail("需要一种 v1 单文件或多文件布局");
    Names names(root);
    Metadata result;
    result.name = names.field(info, "name", true);
    if (!validName(result.name))
        fail("发布文件记录的名称无效");
    if (single) {
        if (single->kind != 'i' || single->number < 0)
            fail("文件长度无效");
        result.total = single->number;
    } else {
        if (files->kind != 'l' || files->list.isEmpty() || files->list.size() > maxFiles)
            fail("文件列表为空或超过 8192 项");
        QSet<QString> paths;
        for (const auto &entry : files->list) {
            auto size = entry.member("length", 'i').number;
            if (size < 0 || size > std::numeric_limits<qint64>::max() - result.total)
                fail("文件总长度超出范围");
            if (entry.find("symlink path"))
                fail("不支持符号链接条目");
            auto path = names.path(entry);
            if (paths.contains(path))
                fail("发布文件中有重名条目");
            paths.insert(path);
            result.names.append(path);
            result.sizes.append(size);
            result.total += size;
        }
    }
    auto length = info.member("piece length", 'i').number;
    if (length <= 0 || length > std::numeric_limits<int>::max())
        fail("每块长度无效");
    const auto &pieces = info.member("pieces", 's').data;
    result.pieceLength = int(length);
    result.pieces = pieces.size() / 20;
    if (pieces.size() % 20 || result.pieces != result.total / length + (result.total % length != 0))
        fail("分块数量与文件总长度不符");
    result.checksum =
        QString::fromLatin1(QCryptographicHash::hash(QByteArray::fromRawData(raw.constData() + info.start,
                                                                             info.end - info.start),
                                                     QCryptographicHash::Sha1)
                                .toHex());
    result.comment = names.field(root, "comment");
    result.creator = names.field(root, "created by");
    result.servers = serverList(root, names);
    auto stamp = root.find("creation date");
    if (stamp && (stamp->kind != 'i' || stamp->number < 0 || stamp->number > 253402300799LL))
        fail("文件建立时间无效");
    auto local = QDateTime::fromSecsSinceEpoch(stamp ? stamp->number : 0, Qt::LocalTime);
    if (!local.isValid() || local.date().year() > 9999)
        fail("文件建立时间超出范围");
    result.created = serial(local.date(), local.time());
    return result;
}

QByteArray gbk(const QString &value) {
    auto codec = QTextCodec::codecForName("GBK");
    if (!codec)
        fail("当前系统不支持 GBK 编码", -2);
    auto raw = codec->fromUnicode(value);
    if (codec->toUnicode(raw) != value)
        fail("原版发布文件的 GBK 编码无法表示给定文本", -2);
    return raw;
}
QByteArray encodeServers(const QString &list) {
    auto labels = list.split(';', Qt::SkipEmptyParts);
    if (labels.isEmpty() || labels.size() > maxServers)
        fail("请提供 1 至 128 个以分号分隔的服务器名称");
    QByteArray first, tiers;
    for (const auto &item : labels) {
        auto name = item.trimmed();
        if (name.isEmpty() || name.size() > 2048 || name.contains('\r') || name.contains('\n'))
            fail("服务器名称无效或过长");
        auto encodedName = encoded(gbk(name));
        if (first.isEmpty())
            first = encodedName;
        tiers += 'l' + encodedName + 'e';
    }
    auto result = "8:announce" + first;
    if (labels.size() > 1)
        result += "13:announce-listl" + tiers + 'e';
    return result;
}
QString destination(QString directory, const QFileInfo &source) {
    directory.replace('\\', '/');
    if (directory.isEmpty())
        fail("请指定现有的本地发布目录", -3);
    if (!directory.endsWith('/'))
        directory += '/';
    const auto base = source.completeBaseName();
    if (base.isEmpty() || !validName(base + ".torrent"))
        fail("不能根据文件名生成发布文件名");
    QString path;
    try {
        path = localFile(directory + base + ".torrent");
    } catch (const Failure &) {
        fail("请指定现有的本地发布目录", -3);
    }
    if (QFileInfo::exists(path))
        fail("拒绝覆盖已有的发布文件", -3);
    return path;
}
QByteArray hashes(const QFileInfo &source, int length) {
    QFile input(source.filePath());
    if (!input.open(QIODevice::ReadOnly) || input.isSequential() || input.size() != source.size())
        fail("无法打开源文件或源文件已变更", -4);
    QByteArray pieces;
    qint64 remaining = source.size();
    while (remaining > 0) {
        auto size = qMin<qint64>(length, remaining);
        auto chunk = input.read(size);
        if (chunk.size() != size)
            fail("未能读完本地文件分块", -4);
        pieces += QCryptographicHash::hash(chunk, QCryptographicHash::Sha1);
        remaining -= size;
    }
    if (input.error() != QFile::NoError || input.size() != source.size() ||
        input.fileTime(QFileDevice::FileModificationTime) != source.lastModified())
        fail("读取分块时源文件发生变化", -4);
    return pieces;
}
void create(const QString &path, const QString &servers, const QString &directory, int length,
            const QString &comment, const QString &creator) {
    if (length < 32768 || length > 2097152 || (length & (length - 1)))
        fail("仅支持单个普通文件，块大小应为 KB32 至 KB2048");
    const QFileInfo source(localFile(path));
    if (!source.isFile() || source.isSymLink() || source.size() < 0 || source.size() > maxInput)
        fail("请指定不超过 1 GiB 的普通本地文件，不支持目录扫描");
    auto target = destination(directory, source);
    auto name = gbk(source.fileName());
    auto raw = "d" + encodeServers(servers);
    raw += "7:comment" + encoded(gbk(comment));
    raw += "10:created by" + encoded(gbk(creator));
    raw += "13:creation date" + encoded(QDateTime::currentSecsSinceEpoch());
    raw += "8:encoding3:GBK4:infod6:length" + encoded(source.size());
    raw += "4:name" + encoded(name);
    raw += "12:piece length" + encoded(length);
    raw += "6:pieces" + encoded(hashes(source, length)) + "ee";
    if (raw.size() > maxMetadata)
        fail("生成的发布文件过长", -2);
    // Commit only after reading the entire explicit input. NewOnly keeps an
    // existing destination intact even if it appears during hashing.
    QFile output(target);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        fail("无法新建发布文件，已有文件不会覆盖", -3);
    if (output.write(raw) != raw.size() || !output.flush()) {
        output.remove();
        fail("未能写完发布文件", -3);
    }
}
} // namespace

extern "C" {
i32 e_torrent_read(Object *path, Object **servers, Object **comment, Object **creator, Object **name,
                   i64 *total, i32 *pieceLength, i32 *pieces, Array *sizes, Array *names, Object **hash,
                   double *date) {
    lastError.clear();
    try {
        if (!sizes || !names || sizes->managed || !names->managed || sizes->make || names->make ||
            sizes->dims.size() > 1 || names->dims.size() > 1)
            fail("发布信息需要长度和名称两个一维数组");
        auto info = parse(readFile(argument(path)));
        replace(servers, info.servers);
        replace(comment, info.comment);
        replace(creator, info.creator);
        replace(name, info.name);
        if (total)
            *total = info.total;
        if (pieceLength)
            *pieceLength = info.pieceLength;
        if (pieces)
            *pieces = info.pieces;
        i32 n = info.names.size();
        sizes->resize(false, 1, &n);
        names->resize(false, 1, &n);
        for (int i = 0; i < n; ++i) {
            sizes->data[size_t(i)].value = info.sizes.at(i);
            replace(&names->data[size_t(i)].object, info.names.at(i));
        }
        replace(hash, info.checksum);
        if (date)
            *date = info.created;
        return 1;
    } catch (const Failure &problem) {
        lastError = problem.reason;
        return 0;
    }
}
i32 e_torrent_create(Object *path, Object *servers, Object *directory, i32 length, Object *comment,
                     Object *creator) {
    lastError.clear();
    try {
        create(argument(path), argument(servers, 65536), argument(directory), length,
               argument(comment, 65536), argument(creator, 4096));
        return 0;
    } catch (const Failure &problem) {
        lastError = problem.reason;
        return problem.code;
    }
}
Object *e_torrent_error() {
    return text(lastError);
}
}
} // namespace e::rt::torrent
