#pragma once
#include <QtSql>

namespace e::rt::sql {
inline QString path(QString name) {
    return name.replace('\\', '/');
}
inline QString quoted(QString name) {
    return '"' + name.replace("\"", "\"\"") + '"';
}
inline QString odbcValue(QString value) {
    return '{' + value.replace("}", "}}") + '}';
}
inline QString dbName() {
    return "ecc-edb-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// All connection copies and attached recordsets share the SQL connection.
// Queries are scoped to a single operation, so the final owner can safely
// remove its named Qt connection without invalidating a live query.
struct Session {
    QSqlDatabase db;
    QString error, provider, version;
    int mode = 0, loginTimeout = 15, timeout = 30, depth = 0;
    int generation = 0;
    bool persistent = false;

    ~Session() { close(); }
    bool fail(const QString &reason) {
        error = reason;
        return false;
    }
    bool ok() {
        error.clear();
        return true;
    }
    bool connected() const { return persistent || db.isOpen(); }
    bool sqlite() const { return db.driverName() == "QSQLITE"; }
    bool readOnly() const { return (mode & 3) == 1; }
    bool close() {
        ++generation;
        if (db.isValid()) {
            auto name = db.connectionName();
            if (depth)
                db.rollback();
            db.close();
            db = QSqlDatabase{};
            QSqlDatabase::removeDatabase(name);
        }
        provider.clear();
        version.clear();
        persistent = false;
        depth = 0;
        return ok();
    }
    QString identifier(const QString &name, bool table = false) const {
        if (sqlite())
            return quoted(name);
        return db.driver()->escapeIdentifier(name, table ? QSqlDriver::TableName : QSqlDriver::FieldName);
    }
    bool busyTimeout(int seconds) {
        if (!sqlite())
            return true;
        auto ms = seconds ? qMin<qint64>(qint64(seconds) * 1000, INT_MAX) : INT_MAX;
        QSqlQuery q(db);
        return q.exec("PRAGMA busy_timeout=" + QString::number(ms)) || fail(q.lastError().text());
    }
    bool open(const QString &driver, const QString &database) {
        close();
        if (database.isEmpty() || database.contains(QChar::Null))
            return fail("数据库连接文本无效");
        if (!QSqlDatabase::isDriverAvailable(driver))
            return fail("未安装 Qt SQL 驱动 " + driver);
        db = QSqlDatabase::addDatabase(driver, dbName());
        db.setDatabaseName(database);
        if (sqlite()) {
            if (readOnly() && database != ":memory:")
                db.setConnectOptions("QSQLITE_OPEN_READONLY");
        } else {
            auto options = "SQL_ATTR_LOGIN_TIMEOUT=" + QString::number(loginTimeout);
            if (readOnly())
                options += ";SQL_ATTR_ACCESS_MODE=SQL_MODE_READ_ONLY";
            db.setConnectOptions(options);
        }
        if (!db.open()) {
            // A driver's diagnostic may contain credentials from its input.
            auto reason = sqlite() ? db.lastError().text() : "ODBC 连接失败，请检查驱动、数据源和连接参数";
            close();
            return fail(reason);
        }
        provider = driver;
        if (sqlite()) {
            if (!busyTimeout(timeout))
                return false;
            QSqlQuery query(db);
            if (readOnly() && !query.exec("PRAGMA query_only=ON"))
                return fail(query.lastError().text());
            if ((mode & 12) == 12 && !query.exec("PRAGMA locking_mode=EXCLUSIVE"))
                return fail(query.lastError().text());
            if (query.exec("SELECT sqlite_version()") && query.next())
                version = query.value(0).toString();
        }
        return ok();
    }
    bool access(const QString &name, const QString &password) {
        QFileInfo info(path(name));
        if (!info.isFile())
            return fail("Access 数据库文件不存在");
        auto spec = "DRIVER={Microsoft Access Driver (*.mdb, *.accdb)};DBQ=" +
                    odbcValue(QDir::toNativeSeparators(info.absoluteFilePath()));
        if (!password.isEmpty())
            spec += ";PWD=" + odbcValue(password);
        return open("QODBC", spec);
    }
    bool sqlServer(const QString &server, const QString &database, const QString &user,
                   const QString &password) {
        if (server.isEmpty() || database.isEmpty())
            return fail("服务器名和数据库名不能为空");
        auto spec = "DRIVER={ODBC Driver 18 for SQL Server};SERVER=" + odbcValue(server) +
                    ";DATABASE=" + odbcValue(database);
        if (user.isEmpty())
            spec += ";Trusted_Connection=Yes";
        else
            spec += ";UID=" + odbcValue(user) + ";PWD=" + odbcValue(password);
        return open("QODBC", spec);
    }
    bool connect(QString spec) {
        spec = spec.trimmed();
        if (spec.isEmpty())
            return fail("连接文本为空");
        if (spec.startsWith("QODBC:", Qt::CaseInsensitive) ||
            spec.startsWith("QODBC;", Qt::CaseInsensitive))
            return open("QODBC", spec.mid(6));
        if (spec.startsWith("ODBC:", Qt::CaseInsensitive))
            return open("QODBC", spec.mid(5));
        if (spec.startsWith("QSQLITE:", Qt::CaseInsensitive) ||
            spec.startsWith("SQLITE:", Qt::CaseInsensitive)) {
            auto name = spec.mid(spec.indexOf(':') + 1);
            if (name == "memory:")
                name = ":memory:";
            return open("QSQLITE", path(name));
        }
        if (!spec.contains('='))
            return open("QSQLITE", path(spec));
        QMap<QString, QString> options;
        for (auto item : spec.split(';', Qt::SkipEmptyParts)) {
            int p = item.indexOf('=');
            if (p > 0)
                options[item.left(p).trimmed().toLower()] = item.mid(p + 1).trimmed();
        }
        auto provider = options.value("provider").toLower();
        auto source = options.value("data source", options.value("database"));
        if (options.contains("driver") || options.contains("dsn"))
            return open("QODBC", spec);
        if (provider.contains("jet.oledb") || provider.contains("ace.oledb"))
            return access(source, options.value("jet oledb:database password", options.value("password")));
        if (provider.startsWith("sqloledb") || provider.startsWith("msoledbsql"))
            return sqlServer(source, options.value("initial catalog"), options.value("user id"),
                             options.value("password"));
        if (provider.isEmpty() || provider == "sqlite" || provider == "qsqlite")
            return open("QSQLITE", path(source));
        return fail("本机不支持指定的数据库提供程序");
    }
    bool execute(const QString &sql, int seconds = -1) {
        if (!db.isOpen())
            return fail("尚未连接数据库");
        if (seconds < -1)
            return fail("命令超时不能小于 -1");
        if (seconds >= 0 && !busyTimeout(seconds))
            return false;
        QSqlQuery query(db);
        auto success = query.exec(sql);
        auto reason = query.lastError().text();
        query.finish();
        if (seconds >= 0 && !busyTimeout(timeout))
            return false;
        return success ? ok() : fail(reason);
    }
    int begin() {
        if (!db.isOpen()) {
            fail("尚未连接数据库");
            return 0;
        }
        if (depth) {
            if (!execute("SAVEPOINT ecc_edb_" + QString::number(depth)))
                return 0;
        } else if (!db.transaction()) {
            fail(db.lastError().text());
            return 0;
        }
        ok();
        return ++depth;
    }
    bool finish(bool commit) {
        if (!depth || !db.isOpen())
            return fail("没有可结束的事务");
        if (depth > 1) {
            auto name = "ecc_edb_" + QString::number(depth - 1);
            if (!commit && !execute("ROLLBACK TO SAVEPOINT " + name))
                return false;
            if (!execute("RELEASE SAVEPOINT " + name))
                return false;
        } else if (!(commit ? db.commit() : db.rollback()))
            return fail(db.lastError().text());
        --depth;
        return ok();
    }
};
} // namespace e::rt::sql
