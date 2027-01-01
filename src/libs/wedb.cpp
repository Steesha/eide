#include "../rt_record.hpp"
#include "pinyin.hpp"
#include "diskfile.hpp"
#include "variant.hpp"
#include "datasource.hpp"
#include <QtEndian>
#include <QtWidgets>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <thread>
#include <type_traits>
#include <cerrno>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace e::rt;
namespace ir = e::ir;
extern "C" i32 e_desktop_ui();
namespace {
const auto initialThread = std::this_thread::get_id();
// WEDB v1 is a little-endian fixed-record table. The first four bytes in
// each record hold its immutable bookmark. A negative bookmark marks a
// deleted row without discarding any of its fields.
constexpr int headerSize = 116, columnSize = 72, blockSize = 512;
constexpr int maxFile = 128 * 1024 * 1024, maxFields = 4096, maxRecords = 2000000;
enum FieldType { Byte = 1, Short, Int, Long, Float, Double, Bool, Date, TextField = 10, Binary, Memo };
struct Failure {
    int code;
    QString message;
};
thread_local Failure status{};
[[noreturn]] void fail(const QString &message, int code = 1) {
    throw Failure{code, message};
}
void verify(bool ok) {
    if (!ok)
        fail("数据库格式或记录长度无效");
}
template <class T> T read(const QByteArray &data, int offset) {
    verify(offset >= 0 && offset <= data.size() - int(sizeof(T)));
    return qFromLittleEndian<T>(data.constData() + offset);
}
template <class T> void write(QByteArray &data, int offset, T value) {
    verify(offset >= 0 && offset <= data.size() - int(sizeof(T)));
    qToLittleEndian<T>(value, data.data() + offset);
}
double real(const QByteArray &data, int at) {
    const auto bits = read<quint64>(data, at);
    double value;
    std::memcpy(&value, &bits, 8);
    return value;
}
void putReal(QByteArray &data, int at, double value) {
    quint64 bits;
    std::memcpy(&bits, &value, 8);
    write(data, at, bits);
}
QByteArray fieldName(const QString &name) {
    auto encoded = ansi(name);
    if (name.trimmed().isEmpty() || name.contains(QChar::Null) || encoded.size() > 20)
        fail("字段名称为空或超过 20 字节");
    return encoded;
}
QByteArray fixedText(const QString &s, int width) {
    auto data = ansi(s.section(QChar::Null, 0, 0));
    if (data.size() > width) {
        int n = 0;
        while (n < width) {
            int span = uchar(data[n]) < 128 ? 1 : 2;
            if (span == 2 && n + 1 < data.size() && data[n + 1] >= '0' && data[n + 1] <= '9')
                span = 4;
            if (n + span > width)
                break;
            n += span;
        }
        data.truncate(n);
    }
    return data;
}
QString filePath(QString name) {
    if (name.isEmpty() || name.contains(QChar::Null))
        fail("数据库文件名为空");
    name.replace('\\', '/');
    if (name.startsWith("//") || name.contains("://"))
        fail("仅支持本地数据库文件");
    if (QFileInfo(name).suffix().isEmpty())
        name += ".edb";
    auto path = QFileInfo(name).absoluteFilePath();
    return QDir::cleanPath(path);
}
QString memoPath(const QString &path) {
    QFileInfo file(path);
    auto base = file.dir().filePath(file.completeBaseName());
    auto name = base + ".edt";
    if (!QFileInfo::exists(name) && QFileInfo::exists(base + ".EDT"))
        name = base + ".EDT";
    if (name.compare(path, Qt::CaseInsensitive) == 0)
        fail("数据库和附属文件名称冲突");
    return name;
}
QByteArray load(const QString &path) {
    QFile f(path);
    if (!QFileInfo(f).isFile() || !f.open(QIODevice::ReadOnly))
        fail("无法打开数据库文件 " + path);
    if (f.size() < 0 || f.size() > maxFile)
        fail("数据库超出本地表大小限制");
    auto bytes = f.read(f.size() + 1);
    if (bytes.size() != f.size() || bytes.size() > maxFile || f.error() != QFileDevice::NoError)
        fail("读取数据库文件失败");
    return bytes;
}
void save(const QString &path, const QByteArray &next, const QByteArray &old) {
    if (next == old)
        return;
    if (next.size() > maxFile)
        fail("数据库超出本地表大小限制");
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(next) != next.size())
        fail("写入数据库文件失败");
    // Memo and index files are validated again before atomic replacement.
    if (old.isEmpty()) {
        if (QFileInfo::exists(path))
            fail("目标文件已存在");
    } else if (load(path) != old)
        fail("数据库已被修改，请重新打开");
    if (!output.commit())
        fail("保存数据库文件失败");
}
#include "wedb_lock.hpp"

