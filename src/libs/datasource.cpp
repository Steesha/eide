#include "datasource.hpp"
#include "datasource_sqlite.hpp"
#include "picture.hpp"
#include "printer.hpp"
#include "sql_session.hpp"
#include "variant.hpp"
#include "../rt_array.hpp"
#include "../platform/office.hpp"
#include <QtPrintSupport>
#include <QtEndian>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace e::rt {
namespace {
constexpr int maxRows = 100000, maxColumns = 256, maxCells = 500000;
constexpr int maxBytes = 64 * 1024 * 1024;
constexpr int systemColor = -16777216;
bool validSize(int rows, int columns) {
    return rows >= 0 && columns >= 0 && rows <= maxRows && columns <= maxColumns &&
           qint64(rows) * columns <= maxCells;
}
bool rowQuery(const QString &statement) {
    const auto text = statement.trimmed();
    return text.startsWith("SELECT", Qt::CaseInsensitive) || text.startsWith("WITH", Qt::CaseInsensitive) ||
           text.startsWith("VALUES", Qt::CaseInsensitive);
}
struct Result {
    QString sql;
    QStringList fields;
    QVector<local_sql::Field> kinds;
    QVector<QVariantList> rows;
    int position = 0;
    bool before() const { return rows.isEmpty() || position < 0; }
    bool after() const { return position >= rows.size(); }
    int column(QVariant key) const {
        if (key.type() == QVariant::String) {
            auto name = key.toString();
            if (name.isEmpty())
                return -1;
            int exact = fields.indexOf(name);
            if (exact >= 0)
                return exact;
            for (int i = 0; i < fields.size(); ++i)
                if (fields.at(i).compare(name, Qt::CaseInsensitive) == 0)
                    return i;
            return -1;
        }
        if (key.type() == QVariant::Bool || key.type() == QVariant::ByteArray)
            return -1;
        auto n = key.toLongLong();
        return n > 0 && n <= fields.size() && double(n) == key.toDouble() ? int(n) - 1 : -1;
    }
    QVariant value(const QVariant &field) const {
        int col = column(field);
        if (col < 0)
            return QString();
        if (before() || after())
            return local_sql::empty(kinds.value(col));
        auto result = rows.at(position).value(col);
        if (result.isNull()) {
            switch (result.type()) {
                case QVariant::Bool:
                    return false;
                case QVariant::ByteArray:
                    return QByteArray();
                case QVariant::Date:
                case QVariant::Time:
                case QVariant::DateTime:
                    return QDateTime(QDate(100, 1, 1), QTime(0, 0));
                case QVariant::Int:
                case QVariant::UInt:
                case QVariant::LongLong:
                case QVariant::ULongLong:
                case QVariant::Double:
                    return 0;
                default:
                    return QString();
            }
        }
        if (result.type() == QVariant::Date)
            return QDateTime(result.toDate(), QTime(0, 0));
        if (result.type() == QVariant::Time)
            return QDateTime(QDate(1899, 12, 30), result.toTime());
        if (result.type() == QVariant::LongLong || result.type() == QVariant::ULongLong) {
            bool ok = false;
            auto n = result.toLongLong(&ok);
            if (ok && n >= INT_MIN && n <= INT_MAX)
                return int(n);
            return result.toString();
        }
        return result;
    }
    bool load(local_sql::Database &db, const QString &statement) {
        auto query = db.prepare(statement, true);
        if (!query)
            return false;
        auto *stmt = query.get();
        // The first step may have recompiled the query after a schema change.
        int rc = sqlite3_step(stmt);
        const int count = sqlite3_column_count(stmt);
        if ((rc != SQLITE_ROW && rc != SQLITE_DONE) || count <= 0 || !validSize(0, count))
            return false;
        QStringList names;
        QVector<local_sql::Field> types;
        for (int c = 0; c < count; ++c) {
            names << QString::fromUtf8(sqlite3_column_name(stmt, c));
            types << local_sql::fieldType(sqlite3_column_decltype(stmt, c));
        }
        QVector<QVariantList> data;
        qint64 bytes = 0;
        while (rc == SQLITE_ROW) {
            if (!validSize(data.size() + 1, count))
                return false;
            QVariantList row;
            row.reserve(count);
            for (int c = 0; c < count; ++c) {
                auto value = local_sql::read(stmt, c, types.at(c));
                bytes += value.type() == QVariant::ByteArray ? value.toByteArray().size()
                                                             : 2LL * value.toString().size();
                if (bytes > maxBytes)
                    return false;
                row.append(value);
            }
            data.append(std::move(row));
            rc = sqlite3_step(stmt);
        }
        if (rc != SQLITE_DONE)
            return false;
        fields.swap(names);
        kinds.swap(types);
        rows.swap(data);
        sql = statement;
        position = 0;
        return true;
    }
    bool load(sql::Session &session, const QString &statement) {
        if (!session.db.isOpen() || !rowQuery(statement))
            return session.fail("请先连接数据库并提供查询语句");
        QSqlQuery query(session.db);
        query.setForwardOnly(true);
        if (!query.exec(statement) || !query.isSelect())
            return session.fail("执行查询失败，请检查查询语句");
        auto record = query.record();
        if (!validSize(0, record.count()) || !record.count())
            return session.fail("查询列数超限");
        QStringList names;
        for (int i = 0; i < record.count(); ++i)
            names << record.fieldName(i);
        QVector<QVariantList> data;
        qint64 bytes = 0;
        while (query.next()) {
            if (!validSize(data.size() + 1, record.count()))
                return session.fail("查询结果行数超限");
            QVariantList row;
            for (int i = 0; i < record.count(); ++i) {
                auto value = query.value(i);
                bytes += value.type() == QVariant::ByteArray ? value.toByteArray().size()
                                                             : 2LL * value.toString().size();
                if (bytes > maxBytes)
                    return session.fail("查询结果超过 64 MiB");
                row.append(value);
            }
            data.append(row);
        }
        if (query.lastError().isValid())
            return session.fail("读取查询结果失败");
        fields.swap(names);
        rows.swap(data);
        sql = statement;
        position = 0;
        return session.ok();
    }
};
// Resource IDs are scoped to a shared connection, not based on addresses.
// Copies of an 易语言 external database object refer to the same connection.
struct ExternalConnection {
    sql::Session session;
    QMap<int, Result> records;
    QString description;
    local_sql::Database local;
    void close() {
        records.clear();
        local.close();
        session.close();
        description.clear();
    }
    bool connect(QString source, bool readOnly, bool allowOdbc = true) {
        close();
        session.mode = readOnly ? 1 : 3;
        source = source.trimmed();
        if (source.isEmpty() || source.size() > 32768 || source.contains(QChar::Null))
            return session.fail("需要显式连接文本，不启动 ODBC 选择器");
        local_sql::Target target;
        target.readOnly = readOnly;
        auto odbc = [&](const QString &spec) {
            // Never initiate a network connection from a form's saved properties.
            if (!allowOdbc || !session.open("QODBC", spec))
                return false;
            description = "QODBC";
            return true;
        };
        auto starts = [&](const char *prefix) {
            return source.startsWith(prefix, Qt::CaseInsensitive);
        };
        if (starts("QODBC:") || starts("QODBC;"))
            return odbc(source.mid(6));
        if (starts("ODBC:"))
            return odbc(source.mid(5));
        if (starts("QSQLITE:") || starts("SQLITE:")) {
            auto name = source.mid(source.indexOf(':') + 1);
            if (name == "memory:")
                name = ":memory:";
            if (!target.sqlite(name, true))
                return false;
        } else if (!source.contains('=')) {
            if (!target.sqlite(source, false))
                return false;
        } else {
            QMap<QString, QString> options;
            if (!local_sql::parseOptions(source, options))
                return false;
            auto driver = options.value("driver").toLower();
            auto provider = options.value("provider").toLower();
            if (!options.value("dsn").isEmpty() ||
                (!driver.isEmpty() && !local_sql::sqliteDriver(driver))) {
                if (!provider.isEmpty())
                    return false;
                return odbc(source);
            }
            if (allowOdbc && (provider.startsWith("microsoft.jet.oledb.") ||
                              provider.startsWith("microsoft.ace.oledb."))) {
                auto path = sql::path(options.value("data source"));
                if (!local_sql::filePath(path) ||
                    !session.access(
                        path, options.value("jet oledb:database password", options.value("password"))))
                    return false;
                description = "QODBC";
                return true;
            }
            if (allowOdbc &&
                (provider == "sqloledb" || provider == "sqloledb.1" || provider == "msoledbsql")) {
                if (!session.sqlServer(options.value("data source"), options.value("initial catalog"),
                                       options.value("user id"), options.value("password")))
                    return false;
                description = "QODBC";
                return true;
            }
            if (!target.configure(options))
                return false;
        }
        if (!local.open(target))
            return session.fail("无法打开本地 SQLite 数据源");
        description = source.contains('=') ? "QSQLITE:" + target.name : source;
        return true;
    }
    bool begin() { return local.connected() ? local.begin() : session.begin() > 0; }
    void finish(bool commit) {
        if (local.connected())
            local.finish(commit);
        else
            session.finish(commit);
    }
    bool load(Result &result, const QString &statement) {
        return local.connected() ? result.load(local, statement) : result.load(session, statement);
    }
    bool execute(const QString &statement, const QVariantList &params) {
        if (local.connected())
            return local.execute(statement, params);
        if (!session.db.isOpen() || session.readOnly() || statement.trimmed().isEmpty() ||
            rowQuery(statement))
            return false;
        QSqlQuery command(session.db);
        if (params.isEmpty())
            return command.exec(statement);
        if (!command.prepare(statement))
            return false;
        for (const auto &param : params)
            command.addBindValue(param);
        return command.exec();
    }
    Result *record(int id) {
        auto it = records.find(id);
        return it == records.end() ? nullptr : &it.value();
    }
    int query(const QString &statement) {
        Result result;
        if (records.size() >= 256 || !load(result, statement))
            return 0;
        static std::atomic<unsigned> next{0};
        int n;
        do {
            n = int((++next) & INT_MAX);
        } while (n <= 0 || records.contains(n));
        records.insert(n, std::move(result));
        return n;
    }
};
struct External final : NativeObject {
    std::shared_ptr<ExternalConnection> value = std::make_shared<ExternalConnection>();
    External *clone() const override { return new External(*this); }
};
} // namespace

