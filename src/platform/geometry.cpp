#include "../libs/extensions.hpp"
#include "../libs/variant.hpp"
#include "../libs/wide.hpp"
#include "../rt_record.hpp"
#include <QtEndian>
#include <QtPrintSupport/QPageSetupDialog>
#include <QtPrintSupport/QPrintDialog>
#include <QtPrintSupport/QPrinter>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#ifdef Q_OS_WIN
#include "localfile_win.hpp"
#endif

using namespace e::rt;
namespace {
QApplication *application() {
    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    return app && app->thread() == QThread::currentThread() ? app : nullptr;
}
// A platform call can only draw a project-owned client area. Qt windows
// created by a dialog, a plugin or the platform itself do not qualify.
QList<QWidget *> projectWindows() {
    QList<QWidget *> windows;
    if (!application())
        return windows;
    auto *active = QApplication::activeWindow();
    for (auto *w : QApplication::topLevelWidgets()) {
        if (!w || !w->isWindow() || !projectControlHandle(w))
            continue;
        if (w == active)
            windows.prepend(w);
        else
            windows.append(w);
    }
    return windows;
}
QWidget *projectWindow() {
    auto windows = projectWindows();
    for (auto *w : windows)
        if (w->isVisible())
            return w;
    return windows.size() == 1 ? windows.first() : nullptr;
}
QImage drawRegion(QWidget *w, const QRect &rect) {
    if (!w || !projectControlHandle(w) || rect.isEmpty() || !w->rect().contains(rect) ||
        rect.width() > 16384 || rect.height() > 16384 || qint64(rect.width()) * rect.height() > 16777216)
        return {};
    static thread_local bool rendering = false;
    if (rendering)
        return {};
    QScopedValueRollback<bool> guard(rendering, true);
    QImage image(rect.size(), QImage::Format_RGB32);
    if (image.isNull())
        return {};
    image.fill(Qt::white);
    w->render(&image, QPoint(), QRegion(rect), QWidget::DrawWindowBackground | QWidget::DrawChildren);
    return image;
}
QByteArray bitmap(const QImage &image) {
    if (image.isNull())
        return {};
    QByteArray data;
    QBuffer buf(&data);
    if (!buf.open(QIODevice::WriteOnly) || !image.save(&buf, "BMP"))
        return {};
    return data;
}
Object *octets(const QByteArray &data) {
    return new Text(data);
}
Record *plain(Object *object, int count, unsigned objects) {
    auto *record = dynamic_cast<Record *>(object);
    if (!record || record->methods || record->destroy || record->fields.size() != size_t(count) ||
        record->kinds.size() != size_t(count))
        return nullptr;
    for (int i = 0; i < count; ++i) {
        bool managed = (objects >> i) & 1;
        if (record->kinds[size_t(i)] != int(managed))
            return nullptr;
        if (managed) {
            auto *value = record->fields[size_t(i)].object;
            if (value && !dynamic_cast<Text *>(value))
                return nullptr;
        }
    }
    return record;
}

QString localPath(const Object *source, bool write = false) {
#ifdef Q_OS_WIN
    auto path = winfile::localPath(str(source), write);
#else
    QString value = QDir::fromNativeSeparators(str(source));
    if (value.isEmpty() || value.contains(QChar::Null) || value.contains("://") || value.startsWith(':') ||
        value.startsWith("//") || value.startsWith("\\\\"))
        return {};
    auto path = QDir::cleanPath(QDir::current().absoluteFilePath(value));
    QFileInfo info(path);
    if (info.isSymLink() || (!info.isFile() && (!write || info.exists())))
        return {};
#endif
    if (write && path.endsWith(".lnk", Qt::CaseInsensitive))
        return {};
    return path;
}
QByteArray readLocal(const QString &path, int limit) {
#ifdef Q_OS_WIN
    return winfile::readLocal(path, limit);
#else
    if (path.isEmpty())
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto size = file.size();
    if (size <= 0 || size > limit)
        return {};
    auto data = file.read(size);
    if (data.size() != size || size != file.size())
        return {};
    return data;
#endif
}
bool saveLocal(const QString &path, const QByteArray &data) {
    if (path.isEmpty() || data.isEmpty())
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
bool clipboardImage(const QImage &image) {
    if (!application() || image.isNull())
        return false;
    auto *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return false;
    clipboard->setImage(image);
    return true;
}

struct BadFile {};
void check(bool valid) {
    if (!valid)
        throw BadFile{};
}
// All offsets below are file-relative, little endian and checked before use.
// This reader does not ask the OS loader to map binaries or resolve shell links.
struct Block {
    const char *p;
    int length;
    explicit Block(const QByteArray &data) : p(data.constData()), length(data.size()) {}
    Block(const char *bytes, int n) : p(bytes), length(n) {}
    Block part(qint64 offset, qint64 size) const {
        check(offset >= 0 && size >= 0 && offset <= length && size <= length - offset);
        return {p + offset, int(size)};
    }
    Block rest(qint64 at) const { return part(at, length - at); }
    quint16 u16(qint64 i) const { return qFromLittleEndian<quint16>(part(i, 2).p); }
    quint32 u32(qint64 i) const { return qFromLittleEndian<quint32>(part(i, 4).p); }
    QByteArray copy() const { return QByteArray(p, length); }
    QString string(int offset, bool wide = true, int *after = nullptr) const {
        auto b = rest(offset);
        if (!wide) {
            const auto *end = static_cast<const char *>(std::memchr(b.p, 0, size_t(b.length)));
            check(end && end - b.p <= 32767);
            if (after)
                *after = offset + int(end - b.p) + 1;
            return decode(QByteArray(b.p, int(end - b.p)));
        }
        QString value;
        for (int i = 0; i + 1 < b.length && i <= 65534; i += 2) {
            ushort c = b.u16(i);
            if (!c) {
                if (after)
                    *after = offset + i + 2;
                return value;
            }
            value.append(QChar(c));
        }
        throw BadFile{};
    }
    QString fixedString(bool wide) const {
        check(length <= 131070);
        if (!wide) {
            check(!std::memchr(p, 0, size_t(length)));
            return decode(copy());
        }
        check(!(length & 1));
        QString value;
        for (int i = 0; i < length; i += 2) {
            auto c = u16(i);
            check(c != 0);
            value += QChar(c);
        }
        return value;
    }
};

struct Resources {
    struct Entry {
        quint32 id, offset;
    };
    const Block file;
    Block tree{nullptr, 0};
    int table = 0, count = 0;
    explicit Resources(const Block &image) : file(image) {
        check(file.u16(0) == 0x5a4d);
        qint64 offset = file.u32(0x3c);
        check(offset >= 64 && file.u32(offset) == 0x4550);
        count = file.u16(offset + 6);
        check(count > 0 && count <= 96);
        auto optional = file.part(offset + 24, file.u16(offset + 20));
        auto magic = optional.u16(0);
        check(magic == 0x10b || magic == 0x20b);
        int directory = magic == 0x10b ? 96 : 112;
        check(optional.u32(directory - 4) >= 3);
        table = int(offset) + 24 + optional.length;
        file.part(table, count * 40);
        auto rva = optional.u32(directory + 16), size = optional.u32(directory + 20);
        check(rva && size >= 16);
        tree = at(rva, size);
    }
    Block at(quint32 rva, quint32 size) const {
        for (int i = 0; i < count; ++i) {
            int row = table + 40 * i;
            auto base = file.u32(row + 12), extent = file.u32(row + 16);
            if (rva < base || rva - base > extent || size > extent - (rva - base))
                continue;
            return file.part(qint64(file.u32(row + 20)) + (rva - base), size);
        }
        throw BadFile{};
    }
    QVector<Entry> entries(quint32 directory) const {
        int n = tree.u16(qint64(directory) + 12) + tree.u16(qint64(directory) + 14);
        check(n > 0 && n <= 16384);
        auto names = tree.part(qint64(directory) + 16, 8 * n);
        QVector<Entry> result;
        result.reserve(n);
        for (int i = 0; i < n; ++i)
            result.append({names.u32(8 * i), names.u32(8 * i + 4)});
        return result;
    }
    static quint32 subdir(Entry entry) {
        check(entry.offset & 0x80000000u);
        return entry.offset & 0x7fffffffu;
    }
    QVector<Entry> type(quint32 key) const {
        for (auto entry : entries(0))
            if (entry.id == key)
                return entries(subdir(entry));
        throw BadFile{};
    }
    Block data(Entry name, quint16 *language = nullptr) const {
        auto leaf = entries(subdir(name)).first();
        check(!(leaf.offset & 0x80000000u));
        if (language)
            *language = quint16(leaf.id);
        auto info = tree.part(leaf.offset, 16);
        check(info.u32(4) > 0 && info.u32(4) <= 16 * 1024 * 1024);
        return at(info.u32(0), info.u32(4));
    }
};
struct VersionNode {
    QString key;
    Block bytes, value;
    int children;
    explicit VersionNode(Block raw) : bytes(raw.part(0, raw.u16(0))), value(nullptr, 0), children(0) {
        int end = 0;
        key = bytes.string(6, true, &end);
        int offset = (end + 3) & ~3;
        int size = bytes.u16(2) * (bytes.u16(4) ? 2 : 1);
        if (size)
            value = bytes.part(offset, size);
        children = (offset + size + 3) & ~3;
    }
    template <class Visit> void each(const Visit &visit) const {
        int seen = 0;
        for (int p = children; p + 6 <= bytes.length;) {
            check(++seen <= 1024);
            VersionNode node(bytes.rest(p));
            visit(node);
            p += (node.bytes.length + 3) & ~3;
        }
    }
};
bool versionInfo(Object *input, Object *out) {
    auto *r = plain(out, 11, 2047);
    if (!r)
        return false;
    auto bytes = readLocal(localPath(input), 128 * 1024 * 1024);
    try {
        Resources pe{Block(bytes)};
        quint16 language = 0;
        VersionNode root(pe.data(pe.type(16).first(), &language));
        check(root.key == "VS_VERSION_INFO");
        QStringList keys = {"FileVersion",    "FileDescription", "InternalName",     "CompanyName",
                            "LegalCopyright", "LegalTrademarks", "OriginalFilename", "ProductName",
                            "ProductVersion", "Language",        "Comments"};
        QVector<QString> values(keys.size());
        bool found = false;
        if (root.value.length >= 52 && root.value.u32(0) == 0xfeef04bdu) {
            auto version = [&](int off) {
                return QString("%1.%2.%3.%4")
                    .arg(root.value.u16(off + 2))
                    .arg(root.value.u16(off))
                    .arg(root.value.u16(off + 6))
                    .arg(root.value.u16(off + 4));
            };
            values[0] = version(8);
            values[8] = version(16);
            found = true;
        }
        bool haveTable = false;
        root.each([&](const VersionNode &info) {
            if (info.key != "StringFileInfo")
                return;
            info.each([&](const VersionNode &table) {
                if (haveTable)
                    return;
                if (table.key.size() == 8) {
                    bool ok = false;
                    auto id = table.key.left(4).toUShort(&ok, 16);
                    if (ok)
                        language = id;
                }
                table.each([&](const VersionNode &entry) {
                    int field = keys.indexOf(entry.key);
                    if (field < 0 || entry.value.length < 2)
                        return;
                    auto value = entry.value.string(0);
                    if (!value.isEmpty())
                        values[field] = value;
                    found = true;
                    haveTable = true;
                });
            });
        });
        if (!found)
            return false;
        if (values[9].isEmpty() && language)
            values[9] = QString("%1").arg(language, 4, 16, QChar('0')).toUpper();
        for (int i = 0; i < values.size(); ++i)
            if (!writeValue(&r->fields[size_t(i)].object, e::ir::Text, values.at(i)))
                return false;
        return true;
    } catch (const BadFile &) {
        return false;
    }
}
struct LocalIcon {
    struct Image {
        int width, height, depth;
        Block payload;
    };
    QByteArray file;
    int count = 0;
    static int checkedCount(Block header) {
        check(header.u16(0) == 0 && header.u16(2) == 1);
        int n = header.u16(4);
        check(n > 0 && n <= 256);
        return n;
    }
    // Convert the native group directory and its individually indexed icon
    // payloads to a standalone, multi-resolution ICO stream.
    void collect(Block input, int index) {
        if (input.u16(0) == 0 && input.u16(2) == 1) {
            check(index == 0);
            count = 1;
            file = input.copy();
            return;
        }
        Resources pe(input);
        auto groups = pe.type(14);
        count = groups.size();
        check(index >= 0 && index < count);
        auto group = pe.data(groups.at(index));
        int n = checkedCount(group);
        group.part(6, 14 * n);
        QHash<quint32, Resources::Entry> images;
        for (auto key : pe.type(3))
            images.insert(key.id, key);
        file = group.part(0, 6).copy();
        file.resize(6 + 16 * n);
        for (int i = 0; i < n; ++i) {
            auto part = group.part(6 + i * 14, 14);
            int id = part.u16(12);
            check(images.contains(id));
            auto image = pe.data(images.value(id));
            check(image.length == int(part.u32(8)) && file.size() <= 32 * 1024 * 1024 - image.length);
            std::memcpy(file.data() + 6 + 16 * i, part.p, 12);
            qToLittleEndian<quint32>(file.size(), file.data() + 18 + 16 * i);
            file.append(image.p, image.length);
        }
    }
    Image best() const {
        Block input(file);
        int n = checkedCount(input);
        input.part(6, n * 16);
        Image best{0, 0, 0, {nullptr, 0}};
        for (int i = 0; i < n; ++i) {
            auto frame = input.part(6 + 16 * i, 16);
            int w = uchar(frame.p[0]), h = uchar(frame.p[1]);
            if (!w)
                w = 256;
            if (!h)
                h = 256;
            check(frame.u32(12) >= quint32(6 + 16 * n));
            auto payload = input.part(frame.u32(12), frame.u32(8));
            int bpp = frame.u16(6);
            if (payload.length >= 24 && !std::memcmp(payload.p, "\x89PNG\r\n\x1a\n", 8)) {
                check(qFromBigEndian<quint32>(payload.p + 16) == quint32(w) &&
                      qFromBigEndian<quint32>(payload.p + 20) == quint32(h));
            } else {
                auto header = payload.u32(0);
                check(header >= 40 && header <= quint32(payload.length) && int(payload.u32(4)) == w &&
                      int(payload.u32(8)) == h * 2 && payload.u16(12) == 1 && !payload.u32(16));
                bpp = payload.u16(14);
                check(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32);
                auto colors = payload.u32(32);
                if (!colors && bpp <= 8)
                    colors = 1u << bpp;
                check(colors <= 256);
                payload.part(header + 4 * colors, ((w * bpp + 31) / 32) * 4 * h);
            }
            if (w * h > best.width * best.height || (w * h == best.width * best.height && bpp > best.depth))
                best = {w, h, bpp, payload};
        }
        return best;
    }
    QImage decodeImage() const {
        auto frame = best();
        auto data = frame.payload;
        if (!std::memcmp(data.p, "\x89PNG\r\n\x1a\n", 8))
            return QImage::fromData(data.copy(), "PNG");
        int w = frame.width, h = frame.height, bits = frame.depth;
        int palette = int(data.u32(0)), colors = int(data.u32(32));
        if (!colors && bits <= 8)
            colors = 1 << bits;
        int start = palette + 4 * colors, stride = ((w * bits + 31) / 32) * 4,
            maskStride = ((w + 31) / 32) * 4;
        int mask = start + stride * h;
        bool hasMask = mask + h * maskStride <= data.length, alpha = false;
        QImage image(w, h, QImage::Format_ARGB32);
        check(!image.isNull());
        for (int y = 0; y < h; ++y) {
            auto *dest = reinterpret_cast<QRgb *>(image.scanLine(h - y - 1));
            auto row = data.part(start + y * stride, stride);
            auto *p = reinterpret_cast<const uchar *>(row.p);
            for (int x = 0; x < w; ++x) {
                if (bits == 32) {
                    dest[x] = row.u32(4 * x);
                    alpha |= qAlpha(dest[x]) != 0;
                } else if (bits == 24)
                    dest[x] = qRgb(p[3 * x + 2], p[3 * x + 1], p[3 * x]);
                else if (bits == 16) {
                    int rgb = row.u16(2 * x);
                    dest[x] = qRgb(((rgb >> 10) & 31) * 255 / 31, ((rgb >> 5) & 31) * 255 / 31,
                                   (rgb & 31) * 255 / 31);
                } else {
                    int k = (p[x * bits / 8] >> (8 - bits - (x * bits) % 8)) & ((1 << bits) - 1);
                    check(k < colors);
                    dest[x] = data.u32(palette + k * 4) | 0xff000000u;
                }
            }
        }
        if (!alpha)
            for (int y = 0; y < h; ++y) {
                auto *dest = reinterpret_cast<QRgb *>(image.scanLine(h - y - 1));
                for (int x = 0; x < w; ++x) {
                    bool clear =
                        hasMask && (uchar(data.p[mask + y * maskStride + x / 8]) & (128 >> (x % 8)));
                    dest[x] = (dest[x] & 0xffffffu) | (clear ? 0 : 0xff000000u);
                }
            }
        return image;
    }
};
int extractIcon(Object *resource, bool toClipboard, Object *target, int index) {
    auto path = localPath(resource);
    auto bytes = readLocal(path, 128 * 1024 * 1024);
    try {
        LocalIcon icon;
        icon.collect(Block(bytes), index);
        auto image = icon.decodeImage();
        if (image.isNull())
            return 0;
        if (toClipboard)
            return clipboardImage(image) ? icon.count : 0;
        if (str(target).isEmpty())
            return icon.count;
        auto destination = localPath(target, true);
        if (destination.isEmpty() || path.compare(destination, Qt::CaseInsensitive) == 0)
            return 0;
        auto ext = QFileInfo(destination).suffix().toLower();
        QByteArray data;
        if (ext == "ico")
            data = icon.file;
        else if (ext == "bmp")
            data = bitmap(image);
        return saveLocal(destination, data) ? icon.count : 0;
    } catch (const BadFile &) {
        return 0;
    }
}

bool localReference(QString value) {
    value = value.trimmed();
    value.replace('\\', '/');
    if (value.startsWith("//") || value.contains(QChar::Null))
        return false;
    int colon = value.indexOf(':');
    return colon < 0 ||
           (colon == 1 && value.front().isLetter() && value.indexOf(':', 2) < 0 && !value.contains("://"));
}
QString linkInfoPath(Block link) {
    int header = int(link.u32(4));
    check(header >= 28 && header <= link.length && link.u32(8) == 1);
    auto field = [&](int ansiOffset, int unicodeOffset) {
        quint32 wide = header >= 36 ? link.u32(unicodeOffset) : 0;
        auto offset = wide ? wide : link.u32(ansiOffset);
        if (!offset)
            return QString{};
        check(offset >= quint32(header) && offset < quint32(link.length));
        return link.string(int(offset), wide != 0);
    };
    auto path = field(16, 28), suffix = field(24, 32);
    check(!path.isEmpty() && localReference(path) && localReference(suffix));
    if (!suffix.isEmpty() && !path.endsWith(suffix, Qt::CaseInsensitive)) {
        if (!path.endsWith('\\') && !path.endsWith('/') && !suffix.startsWith('\\') &&
            !suffix.startsWith('/'))
            path += '\\';
        path += suffix;
    }
    return path;
}
bool shortcut(Object *filename, Object **target, Object **arguments, Object **working, Object **icon,
              i32 *mode, i32 *key, Object **comment) {
    auto path = localPath(filename);
    if (!target || !arguments || !working || !icon || !mode || !key || !comment ||
        !path.endsWith(".lnk", Qt::CaseInsensitive))
        return false;
    auto data = readLocal(path, 4 * 1024 * 1024);
    try {
        Block input(data);
        check(input.u32(0) == 76 &&
              input.part(4, 16).copy() == QByteArray::fromHex("0114020000000000c000000000000046"));
        auto flags = input.u32(20);
        auto iconIndex = i32(input.u32(56));
        auto show = input.u32(60);
        auto hotkey = input.u16(64);
        int cursor = 76;
        if (flags & 1)
            cursor += input.u16(cursor) + 2;
        QString destination;
        if (flags & 2) {
            auto link = input.part(cursor, input.u32(cursor));
            destination = linkInfoPath(link);
            cursor += link.length;
        }
        const bool unicode = flags & 128;
        auto entry = [&](int bit) {
            if (!(flags & bit))
                return QString{};
            int count = input.u16(cursor);
            cursor += 2;
            auto field = input.part(cursor, count * (unicode ? 2 : 1));
            cursor += field.length;
            return field.fixedString(unicode);
        };
        auto remark = entry(4), relative = entry(8), start = entry(16), args = entry(32), image = entry(64);
        // Never dereference any path stored in the shortcut, expand environment
        // strings, invoke a shell handler, or inspect tracking/extra-data blocks.
        if (destination.isEmpty())
            destination = relative;
        if (destination.isEmpty() || !localReference(destination) || !localReference(relative) ||
            !localReference(start) || !localReference(image))
            return false;
        if (!image.isEmpty())
            image += "," + QString::number(iconIndex);
        *mode = show == 3 ? 3 : show == 7 || show == 2 ? 2 : 1;
        *key = hotkey;
        return writeValue(target, e::ir::Text, destination) && writeValue(arguments, e::ir::Text, args) &&
               writeValue(working, e::ir::Text, start) && writeValue(icon, e::ir::Text, image) &&
               writeValue(comment, e::ir::Text, remark);
    } catch (const BadFile &) {
        return false;
    }
}
QString hotkeyName(int code) {
    int key = code & 255;
    if (!key)
        return {};
    if ((key >= 48 && key <= 57) || (key >= 65 && key <= 90))
        return QString(QChar(ushort(key)));
    if (key >= 112 && key <= 135)
        return "F" + QString::number(key - 111);
    if (key >= 96 && key <= 105)
        return "Num " + QString::number(key - 96);
    switch (key) {
        case 8:
            return "Backspace";
        case 9:
            return "Tab";
        case 13:
            return "Enter";
        case 27:
            return "Esc";
        case 32:
            return "Space";
        case 33:
            return "Page Up";
        case 34:
            return "Page Down";
        case 35:
            return "End";
        case 36:
            return "Home";
        case 37:
            return "Left";
        case 38:
            return "Up";
        case 39:
            return "Right";
        case 40:
            return "Down";
        case 45:
            return "Insert";
        case 46:
            return "Delete";
        case 106:
            return "Num *";
        case 107:
            return "Num +";
        case 109:
            return "Num -";
        case 110:
            return "Num .";
        case 111:
            return "Num /";
        default:
            return QString::number(key);
    }
}

// The SDK accepts a printf-like subset. Convert values explicitly so the
// format string can never direct C variadic reads or pointer writes.
class Format {
    static constexpr int maxOutput = 1024 * 1024, maxDigits = 65536;
    const QString source;
    const Array *arguments;
    const bool wideOutput;
    int cursor = 0, next = 0;
    QString output = QStringLiteral("");

    bool consume(char c) {
        if (cursor >= source.size() || source.at(cursor) != QLatin1Char(c))
            return false;
        ++cursor;
        return true;
    }
    const QVariant &argument() {
        check(next < int(arguments->data.size()));
        const auto *value = dynamic_cast<ComponentValue *>(arguments->data.at(size_t(next++)).object);
        check(value != nullptr);
        return value->value;
    }
    int field() {
        if (consume('*')) {
            auto n = integer(argument());
            check(n >= -maxDigits && n <= maxDigits);
            return int(n);
        }
        int value = 0;
        while (cursor < source.size() && source.at(cursor) >= '0' && source.at(cursor) <= '9') {
            value = value * 10 + source.at(cursor++).unicode() - '0';
            check(value <= maxDigits);
        }
        return value;
    }
    static qint64 integer(const QVariant &value) {
        if (value.userType() == QMetaType::Float || value.type() == QVariant::Double) {
            double d = value.toDouble();
            return d >= -0x1p63 && d < 0x1p63 ? qint64(d) : 0;
        }
        return value.toLongLong();
    }
    // A width counts encoded bytes, W counts UTF-16 units. A precision
    // limit must not split a GB18030 sequence or a surrogate pair.
    int fitText(QString &s, int precision) const {
        check(s.size() <= maxOutput);
        if (wideOutput) {
            if (precision >= 0 && precision < s.size()) {
                if (precision && s.at(precision - 1).isHighSurrogate() && s.at(precision).isLowSurrogate())
                    --precision;
                s.truncate(precision);
            }
            return s.size();
        }
        const auto encoded = ansi(s);
        if (precision < 0 || precision >= encoded.size())
            return encoded.size();
        int n = 0;
        while (n < precision) {
            int step = uchar(encoded.at(n)) < 128 ? 1 : 2;
            if (step == 2 && n + 1 < encoded.size() && encoded.at(n + 1) >= '0' && encoded.at(n + 1) <= '9')
                step = 4;
            if (n + step > precision)
                break;
            n += step;
        }
        s = decode(encoded.left(n));
        return n;
    }
    void item() {
        bool left = false, plus = false, blank = false, zero = false, prefix = false;
        for (;;) {
            if (consume('-'))
                left = true;
            else if (consume('+'))
                plus = true;
            else if (consume(' '))
                blank = true;
            else if (consume('0'))
                zero = true;
            else if (consume('#'))
                prefix = true;
            else
                break;
        }
        int width = field();
        if (width < 0) {
            left = true;
            width = -width;
        }
        int precision = consume('.') ? qMax(-1, field()) : -1;
        // Both Windows ABIs use 32-bit long. Only ll and I64 select
        // 64-bit integers. For text, h/l override the A/W input encoding.
        int bits = 32, encoding = -1;
        if (consume('l')) {
            if (consume('l'))
                bits = 64;
            else
                encoding = 1;
        } else if (consume('h')) {
            bits = consume('h') ? 8 : 16;
            encoding = 0;
        } else if (consume('I')) {
            if (consume('6')) {
                check(consume('4'));
                bits = 64;
            } else
                check(consume('3') && consume('2'));
        } else if (consume('w'))
            encoding = 1;
        check(cursor < source.size());
        const auto &v = argument();
        char spec = source.at(cursor++).toLatin1();
        const bool wideInput =
            encoding == -1 ? (wideOutput != (spec == 'S' || spec == 'C')) : encoding == 1;
        QString sign, body;
        int units = 0;
        switch (spec) {
            case 's':
            case 'S': {
                if (v.type() == QVariant::ByteArray) {
                    auto data = v.toByteArray();
                    check(data.size() <= 4 * maxOutput);
                    if (wideInput)
                        body = decodeWide(data);
                    else {
                        int end = data.indexOf('\0');
                        if (end >= 0)
                            data.truncate(end);
                        body = decode(data);
                    }
                } else
                    body = valueString(v);
                units = fitText(body, precision);
                zero = false;
                break;
            }
            case 'c':
            case 'C': {
                body = QString(QChar(ushort(integer(v) & (wideInput ? 65535 : 255))));
                units = fitText(body, -1);
                zero = false;
                break;
            }
            case 'd':
            case 'i': {
                qint64 number = integer(v);
                if (bits == 8)
                    number = qint8(number);
                else if (bits == 16)
                    number = qint16(number);
                else if (bits == 32)
                    number = qint32(number);
                if (number < 0)
                    sign = "-";
                else if (plus)
                    sign = "+";
                else if (blank)
                    sign = " ";
                if (number || precision != 0)
                    body = QString::number(number < 0 ? quint64(0) - quint64(number) : quint64(number));
                break;
            }
            case 'u':
            case 'o':
            case 'x':
            case 'X': {
                auto number = quint64(integer(v));
                if (bits < 64)
                    number &= (quint64(1) << bits) - 1;
                if (number || precision != 0)
                    body = QString::number(number, spec == 'u' ? 10 : spec == 'o' ? 8 : 16);
                if (spec == 'X')
                    body = body.toUpper();
                if (prefix && spec == 'o' && !body.startsWith('0') && precision <= body.size())
                    sign = "0";
                if (prefix && number && (spec == 'x' || spec == 'X'))
                    sign = spec == 'x' ? "0x" : "0X";
                break;
            }
            case 'f':
            case 'F':
            case 'g':
            case 'G':
            case 'e':
            case 'E': {
                double d = v.toDouble();
                check(precision <= 512);
                if (std::signbit(d))
                    sign = "-";
                else if (plus)
                    sign = "+";
                else if (blank)
                    sign = " ";
                body = QString::number(std::abs(d), spec, precision < 0 ? 6 : precision);
                if (!precision && prefix && !body.contains('.'))
                    body += '.';
                precision = -1;
                break;
            }
            default:
                throw BadFile{};
        }
        if (spec != 's' && spec != 'S' && spec != 'c' && spec != 'C') {
            if (precision >= 0) {
                zero = false;
                body = body.rightJustified(precision, '0');
            }
            units = body.size();
        }
        int padding = qMax(0, width - units - sign.size());
        check(output.size() + padding + body.size() + sign.size() <= maxOutput);
        if (!left && !zero)
            output += QString(padding, ' ');
        output += sign;
        if (!left && zero)
            output += QString(padding, '0');
        output += body;
        if (left)
            output += QString(padding, ' ');
    }

public:
    Format(QString pattern, const Array *args, bool wide = false)
        : source(std::move(pattern)), arguments(args), wideOutput(wide) {}
    QString run() {
        if (!arguments || !arguments->managed || arguments->make || arguments->dims.size() != 1 ||
            arguments->data.size() > 512 || arguments->dims[0] != int(arguments->data.size()) ||
            source.size() > maxOutput)
            return {};
        try {
            while (cursor < source.size()) {
                if (!consume('%'))
                    output += source.at(cursor++);
                else if (consume('%'))
                    output += '%';
                else
                    item();
                check(output.size() <= maxOutput);
            }
            return output;
        } catch (const BadFile &) {
            return {};
        }
    }
};

int printDialog(int kind, Object *settings) {
    auto *record = plain(settings, 6, 1);
    auto *parent = projectWindow();
    if (!record || !parent || kind < 0 || kind > 2 || QGuiApplication::platformName() == "offscreen" ||
        QGuiApplication::platformName() == "minimal")
        return 2;
    auto &fields = record->fields;
    auto get = [&](int i) {
        return loadValue<i32>(&fields[size_t(i)]);
    };
    QPrinter printer(QPrinter::ScreenResolution);
    auto printerName = str(fields[0].object);
    if (!printerName.isEmpty())
        printer.setPrinterName(printerName);
    if (get(1) == 1 || get(1) == 2)
        printer.setPageOrientation(get(1) == 1 ? QPageLayout::Portrait : QPageLayout::Landscape);
    if (get(5) > 0 && get(5) <= 9999)
        printer.setCopyCount(get(5));
    auto id = get(2) > 0 ? QPageSize::id(get(2)) : QPageSize::Custom;
    if (id != QPageSize::Custom)
        printer.setPageSize(QPageSize(id));
    else if (get(3) > 0 && get(4) > 0 && get(3) <= 100000 && get(4) <= 100000)
        printer.setPageSize(QPageSize(QSizeF(get(3) / 10., get(4) / 10.), QPageSize::Millimeter));
    // The dialog edits this job's transient setup. It never starts a print
    // job, changes the default device or stores persistent system preferences.
    bool accepted = false;
    if (kind == 1) {
        QPrintDialog dialog(&printer, parent);
        dialog.setOption(QAbstractPrintDialog::PrintToFile, false);
        accepted = dialog.exec() == QDialog::Accepted;
    } else {
        QPageSetupDialog dialog(&printer, parent);
        accepted = dialog.exec() == QDialog::Accepted;
    }
    if (!accepted)
        return 2;
    auto page = printer.pageLayout().pageSize();
    auto mm = page.size(QPageSize::Millimeter);
    writeValue(&fields[0].object, e::ir::Text, printer.printerName());
    storeValue<i32>(&fields[1], printer.pageLayout().orientation() == QPageLayout::Landscape ? 2 : 1);
    storeValue<i32>(&fields[2], page.windowsId());
    storeValue<i32>(&fields[3], qRound(mm.width() * 10));
    storeValue<i32>(&fields[4], qRound(mm.height() * 10));
    storeValue<i32>(&fields[5], printer.copyCount());
    return 1;
}
} // namespace

extern "C" {
i32 e_geometry_mode(i32 *w, i32 *h, i32 *depth, i32 *hz) {
    auto *window = projectWindow();
    if (!window || !w || !h || !depth || !hz)
        return false;
    auto *surface = window->windowHandle();
    auto *screen = surface ? surface->screen() : QGuiApplication::primaryScreen();
    if (!screen || screen->size().isEmpty())
        return false;
    *w = screen->size().width();
    *h = screen->size().height();
    *depth = screen->depth();
    *hz = qRound(screen->refreshRate());
    return true;
}
Object *e_geometry_windows() {
    auto windows = projectWindows();
    QVector<i32> ids;
    for (auto *window : windows)
        ids.append(projectControlHandle(window));
    std::sort(ids.begin(), ids.end());
    auto *array = new Array(true);
    array->dims = {ids.size()};
    array->data.resize(size_t(ids.size()));
    for (int i = 0; i < ids.size(); ++i)
        array->data[size_t(i)].object = text(QString::number(ids.at(i)));
    return array;
}
i32 e_geometry_color() {
    if (!application())
        return -1;
    auto point = QCursor::pos();
    auto *under = QApplication::widgetAt(point);
    if (!under)
        return -1;
    auto *window = under->window();
    if (!projectControlHandle(window))
        return -1;
    auto color = drawRegion(window, QRect(window->mapFromGlobal(point), QSize(1, 1)));
    return color.isNull() ? -1 : i32(color.pixel(0, 0) & 0xffffff);
}
Object *e_geometry_region(i32 whole, i32 x, i32 y, i32 w, i32 h) {
    if (whole) {
        auto *window = projectWindow();
        return octets(window ? bitmap(drawRegion(window, window->rect())) : QByteArray{});
    }
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384)
        return octets({});
    for (auto *window : projectWindows()) {
        auto origin = window->mapToGlobal(QPoint());
        i64 left = i64(x) - origin.x(), top = i64(y) - origin.y();
        if (left < 0 || top < 0 || left + w > window->width() || top + h > window->height())
            continue;
        return octets(bitmap(drawRegion(window, QRect(int(left), int(top), w, h))));
    }
    return octets({});
}
i32 e_geometry_save(Object *data, Object *target, i32 clipboard) {
    auto raw = bytes(data);
    if (raw.size() < 54 || !raw.startsWith("BM") || raw.size() > 80 * 1024 * 1024)
        return false;
    if (!clipboard)
        return saveLocal(localPath(target, true), raw);
    QBuffer buffer(&raw);
    if (!buffer.open(QIODevice::ReadOnly))
        return false;
    QImageReader reader(&buffer, "BMP");
    reader.setAutoDetectImageFormat(false);
    QSize size = reader.size();
    if (size.isEmpty() || size.width() > 16384 || size.height() > 16384 ||
        i64(size.width()) * size.height() > 16777216)
        return false;
    return clipboardImage(reader.read());
}
i32 e_geometry_version(Object *path, Object *out) {
    return versionInfo(path, out);
}
i32 e_geometry_icon(Object *source, i32 clipboard, Object *target, i32 index) {
    return extractIcon(source, clipboard, target, index);
}
i32 e_geometry_shortcut(Object *path, Object **target, Object **arguments, Object **working, Object **icon,
                        i32 *mode, i32 *key, Object **comment) {
    return shortcut(path, target, arguments, working, icon, mode, key, comment);
}
i32 e_geometry_print(i32 kind, Object *settings) {
    return printDialog(kind, settings);
}
i32 e_geometry_is_string(const void *slot, i32 type) {
    return readValue(slot, type).type() == QVariant::String;
}
Object *e_geometry_key(i32 key) {
    return text(hotkeyName(key));
}
Object *e_geometry_format(Object *pattern, Array *args) {
    return text(Format(str(pattern), args).run());
}
Object *e_geometry_format_wide(Object *pattern, Array *args) {
    const auto data = bytes(pattern);
    if (data.size() % 2 || data.size() > 2 * (1024 * 1024 + 1))
        return octets({});
    const auto result = Format(decodeWide(data), args, true).run();
    return octets(result.isNull() ? QByteArray{} : encodeWide(result));
}
} // extern "C"