struct Column {
    QString name;
    int type = 0, at = 0, width = 0;
    bool extended() const { return type == Binary || type == Memo; }
    static int size(int type, int length) {
        switch (type) {
            case Byte:
            case Bool:
                return 1;
            case Short:
                return 2;
            case Int:
            case Float:
            case Binary:
            case Memo:
                return 4;
            case Long:
            case Double:
            case Date:
                return 8;
            case TextField:
                if (length > 0 && length <= 65535)
                    return length;
                fail("最大文本长度无效");
            default:
                fail("字段类型无效");
        }
    }
};
struct Table;
struct Arguments;
struct Index {
    QString path, name;
    QVector<int> columns, order;
    QByteArray keys, raw;
    int options = 0, mode = 1, block = blockSize, width = 0;
    double created = 0;
    void build(const Table &db);
    void validate(const Table &db, const QByteArray &data) const;
    QByteArray key(const Table &db, int row) const;
    int seek(const Table &db, const Arguments &args) const;
};
void attachIndex(Table &table, const QString &name);
struct Table {
    QString path, alias;
    std::shared_ptr<TableAccess> access;
    QByteArray rows, extra;
    QVector<Column> columns;
    QVector<Index> indexes;
    int currentIndex = -1;
    int start = 0, width = 0, position = 1;
    bool readOnly = false;
    int sharing = 1;
    quint64 revision = 0;
    int count() const { return read<i32>(rows, 16); }
    int nextLabel() const { return read<i32>(rows, 20); }
    bool validRecord(int no) const { return no >= 1 && no <= count(); }
    int offset(int no) const {
        if (!validRecord(no))
            fail("当前记录指针越界");
        return start + width * (no - 1);
    }
    int label(int no) const { return read<i32>(rows, offset(no)); }
    int rowOf(int labelValue) const {
        if (labelValue < 1)
            return 0;
        for (int i = 1, n = count(); i <= n; ++i)
            if (qAbs(label(i)) == labelValue)
                return i;
        return 0;
    }
    void requireWritable() const {
        if (readOnly)
            fail("数据库以只读方式打开");
    }
    int column(const QVariant &key, bool required = true) const {
        if (key.type() == QVariant::String) {
            const auto name = key.toString();
            for (int i = 0; i < columns.size(); ++i)
                if (columns[i].name.compare(name, Qt::CaseInsensitive) == 0)
                    return i;
        } else {
            bool ok = false;
            auto n = key.toInt(&ok);
            if (ok && n > 0 && n <= columns.size() && key.toDouble() == n)
                return n - 1;
        }
        if (required)
            fail("指定字段不存在");
        return -1;
    }
    static Table schema(const QString &path, const QVector<Column> &fields) {
        if (fields.isEmpty() || fields.size() > maxFields)
            fail("字段数无效");
        Table db;
        db.path = path;
        db.start = headerSize + columnSize * fields.size();
        db.width = 4;
        db.rows = QByteArray(db.start, 0);
        db.rows.replace(0, 4, "WEDB");
        write<i32>(db.rows, 4, 0x10000);
        auto now = QDateTime::currentDateTime();
        putReal(db.rows, 8, serial(now.date(), now.time()));
        write<i32>(db.rows, 20, 1);
        write<i32>(db.rows, 112, fields.size());
        bool extended = false;
        QSet<QString> names;
        for (auto col : fields) {
            auto encoded = fieldName(col.name);
            auto key = col.name.toCaseFolded();
            if (names.contains(key))
                fail("字段名重复");
            names.insert(key);
            int at = headerSize + db.columns.size() * columnSize;
            col.at = db.width;
            col.width = Column::size(col.type, col.width);
            db.rows.replace(at, encoded.size(), encoded);
            write<i32>(db.rows, at + 20, col.type);
            write<i32>(db.rows, at + 24, col.at);
            if (col.type == TextField)
                write<i32>(db.rows, at + 28, col.width);
            db.width += col.width;
            if (db.width > maxFile - db.start)
                fail("单条记录过长");
            db.columns.append(col);
            extended |= col.extended();
        }
        write<i32>(db.rows, 24, db.width);
        if (extended) {
            db.extra = QByteArray(blockSize, 0);
            db.extra.replace(0, 16, db.rows.left(16));
            db.extra[3] = 'T';
            write<i32>(db.extra, 16, 1);
        }
        return db;
    }
    static Table open(const QString &path, QString alias, bool readOnly, int share,
                      std::shared_ptr<TableAccess> access = {}) {
        if (share < 1 || share > 4)
            fail("数据库共享方式无效");
        Table db;
        db.path = path;
        db.alias = alias.isEmpty() ? QFileInfo(path).completeBaseName() : alias;
        db.readOnly = readOnly;
        db.sharing = share;
        db.access = access;
        db.rows = access ? access->snapshot() : load(path);
        const auto &raw = db.rows;
        if (raw.size() < headerSize || !raw.startsWith("WEDB") || read<i32>(raw, 4) != 0x10000 ||
            raw.mid(28, 84) != QByteArray(84, 0))
            fail("仅支持普通 WEDB 版本 1 文件");
        int fields = read<i32>(raw, 112);
        verify(fields > 0 && fields <= maxFields);
        db.start = headerSize + columnSize * fields;
        db.width = read<i32>(raw, 24);
        int count = db.count();
        verify(db.width > 4 && db.width <= maxFile - db.start && count >= 0 && count <= maxRecords &&
               qint64(db.start) + qint64(count) * db.width == raw.size());
        int next = 4;
        bool extended = false;
        QSet<QString> names;
        for (int i = 0; i < fields; ++i) {
            int at = headerSize + i * columnSize;
            auto encoded = raw.mid(at, 20);
            int zero = encoded.indexOf('\0');
            if (zero >= 0)
                encoded.truncate(zero);
            auto name = decode(encoded);
            auto key = name.toCaseFolded();
            verify(!key.isEmpty() && !names.contains(key));
            names.insert(key);
            int type = read<i32>(raw, at + 20);
            int width = Column::size(type, read<i32>(raw, at + 28));
            verify(read<i32>(raw, at + 24) == next && next <= db.width - width);
            Column col{name, type, next, width};
            db.columns.append(col);
            extended |= col.extended();
            next += width;
        }
        verify(next == db.width && db.nextLabel() > 0);
        QSet<int> bookmarks;
        for (int i = 1; i <= count; ++i) {
            auto mark = db.label(i);
            verify(mark && mark > -db.nextLabel() && mark < db.nextLabel() &&
                   !bookmarks.contains(qAbs(mark)));
            bookmarks.insert(qAbs(mark));
        }
        if (extended) {
            db.extra = load(memoPath(path));
            const auto &m = db.extra;
            verify(m.size() >= blockSize && m.size() % blockSize == 0 && m.startsWith("WEDT") &&
                   read<i32>(m, 4) == 0x10000 && m.mid(8, 8) == raw.mid(8, 8) &&
                   read<i32>(m, 16) == m.size() / blockSize);
        }
        return db;
    }
    void refresh() {
        if (!access)
            return;
        TableAccess::Guard guard(access.get());
        guard.transfer(false);
        if (!access->changed(rows))
            return;
        Table next = Table::open(path, alias, readOnly, sharing, access);
        for (const auto &index : std::as_const(indexes))
            attachIndex(next, index.path);
        next.currentIndex = currentIndex;
        next.position = qBound(0, position, next.count() + 1);
        next.revision = revision + 1;
        access->remember();
        *this = std::move(next);
    }
    void checkRecord(int row) const {
        if (access)
            access->checkRecord(row);
    }
    void commit(const Table &old);
    Index &index() {
        if (currentIndex < 0 || currentIndex >= indexes.size())
            fail("未设置当前索引");
        return indexes[currentIndex];
    }
    void append() {
        int next = nextLabel(), n = count();
        if (n >= maxRecords || next >= std::numeric_limits<i32>::max() || width > maxFile - rows.size())
            fail("记录数或文件大小超出限制");
        position = n + 1;
        int at = rows.size();
        rows.append(QByteArray(width, 0));
        write<i32>(rows, 16, position);
        write<i32>(rows, 20, next + 1);
        write<i32>(rows, at, next);
    }
    void pack(bool clear) {
        QByteArray kept = rows.left(start);
        int n = 0;
        if (!clear)
            for (int i = 1; i <= count(); ++i)
                if (label(i) > 0) {
                    kept.append(rows.constData() + offset(i), width);
                    ++n;
                }
        rows = kept;
        write<i32>(rows, 16, n);
        if (!extra.isEmpty()) {
            // Reclaim discarded memo chains, remapping retained pointers
            // before any file changes. Keep the original table timestamp.
            auto source = *this;
            extra = extra.left(16).leftJustified(blockSize, '\0');
            write<i32>(extra, 16, 1);
            for (int i = 1; i <= n; ++i)
                for (const auto &field : std::as_const(columns)) {
                    if (!field.extended())
                        continue;
                    int at = offset(i) + field.at;
                    auto content = source.readExtra(read<i32>(source.rows, at));
                    write<i32>(rows, at, storeExtra(content));
                }
        }
        position = 1;
    }
    QByteArray readExtra(int block) const;
    int storeExtra(const QByteArray &data);
    QVariant readField(int row, int field) const;
    void put(int row, int field, const QVariant &value);
};