extern "C" {
Object *e_odbc_new() {
    return new External;
}
i32 e_odbc_539(External *db, Object *source, i32 readOnly, i32) {
    return db->value->connect(str(source), readOnly != 0);
}
void e_odbc_540(External *db) {
    db->value->close();
}
Object *e_odbc_541(External *db) {
    return text(db->value->description);
}
i32 e_odbc_542(External *db) {
    return db->value->begin();
}
void e_odbc_543(External *db) {
    db->value->finish(false);
}
void e_odbc_544(External *db) {
    db->value->finish(true);
}
i32 e_odbc_545(External *db, Object *sql) {
    return db->value->query(str(sql));
}
i32 e_odbc_546(External *db, i32 id) {
    auto result = db->value->record(id);
    return result && db->value->load(*result, result->sql);
}
void e_odbc_547(External *db, i32 id) {
    if (id)
        db->value->records.remove(id);
    else
        db->value->records.clear();
}
i32 e_odbc_548(External *db, i32 id) {
    auto result = db->value->record(id);
    return !result || result->before();
}
i32 e_odbc_549(External *db, i32 id) {
    auto result = db->value->record(id);
    return !result || result->after();
}
void e_odbc_550(External *db, i32 id) {
    if (auto row = db->value->record(id))
        row->position = 0;
}
void e_odbc_551(External *db, i32 id) {
    if (auto row = db->value->record(id))
        row->position = qMax(0, row->rows.size() - 1);
}
void e_odbc_552(External *db, i32 id) {
    if (auto row = db->value->record(id))
        row->position = qMax(-1, row->position - 1);
}
void e_odbc_553(External *db, i32 id) {
    if (auto row = db->value->record(id))
        row->position = qMin(row->rows.size(), row->position + 1);
}
Object *e_odbc_554(External *db, i32 id, const void *field, i32 type) {
    auto record = db->value->record(id);
    return new ComponentValue(record ? record->value(readValue(field, type)) : QVariant(QString()));
}
i32 e_odbc_555(External *db, Object *statement, i32 count, const void *const *slots, const i32 *tags) {
    if (count < 0 || count > 512 || (count && (!tags || !slots)))
        return false;
    if (count == 1 && tags[0] == 0)
        count = 0;
    QVariantList params;
    qint64 length = 0;
    for (int i = 0; i < count; ++i) {
        if (!slots[i])
            return false;
        QVariant value;
        if (tags[i] == 256 + ir::Byte) {
            auto data = loadValue<Array *>(slots[i]);
            if (!data || data->data.size() > maxBytes)
                return false;
            QByteArray raw(int(data->data.size()), 0);
            for (int j = 0; j < raw.size(); ++j)
                raw[j] = char(data->data[size_t(j)].value);
            value = raw;
        } else {
            if (tags[i] >= 256)
                return false;
            value = readValue(slots[i], tags[i]);
            if (value.type() != QVariant::String && value.type() != QVariant::ByteArray)
                return false;
        }
        length += value.type() == QVariant::ByteArray ? value.toByteArray().size()
                                                      : 2LL * value.toString().size();
        if (length > maxBytes)
            return false;
        params.append(value);
    }
    return db->value->execute(str(statement), params);
}
i32 e_odbc_573(External *db, Object *file, Object *user, Object *password, i32 readOnly, i32) {
    auto name = sql::path(str(file));
    if (!local_sql::filePath(name) || !QFileInfo(name).isFile())
        return false;
    auto source = "QODBC:DRIVER={Microsoft Access Driver (*.mdb, *.accdb)};DBQ=" +
                  sql::odbcValue(QDir::toNativeSeparators(QFileInfo(name).absoluteFilePath()));
    if (!str(user).isEmpty())
        source += ";UID=" + sql::odbcValue(str(user));
    if (!str(password).isEmpty())
        source += ";PWD=" + sql::odbcValue(str(password));
    return db->value->connect(source, readOnly != 0);
}
i32 e_odbc_574(External *db, Object *server, Object *user, Object *password, Object *name, i32 readOnly,
               i32) {
    if (str(server).trimmed().isEmpty())
        return false;
    auto source = "QODBC:DRIVER={ODBC Driver 18 for SQL Server};SERVER=" + sql::odbcValue(str(server));
    if (!str(name).isEmpty())
        source += ";DATABASE=" + sql::odbcValue(str(name));
    if (!str(user).isEmpty())
        source += ";UID=" + sql::odbcValue(str(user)) + ";PWD=" + sql::odbcValue(str(password));
    return db->value->connect(source, readOnly != 0);
}
} // extern "C"

