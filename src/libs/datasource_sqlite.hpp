#pragma once
#include "dates.hpp"
#include "sqlite_values.hpp"
#include "zip.hpp"
#ifdef Q_OS_WIN
#include <QtCore/qt_windows.h>
#endif

namespace e::rt::local_sql {
// Match the SDK's SQL types even when SQLite's per-cell storage class is
// different, for example a BIGINT stored as a signed 64-bit integer.
enum class Field { Auto, Bit, Byte, Short, Integer, Real, Double, Date, Time, Timestamp, Text, Binary };
inline Field fieldType(const char *type) {
    if (!type)
        return Field::Auto;
    static const QHash<QByteArray, Field> names = {{"BIT", Field::Bit},
                                                   {"BOOL", Field::Bit},
                                                   {"BOOLEAN", Field::Bit},
                                                   {"TINYINT", Field::Byte},
                                                   {"SMALLINT", Field::Short},
                                                   {"INTEGER", Field::Integer},
                                                   {"INT", Field::Integer},
                                                   {"REAL", Field::Real},
                                                   {"FLOAT", Field::Double},
                                                   {"DOUBLE", Field::Double},
                                                   {"DATE", Field::Date},
                                                   {"TIME", Field::Time},
                                                   {"TIMESTAMP", Field::Timestamp},
                                                   {"DATETIME", Field::Timestamp},
                                                   {"NUMERIC", Field::Text},
                                                   {"DECIMAL", Field::Text},
                                                   {"BIGINT", Field::Text},
                                                   {"CHAR", Field::Text},
                                                   {"VARCHAR", Field::Text},
                                                   {"LONGVARCHAR", Field::Text},
                                                   {"TEXT", Field::Text},
                                                   {"BINARY", Field::Binary},
                                                   {"VARBINARY", Field::Binary},
                                                   {"LONGVARBINARY", Field::Binary},
                                                   {"BLOB", Field::Binary}};
    auto name = QByteArray(type).simplified().toUpper();
    const int paren = name.indexOf('(');
    if (paren >= 0)
        name.truncate(paren);
    return names.value(name.trimmed().split(' ').first(), Field::Auto);
}
inline QVariant empty(Field type) {
    switch (type) {
        case Field::Bit:
            return false;
        case Field::Byte:
            return QVariant::fromValue(quint8(0));
        case Field::Short:
            return QVariant::fromValue(qint16(0));
        case Field::Integer:
            return 0;
        case Field::Real:
            return QVariant::fromValue(0.f);
        case Field::Double:
            return 0.;
        case Field::Date:
        case Field::Time:
        case Field::Timestamp:
            return civil(QDate(100, 1, 1));
        case Field::Binary:
            return QByteArray("");
        default:
            return QString("");
    }
}
inline QVariant read(sqlite3_stmt *stmt, int index, Field type) {
    if (sqlite3_column_type(stmt, index) == SQLITE_NULL)
        return empty(type);
    auto asText = [&] {
        const auto *data = reinterpret_cast<const char *>(sqlite3_column_text(stmt, index));
        return QString::fromUtf8(data, sqlite3_column_bytes(stmt, index));
    };
    switch (type) {
        case Field::Bit: {
            if (sqlite3_column_type(stmt, index) == SQLITE_TEXT) {
                const auto text = asText().trimmed();
                return text == "真" || !text.compare("true", Qt::CaseInsensitive) || text.toDouble() != 0;
            }
            return sqlite3_column_double(stmt, index) != 0;
        }
        case Field::Byte:
            return QVariant::fromValue(quint8(sqlite3_column_int(stmt, index)));
        case Field::Short:
            return QVariant::fromValue(qint16(sqlite3_column_int(stmt, index)));
        case Field::Integer: {
            const auto n = sqlite3_column_int64(stmt, index);
            return n < INT_MIN || n > INT_MAX ? QVariant(asText()) : QVariant(int(n));
        }
        case Field::Real:
            return QVariant::fromValue(float(sqlite3_column_double(stmt, index)));
        case Field::Double:
            return sqlite3_column_double(stmt, index);
        case Field::Text:
            return asText();
        case Field::Date:
        case Field::Time:
        case Field::Timestamp: {
            const auto text = asText();
            if (type == Field::Time) {
                auto time = QTime::fromString(text, Qt::ISODateWithMs);
                if (!time.isValid())
                    time = QTime::fromString(text, "H:m:s");
                if (time.isValid())
                    return civil(QDate(1899, 12, 30), time);
            }
            auto date = parseDate(text);
            if (!date.isValid())
                date = QDateTime::fromString(text, Qt::ISODateWithMs);
            if (!date.isValid())
                return empty(type);
            return civil(type == Field::Time ? QDate(1899, 12, 30) : date.date(),
                         type == Field::Date ? QTime(0, 0) : date.time());
        }
        case Field::Binary: {
            auto *data = static_cast<const char *>(sqlite3_column_blob(stmt, index));
            return QByteArray(data ? data : "", sqlite3_column_bytes(stmt, index));
        }
        default:
            return sqlite_value::column(stmt, index);
    }
}

// A semicolon within an ODBC-braced or quoted value is part of the value.
// Parse once so the provider is always selected from an explicit key.
inline bool parseOptions(const QString &source, QMap<QString, QString> &options) {
    int i = 0;
    while (i < source.size()) {
        if (source[i] == ';' || source[i].isSpace()) {
            ++i;
            continue;
        }
        int begin = i;
        while (i < source.size() && source[i] != ';' && source[i] != '=')
            ++i;
        if (i == source.size() || source[i] != '=')
            return false;
        auto key = source.mid(begin, i - begin).trimmed().toLower();
        if (key.isEmpty() || options.contains(key))
            return false;
        ++i;
        while (i < source.size() && source[i].isSpace())
            ++i;
        QString value;
        if (i < source.size() && (source[i] == '{' || source[i] == '\'' || source[i] == '"')) {
            auto close = source[i] == '{' ? QChar('}') : source[i];
            ++i;
            for (;;) {
                if (i >= source.size())
                    return false;
                auto c = source[i++];
                if (c == close) {
                    if (i == source.size() || source[i] != close)
                        break;
                    ++i;
                }
                value += c;
            }
            while (i < source.size() && source[i].isSpace())
                ++i;
            if (i < source.size() && source[i] != ';')
                return false;
        } else {
            begin = i;
            while (i < source.size() && source[i] != ';')
                ++i;
            value = source.mid(begin, i - begin).trimmed();
        }
        options.insert(key, value);
    }
    return !options.isEmpty();
}
inline bool filePath(const QString &path) {
    if (path.isEmpty() || path.size() > 4096 || path.contains(QChar::Null) || path.startsWith("//") ||
        path.startsWith(':') || path.contains("://") || path.endsWith(".lnk", Qt::CaseInsensitive))
        return false;
#ifdef Q_OS_WIN
    const auto full = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (full.size() < 4 || full[1] != ':' || full[2] != '/' || full.mid(2).contains(':'))
        return false;
    const auto win = QDir::toNativeSeparators(full);
    auto root = win.left(3).toStdWString();
    auto drive = GetDriveTypeW(root.c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK)
        return false;
    for (int p = win.indexOf('\\', 3); p > 0; p = win.indexOf('\\', p + 1)) {
        auto attributes = GetFileAttributesW(win.left(p).toStdWString().c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            return false;
    }
#endif
    return localDocumentPath(path);
}

inline bool sqliteDriver(const QString &name) {
    return name == "sqlite3 odbc driver" || name == "sqlite odbc driver" || name == "sqlite" ||
           name == "sqlite3" || name == "qsqlite";
}
struct Target {
    QString name;
    bool readOnly = false, create = true;

    bool sqlite(QString path, bool explicitDriver) {
        path.replace('\\', '/');
        if (path == ":memory:") {
            name = path;
            return true;
        }
        if (!filePath(path))
            return false;
        if (!explicitDriver && !path.contains('/')) {
            static const QStringList suffixes = {"db", "db3", "sqlite", "sqlite3", "s3db"};
            QFileInfo file(path);
            if (!suffixes.contains(file.suffix().toLower()) && !file.isFile())
                return false;
        }
        name = path;
        return true;
    }
    bool configure(QMap<QString, QString> options) {
        const auto provider = options.take("provider").toLower();
        const auto driver = options.take("driver").toLower();
        const bool explicitDriver = !provider.isEmpty() || !driver.isEmpty();
        if (!provider.isEmpty() && provider != "sqlite" && provider != "qsqlite")
            return false;
        if (!driver.isEmpty() && !sqliteDriver(driver))
            return false;
        const auto path = options.take(options.contains("data source") ? "data source" : "database");
        if (options.contains("version") && options.take("version") != "3")
            return false;
        if (options.contains("mode")) {
            auto mode = options.take("mode").toLower();
            if (mode == "readonly")
                readOnly = true;
            else if (mode == "readwrite")
                create = false;
            else if (mode != "readwritecreate")
                return false;
        }
        for (auto key : {"read only", "readonly", "failifmissing"}) {
            if (!options.contains(key))
                continue;
            auto v = options.take(key).toLower();
            if (v == "false" || v == "0" || v == "no")
                continue;
            if (v != "true" && v != "1" && v != "yes")
                return false;
            if (qstrcmp(key, "failifmissing") == 0)
                create = false;
            else
                readOnly = true;
        }
        return options.isEmpty() && sqlite(path, explicitDriver);
    }
};

class Database {
    sqlite3 *db = nullptr;
    int depth = 0;
    bool readOnly = false;
    // Keep the connection on its chosen database. Deny operations that
    // could add a separate file or change the read-only mode during prepare.
    static int SQLITE_CALLBACK authorize(void *, int action, const char *first, const char *second,
                                         const char *, const char *) {
        switch (action) {
            case SQLITE_ATTACH:
            case SQLITE_DETACH:
            case SQLITE_CREATE_VTABLE:
            case SQLITE_DROP_VTABLE:
                return SQLITE_DENY;
            case SQLITE_FUNCTION:
                if (second && (!qstricmp(second, "load_extension") || !qstricmp(second, "readfile") ||
                               !qstricmp(second, "writefile")))
                    return SQLITE_DENY;
                break;
            case SQLITE_PRAGMA: {
                const auto name = QByteArray(first).toLower();
                if (name == "table_info" || name == "table_xinfo" || name == "index_info" ||
                    name == "index_list" || name == "foreign_key_list" ||
                    (!second && (name == "user_version" || name == "query_only")))
                    break;
                return SQLITE_DENY;
            }
        }
        return SQLITE_OK;
    }
    bool control(const QByteArray &sql) {
        return db && sqlite3_exec(db, sql.constData(), nullptr, nullptr, nullptr) == SQLITE_OK;
    }

public:
    Database() = default;
    Database(const Database &) = delete;
    Database &operator=(const Database &) = delete;
    ~Database() { close(); }
    bool connected() const { return db != nullptr; }
    void close() {
        if (db)
            sqlite3_close_v2(db);
        db = nullptr;
        depth = 0;
        readOnly = false;
    }
    bool open(const Target &target) {
        close();
        if (target.name.isEmpty())
            return false;
        const bool memory = target.name == ":memory:";
        readOnly = target.readOnly;
        int flags = SQLITE_OPEN_READWRITE;
        if (memory || target.create)
            flags |= SQLITE_OPEN_CREATE;
        if (readOnly && !memory)
            flags = SQLITE_OPEN_READONLY;
        if (sqlite3_open_v2(target.name.toUtf8().constData(), &db, flags, nullptr) != SQLITE_OK) {
            close();
            return false;
        }
        sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 64 * 1024 * 1024);
        sqlite3_limit(db, SQLITE_LIMIT_COLUMN, 256);
        sqlite3_limit(db, SQLITE_LIMIT_VARIABLE_NUMBER, 512);
        sqlite3_limit(db, SQLITE_LIMIT_ATTACHED, 0);
        if (sqlite3_busy_timeout(db, 30000) != SQLITE_OK || !control("PRAGMA trusted_schema=OFF") ||
            (readOnly && !control("PRAGMA query_only=ON")) ||
            sqlite3_set_authorizer(db, authorize, nullptr) != SQLITE_OK ||
            !control("SELECT name FROM sqlite_master LIMIT 0")) {
            close();
            return false;
        }
        return true;
    }
    // Never step a statement until its shape, statement count and all
    // parameters have been checked. WITH can introduce writable statements.
    sqlite_value::Statement prepare(const QString &sql, bool query, int count = 0) const {
        sqlite_value::Statement statement(nullptr, sqlite3_finalize);
        if (!db || sql.contains(QChar::Null) || (!query && readOnly))
            return statement;
        const auto utf8 = sql.toUtf8();
        auto *next = utf8.constData();
        while (*next) {
            sqlite3_stmt *raw = nullptr;
            const char *tail = nullptr;
            auto rc = sqlite3_prepare_v2(db, next, -1, &raw, &tail);
            sqlite_value::Statement part(raw, sqlite3_finalize);
            if (rc != SQLITE_OK || tail <= next || (part && statement)) {
                statement.reset();
                break;
            }
            if (part)
                statement = std::move(part);
            next = tail;
        }
        auto *stmt = statement.get();
        if (stmt && (sqlite3_bind_parameter_count(stmt) != count ||
                     query != (sqlite3_column_count(stmt) > 0) || (query && !sqlite3_stmt_readonly(stmt))))
            statement.reset();
        return statement;
    }
    bool execute(const QString &sql, const QVariantList &values) {
        auto stmt = prepare(sql, false, values.size());
        if (!stmt)
            return false;
        for (int i = 0; i < values.size(); ++i) {
            if (sqlite_value::bind(stmt.get(), i + 1, values.at(i)) != SQLITE_OK)
                return false;
        }
        bool ok = sqlite3_step(stmt.get()) == SQLITE_DONE;
        if (sqlite3_get_autocommit(db))
            depth = 0;
        return ok;
    }
    bool begin() {
        if (!db || depth >= 256)
            return false;
        if (!control(depth ? QByteArray("SAVEPOINT ecc_") + QByteArray::number(depth)
                           : QByteArray("BEGIN")))
            return false;
        ++depth;
        return true;
    }
    void finish(bool commit) {
        if (!depth)
            return;
        if (depth == 1) {
            if (!control(commit ? "COMMIT" : "ROLLBACK"))
                return;
        } else {
            auto name = QByteArray("ecc_") + QByteArray::number(depth - 1);
            if (!commit && !control("ROLLBACK TO SAVEPOINT " + name))
                return;
            if (!control("RELEASE SAVEPOINT " + name))
                return;
        }
        --depth;
    }
};
} // namespace e::rt::local_sql