// WEDT memo and binary fields are chains of 512-byte blocks. The pointer
// stored in the row refers to the first block, numbered from one.
QByteArray Table::readExtra(int block) const {
    QByteArray data;
    int previous = 0;
    int left = extra.size() / blockSize;
    while (block) {
        verify(block > 0 && block < extra.size() / blockSize && --left >= 0);
        int at = block * blockSize;
        int length = read<i32>(extra, at + 8);
        verify(read<i32>(extra, at) == previous && length >= 0 && length <= blockSize - 12);
        data.append(extra.constData() + at + 12, length);
        previous = block;
        block = read<i32>(extra, at + 4);
    }
    return data;
}
int Table::storeExtra(const QByteArray &data) {
    if (data.isEmpty())
        return 0;
    constexpr int capacity = blockSize - 12;
    int count = 1 + (data.size() - 1) / capacity;
    if (count > (maxFile - extra.size()) / blockSize)
        fail("数据库附属文件超出大小限制");
    // Append new blocks first. If replacing the .edb file fails, every
    // old bookmark still refers to its unchanged .edt block chain.
    int first = extra.size() / blockSize;
    extra.append(QByteArray(count * blockSize, 0));
    for (int i = 0; i < count; ++i) {
        int block = first + i, at = block * blockSize;
        int n = qMin(capacity, data.size() - i * capacity);
        write<i32>(extra, at, i ? block - 1 : 0);
        write<i32>(extra, at + 4, i + 1 < count ? block + 1 : 0);
        write<i32>(extra, at + 8, n);
        std::memcpy(extra.data() + at + 12, data.constData() + i * capacity, size_t(n));
    }
    write<i32>(extra, 16, first + count);
    return first;
}

QVariant Table::readField(int row, int field) const {
    const auto &col = columns.at(field);
    int at = offset(row) + col.at;
    switch (col.type) {
        case Byte:
            return read<quint8>(rows, at);
        case Short:
            return read<qint16>(rows, at);
        case Int:
            return read<i32>(rows, at);
        case Long:
            return qlonglong(read<i64>(rows, at));
        case Float: {
            auto bits = read<quint32>(rows, at);
            float value;
            std::memcpy(&value, &bits, 4);
            return value;
        }
        case Double:
            return real(rows, at);
        case Bool:
            return rows.at(at) != 0;
        case Date:
            return civil(real(rows, at));
        case TextField: {
            const auto *start = rows.constData() + at;
            auto end = static_cast<const char *>(std::memchr(start, 0, size_t(col.width)));
            return decode(QByteArray::fromRawData(start, end ? int(end - start) : col.width));
        }
        case Binary:
            return readExtra(read<i32>(rows, at));
        case Memo:
            return decode(readExtra(read<i32>(rows, at)));
        default:
            fail("未知字段类型");
    }
}
void Table::put(int row, int field, const QVariant &value) {
    const auto &col = columns.at(field);
    int at = offset(row) + col.at;
    if (!value.isValid()) {
        std::memset(rows.data() + at, 0, size_t(col.width));
        return;
    }
    auto numeric = [&](auto empty, int type) {
        auto n = empty;
        if (!writeValue(&n, type, value))
            fail("无法转换字段值 " + col.name);
        return n;
    };
    switch (col.type) {
        case Byte:
            write(rows, at, numeric(quint8{}, ir::Byte));
            break;
        case Short:
            write(rows, at, numeric(qint16{}, ir::Short));
            break;
        case Int:
            write(rows, at, numeric(i32{}, ir::Int));
            break;
        case Long:
            write(rows, at, numeric(i64{}, ir::Long));
            break;
        case Float: {
            auto n = numeric(0.f, ir::Float);
            quint32 bits;
            std::memcpy(&bits, &n, 4);
            write(rows, at, bits);
            break;
        }
        case Double:
            putReal(rows, at, numeric(0., ir::Real));
            break;
        case Bool:
            write(rows, at, numeric(quint8{}, ir::Bool));
            break;
        case Date: {
            auto n = numeric(0., ir::Date);
            if (!civil(n).isValid())
                fail("日期时间超出范围");
            putReal(rows, at, n);
            break;
        }
        case TextField: {
            auto s = fixedText(valueString(value), col.width);
            std::memset(rows.data() + at, 0, size_t(col.width));
            std::memcpy(rows.data() + at, s.constData(), size_t(s.size()));
            break;
        }
        case Binary:
        case Memo: {
            auto data = col.type == Binary && value.type() == QVariant::ByteArray
                            ? value.toByteArray()
                            : ansi(valueString(value));
            write<i32>(rows, at, storeExtra(data));
            break;
        }
        default:
            fail("未知字段类型");
    }
}