namespace {
int number(const QVariantList &args, int index, int fallback = 0) {
    return args.value(index).isValid() ? args.at(index).toInt() : fallback;
}
int px(int units, int zoom = 100) {
    return qRound(qBound(0, units, 50000) * 96. / 254. * zoom / 100.);
}
int units(int pixels, int zoom) {
    return qBound(0, qRound(pixels * 254. / 96. * 100. / zoom), 50000);
}
QColor rgb(int value, QColor fallback = Qt::white) {
    return value == systemColor ? fallback : QColor(value & 255, (value >> 8) & 255, (value >> 16) & 255);
}
bool checked(const QVariant &value) {
    auto s = value.toString();
    return s == "真" || s == "1" || s.compare("True", Qt::CaseInsensitive) == 0;
}
struct Cell {
    int type = 1, foreground = 0, background = systemColor, fontSize = 40, attributes = 0, margin = 9,
        format = 0, alignment = 1;
    int lines = 0;
    quint32 reserved = 0;
    bool masked = false, readOnly = false;
    QString family = "宋体", text;
    QByteArray binary;
    QFont font(int scale = 100) const {
        QFont f(family);
        f.setPixelSize(qBound(1, px(fontSize, scale), 512));
        f.setBold(attributes & 1);
        f.setItalic(attributes & 2);
        f.setUnderline(attributes & 4);
        f.setStrikeOut(attributes & 8);
        return f;
    }
    Qt::Alignment align() const {
        constexpr Qt::AlignmentFlag h[] = {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight};
        constexpr Qt::AlignmentFlag v[] = {Qt::AlignTop, Qt::AlignVCenter, Qt::AlignBottom};
        int a = qBound(1, alignment, 9) - 1;
        return h[a % 3] | v[a / 3];
    }
    QString visible() const { return masked ? QString(text.size(), '*') : text; }
    // 输入格式 applies to interactive input. Programmatic 置文本 stores the
    // supplied value verbatim, which matters for e.g. identifiers with zeros.
    bool edit(const QString &value) {
        if (type > 2 || readOnly || value.size() > maxBytes / 2)
            return false;
        if (type == 2 || !format || value.isEmpty()) {
            if (type == 2 && value != text)
                binary.clear();
            text = value;
            return true;
        }
        bool ok = false;
        switch (format) {
            case 1:
            case 2:
            case 3:
            case 4: {
                auto i = value.toLongLong(&ok);
                if (!ok || (format == 1 && (i < 0 || i > 255)) ||
                    (format == 2 && (i < SHRT_MIN || i > SHRT_MAX)) ||
                    (format == 3 && (i < INT_MIN || i > INT_MAX)))
                    return false;
                text = QString::number(i);
                break;
            }
            case 5:
            case 6: {
                double d = format == 5 ? value.toFloat(&ok) : value.toDouble(&ok);
                if (!ok || !std::isfinite(d))
                    return false;
                text = QString::number(d, 'g', format == 5 ? 7 : 15);
                break;
            }
            case 7:
                text = checked(value) ? "真" : "假";
                break;
            case 8: {
                auto d = parseDate(value);
                if (!d.isValid())
                    d = QDateTime::fromString(value, Qt::ISODate);
                if (!d.isValid())
                    d = QLocale(QLocale::Chinese).toDateTime(value, QLocale::ShortFormat);
                if (!d.isValid())
                    return false;
                text = valueString(d);
                break;
            }
            default:
                return false;
        }
        return true;
    }
    QVariant property(int op) const {
        switch (op) {
            case 469:
                return type;
            case 471:
                return foreground;
            case 473:
                return background;
            case 475:
                return family;
            case 477:
                return fontSize;
            case 479:
                return attributes;
            case 481:
                return margin;
            case 483:
                return format;
            case 485:
                return alignment;
            case 487:
                return masked;
            case 489:
                return type < 3 ? text : QString();
            case 491:
                return type >= 3 ? binary : QByteArray();
            case 575:
                return readOnly;
            default:
                return {};
        }
    }
    void set(int op, const QVariant &value) {
        int n = value.toInt();
        switch (op) {
            case 470:
                if (n >= 1 && n <= 4 && n != type) {
                    if ((type < 3) != (n < 3)) {
                        text.clear();
                        binary.clear();
                    }
                    if (n == 1 || n == 2)
                        binary.clear();
                    type = n;
                }
                break;
            case 472:
                foreground = n;
                break;
            case 474:
                background = n;
                break;
            case 476:
                family = value.toString().left(128);
                break;
            case 478:
                fontSize = qBound(1, n, 4096);
                break;
            case 480:
                attributes = n & 15;
                break;
            case 482:
                margin = qBound(0, n, 4096);
                break;
            case 484:
                format = qBound(0, n, 8);
                break;
            case 486:
                alignment = qBound(1, n, 14);
                break;
            case 488:
                masked = value.toBool();
                break;
            case 490:
                if (type < 3)
                    text = value.toString();
                // Resolve a filename only at the program's explicit 置文本 call.
                // Opening a table or pasting a cell must never follow file links.
                if (type == 2)
                    binary = office::picture(sql::path(text));
                break;
            case 492:
                if (type >= 3)
                    binary = value.toByteArray();
                break;
            case 576:
                readOnly = value.toBool();
                break;
        }
    }
};
struct Data {
    QVector<Cell> cells;
    QVector<int> heights, widths;
    QVector<QRect> merges;
    int headRows = 0, headCols = 0;
    Cell initial;
    QStringList fields;
    QVariantList print{0,         0,     230,   230, 230, 230, 0, 1, 1,  false,
                       QString(), false, false, 0,   0,   0,   0, 0, 100};
    QByteArray trailer =
        QByteArray::fromHex("e6000000e6000000e6000000e60000000000640000000100000000000000000000000000");
    int rows() const { return heights.size(); }
    int cols() const { return widths.size(); }
    QRect all() const { return {0, 0, cols(), rows()}; }
    Cell &at(int row, int col) { return cells[row * cols() + col]; }
    const Cell &at(int row, int col) const { return cells.at(row * cols() + col); }
    bool valid(int row, int col) const { return row >= 0 && col >= 0 && row < rows() && col < cols(); }
    QRect rect(int row, int col, int height, int width) const {
        if (!valid(row, col) || height < 1 || width < 1)
            return {};
        return {col, row, qMin(width, cols() - col), qMin(height, rows() - row)};
    }
    QRect mergeAt(int row, int col) const {
        for (const auto &area : merges)
            if (area.contains(col, row))
                return area;
        return {};
    }
    void unmerge(QRect rect) {
        merges.erase(std::remove_if(merges.begin(), merges.end(),
                                    [&](const QRect &r) { return rect.intersects(r); }),
                     merges.end());
    }
    bool reset(int height, int width) {
        if (!validSize(height, width))
            return false;
        heights.fill(58, height);
        widths.fill(326, width);
        cells.fill(initial, height * width);
        headRows = headCols = 0;
        merges.clear();
        fields.clear();
        return true;
    }
    bool splice(bool rowsAxis, int pos, int amount) {
        int count = rowsAxis ? rows() : cols();
        if (pos < 0 || pos > count || amount > maxRows || amount < -maxRows ||
            (amount < 0 && pos - amount > count))
            return false;
        int r = rows() + (rowsAxis ? amount : 0), c = cols() + (rowsAxis ? 0 : amount);
        if (!validSize(r, c))
            return false;
        auto &axis = rowsAxis ? heights : widths;
        QVector<Cell> result(r * c, initial);
        for (int i = 0; i < rows(); ++i)
            for (int j = 0; j < cols(); ++j) {
                int key = rowsAxis ? i : j;
                if (amount < 0 && key >= pos && key < pos - amount)
                    continue;
                auto index = (i + (rowsAxis && key >= pos ? amount : 0)) * c + j +
                             (!rowsAxis && key >= pos ? amount : 0);
                result[index] = at(i, j);
            }
        if (amount >= 0)
            axis.insert(pos, amount, rowsAxis ? 58 : 326);
        else
            axis.remove(pos, -amount);
        cells.swap(result);
        headRows = qMin(headRows, r);
        headCols = qMin(headCols, c);
        if (!rowsAxis)
            fields.clear();
        for (int i = merges.size() - 1; i >= 0; --i) {
            auto &span = merges[i];
            int begin = rowsAxis ? span.top() : span.left(), end = rowsAxis ? span.bottom() : span.right();
            if (end < pos)
                continue;
            if (begin >= pos + qMax(0, -amount))
                span.translate(rowsAxis ? 0 : amount, rowsAxis ? amount : 0);
            else
                merges.removeAt(i);
        }
        return true;
    }
    Data region(QRect rect) const {
        Data next;
        if (rect.isEmpty() || !all().contains(rect))
            return next;
        next.reset(rect.height(), rect.width());
        for (int r = 0; r < next.rows(); ++r)
            for (int c = 0; c < next.cols(); ++c)
                next.at(r, c) = at(rect.y() + r, rect.x() + c);
        for (const auto &span : merges)
            if (rect.contains(span))
                next.merges << span.translated(-rect.topLeft());
        return next;
    }
    bool paste(int row, int col, const Data &other, bool expand) {
        if (row < 0 || col < 0 || row >= maxRows || col >= maxColumns || !other.rows() || !other.cols())
            return false;
        int r = row + other.rows(), c = col + other.cols();
        if (expand) {
            if (!validSize(qMax(rows(), r), qMax(cols(), c)))
                return false;
            if (r > rows())
                splice(true, rows(), r - rows());
            if (c > cols())
                splice(false, cols(), c - cols());
        }
        if (!valid(row, col))
            return false;
        auto area = rect(row, col, other.rows(), other.cols());
        unmerge(area);
        for (int i = 0; i < area.height(); ++i)
            for (int j = 0; j < area.width(); ++j)
                at(row + i, col + j) = other.at(i, j);
        for (const auto &span : other.merges)
            if (area.contains(span.translated(col, row)))
                merges << span.translated(col, row);
        return true;
    }
    bool import(const QStringList &names, const QVector<QVariantList> &values, int mode) {
        if (!reset(values.size(), names.size()))
            return false;
        fields = names;
        for (int r = 0; r < rows(); ++r) {
            const auto &data = values.at(r);
            for (int c = 0; c < cols(); ++c) {
                auto v = data.value(c);
                auto &cell = at(r, c);
                if (v.type() == QVariant::ByteArray && mode != 2) {
                    cell.type = mode == 1 ? 3 : 4;
                    cell.binary = v.toByteArray();
                } else
                    cell.text = valueString(v);
            }
        }
        return true;
    }
    QByteArray encode(bool full) const;
    bool decodeTable(const QByteArray &data, bool full);
};

class Model final : public QAbstractTableModel {
public:
    Data values;
    bool locked = false;
    int cursor = -1;
    int rowCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : values.rows();
    }
    int columnCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : values.cols();
    }
    QVariant data(const QModelIndex &index, int role) const override {
        if (!values.valid(index.row(), index.column()))
            return {};
        auto &cell = values.at(index.row(), index.column());
        switch (role) {
            case Qt::DisplayRole:
                return cell.visible();
            case Qt::EditRole:
                return cell.text;
            case Qt::TextAlignmentRole:
                return int(cell.align());
            case Qt::BackgroundRole:
                return cell.background == systemColor ? QVariant() : QVariant(rgb(cell.background));
            case Qt::ForegroundRole:
                return rgb(cell.foreground, Qt::black);
            case Qt::FontRole:
                return cell.font();
            default:
                return {};
        }
    }
    QVariant headerData(int index, Qt::Orientation axis, int role) const override {
        if (role == Qt::DisplayRole && axis == Qt::Horizontal && index >= 0 && index < values.fields.size())
            return values.fields.at(index);
        return QAbstractTableModel::headerData(index, axis, role);
    }
    Qt::ItemFlags flags(const QModelIndex &index) const override {
        auto f = QAbstractTableModel::flags(index);
        if (!locked && values.valid(index.row(), index.column())) {
            auto &entry = values.at(index.row(), index.column());
            if (!entry.readOnly && entry.type <= 2 && index.row() >= values.headRows &&
                index.column() >= values.headCols)
                f |= Qt::ItemIsEditable;
        }
        return f;
    }
    bool setData(const QModelIndex &index, const QVariant &v, int role) override {
        if (role != Qt::EditRole || !(flags(index) & Qt::ItemIsEditable) ||
            v.toString().size() > maxBytes / 2)
            return false;
        if (!values.at(index.row(), index.column()).edit(v.toString()))
            return false;
        Q_EMIT dataChanged(index, index);
        return true;
    }
    void touch(QRect area) {
        if (!area.isEmpty())
            Q_EMIT dataChanged(index(area.top(), area.left()), index(area.bottom(), area.right()));
    }
    void replace(Data next, int pos = -1) {
        beginResetModel();
        values = std::move(next);
        cursor = values.rows() > values.headRows ? qBound(values.headRows, pos, values.rows() - 1) : -1;
        endResetModel();
    }
};

struct Bindings {
    QVariantMap properties;
    QMap<QString, EventHandler> handlers;
    QSet<QString> active;
    explicit Bindings(QVariantMap defaults) : properties(std::move(defaults)) {}
    bool assign(const QString &key, const QVariant &value) {
        auto it = properties.find(key);
        if (it == properties.end())
            return false;
        if (it->type() == QVariant::Bool)
            *it = checked(value);
        else if (it->type() == QVariant::Int)
            *it = value.toInt();
        else
            *it = value.toString();
        return true;
    }
    void fire(const QString &event, QVariantList args = {}) {
        auto handler = handlers.value(event);
        if (!handler || active.contains(event))
            return;
        active.insert(event);
        handler(&args);
        active.remove(event);
    }
    bool boolProp(const QString &key) const { return properties.value(key).toBool(); }
    int intProp(const QString &key) const { return properties.value(key).toInt(); }
    QString label(const QString &key) const { return properties.value(key).toString(); }
};
QVariantMap sourceDefaults(const QString &kind) {
    if (kind == "数据源")
        return {{"数据提供者", ""}, {"只读", false}, {"允许添加", true}, {"允许删除", true}};
    if (kind == "通用提供者")
        return {{"初始行数", 0}, {"初始列数", 0}};
    if (kind == "数据库提供者")
        return {{"数据库文件名", ""}, {"字节集字段处理", 0}, {"数据库密码", ""}};
    return {{"连接文本", ""}, {"查询SQL", ""}};
}
class Source final : public QWidget, public Bindings {
public:
    const QString kind;
    std::shared_ptr<Model> local = std::make_shared<Model>();
    std::shared_ptr<Model> model = local;
    QPointer<Source> provider;
    bool syncing = false;
    explicit Source(const QString &type, const QJsonObject &settings, QWidget *parent)
        : QWidget(parent), Bindings(sourceDefaults(type)), kind(type) {
        for (auto i = settings.begin(); i != settings.end(); ++i)
            assign(i.key(), i.value().toVariant());
        if (kind == "通用提供者")
            initialSize();
        if (kind == "数据源")
            QTimer::singleShot(0, this, [this] { attach(); });
    }
    void setVisible(bool) override { QWidget::setVisible(false); }
    void initialSize() {
        Data next;
        if (next.reset(intProp("初始行数"), intProp("初始列数")))
            local->replace(std::move(next));
    }
    Source *named(const QString &name) const {
        if (name.isEmpty())
            return nullptr;
        for (auto *w : window()->findChildren<QWidget *>(name))
            if (auto *p = dynamic_cast<Source *>(w))
                return p;
        return nullptr;
    }
    bool persistent() const {
        auto *p = provider ? provider.data() : this;
        return p->kind == "数据库提供者" || p->kind == "外部数据提供者";
    }
    void attach() {
        if (kind != "数据源")
            return;
        auto *p = named(label("数据提供者"));
        if (p && p->kind == "数据源")
            p = nullptr;
        provider = p;
        auto shared = p ? p->local : local;
        if (shared != model) {
            model = std::move(shared);
            sync(false);
            updateTables();
        }
    }
    bool write(const QString &key, const QString &value) {
        if (!assign(key, value))
            return false;
        if (key == "初始行数" || key == "初始列数")
            initialSize();
        if (key == "数据提供者")
            attach();
        if (key == "只读")
            updateTables();
        return true;
    }
    // Snapshot providers never connect while loading, laying out or previewing a
    // form. Database I/O requires the program to call 刷新 or 添加 explicitly.
    bool snapshot(Data &next) {
        auto *p = provider ? provider.data() : this;
        if (!persistent()) {
            next = model->values;
            return true;
        }
        auto error = [](const QString &why) {
            qWarning().noquote() << "数据提供者读取失败，" << why;
            return false;
        };
        if (p->kind == "数据库提供者") {
            QStringList fields;
            QVector<QVariantList> rows;
            QString reason;
            if (!p->label("数据库密码").isEmpty())
                return error("仅支持未加密的本地数据库");
            if (!readDataTable(sql::path(p->label("数据库文件名")), fields, rows, reason))
                return error(reason);
            return next.import(fields, rows, p->intProp("字节集字段处理"));
        }
        ExternalConnection source;
        if (!source.connect(p->label("连接文本"), true, false))
            return error("需要本地 SQLite 只读数据源");
        Result result;
        if (!source.load(result, p->label("查询SQL")))
            return error("需要一条有效的只读查询语句");
        return next.import(result.fields, result.rows, 0);
    }
    int column(const QString &key) const {
        const auto &d = model->values;
        for (int i = 0; i < d.fields.size(); ++i)
            if (key.compare(d.fields[i], Qt::CaseInsensitive) == 0)
                return i;
        if (d.headRows)
            for (int c = 0; c < d.cols(); ++c)
                if (key == d.at(d.headRows - 1, c).text)
                    return c;
        bool ok = false;
        auto index = key.toInt(&ok);
        return ok && index >= 1 && index <= d.cols() ? index - 1 : -1;
    }
    void sync(bool writeBack) {
        if (syncing || objectName().isEmpty() || (writeBack && (boolProp("只读") || persistent())))
            return;
        QScopedValueRollback<bool> guard(syncing, true);
        const auto owner = model;
        const int r = owner->cursor;
        if (writeBack && r < 0)
            return;
        QRect changed;
        for (auto *w : window()->findChildren<QWidget *>()) {
            if (w->property("_ecc_source").toString() != objectName())
                continue;
            auto key = w->property("_ecc_column").toString();
            if (key.isEmpty())
                continue;
            int col = column(key);
            if (col < 0 && writeBack)
                continue;
            auto &d = owner->values;
            const QString value = d.valid(r, col) ? d.at(r, col).text : QString();
            QSignalBlocker blocker(w);
            QString user;
            if (auto *line = qobject_cast<QLineEdit *>(w)) {
                if (writeBack)
                    user = line->text();
                else
                    line->setText(value);
            } else if (auto *plain = qobject_cast<QPlainTextEdit *>(w)) {
                if (writeBack)
                    user = plain->toPlainText();
                else
                    plain->setPlainText(value);
            } else if (auto *text = qobject_cast<QTextEdit *>(w)) {
                if (writeBack)
                    user = text->toPlainText();
                else
                    text->setPlainText(value);
            } else if (auto *label = qobject_cast<QLabel *>(w)) {
                if (!writeBack) {
                    label->setTextFormat(Qt::PlainText);
                    label->setText(value);
                }
                continue;
            } else if (auto *button = qobject_cast<QAbstractButton *>(w); button && button->isCheckable()) {
                if (writeBack)
                    user = button->isChecked() ? "真" : "假";
                else
                    button->setChecked(checked(value));
            } else if (auto *combo = qobject_cast<QComboBox *>(w)) {
                if (writeBack)
                    user = combo->currentText();
                else
                    combo->setCurrentText(value);
            } else if (auto *list = qobject_cast<QListWidget *>(w)) {
                if (writeBack)
                    user = list->currentItem() ? list->currentItem()->text() : QString();
                else
                    list->setCurrentItem(list->findItems(value, Qt::MatchExactly).value(0));
            } else if (auto *time = qobject_cast<QDateTimeEdit *>(w)) {
                if (writeBack)
                    user = dateText(time->dateTime());
                else {
                    auto d = parseDate(value);
                    if (!d.isValid())
                        d = QDateTime::fromString(value, Qt::ISODate);
                    if (d.isValid())
                        time->setDateTime(d);
                }
            } else {
                auto image = pictureData(w, "图片");
                if (!image)
                    continue;
                if (writeBack) {
                    if (!d.valid(r, col))
                        continue;
                    auto &entry = d.at(r, col);
                    if (entry.type >= 3 && !entry.readOnly && entry.binary != *image) {
                        entry.binary = *image;
                        changed |= QRect(col, r, 1, 1);
                    }
                } else {
                    auto bytes = d.valid(r, col) ? d.at(r, col).binary : QByteArray();
                    if (!bytes.isEmpty() && office::raster(bytes).isNull())
                        bytes.clear();
                    setPictureData(w, "图片", bytes);
                }
                continue;
            }
            if (writeBack && d.valid(r, col) && user != value && d.at(r, col).edit(user))
                changed |= QRect(col, r, 1, 1);
        }
        owner->touch(changed);
    }
    void moveTo(qint64 row) {
        auto &data = model->values;
        if (row < data.headRows || row >= data.rows() || row == model->cursor)
            return;
        model->cursor = int(row);
        sync(false);
        updateTables(false);
        fire("当前记录改变");
    }
    void replace(Data next, int position = -1) {
        auto previous = model->cursor;
        model->replace(std::move(next), position);
        sync(false);
        if (previous != model->cursor)
            fire("当前记录改变");
    }
    void updateTables(bool structure = true);
    QVariant invoke(int op, const QVariantList &args);
};

// Original SDTW tables and TSTW cell blocks have the same little-endian
// cell stream. Strings are GB18030, terminated only for text cell content.
// Merges are encoded by four reciprocal neighbour flags, not rectangles.
constexpr quint32 cellTypes[] = {0, 0, 0x20000, 0x8000, 0x10000};
QByteArray Data::encode(bool full) const {
    if (!validSize(rows(), cols()) || (!full && cells.isEmpty()))
        return {};
    QByteArray bytes = full ? "SDTW" : "TSTW";
    auto add32 = [&](quint32 n) {
        auto v = qToLittleEndian(n);
        bytes.append(reinterpret_cast<const char *>(&v), 4);
    };
    auto add16 = [&](quint16 n) {
        auto v = qToLittleEndian(n);
        bytes.append(reinterpret_cast<const char *>(&v), 2);
    };
    auto addBlock = [&](const QByteArray &content) {
        add32(content.size());
        bytes.append(content);
    };
    add32(rows());
    add32(cols());
    if (full) {
        add32(headRows);
        add32(headCols);
        for (int height : heights)
            add32(height);
        for (int width : widths)
            add32(width);
    }
    QVector<quint8> joins(cells.size(), 0);
    for (const auto &area : merges) {
        if (!all().contains(area))
            return {};
        for (int r = area.top(); r <= area.bottom(); ++r)
            for (int c = area.left(); c <= area.right(); ++c)
                joins[r * cols() + c] = (c > area.left() ? 1 : 0) | (r > area.top() ? 2 : 0) |
                                        (c < area.right() ? 4 : 0) | (r < area.bottom() ? 8 : 0);
    }
    for (int i = 0; i < cells.size(); ++i) {
        const auto &cell = cells.at(i);
        auto flags = cell.reserved | cellTypes[cell.type] | cell.alignment | ((cell.lines & 15) << 4) |
                     ((cell.lines & 448) << 2) | (cell.attributes << 11) | (quint32(joins.at(i)) << 18) |
                     (cell.format << 22) | (cell.masked ? 1 << 26 : 0) | (cell.readOnly ? 1 << 27 : 0);
        add32(flags);
        add32(cell.foreground);
        add32(cell.background);
        add16(cell.fontSize);
        add16(cell.margin);
        addBlock(cell.family == "宋体" ? QByteArray() : ansi(cell.family));
        if (cell.type < 3) {
            if (cell.text.size() > maxBytes / 2 || cell.text.contains(QChar::Null))
                return {};
            addBlock(cell.text.isEmpty() ? QByteArray() : ansi(cell.text) + '\0');
        } else {
            if (cell.binary.size() > maxBytes - bytes.size())
                return {};
            addBlock(cell.binary);
        }
        if (bytes.size() > maxBytes)
            return {};
    }
    if (full) {
        for (int i = 2; i <= 5; ++i)
            add32(print[i].toInt());
        add16(print[6].toInt());
        add16(print[18].toInt());
        bytes.append(trailer.constData() + 20, 4);
        add32(print[11].toBool());
        add32(print[12].toBool());
        add32(print[17].toInt());
    }
    return bytes.size() <= maxBytes ? bytes : QByteArray();
}
bool Data::decodeTable(const QByteArray &bytes, bool full) {
    const int tail = full ? 36 : 0;
    if (bytes.size() < 12 + tail || bytes.size() > maxBytes || !bytes.startsWith(full ? "SDTW" : "TSTW"))
        return false;
    int index = 4;
    const int limit = bytes.size() - tail;
    auto get32 = [&]() {
        index += 4;
        return qFromLittleEndian<qint32>(bytes.constData() + index - 4);
    };
    auto get16 = [&]() {
        index += 2;
        return qFromLittleEndian<quint16>(bytes.constData() + index - 2);
    };
    auto block = [&](QByteArray &out, int cap = maxBytes) {
        if (index > limit - 4)
            return false;
        int size = get32();
        if (size < 0 || size > cap || size > limit - index)
            return false;
        out = bytes.mid(index, size);
        index += size;
        return true;
    };
    auto h = get32(), w = get32();
    if (!validSize(h, w) || (full ? 8 + 4 * (h + w) : 0) + 24 * h * w > limit - index)
        return false;
    Data result;
    if (!result.reset(h, w))
        return false;
    if (full) {
        result.headRows = get32();
        result.headCols = get32();
        if (result.headRows < 0 || result.headRows > h || result.headCols < 0 || result.headCols > w)
            return false;
        for (auto *axis : {&result.heights, &result.widths})
            for (auto &length : *axis) {
                length = get32();
                if (length < 0 || length > 50000)
                    return false;
            }
    }
    QVector<quint8> joins;
    joins.reserve(h * w);
    for (auto &cell : result.cells) {
        if (limit - index < 24)
            return false;
        quint32 flags = get32();
        cell.reserved = flags & 0xf0000000;
        auto type = flags & 0x38000;
        while (cell.type <= 4 && cellTypes[cell.type] != type)
            ++cell.type;
        if (cell.type > 4)
            return false;
        cell.alignment = flags & 15;
        cell.lines = ((flags >> 4) & 15) | ((flags >> 2) & 448);
        cell.attributes = (flags >> 11) & 15;
        joins << quint8((flags >> 18) & 15);
        cell.format = (flags >> 22) & 15;
        cell.masked = flags & (1 << 26);
        cell.readOnly = flags & (1 << 27);
        cell.foreground = get32();
        cell.background = get32();
        cell.fontSize = get16();
        cell.margin = get16();
        QByteArray family, content;
        if (!block(family, 512) || !block(content))
            return false;
        if (!family.isEmpty()) {
            cell.family = decode(family);
            if (cell.family.contains(QChar::Null) || ansi(cell.family) != family)
                return false;
        }
        if (cell.type >= 3)
            cell.binary = std::move(content);
        else if (!content.isEmpty()) {
            if (content.back() != '\0')
                return false;
            content.chop(1);
            cell.text = decode(content);
            if (cell.text.contains(QChar::Null) || ansi(cell.text) != content)
                return false;
        }
    }
    if (index != limit)
        return false;
    for (int i = 0; i < joins.size(); ++i) {
        if (!joins[i])
            continue;
        if (joins[i] & 3)
            return false;
        int row = i / w, col = i % w, right = col, bottom = row;
        while (right + 1 < w && (joins[row * w + right] & 4))
            ++right;
        while (bottom + 1 < h && (joins[bottom * w + col] & 8))
            ++bottom;
        for (int r = row; r <= bottom; ++r)
            for (int c = col; c <= right; ++c) {
                int expected =
                    (c > col ? 1 : 0) | (r > row ? 2 : 0) | (c < right ? 4 : 0) | (r < bottom ? 8 : 0);
                if (joins[r * w + c] != expected)
                    return false;
                joins[r * w + c] = 0;
            }
        if (result.merges.size() >= 16384)
            return false;
        result.merges << QRect(col, row, right - col + 1, bottom - row + 1);
    }
    if (full) {
        result.trailer = bytes.right(tail);
        for (int n = 0; n < 4; ++n)
            result.print[n + 2] = get32();
        result.print[6] = int(get16());
        result.print[18] = int(qint16(get16()));
        index += 4;
        result.print[11] = get32() != 0;
        result.print[12] = get32() != 0;
        result.print[17] = get32();
    }
    *this = std::move(result);
    return true;
}