struct Arguments {
    int count;
    const void *const *slots;
    const i32 *types;
    QVariant get(int at) const {
        auto tag = types[at];
        if (tag == 256 + ir::Byte) {
            auto *data = loadValue<Array *>(slots[at]);
            if (!data || data->managed || data->data.size() > size_t(maxFile))
                fail("字节数组无效");
            QByteArray value(int(data->data.size()), Qt::Uninitialized);
            for (int i = 0; i < value.size(); ++i)
                value[i] = char(data->data[size_t(i)].value);
            return value;
        }
        if (tag >= 256)
            fail("只支持标量和字节数组字段");
        return readValue(slots[at], tag);
    }
    template <class F> void eachName(F visit) const {
        for (int i = 0; i < count; ++i) {
            if (!types[i])
                continue;
            if (types[i] == 256 + ir::Text) {
                auto *array = loadValue<Array *>(slots[i]);
                if (!array || !array->managed || array->data.size() > maxFields)
                    fail("文本数组无效");
                for (const auto &entry : array->data)
                    visit(str(entry.object));
            } else {
                auto value = get(i);
                if (value.type() != QVariant::String)
                    fail("需要文本型名称");
                visit(value.toString());
            }
        }
    }
};
struct Session {
    QMap<QString, std::shared_ptr<Table>> open;
    QString current;
    TableAccess &locks() {
        auto db = open.value(current);
        if (!db || !db->access)
            fail("未设置当前数据库");
        return *db->access;
    }
    void closeAll() {
        for (auto &db : open)
            if (db->access)
                db->access->close();
        open.clear();
        current.clear();
    }
    Table &table(const QString &alias = {}) {
        auto t = open.value(alias.isEmpty() ? current : alias.toCaseFolded());
        if (!t)
            fail(alias.isEmpty() ? "未设置当前数据库" : "数据库尚未打开");
        t->refresh();
        return *t;
    }
    bool used(const QString &path) const {
        for (const auto &db : open) {
#ifdef Q_OS_WIN
            if (!db->path.compare(path, Qt::CaseInsensitive))
                return true;
#else
            if (db->path == path)
                return true;
#endif
        }
        return false;
    }
    void select(const QString &alias) {
        if (alias.isEmpty())
            fail("未提供数据库别名或名称");
        table(alias);
        current = alias.toCaseFolded();
    }
    void close(const QString &alias) {
        QString key = alias.isEmpty() ? current : alias.toCaseFolded();
        auto db = open.take(key);
        if (!db)
            fail("数据库尚未打开");
        if (db->access)
            db->access->close();
        if (key == current)
            current.clear();
    }
    void use(Object *file, Object *alias, i32 readOnly, i32 sharing, Object *reserved, Object *protection,
             Arguments indices, bool replace) {
        if (!bytes(reserved).isEmpty() || !bytes(protection).isEmpty())
            fail("仅支持普通本地数据库");
        auto path = filePath(str(file));
        auto previous = replace ? open.value(current) : nullptr;
        bool same = previous && previous->path == path;
        if (used(path) && !same)
            fail("数据库已经打开");
        auto access = same && previous->readOnly == bool(readOnly) && previous->sharing == sharing
                          ? previous->access
                          : std::make_shared<TableAccess>(path, readOnly, sharing);
        TableAccess::Guard guard(access.get());
        guard.transfer(false);
        auto db = std::make_shared<Table>(Table::open(path, str(alias), readOnly, sharing, access));
        access->remember();
        indices.eachName([&](const QString &name) {
            if (!name.isEmpty())
                attachIndex(*db, name);
        });
        auto key = db->alias.toCaseFolded();
        if (key.isEmpty())
            fail("数据库别名无效");
        if (open.contains(key) && !(replace && key == current))
            fail("数据库别名已被使用");
        if (previous) {
            if (previous->access == access)
                access->unlockAll();
            else if (previous->access)
                previous->access->close();
            open.remove(current);
        }
        open.insert(key, db);
        current = key;
    }
};
Session session;
QMutex mutex;
template <class R, class F> R query(R fallback, F run) {
    QMutexLocker guard(&mutex);
    status = {};
    try {
        return run();
    } catch (const Failure &error) {
        status = error;
        return fallback;
    }
}
template <class F> i32 action(F run) {
    return query<i32>(0, [&] {
        run();
        return 1;
    });
}
// Execute an operation on a detached snapshot. Validation errors can never
// leave half a row modified, including variadic writes and bulk operations.
template <class F> i32 update(F change, const QString &alias = {}) {
    return action([&] {
        auto &old = session.table(alias);
        old.requireWritable();
        Table next = old;
        change(next);
        next.commit(old);
        ++next.revision;
        old = std::move(next);
    });
}

// LLVM emits the expression loop in the caller's own frame so that local
// variables, method receivers and nested scans retain their normal lifetime.
// Never keep the session mutex locked while running application code.
struct Scan final : Object {
    std::shared_ptr<Table> source;
    QString alias, previous;
    quint64 revision = 0;
    int saved = 0, at = 0, op = 0;
    int bookmark = 0;
    bool finished = false;
    Failure failure{};
    QVector<int> matches;
    QVector<double> values;