int offset(const QVariantList &args, int index, int first = 1) {
    int value = number(args, index, first);
    return value > 0 ? value - 1 : -1;
}
QRect range(const Data &data, const QVariantList &args) {
    return data.rect(offset(args, 0), offset(args, 1), number(args, 2, 1), number(args, 3, 1));
}
void edges(Data &data, QRect area, int flags, bool add) {
    auto mark = [&](int r, int c, int bits) {
        if (!data.valid(r, c))
            return;
        auto &cell = data.at(r, c);
        if (add)
            cell.lines |= bits;
        else
            cell.lines &= ~bits;
    };
    for (int r = area.top(); r <= area.bottom(); ++r)
        for (int c = area.left(); c <= area.right(); ++c) {
            if (flags & (c == area.left() ? 1 : 32)) {
                mark(r, c, 1);
                mark(r, c - 1, 4);
            }
            if (flags & (r == area.top() ? 2 : 16)) {
                mark(r, c, 2);
                mark(r - 1, c, 8);
            }
            if (flags & 4 && c == area.right()) {
                mark(r, c, 4);
                mark(r, c + 1, 1);
            }
            if (flags & 8 && r == area.bottom()) {
                mark(r, c, 8);
                mark(r + 1, c, 2);
            }
            mark(r, c, flags & 448);
        }
}
QPageLayout pageLayout(const QVariantList &p) {
    auto page = printerPageSize({0, 0, p.value(0)}, QPageSize(QPageSize::A4));
    return QPageLayout(
        page, number(p, 1) == 1 ? QPageLayout::Landscape : QPageLayout::Portrait,
        QMarginsF(number(p, 2) / 10., number(p, 3) / 10., number(p, 4) / 10., number(p, 5) / 10.),
        QPageLayout::Millimeter);
}
bool printOptions(const QVariantList &p) {
    if (p.size() != 19 || number(p, 1) < 0 || number(p, 1) > 1 || number(p, 6) < 0 || number(p, 6) > 6 ||
        number(p, 7) < 0 || number(p, 7) > 999 || number(p, 17) < 0 || number(p, 17) > maxRows ||
        number(p, 18) < -2 || number(p, 18) > 1000 || number(p, 15) < 0 || number(p, 16) < 0)
        return false;
    for (int n = 2; n <= 5; ++n)
        if (number(p, n) < 0 || number(p, n) > 50000)
            return false;
    auto layout = pageLayout(p);
    auto sheet = layout.fullRect(QPageLayout::Millimeter);
    return layout.isValid() && number(p, 2) + number(p, 4) < sheet.width() * 10 &&
           number(p, 3) + number(p, 5) < sheet.height() * 10;
}
bool setupPage(QWidget *parent, QVariantList &settings) {
    auto p = settings;
    QPrinter printer;
    if (printOptions(p))
        printer.setPageLayout(pageLayout(p));
    QPageSetupDialog dialog(&printer, parent);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    auto layout = printer.pageLayout();
    p[0] = layout.pageSize().windowsId() > 0 ? 1000 + layout.pageSize().windowsId() : 0;
    p[1] = layout.orientation() == QPageLayout::Landscape ? 1 : 0;
    auto margins = layout.margins(QPageLayout::Millimeter);
    p[2] = qRound(margins.left() * 10);
    p[3] = qRound(margins.top() * 10);
    p[4] = qRound(margins.right() * 10);
    p[5] = qRound(margins.bottom() * 10);
    if (!printOptions(p))
        return false;
    settings = p;
    return true;
}
QVariant Source::invoke(int op, const QVariantList &args) {
    attach();
    const auto owner = model;
    auto &data = owner->values;
    int row = offset(args, 0), col = offset(args, 1);
    auto area = range(data, args);
    auto changed = [&] {
        owner->touch(area);
        if (owner->cursor >= area.top() && owner->cursor <= area.bottom())
            sync(false);
    };
    // Persistent providers expose a snapshot of a requested static query.
    // Never infer an update statement, table name or primary key from it.
    if (persistent() && (op == 490 || op == 492 || op == 499 || op == 501 || (op >= 504 && op <= 509) ||
                         op == 511 || op == 513 || op == 515 || op == 517))
        return false;
    if ((op >= 469 && op <= 492) || op == 575 || op == 576) {
        if (!data.valid(row, col))
            return {};
        if (op % 2)
            return data.at(row, col).property(op);
        int index = op == 490 || op == 492 ? 2 : 4;
        auto value = args.value(index);
        if (!value.isValid())
            value = Cell().property(op - 1);
        if (index == 2) {
            area = QRect(col, row, 1, 1);
            data.at(row, col).set(op, value);
        } else
            for (int r = area.top(); r <= area.bottom(); ++r)
                for (int c = area.left(); c <= area.right(); ++c)
                    data.at(r, c).set(op, value);
        changed();
        return {};
    }
    switch (op) {
        case 456:
            moveTo(data.headRows);
            break;
        case 457:
            moveTo(data.rows() - 1);
            break;
        case 458:
            moveTo(qint64(owner->cursor) + number(args, 0, 1));
            break;
        case 459:
            if (row >= 0)
                moveTo(qint64(data.headRows) + row);
            break;
        case 460:
            return owner->cursor >= data.headRows ? owner->cursor - data.headRows + 1 : 0;
        case 461:
            return data.headRows;
        case 462:
        case 464: {
            int n = number(args, 0);
            if (n < 0 || n > (op == 462 ? data.rows() : data.cols()))
                break;
            if (op == 462)
                data.headRows = n;
            else
                data.headCols = n;
            replace(data, owner->cursor);
            break;
        }
        case 463:
            return data.headCols;
        case 465:
            return data.heights.value(row);
        case 467:
            return data.widths.value(row);
        case 466:
        case 468: {
            auto &sizes = op == 466 ? data.heights : data.widths;
            int count = number(args, 1, 1);
            if (row < 0 || row >= sizes.size() || count < 1)
                break;
            std::fill_n(sizes.begin() + row, qMin(count, sizes.size() - row),
                        qBound(0, number(args, 2), 50000));
            updateTables();
            break;
        }
        case 493:
        case 494: {
            if (op == 494)
                area = data.mergeAt(row, col);
            if (area.isEmpty())
                break;
            data.unmerge(area);
            if (op == 493 && (area.width() > 1 || area.height() > 1) && data.merges.size() < 16384)
                data.merges << area;
            updateTables();
            break;
        }
        case 495: {
            if (!data.valid(row, col))
                return false;
            auto span = data.mergeAt(row, col);
            switch (number(args, 2)) {
                case 1:
                    return span.contains(col - 1, row);
                case 2:
                    return span.contains(col, row - 1);
                case 3:
                    return span.contains(col + 1, row);
                case 4:
                    return span.contains(col, row + 1);
                default:
                    return false;
            }
        }
        case 496:
        case 497:
            if (!area.isEmpty()) {
                edges(data, area, number(args, 4, op == 496 ? 63 : 511), op == 496);
                owner->touch(area.adjusted(-1, -1, 1, 1).intersected(data.all()));
            }
            break;
        case 498: {
            int flags = number(args, 2);
            if (!data.valid(row, col) || !flags)
                return false;
            int lines = data.at(row, col).lines;
            if (lines & 10)
                lines |= 16;
            if (lines & 5)
                lines |= 32;
            return (lines & flags) == flags;
        }
        case 499:
            for (int r = area.top(); r <= area.bottom(); ++r)
                for (int c = area.left(); c <= area.right(); ++c) {
                    data.at(r, c).text.clear();
                    data.at(r, c).binary.clear();
                }
            changed();
            break;
        case 500: {
            Cell initial;
            constexpr int commands[] = {470, 472, 474, 476, 478, 480, 482, 486, 484};
            for (int i = 0; i < 9; ++i)
                if (args.value(i).isValid())
                    initial.set(commands[i], args.at(i));
            if (args.value(9).toBool())
                initial.lines = 15;
            data.initial = std::move(initial);
            break;
        }
        case 501: {
            Data next = data;
            if (!next.reset(number(args, 0), number(args, 1)))
                return false;
            replace(std::move(next));
            return true;
        }
        case 502:
            return data.rows();
        case 503:
            return data.cols();
        case 504:
        case 505:
        case 506:
        case 507:
        case 508: {
            bool byRows = op <= 506, adding = op != 506 && op != 508;
            if (byRows && !boolProp(adding ? "允许添加" : "允许删除"))
                return false;
            int pos = op == 505 ? data.rows() : row;
            int count = number(args, op == 505 ? 0 : 1, 1);
            Data next = data;
            if (count < 1 || !next.splice(byRows, pos, adding ? count : -count))
                return false;
            int cursor = owner->cursor;
            if (byRows && cursor >= pos)
                cursor = adding ? cursor + count : qMax(pos, cursor - count);
            replace(std::move(next), cursor);
            if (byRows)
                fire(adding ? "添加记录" : "删除记录");
            return true;
        }
        case 509: {
            if (!boolProp("允许添加"))
                return false;
            auto *other = dynamic_cast<Source *>(args.value(0).value<QObject *>());
            if (!other)
                other = named(args.value(0).toString());
            if (!other)
                return false;
            other->attach();
            Data source;
            if (!other->snapshot(source))
                return false;
            auto subset = source.rect(offset(args, 1), 0, number(args, 2, source.rows()), source.cols());
            if (subset.isEmpty())
                return false;
            Data next = data;
            if (!next.paste(data.rows(), 0, source.region(subset), true))
                return false;
            replace(std::move(next), owner->cursor);
            fire("添加记录");
            return true;
        }
        case 510:
        case 512:
        case 514:
        case 516: {
            auto block = op < 514 ? data.encode(true) : data.region(area).encode(false);
            if (op == 510 || op == 514)
                return block;
            return !block.isEmpty() && office::saveLocal(office::path(args, op == 512 ? 0 : 4), block);
        }
        case 511:
        case 513:
        case 515:
        case 517: {
            bool full = op < 515;
            int index = full ? 0 : 2;
            QByteArray bytes;
            if (op == 511 || op == 515)
                bytes = args.value(index).toByteArray();
            else if (!office::readLocal(office::path(args, index), bytes))
                return false;
            Data input;
            if (!input.decodeTable(bytes, full))
                return false;
            if (full)
                replace(std::move(input));
            else {
                Data next = data;
                if (!next.paste(row, col, input, args.value(3).toBool()))
                    return false;
                replace(std::move(next), owner->cursor);
            }
            return true;
        }
        case 518:
            if (persistent()) {
                Data result;
                if (!snapshot(result))
                    result = Data();
                owner->locked = true;
                replace(std::move(result), owner->cursor);
            } else {
                sync(false);
                updateTables();
            }
            break;
        case 519:
            sync(true);
            break;
        case 520:
            return setupPage(window(), data.print);
        case 521:
            return data.print;
        case 522: {
            auto next = args.value(0).toList();
            if (!printOptions(next))
                return false;
            if (!number(next, 7))
                next[7] = 1;
            if (!number(next, 18))
                next[18] = 100;
            data.print = next;
            return true;
        }
        case 523:
        case 524: {
            if (!printOptions(data.print))
                return 0;
            auto rect = pageLayout(data.print).paintRect(QPageLayout::Millimeter);
            return qRound((op == 523 ? rect.width() : rect.height()) * 10);
        }
    }
    return {};
}

void paintCell(QPainter &p, const Cell &cell, QRect rect, int zoom, QColor bg, QColor fg, bool outline) {
    if (rect.isEmpty())
        return;
    p.save();
    p.setClipRect(rect, Qt::IntersectClip);
    p.fillRect(rect, bg);
    p.setPen(fg);
    int margin = px(cell.margin, zoom);
    auto inside = rect.adjusted(margin, margin, -margin, -margin);
    if (cell.type == 1 && !inside.isEmpty()) {
        p.setFont(cell.font(zoom));
        p.drawText(inside, int(cell.align()) | Qt::TextWordWrap, cell.visible());
    } else if ((cell.type == 2 || cell.type == 3) && !inside.isEmpty() && !cell.binary.isEmpty()) {
        auto image = office::raster(cell.binary);
        if (!image.isNull()) {
            QRect target(inside.topLeft(), image.size());
            if (cell.alignment == 10)
                target = inside;
            if (cell.alignment == 12 || cell.alignment == 14)
                target.setSize(image.size().scaled(inside.size(), Qt::KeepAspectRatio));
            if (cell.alignment == 11 || cell.alignment == 12)
                target.moveCenter(inside.center());
            if (cell.alignment == 13 || cell.alignment == 14) {
                p.save();
                p.translate(inside.topLeft());
                QBrush brush(image);
                if (cell.alignment == 14)
                    brush.setTransform(QTransform::fromScale(double(target.width()) / image.width(),
                                                             double(target.height()) / image.height()));
                p.fillRect(QRect(QPoint(), inside.size()), brush);
                p.restore();
            } else
                p.drawImage(target, image);
        }
    }
    const auto tl = rect.topLeft(), tr = rect.topRight(), bl = rect.bottomLeft(), br = rect.bottomRight();
    p.setPen(Qt::black);
    if (outline)
        p.drawRect(rect.adjusted(0, 0, -1, -1));
    if (cell.lines & 1)
        p.drawLine(tl, bl);
    if (cell.lines & 2)
        p.drawLine(tl, tr);
    if (cell.lines & 4)
        p.drawLine(tr, br);
    if (cell.lines & 8)
        p.drawLine(bl, br);
    if (cell.lines & (64 | 256))
        p.drawLine(tl, br);
    if (cell.lines & 128) {
        p.drawLine(tl, (tr + br) / 2);
        p.drawLine(tl, (bl + br) / 2);
    }
    if (cell.lines & 256)
        p.drawLine(tr, bl);
    p.restore();
}
class Delegate final : public QStyledItemDelegate {
public:
    int zoom = 100;
    explicit Delegate(QObject *parent) : QStyledItemDelegate(parent) {}
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &item) const override {
        const auto &values = static_cast<const Model *>(item.model())->values;
        if (!values.valid(item.row(), item.column()))
            return;
        auto &cell = values.at(item.row(), item.column());
        const auto &palette = option.palette;
        auto header = item.row() < values.headRows || item.column() < values.headCols;
        bool selected = option.state & QStyle::State_Selected;
        auto bg = selected
                      ? palette.highlight().color()
                      : rgb(cell.background, header ? palette.button().color() : palette.base().color());
        auto fg =
            selected ? palette.highlightedText().color() : rgb(cell.foreground, palette.text().color());
        paintCell(*p, cell, option.rect, zoom, bg, fg, false);
        if (option.state & QStyle::State_HasFocus) {
            p->save();
            p->setPen(QPen(fg, 1, Qt::DotLine));
            p->drawRect(option.rect.adjusted(0, 0, -1, -1));
            p->restore();
        }
    }
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &,
                          const QModelIndex &item) const override {
        auto &cell = static_cast<const Model *>(item.model())->values.at(item.row(), item.column());
        auto *edit = new QLineEdit(parent);
        edit->setFont(cell.font(zoom));
        if (cell.masked)
            edit->setEchoMode(QLineEdit::Password);
        return edit;
    }
};
// Draw on the same physical scale for PDF, printer and preview. Tables are
// paged by height, with fixed rows repeated at the top of every page.
QString printTable(const Data &data, QWidget *parent, bool preview, const QString &title) {
    const auto &options = data.print;
    if (!data.rows() || !data.cols())
        return "没有可打印的数据";
    if (!printOptions(options))
        return "打印设置无效";
    auto layout = pageLayout(options);
    auto paint = [&](QPagedPaintDevice &device) {
        QPainter p(&device);
        if (!p.isActive())
            return false;
        const int scaleMode = number(options, 18);
        const int zoom = scaleMode > 0 ? scaleMode : 100;
        auto width = device.width() * 96. / device.logicalDpiX();
        auto height = device.height() * 96. / device.logicalDpiY();
        auto scale = device.logicalDpiX() / 96.;
        QVector<int> offsets{0};
        for (auto size : data.widths)
            offsets.append(offsets.back() + px(size, zoom));
        if (!offsets.back() || width <= 0 || height <= 0)
            return false;
        QVector<int> mergeIndex(data.cells.size(), -1);
        for (int i = 0; i < data.merges.size(); ++i) {
            const auto &span = data.merges.at(i);
            for (int r = span.top(); r <= span.bottom(); ++r)
                std::fill_n(mergeIndex.begin() + r * data.cols() + span.left(), span.width(), i);
        }
        if (offsets.back() > width || options[11].toBool() || scaleMode == -1) {
            auto ratio = width / offsets.back();
            scale *= ratio;
            height /= ratio;
        }
        int end = 0, page = 0, printed = 0;
        qint64 work = 0;
        const int pageMode = number(options, 13), rangeMode = number(options, 14),
                  pageNo = number(options, 6);
        auto limit = number(options, 17);
        auto first = number(options, 15), last = number(options, 16);
        if (rangeMode == 2)
            end = qBound(0, first - 1, data.rows() - 1);
        int stop = rangeMode == 2 && last > 0 ? qMin(data.rows(), last) : data.rows();
        do {
            if (++page > office::maxPages)
                return false;
            auto top = qMax(end, data.headRows);
            end = top;
            int y = pageNo >= 1 && pageNo <= 3 ? 24 : 0;
            QVector<int> yOffsets{y};
            for (int r = 0; r < data.headRows; ++r) {
                int line = px(data.heights[r], zoom);
                if (line > INT_MAX - y || y + line > height)
                    return false;
                y += line;
                yOffsets << y;
            }
            while (end < stop && (!limit || end - top < limit)) {
                int nextHeight = px(data.heights.at(end), zoom);
                if (nextHeight > INT_MAX - y)
                    return false;
                if (end > top && y + nextHeight > height - (pageNo >= 4 ? 24 : 0))
                    break;
                y += nextHeight;
                yOffsets << y;
                ++end;
            }
            if ((pageMode == 1 && page % 2 == 0) || (pageMode == 2 && page % 2 == 1))
                continue;
            if (rangeMode == 1 && (page < first || (last > 0 && page > last)))
                continue;
            if (printed++ && !device.newPage())
                return false;
            if ((work += qint64(yOffsets.size()) * data.cols()) > 5000000)
                return false;
            p.save();
            p.scale(scale, scale);
            if (pageNo) {
                static const Qt::AlignmentFlag align[] = {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight};
                QFont f("宋体");
                f.setPixelSize(14);
                p.setFont(f);
                p.drawText(QRect(0, pageNo <= 3 ? 0 : int(height) - 24, offsets.back(), 24),
                           align[(pageNo - 1) % 3] | Qt::AlignVCenter,
                           QString::number(qint64(number(options, 8)) + page - 1));
            }
            for (int i = 0; i < yOffsets.size() - 1; ++i) {
                int r = i < data.headRows ? i : top + i - data.headRows;
                for (int c = 0; c < data.cols(); ++c) {
                    auto span = data.merges.value(mergeIndex.at(r * data.cols() + c));
                    if (!span.isEmpty() && (span.top() != r || span.left() != c))
                        continue;
                    int right = span.isEmpty() ? c + 1 : span.right() + 1;
                    int bottom = qMin(yOffsets.size() - 1, i + (span.isEmpty() ? 1 : span.height()));
                    auto &cell = data.at(r, c);
                    paintCell(p, cell,
                              {offsets[c], yOffsets[i], offsets[right] - offsets[c],
                               yOffsets[bottom] - yOffsets[i]},
                              zoom, rgb(cell.background), rgb(cell.foreground, Qt::black),
                              options[12].toBool());
                }
            }
            p.restore();
        } while (end < stop);
        return p.end() && printed;
    };
    if (!preview && options[9].toBool()) {
        auto name = office::path(options, 10);
        if (!localDocumentPath(name) || office::extension(name) != "pdf")
            return "打印到文件需要本地 PDF 路径";
        QSaveFile file(name);
        if (!file.open(QIODevice::WriteOnly))
            return "无法创建本地 PDF";
        {
            QPdfWriter pdf(&file);
            pdf.setPageLayout(layout);
            pdf.setTitle(title);
            if (!paint(pdf))
                return "打印数据失败";
        }
        return file.commit() ? QString() : QString("保存 PDF 失败");
    }
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageLayout(layout);
    printer.setDocName(title);
    printer.setCopyCount(qBound(1, number(options, 7), 99));
    if (preview) {
        QPrintPreviewDialog dialog(&printer, parent);
        QObject::connect(&dialog, &QPrintPreviewDialog::paintRequested, &dialog,
                         [&](QPrinter *p) { paint(*p); });
        dialog.exec();
    } else {
        QPrintDialog dialog(&printer, parent);
        if (dialog.exec() == QDialog::Accepted && !paint(printer))
            return "表格打印失败";
    }
    return {};
}