    explicit Scan(int command, const QString &name) : op(command) {
        QMutexLocker guard(&mutex);
        previous = session.current;
        alias = name.isEmpty() ? previous : name.toCaseFolded();
        source = session.open.value(alias);
        if (!source) {
            failure = {1, "未设置当前数据库"};
            finished = true;
            return;
        }
        try {
            source->refresh();
        } catch (const Failure &error) {
            failure = error;
            finished = true;
            return;
        }
        revision = source->revision;
        saved = source->position;
        if (source->validRecord(saved))
            bookmark = qAbs(source->label(saved));
        if (op == 399)
            at = qMax(0, saved - 1);
    }
    bool unchanged() const {
        return source && session.open.value(alias) == source && revision == source->revision;
    }
    void restore() {
        if (finished)
            return;
        finished = true;
        if (source && session.open.value(alias) == source) {
            if (revision == source->revision)
                source->position = saved;
            else {
                auto found = bookmark ? source->rowOf(bookmark) : 0;
                source->position = found ? found : qBound(0, saved, source->count() + 1);
            }
        }
        if (session.open.contains(previous))
            session.current = previous;
        else if (previous.isEmpty() || !session.open.contains(session.current))
            session.current.clear();
    }
    ~Scan() override {
        if (!finished) {
            QMutexLocker guard(&mutex);
            restore();
        }
    }
    bool next() {
        if (finished)
            return false;
        if (!unchanged())
            failure = {1, "求值期间数据库已关闭或发生修改"};
        else if (at < source->count()) {
            try {
                source->checkRecord(at + 1);
            } catch (const Failure &error) {
                failure = error;
            }
        }
        if (failure.code || (op == 399 && !matches.isEmpty()) || at >= source->count()) {
            restore();
            return false;
        }
        session.current = alias;
        source->position = ++at;
        return true;
    }
    void match(double number) {
        if (finished || !at || !unchanged())
            return;
        if (!matches.isEmpty() && matches.last() == at)
            return;
        matches.append(at);
        if ((op >= 370 && op <= 375) || op == 379)
            values.append(number);
    }
    void check(const Table &table) const {
        if (failure.code)
            throw failure;
        if (!finished || !unchanged() || source->path != table.path || revision != table.revision)
            fail("记录条件求值结果已失效");
    }
};
template <class F> void each(const Table &db, Scan *scan, bool currentOnly, F visit) {
    if (scan) {
        scan->check(db);
        for (int row : std::as_const(scan->matches)) {
            db.checkRecord(row);
            visit(row);
        }
    } else if (currentOnly) {
        db.offset(db.position);
        db.checkRecord(db.position);
        visit(db.position);
    } else {
        if (db.access)
            db.access->checkAll(1, db.count());
        for (int row = 1; row <= db.count(); ++row)
            visit(row);
    }
}
double aggregate(Scan *scan) {
    return query<double>(0, [&] {
        auto &db = session.table();
        if (!scan)
            fail("缺少计算表达式");
        scan->check(db);
        auto &values = scan->values;
        if (values.isEmpty())
            return 0.;
        if (scan->op == 370 || scan->op == 371) {
            double sum = 0;
            for (double v : std::as_const(values))
                sum += v;
            return scan->op == 370 ? sum / values.size() : sum;
        }
        const bool maximum = scan->op == 372 || scan->op == 374;
        int best = 0;
        for (int i = 1; i < values.size(); ++i)
            if (maximum ? values[i] > values[best] : values[i] < values[best])
                best = i;
        db.position = scan->matches.at(best);
        return values[best];
    });
}
i32 writeRow(bool append, Arguments args) {
    return update([&](Table &db) {
        if (args.count > db.columns.size())
            fail("字段值过多");
        if (append)
            db.append();
        db.offset(db.position);
        for (int i = 0; i < args.count; ++i)
            if (args.types[i])
                db.put(db.position, i, args.get(i));
    });
}
i32 appendExtra(int type, const QVariant &selector, Arguments values) {
    return update([&](Table &db) {
        int index = db.column(selector);
        if (db.columns[index].type != type)
            fail("附加字段类型不符");
        auto current = db.readField(db.position, index);
        QByteArray all = type == Binary ? current.toByteArray() : ansi(current.toString());
        for (int i = 0; i < values.count; ++i) {
            auto value = values.get(i);
            if (value.type() != (type == Binary ? QVariant::ByteArray : QVariant::String))
                fail("附加数据类型不符");
            auto part = type == Binary ? value.toByteArray() : ansi(value.toString());
            if (part.size() > maxFile - all.size())
                fail("附加数据过长");
            all += part;
        }
        db.put(db.position, index, type == Binary ? QVariant(all) : QVariant(decode(all)));
    });
}
struct Selection {
    QVector<int> fields;
    QVector<Column> columns;
    explicit Selection(const Table &db, Arguments args) {
        auto add = [&](int index) {
            if (fields.contains(index))
                fail("字段重复");
            fields.append(index);
            columns.append(db.columns.at(index));
        };
        args.eachName([&](const QString &field) {
            if (!field.isEmpty())
                add(db.column(field));
        });
        if (fields.isEmpty())
            for (int i = 0; i < db.columns.size(); ++i)
                add(i);
    }
    void copy(Table &result, const Table &source, int pos, const QVector<int> &dest,
              bool total = false) const {
        result.append();
        if (!total && source.label(pos) < 0)
            write<i32>(result.rows, result.offset(result.position), -result.label(result.position));
        for (int i = 0; i < fields.size(); ++i) {
            const auto &field = columns[i];
            if (total && field.extended())
                continue;
            int to = dest.isEmpty() ? i : dest[i];
            const auto &out = result.columns[to];
            if (!field.extended() && field.type == out.type && field.width == out.width) {
                auto from = source.offset(pos) + field.at;
                auto at = result.offset(result.position) + out.at;
                std::memcpy(result.rows.data() + at, source.rows.constData() + from, size_t(field.width));
            } else
                result.put(result.position, to, source.readField(pos, fields[i]));
        }
    }
};
int compare(const QVariant &a, const QVariant &b, int type) {
    if (type == TextField || type == Memo)
        return ansi(a.toString()).compare(ansi(b.toString()));
    if (type == Binary)
        return a.toByteArray().compare(b.toByteArray());
    if (type == Date) {
        auto x = a.toDateTime(), y = b.toDateTime();
        return int(x > y) - int(x < y);
    }
    if (type == Float || type == Double) {
        auto x = a.toDouble(), y = b.toDouble();
        if (std::isnan(x) || std::isnan(y))
            return int(std::isnan(x)) - int(std::isnan(y));
        return int(x > y) - int(x < y);
    }
    auto x = a.toLongLong(), y = b.toLongLong();
    return int(x > y) - int(x < y);
}
#include "wedb_index.hpp"

void totals(Table &result, const Table &db, const Selection &selection, const QVector<int> &order,
            const QVector<int> &indices, int method) {
    QVector<int> destination(db.columns.size(), -1), numeric;
    for (int i = 0; i < selection.fields.size(); ++i) {
        if (selection.columns[i].type > Double)
            continue;
        destination[selection.fields[i]] = i;
        numeric.append(i);
    }
    for (int first = 0; first < order.size();) {
        selection.copy(result, db, order[first], {}, true);
        // Original WEDB compares the next row against the running totals
        // of projected numeric keys. Omitted keys retain their original
        // values. For example, summing keys 1,1,2 yields a single row 4.
        auto sameGroup = [&](int row) {
            for (auto col : indices) {
                const int output = destination.at(col);
                const auto key = output >= 0 ? result.readField(result.position, output)
                                             : db.readField(order[first], col);
                if (compare(key, db.readField(row, col), db.columns.at(col).type))
                    return false;
            }
            return true;
        };
        int last = first + 1;
        while (last < order.size() && sameGroup(order[last])) {
            for (auto i : std::as_const(numeric)) {
                const int type = selection.columns[i].type;
                const auto a = result.readField(result.position, i),
                           b = db.readField(order[last], selection.fields[i]);
                if (method >= 3) {
                    const int cmp = compare(a, b, type);
                    if (method == 3 ? cmp < 0 : cmp > 0)
                        result.put(result.position, i, b);
                } else if (type <= Long) {
                    // Add in unsigned storage to avoid signed overflow or
                    // precision loss on large 64-bit integer columns.
                    auto bits = quint64(a.toLongLong()) + quint64(b.toLongLong());
                    result.put(result.position, i, loadValue<qlonglong>(&bits));
                } else
                    result.put(result.position, i, a.toDouble() + b.toDouble());
            }
            ++last;
        }
        if (method == 1 && last - first > 1)
            for (auto i : std::as_const(numeric)) {
                auto sum = result.readField(result.position, i);
                if (selection.columns[i].type <= Long)
                    result.put(result.position, i, sum.toLongLong() / (last - first));
                else
                    result.put(result.position, i, sum.toDouble() / (last - first));
            }
        first = last;
    }
}
struct SortSpec {
    const void *fields = nullptr;
    i32 fieldType = 0;
    const void *directions = nullptr;
    i32 directionType = 0;
    QVector<int> sort(const Table &db, QVector<int> &rows) const {
        QVector<int> indices;
        QVector<bool> increasing;
        Arguments{1, &fields, &fieldType}.eachName([&](const QString &field) {
            int index = db.column(field, false);
            if (index < 0)
                fail("指定字段不存在", -71);
            if (indices.contains(index))
                fail("排序字段重复");
            indices.append(index);
        });
        if (indices.isEmpty())
            fail("未指定排序字段");
        if (directionType == 256 + ir::Bool) {
            auto *array = loadValue<Array *>(directions);
            if (!array || array->managed || array->data.size() != size_t(indices.size()))
                fail("排序方向与字段数量不一致");
            for (const auto &cell : array->data)
                increasing.append(loadValue<quint8>(&cell) != 0);
        } else {
            if (directionType >= 256)
                fail("排序方向需要逻辑型数组");
            bool flag = !directionType || readValue(directions, directionType).toBool();
            increasing.fill(flag, indices.size());
        }
        std::sort(rows.begin(), rows.end(), [&](int a, int b) {
            for (int j = 0; j < indices.size(); ++j) {
                int index = indices.at(j);
                auto result =
                    compare(db.readField(a, index), db.readField(b, index), db.columns.at(index).type);
                if (result)
                    return increasing.at(j) ? result < 0 : result > 0;
            }
            return a > b;
        });
        return indices;
    }
};
i32 copyTo(Object *name, Arguments range, bool rows, Scan *scan = nullptr, SortSpec sort = {},
           bool ascending = true, std::optional<int> method = {}) {
    return action([&] {
        if (method && (*method < 1 || *method > 4))
            fail("分类计算方法无效");
        if (method && !sort.fieldType)
            fail("未指定分类字段");
        const auto &db = session.table();
        Selection selection(db, range);
        auto result = Table::schema(filePath(str(name)), selection.columns);
        if (rows) {
            QVector<int> order;
            each(db, scan, false, [&](int row) { order.append(row); });
            if (sort.fieldType) {
                auto indices = sort.sort(db, order);
                if (method)
                    totals(result, db, selection, order, indices, *method);
            } else if (scan && scan->op == 379) {
                verify(scan->values.size() == order.size());
                QVector<double> keys(db.count() + 1);
                for (int i = 0; i < order.size(); ++i)
                    keys[order[i]] = scan->values.at(i);
                std::sort(order.begin(), order.end(), [&](int a, int b) {
                    int v = compare(keys[a], keys[b], Double);
                    if (!v)
                        return a > b;
                    return ascending ? v < 0 : v > 0;
                });
            }
            if (!method)
                for (auto pos : std::as_const(order))
                    selection.copy(result, db, pos, {});
        }
        result.commit({});
    });
}
i32 lockRows(bool set, Arguments args) {
    return action([&] {
        auto &locks = session.locks();
        int max = set ? session.table().count() : maxRecords;
        QVector<int> rows;
        auto add = [&](int row) {
            if (row < 1 || row > max || rows.size() >= maxRecords)
                fail("记录号超出范围");
            rows.append(row);
        };
        for (int i = 0; i < args.count; ++i) {
            if (args.types[i] == 256 + ir::Int) {
                auto *data = loadValue<Array *>(args.slots[i]);
                if (!data || data->managed || data->data.size() > maxRecords)
                    fail("记录号数组无效");
                for (const auto &cell : data->data)
                    add(loadValue<i32>(&cell));
            } else {
                auto value = args.get(i);
                bool ok = false;
                int r = value.toInt(&ok);
                if (!ok || value.toDouble() != r)
                    fail("记录号必须为整数");
                add(r);
            }
        }
        if (rows.isEmpty())
            fail("未指定记录号");
        locks.lockRows(rows, set);
    });
}
#include "wedb_editor.hpp"
} // namespace