static const QString cellMime = "application/x-easy-language-tstw";
class View final : public QTableView, public Bindings {
    QPointer<Source> source;
    std::shared_ptr<Model> attached;
    Delegate *delegate;
    bool updating = false;
    int fixedHeight = 0, fixedWidth = 0;
    void resized(bool rows, int index, int size) {
        if (updating || !attached)
            return;
        auto &entries = rows ? attached->values.heights : attached->values.widths;
        if (index < 0 || index >= entries.size())
            return;
        entries[index] = units(size, delegate->zoom);
        if (source)
            source->updateTables();
        fire(rows ? "行高被改变" : "列宽被改变", {index + 1});
    }
    bool locked() const { return !attached || attached->locked || !source || source->boolProp("只读"); }
    void configure() {
        QScopedValueRollback<bool> guard(updating, true);
        delegate->zoom = qBound(5, intProp("缩放比"), 500);
        properties["缩放比"] = delegate->zoom;
        auto p = palette();
        p.setColor(QPalette::Base, rgb(intProp("背景颜色")));
        setPalette(p);
        setStyleSheet("QTableView {gridline-color:" + rgb(intProp("表格线颜色"), Qt::lightGray).name() +
                      ";}");
        setShowGrid(boolProp("显示空表格线"));
        horizontalHeader()->setVisible(boolProp("显示标尺"));
        verticalHeader()->setVisible(boolProp("显示标尺"));
        horizontalHeader()->setSectionResizeMode(boolProp("禁止调整列宽") ? QHeaderView::Fixed
                                                                          : QHeaderView::Interactive);
        verticalHeader()->setSectionResizeMode(boolProp("禁止调整行高") ? QHeaderView::Fixed
                                                                        : QHeaderView::Interactive);
        setSelectionMode(boolProp("允许选择块") ? ContiguousSelection : SingleSelection);
        setEditTriggers(locked() ? NoEditTriggers : DoubleClicked | EditKeyPressed | AnyKeyPressed);
        clearSpans();
        fixedHeight = fixedWidth = 0;
        if (!attached)
            return;
        auto &data = attached->values;
        auto sizes = [&](QHeaderView *header, const QVector<int> &entries, int fixed, int normal) {
            int total = 0;
            header->setDefaultSectionSize(qMax(1, px(normal, delegate->zoom)));
            for (int i = 0; i < entries.size(); ++i) {
                int size = qBound(0, px(entries[i], delegate->zoom), 16384);
                if (header->sectionSize(i) != size)
                    header->resizeSection(i, size);
                if (i < fixed)
                    total += size;
            }
            return total;
        };
        fixedHeight = sizes(verticalHeader(), data.heights, data.headRows, 58);
        fixedWidth = sizes(horizontalHeader(), data.widths, data.headCols, 326);
        for (auto span : data.merges)
            setSpan(span.y(), span.x(), span.height(), span.width());
        viewport()->update();
    }
    QRect selected() const {
        auto selection = selectionModel() ? selectionModel()->selection() : QItemSelection();
        if (!selection.isEmpty()) {
            const auto &first = selection.first();
            return {first.left(), first.top(), first.width(), first.height()};
        }
        return currentIndex().isValid() ? QRect(currentIndex().column(), currentIndex().row(), 1, 1)
                                        : QRect();
    }
    void selectArea(QRect area) {
        if (!attached || area.isEmpty())
            return;
        auto begin = attached->index(area.top(), area.left());
        auto end = attached->index(area.bottom(), area.right());
        selectionModel()->setCurrentIndex(begin, QItemSelectionModel::NoUpdate);
        selectionModel()->select(QItemSelection(begin, end), QItemSelectionModel::ClearAndSelect);
        scrollTo(begin);
    }
    void copyCells(QRect area) {
        if (!attached || area.isEmpty())
            return;
        auto cells = attached->values.region(area);
        QString plain;
        for (int r = 0; r < cells.rows(); ++r) {
            if (r)
                plain += "\r\n";
            for (int c = 0; c < cells.cols(); ++c) {
                if (c)
                    plain += '\t';
                auto &entry = cells.at(r, c);
                if (entry.masked) {
                    entry.text = entry.visible();
                    entry.binary.clear();
                }
                if (plain.size() > maxBytes / 2 - entry.text.size())
                    return;
                plain += entry.text;
            }
        }
        auto *contents = new QMimeData;
        contents->setData(cellMime, cells.encode(false));
        contents->setText(plain);
        QApplication::clipboard()->setMimeData(contents);
    }
    void pasteCells(int row, int col) {
        if (locked() || row < 0 || col < 0)
            return;
        const auto *contents = QApplication::clipboard()->mimeData();
        if (!contents)
            return;
        Data input;
        bool formatted = contents->hasFormat(cellMime);
        if (formatted) {
            if (!input.decodeTable(contents->data(cellMime), false))
                return;
        } else {
            auto value = contents->text();
            if (value.size() > maxBytes / 2 || value.count('\n') >= maxRows ||
                value.count('\t') >= maxCells)
                return;
            auto rows = value.replace("\r\n", "\n").split('\n');
            if (rows.size() > 1 && rows.last().isEmpty())
                rows.removeLast();
            int width = 0;
            for (auto &entry : rows)
                width = qMax(width, entry.count('\t') + 1);
            if (!input.reset(rows.size(), width))
                return;
            for (int r = 0; r < rows.size(); ++r) {
                auto values = rows[r].split('\t');
                for (int c = 0; c < values.size(); ++c)
                    input.at(r, c).text = values[c];
            }
        }
        const auto previous = attached;
        Data next = previous->values;
        if (row < next.headRows || col < next.headCols)
            return;
        for (int i = 0; i < input.rows(); ++i)
            for (int j = 0; j < input.cols(); ++j) {
                if (!next.valid(row + i, col + j))
                    continue;
                Cell target = next.at(row + i, col + j);
                if (target.readOnly)
                    return;
                if (!formatted) {
                    if (!target.edit(input.at(i, j).text))
                        return;
                    input.at(i, j) = target;
                }
            }
        auto larger = row + input.rows() > next.rows() || col + input.cols() > next.cols();
        bool allow = boolProp("允许粘贴扩展") && source->boolProp("允许添加");
        if (!next.paste(row, col, input, allow))
            return;
        auto area = next.rect(row, col, input.rows(), input.cols());
        source->replace(std::move(next), row);
        previous->touch(area);
        selectArea(area);
        if (larger && allow)
            fire("尺寸被扩展");
    }

protected:
    void keyPressEvent(QKeyEvent *e) override {
        if (e->matches(QKeySequence::Copy))
            copyCells(selected());
        else if (e->matches(QKeySequence::Paste))
            pasteCells(currentIndex().row(), currentIndex().column());
        else if (e->key() == Qt::Key_Delete && !locked() && state() != EditingState) {
            auto area = selected();
            auto &data = attached->values;
            for (int r = qMax(data.headRows, area.top()); r <= area.bottom(); ++r)
                for (int c = qMax(data.headCols, area.left()); c <= area.right(); ++c) {
                    auto &cell = data.at(r, c);
                    if (!cell.readOnly) {
                        cell.text.clear();
                        cell.binary.clear();
                    }
                }
            attached->touch(area);
        } else
            QTableView::keyPressEvent(e);
    }
    void scrollContentsBy(int dx, int dy) override {
        QTableView::scrollContentsBy(dx, dy);
        if (fixedWidth || fixedHeight)
            viewport()->update();
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->x() < fixedWidth || event->y() < fixedHeight) {
            event->accept();
            return;
        }
        QTableView::mousePressEvent(event);
    }
    void paintEvent(QPaintEvent *event) override {
        QTableView::paintEvent(event);
        if (!attached || (!fixedWidth && !fixedHeight))
            return;
        QPainter p(viewport());
        const auto &data = attached->values;
        auto pane = [&](bool rows, bool columns) {
            auto region = QRect(columns ? 0 : fixedWidth, rows ? 0 : fixedHeight,
                                columns ? fixedWidth : viewport()->width() - fixedWidth,
                                rows ? fixedHeight : viewport()->height() - fixedHeight);
            region &= event->rect();
            if (region.isEmpty())
                return;
            p.save();
            p.setClipRect(region);
            int r = rows ? 0 : rowAt(region.top()), start = columns ? 0 : columnAt(region.left());
            int y = rows ? 0 : rowViewportPosition(r);
            int left = columns ? 0 : columnViewportPosition(start);
            if (r >= 0 && start >= 0) {
                int first = r;
                for (; r < (rows ? data.headRows : data.rows()) && y <= region.bottom() && r - first < 4096;
                     ++r) {
                    int x = left;
                    for (int c = start; c < (columns ? data.headCols : data.cols()) && x <= region.right();
                         ++c) {
                        if (rowSpan(r, c) > 1 || columnSpan(r, c) > 1) {
                            auto span = data.mergeAt(r, c);
                            if (!span.isEmpty() && span.topLeft() != QPoint(c, r)) {
                                x += columnWidth(c);
                                continue;
                            }
                        }
                        int w = 0, h = 0;
                        for (int i = 0; i < columnSpan(r, c); ++i)
                            w += columnWidth(c + i);
                        for (int i = 0; i < rowSpan(r, c); ++i)
                            h += rowHeight(r + i);
                        const auto &cell = data.at(r, c);
                        paintCell(p, cell, {x, y, w, h}, delegate->zoom,
                                  rgb(cell.background, palette().button().color()),
                                  rgb(cell.foreground, Qt::black), showGrid());
                        x += columnWidth(c);
                    }
                    y += rowHeight(r);
                }
            }
            p.restore();
        };
        if (fixedHeight)
            pane(true, false);
        if (fixedWidth)
            pane(false, true);
        if (fixedHeight && fixedWidth)
            pane(true, true);
    }

public:
    explicit View(const QJsonObject &settings, QWidget *parent)
        : QTableView(parent), Bindings({{"数据源", ""},
                                        {"表格线颜色", 0},
                                        {"背景颜色", 0xffffff},
                                        {"缩放比", 100},
                                        {"允许选择块", true},
                                        {"显示标尺", true},
                                        {"显示空表格线", true},
                                        {"禁止调整行高", false},
                                        {"禁止调整列宽", false},
                                        {"允许粘贴扩展", true}}),
          delegate(new Delegate(this)) {
        for (auto i = settings.begin(); i != settings.end(); ++i)
            assign(i.key(), i.value().toVariant());
        setItemDelegate(delegate);
        setHorizontalScrollMode(ScrollPerPixel);
        setVerticalScrollMode(ScrollPerPixel);
        horizontalHeader()->setMinimumSectionSize(0);
        verticalHeader()->setMinimumSectionSize(0);
        configure();
        connect(horizontalHeader(), &QHeaderView::sectionResized, this,
                [this](int i, int, int n) { resized(false, i, n); });
        connect(verticalHeader(), &QHeaderView::sectionResized, this,
                [this](int i, int, int n) { resized(true, i, n); });
        QTimer::singleShot(0, this, [this] { attach(); });
    }
    ~View() override { setModel(nullptr); }
    void attach() {
        Source *next = nullptr;
        if (!label("数据源").isEmpty())
            for (auto *w : window()->findChildren<QWidget *>(label("数据源"))) {
                auto *p = dynamic_cast<Source *>(w);
                if (p && p->kind == "数据源") {
                    next = p;
                    break;
                }
            }
        source = next;
        if (next)
            next->attach();
        auto model = next ? next->model : nullptr;
        if (model == attached)
            return;
        QScopedValueRollback<bool> guard(updating, true);
        if (attached)
            disconnect(attached.get(), nullptr, this, nullptr);
        auto *previous = selectionModel();
        setModel(model.get());
        if (previous && previous->parent() == this && previous != selectionModel())
            previous->deleteLater();
        attached = model;
        if (attached) {
            connect(attached.get(), &Model::modelReset, this, [this] {
                configure();
                follow();
            });
            connect(attached.get(), &Model::dataChanged, this,
                    [this](const QModelIndex &a, const QModelIndex &b) {
                        if (!updating) {
                            if (source && attached->cursor >= a.row() && attached->cursor <= b.row())
                                source->sync(false);
                            fire("内容被改变", {a.row() + 1, a.column() + 1, b.row() - a.row() + 1,
                                                b.column() - a.column() + 1});
                        }
                    });
            connect(selectionModel(), &QItemSelectionModel::currentChanged, this,
                    [this](const QModelIndex &index) {
                        if (!updating && index.isValid()) {
                            if (source)
                                source->moveTo(index.row());
                            fire("光标位置改变");
                        }
                    });
            connect(selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
                if (!updating)
                    fire("选择行列数改变");
            });
        }
        configure();
        follow();
    }
    void follow() {
        if (!attached || attached->cursor < 0 || currentIndex().row() == attached->cursor)
            return;
        QScopedValueRollback<bool> guard(updating, true);
        int column = qMax(currentIndex().column(), attached->values.headCols);
        if (column < attached->values.cols())
            setCurrentIndex(attached->index(attached->cursor, column));
    }
    void refresh(Source *target, bool structure) {
        if (label("数据源") != target->objectName())
            return;
        attach();
        if (structure)
            configure();
        follow();
    }
    bool write(const QString &key, const QString &value) {
        if (!assign(key, value))
            return false;
        if (key == "数据源")
            attach();
        else
            configure();
        return true;
    }
    QVariant invoke(int op, const QVariantList &args) {
        attach();
        if (!attached)
            return op == 537 ? QVariant("表格未关联数据源") : QVariant();
        auto &data = attached->values;
        switch (op) {
            case 525:
            case 526:
                selectArea(range(data, args));
                break;
            case 527:
                selectArea(data.all());
                break;
            case 528:
                return currentIndex().row() + 1;
            case 529:
                return currentIndex().column() + 1;
            case 530:
                return selected().height();
            case 531:
                return selected().width();
            case 532: {
                int width = 0;
                for (auto size : data.widths)
                    width += px(size);
                if (width > 0) {
                    properties["缩放比"] = int(viewport()->width() * 100. / width);
                    configure();
                }
                break;
            }
            case 533:
                copyCells(data.all());
                break;
            case 534:
                copyCells(range(data, args));
                break;
            case 535:
                pasteCells(currentIndex().row(), currentIndex().column());
                break;
            case 536:
                pasteCells(offset(args, 0), offset(args, 1));
                break;
            case 537:
            case 538: {
                auto snapshot = data;
                return printTable(snapshot, window(), op == 538, args.value(1).toString());
            }
        }
        return {};
    }
};
void Source::updateTables(bool structure) {
    if (objectName().isEmpty())
        return;
    for (auto *widget : window()->findChildren<QWidget *>())
        if (auto *view = dynamic_cast<View *>(widget))
            view->refresh(this, structure);
}
} // namespace
QWidget *makeDataSource(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "表格")
        return new View(settings, parent);
    if (kind == "数据源" || kind == "通用提供者" || kind == "外部数据提供者" || kind == "数据库提供者")
        return new Source(kind, settings, parent);
    return nullptr;
}
bool bindDataSource(QObject *object, const QString &event, EventHandler handler) {
    static const QStringList sourceEvents{"当前记录改变", "添加记录", "删除记录"};
    static const QStringList tableEvents{"光标位置改变", "选择行列数改变", "内容被改变",
                                         "行高被改变",   "列宽被改变",     "尺寸被扩展"};
    auto *bindings = dynamic_cast<Bindings *>(object);
    if (!bindings || !(dynamic_cast<View *>(object) ? tableEvents : sourceEvents).contains(event))
        return false;
    bindings->handlers[event] = std::move(handler);
    return true;
}
std::optional<QString> readDataSource(QObject *object, const QString &key) {
    auto *bindings = dynamic_cast<Bindings *>(object);
    if (!bindings || !bindings->properties.contains(key))
        return std::nullopt;
    auto value = bindings->properties.value(key);
    if (value.type() == QVariant::Bool)
        return value.toBool() ? QString("真") : QString("假");
    return value.toString();
}
bool writeDataSource(QObject *object, const QString &key, const QString &value) {
    if (auto *source = dynamic_cast<Source *>(object))
        return source->write(key, value);
    if (auto *view = dynamic_cast<View *>(object))
        return view->write(key, value);
    return false;
}
std::optional<QVariant> dataSourceCommand(QObject *object, int op, const QVariantList &args) {
    if (auto *source = dynamic_cast<Source *>(object))
        return source->invoke(op, args);
    if (auto *view = dynamic_cast<View *>(object))
        return view->invoke(op, args);
    return std::nullopt;
}
} // namespace e::rt