bool e::rt::readDataTable(const QString &name, QStringList &fields, QVector<QVariantList> &rows,
                          QString &reason) {
    QMutexLocker guard(&mutex);
    try {
        constexpr qint64 limit = 64 * 1024 * 1024;
        const auto path = filePath(name);
        const QFileInfo data(path), memo(memoPath(path));
        if (!data.isFile() || data.isSymLink() || data.isJunction() || memo.isSymLink() ||
            memo.isJunction() || data.size() > limit || memo.size() > limit - data.size())
            fail("请指定有效的本地 WEDB 文件及附属文件");
        auto table = Table::open(path, {}, true, 1);
        int count = table.count(), columns = table.columns.size();
        if (columns > 256 || count > 100000 || qint64(count) * columns > 500000)
            fail("数据表超过数据源容量限制");
        QStringList names;
        QVector<QVariantList> result;
        for (const auto &column : table.columns)
            names << column.name;
        qint64 total = 0;
        for (int i = 1; i <= count; ++i) {
            if (table.label(i) < 0)
                continue;
            QVariantList values;
            for (int j = 0; j < columns; ++j) {
                auto value = table.readField(i, j);
                total += value.type() == QVariant::ByteArray ? value.toByteArray().size()
                                                             : 2LL * value.toString().size();
                if (total > limit)
                    fail("数据表超过数据源容量限制");
                values << value;
            }
            result.append(values);
        }
        fields.swap(names);
        rows.swap(result);
        reason.clear();
        return true;
    } catch (const Failure &error) {
        reason = error.message;
        return false;
    }
}

extern "C" {
Object *e_wedb_scan_begin(i32 op, Object *alias) {
    return new Scan(op, str(alias));
}
i32 e_wedb_scan_next(Scan *scan) {
    QMutexLocker guard(&mutex);
    return scan->next();
}
void e_wedb_scan_match(Scan *scan, double value) {
    QMutexLocker guard(&mutex);
    scan->match(value);
}
i32 e_wedb_multi() {
    return true;
}
i32 e_wedb_code() {
    return status.code;
}
Object *e_wedb_error() {
    return text(status.message);
}
i32 e_wedb_create(Object *file, Array *columns) {
    return action([&] {
        if (!columns || !columns->managed || columns->data.empty() || columns->data.size() > maxFields)
            fail("需要字段信息数组");
        QVector<Column> fields;
        for (const auto &cell : columns->data) {
            auto *r = dynamic_cast<Record *>(cell.object);
            if (!r || r->fields.size() != 3 || !r->kinds[0] || r->kinds[1] || r->kinds[2])
                fail("字段信息格式错误");
            fields.append(Column{str(r->fields[0].object), loadValue<i32>(&r->fields[1]), 0,
                                 loadValue<i32>(&r->fields[2])});
        }
        Table::schema(filePath(str(file)), fields).commit({});
    });
}
i32 e_wedb_open(Object *file, Object *alias, i32 readOnly, i32 sharing, Object *reserved,
                Object *protection, i32 n, const void *const *slots, const i32 *types) {
    return action([&] {
        session.use(file, alias, readOnly, sharing, reserved, protection, {n, slots, types}, false);
    });
}
i32 e_wedb_reopen(Object *file, Object *alias, i32 readOnly, i32 sharing, Object *reserved,
                  Object *protection, i32 n, const void *const *slots, const i32 *types) {
    return action([&] {
        session.use(file, alias, readOnly, sharing, reserved, protection, {n, slots, types}, true);
    });
}
i32 e_wedb_select(Object *name) {
    return action([&] { session.select(str(name)); });
}
Object *e_wedb_current() {
    return text(query<QString>({}, [] { return session.table().alias; }));
}
void e_wedb_close(Object *name) {
    action([&] { session.close(str(name)); });
}
void e_wedb_close_all() {
    action([] { session.closeAll(); });
}
Object *e_wedb_path() {
    return text(query<QString>({}, [] { return QDir::toNativeSeparators(session.table().path); }));
}
i32 e_wedb_used(Object *file) {
    return query<i32>(0, [&] { return session.used(filePath(str(file))); });
}
i32 e_wedb_size() {
    return query<i32>(0, [] { return session.table().count(); });
}
double e_wedb_created() {
    return query<double>(0, [] { return real(session.table().rows, 8); });
}
i32 e_wedb_fields() {
    return query<i32>(0, [] { return session.table().columns.size(); });
}
Object *e_wedb_field_name(const void *selector, i32 type) {
    return text(query<QString>({}, [&] {
        auto &db = session.table();
        int index = db.column(readValue(selector, type), false);
        return index < 0 ? QString{} : db.columns.at(index).name;
    }));
}
i32 e_wedb_rename(const void *selector, i32 type, Object *newName) {
    return update([&](Table &db) {
        if (db.sharing != 4)
            fail("改字段名需要以禁止读写方式打开");
        int index = db.column(readValue(selector, type));
        auto name = str(newName);
        auto encoded = fieldName(name);
        int taken = db.column(name, false);
        if (taken >= 0 && taken != index)
            fail("字段名称重复");
        db.columns[index].name = name;
        db.rows.replace(headerSize + columnSize * index, 20, encoded.leftJustified(20, '\0'));
    });
}
i32 e_wedb_field_type(const void *selector, i32 type) {
    return query<i32>(0, [&] {
        auto &db = session.table();
        int index = db.column(readValue(selector, type), false);
        return index < 0 ? 0 : db.columns.at(index).type;
    });
}
i32 e_wedb_field_size(const void *selector, i32 type) {
    return query<i32>(0, [&] {
        auto &db = session.table();
        int index = db.column(readValue(selector, type), false);
        return index < 0 ? 0 : db.columns.at(index).width;
    });
}
i32 e_wedb_create_index(Object *file, i32 mode, i32 options, i32 block, i32 n, const void *const *slots,
                        const i32 *types) {
    return update([&](Table &db) {
        Index index;
        index.path = indexPath(str(file));
        index.name = QFileInfo(index.path).completeBaseName();
        index.mode = mode;
        index.options = options;
        index.block = qBound(1, block, 10) * blockSize;
        auto now = QDateTime::currentDateTime();
        index.created = serial(now.date(), now.time());
        Arguments{n, slots, types}.eachName([&](const QString &name) {
            int i = db.column(name);
            if (index.columns.contains(i))
                fail("索引字段重复");
            index.columns.append(i);
        });
        checkIndex(db, index);
        index.build(db);
        db.currentIndex = db.indexes.size();
        db.indexes.append(index);
    });
}
i32 e_wedb_select_index(Object *name) {
    return action([&] {
        auto &db = session.table();
        QString selected = str(name);
        for (int i = 0; i < db.indexes.size(); ++i) {
            if (!db.indexes.at(i).name.compare(selected, Qt::CaseInsensitive)) {
                db.currentIndex = i;
                return;
            }
        }
        fail("指定索引没有打开");
    });
}
Object *e_wedb_current_index() {
    return text(query<QString>({}, [] {
        auto &db = session.table();
        return db.currentIndex < 0 ? QString{} : db.index().name;
    }));
}
i32 e_wedb_reindex() {
    return update([](Table &db) { db.index().build(db); });
}
i32 e_wedb_index_count() {
    return query<i32>(0, [] { return session.table().indexes.size(); });
}
Object *e_wedb_index_name(i32 position) {
    return text(query<QString>({}, [&] {
        const auto &items = session.table().indexes;
        return position < 1 || position > items.size() ? QString{} : items.at(position - 1).name;
    }));
}
Array *e_wedb_index_fields(i32 position) {
    auto out = new Array(true);
    action([&] {
        const auto &db = session.table();
        if (position < 1 || position > db.indexes.size())
            return;
        const auto &fields = db.indexes.at(position - 1).columns;
        i32 size = fields.size();
        out->resize(false, 1, &size);
        for (int i = 0; i < size; ++i)
            out->data[size_t(i)].object = text(db.columns.at(fields.at(i)).name);
    });
    return out;
}
i32 e_wedb_index_seek(i32 n, const void *const *slots, const i32 *types) {
    return query<i32>(0, [&] {
        auto &db = session.table();
        int found = db.index().seek(db, {n, slots, types});
        if (found) {
            db.checkRecord(found);
            db.position = found;
        }
        return found != 0;
    });
}
void e_wedb_timeout(i32 seconds) {
    action([&] {
        if (seconds < -1)
            fail("加锁重试时间无效");
        lockTimeout = seconds;
    });
}
i32 e_wedb_lock_table() {
    return action([] { session.locks().lockTable(true); });
}
i32 e_wedb_unlock_table() {
    return action([] { session.locks().lockTable(false); });
}
i32 e_wedb_lock_count() {
    return action([] { session.locks().lockCount(true); });
}
i32 e_wedb_unlock_count() {
    return action([] { session.locks().lockCount(false); });
}
i32 e_wedb_lock_rows(i32 n, const void *const *slots, const i32 *types) {
    return lockRows(true, {n, slots, types});
}
i32 e_wedb_unlock_rows(i32 n, const void *const *slots, const i32 *types) {
    return lockRows(false, {n, slots, types});
}
i32 e_wedb_unlock_all() {
    return action([] { session.locks().unlockAll(); });
}
double e_wedb_avg(Scan *scan) {
    return aggregate(scan);
}
double e_wedb_sum(Scan *scan) {
    return aggregate(scan);
}
double e_wedb_max(Scan *scan) {
    return aggregate(scan);
}
double e_wedb_min(Scan *scan) {
    return aggregate(scan);
}
double e_wedb_max_time(Scan *scan) {
    return aggregate(scan);
}
double e_wedb_min_time(Scan *scan) {
    return aggregate(scan);
}
i32 e_wedb_count(Scan *scan) {
    if (!scan)
        return e_wedb_size();
    return query<i32>(0, [&] {
        scan->check(session.table());
        return scan->matches.size();
    });
}
i32 e_wedb_copy_schema(Object *name, i32 n, const void *const *slots, const i32 *types) {
    return copyTo(name, {n, slots, types}, false);
}
i32 e_wedb_copy_rows(Object *name, Scan *scan, i32 n, const void *const *slots, const i32 *types) {
    return copyTo(name, {n, slots, types}, true, scan);
}
i32 e_wedb_sort(Object *name, const void *fields, i32 fieldType, const void *directions, i32 directionType,
                Scan *scan, i32 n, const void *const *slots, const i32 *types) {
    return copyTo(name, {n, slots, types}, true, scan, {fields, fieldType, directions, directionType});
}
i32 e_wedb_csort(Object *name, Scan *scan, i32 ascending, i32 n, const void *const *slots,
                 const i32 *types) {
    return copyTo(name, {n, slots, types}, true, scan, {}, ascending);
}
i32 e_wedb_total_fields(Object *name, const void *fields, i32 fieldType, i32 method, Scan *scan, i32 n,
                        const void *const *slots, const i32 *types) {
    return copyTo(name, {n, slots, types}, true, scan, {fields, fieldType}, true, method);
}
// Retain the scalar ABI used by already generated native object files.
i32 e_wedb_total(Object *name, Object *field, i32 method, Scan *scan, i32 n, const void *const *slots,
                 const i32 *types) {
    return e_wedb_total_fields(name, &field, ir::Text, method, scan, n, slots, types);
}
i32 e_wedb_add(Object *alias, Scan *scan, i32 n, const void *const *slots, const i32 *types) {
    return update([&](Table &db) {
        const auto &source = session.table(str(alias));
        if (db.path == source.path)
            fail("追加数据库不能与当前数据库相同");
        Selection selection(source, {n, slots, types});
        QVector<int> dest;
        for (const auto &col : std::as_const(selection.columns))
            dest.append(db.column(col.name));
        auto position = db.position;
        each(source, scan, false, [&](int row) { selection.copy(db, source, row, dest); });
        db.position = position;
    });
}
i32 e_wedb_append(i32 n, const void *const *slots, const i32 *types) {
    return writeRow(true, {n, slots, types});
}
i32 e_wedb_blank() {
    return update([](Table &db) { db.append(); });
}
i32 e_wedb_replace(Scan *scan, i32 n, const void *const *slots, const i32 *types) {
    return update([&](Table &db) {
        if (n < 2 || n % 2)
            fail("替换需要成对的字段与数据");
        Arguments args{n, slots, types};
        for (int i = 0; i < n; i += 2) {
            int field = db.column(args.get(i));
            auto value = args.get(i + 1);
            each(db, scan, true, [&](int row) { db.put(row, field, value); });
        }
    });
}
i32 e_wedb_modify(i32 n, const void *const *slots, const i32 *types) {
    return writeRow(false, {n, slots, types});
}
i32 e_wedb_delete(Scan *scan) {
    return update([&](Table &db) {
        each(db, scan, true, [&](int row) { write<i32>(db.rows, db.offset(row), -qAbs(db.label(row))); });
    });
}
i32 e_wedb_deleted() {
    return query<i32>(0, [] {
        auto &db = session.table();
        db.checkRecord(db.position);
        return db.label(db.position) < 0;
    });
}
i32 e_wedb_recall(Scan *scan) {
    return update([&](Table &db) {
        each(db, scan, true, [&](int row) { write<i32>(db.rows, db.offset(row), qAbs(db.label(row))); });
    });
}
i32 e_wedb_pack() {
    return update([](Table &db) { db.pack(false); });
}
i32 e_wedb_clear() {
    return update([](Table &db) { db.pack(true); });
}
Object *e_wedb_read_field(const void *selector, i32 type, Object *alias) {
    return new ComponentValue(query<QVariant>({}, [&] {
        auto &db = session.table(str(alias));
        db.checkRecord(db.position);
        return db.readField(db.position, db.column(readValue(selector, type)));
    }));
}
Object *e_wedb_read(const void *selector, i32 type) {
    return e_wedb_read_field(selector, type, nullptr);
}
i32 e_wedb_write_field(const void *selector, i32 type, Object *alias, const void *slot, i32 tag) {
    return update(
        [&](Table &db) { db.put(db.position, db.column(readValue(selector, type)), readValue(slot, tag)); },
        str(alias));
}
i32 e_wedb_write(const void *selector, i32 type, const void *slot, i32 tag) {
    return e_wedb_write_field(selector, type, nullptr, slot, tag);
}
i32 e_wedb_append_bytes(const void *selector, i32 type, i32 n, const void *const *slots, const i32 *types) {
    return appendExtra(Binary, readValue(selector, type), {n, slots, types});
}
i32 e_wedb_append_text(const void *selector, i32 type, i32 n, const void *const *slots, const i32 *types) {
    return appendExtra(Memo, readValue(selector, type), {n, slots, types});
}
i32 e_wedb_locate(Scan *scan) {
    return query<i32>(0, [&] {
        auto &db = session.table();
        if (!scan)
            fail("缺少查找条件");
        scan->check(db);
        if (scan->matches.isEmpty())
            return false;
        db.position = scan->matches.first();
        return true;
    });
}
void e_wedb_first() {
    action([] { session.table().position = 1; });
}
i32 e_wedb_last() {
    return action([] {
        auto &db = session.table();
        db.position = qMax(1, db.count());
    });
}
i32 e_wedb_skip(i32 by) {
    return action([&] {
        auto &db = session.table();
        db.position = int(qBound<i64>(0, i64(db.position) + by, db.count() + 1));
    });
}
i32 e_wedb_record() {
    return query<i32>(0, [] { return session.table().position; });
}
i32 e_wedb_goto(i32 n) {
    return action([&] {
        auto &db = session.table();
        db.position = qBound(1, n, qMax(1, db.count()));
    });
}
i32 e_wedb_label() {
    return query<i32>(0, [] {
        auto &db = session.table();
        db.checkRecord(db.position);
        return qAbs(db.label(db.position));
    });
}
i32 e_wedb_exists(i32 label) {
    return query<i32>(0, [&] { return session.table().rowOf(label) != 0; });
}
i32 e_wedb_bookmark(i32 label) {
    return action([&] {
        auto &db = session.table();
        int row = db.rowOf(label);
        if (!row)
            fail("记录标签不存在");
        db.position = row;
    });
}
i32 e_wedb_bof() {
    return query<i32>(1, [] {
        auto &db = session.table();
        return !db.count() || db.position < 1;
    });
}
i32 e_wedb_eof() {
    return query<i32>(1, [] {
        auto &db = session.table();
        return !db.count() || db.position > db.count();
    });
}
// Writes are committed before the mutating command returns.
void e_wedb_flush() {
    action([] { session.table(); });
}
void e_wedb_flush_all() {
    status = {};
}
void e_wedb_edit(Object *title, i32 mode, i32 n, const void *const *slots, const i32 *types) {
    if (initialThread != std::this_thread::get_id() || !e_desktop_ui()) {
        status = {1, "数据库编辑器需要主界面线程"};
        return;
    }
    try {
        showTableEditor(str(title), mode, {n, slots, types});
        status = {};
    } catch (const Failure &error) {
        status = error;
    }
}
} // extern "C"
