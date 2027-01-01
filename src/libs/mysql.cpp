#include "../rt_record.hpp"
#include "variant.hpp"
#include <QtSql>
#include <algorithm>
#include <atomic>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace e::rt;
namespace ir = e::ir;
namespace {

QString mysqlDriver() {
    for (auto name : {"QMYSQL", "QMARIADB", "QMYSQL3"})
        if (QSqlDatabase::isDriverAvailable(name))
            return name;
    return {};
}

QString clientVersion() {
    // Qt exposes the server version through a query but does not have a
    // client-version property. Ask the client used by the Qt driver itself.
    auto driver = mysqlDriver();
    if (driver.isEmpty())
        return {};
#ifdef Q_OS_WIN
    using GetVersion = const char *(__stdcall *)();
    auto probe = "ecc-mysql-version-" + QUuid::createUuid().toString();
    QSqlDatabase::addDatabase(driver, probe);
    QSqlDatabase::removeDatabase(probe);
    for (auto module : {L"libmysql.dll", L"libmariadb.dll", L"mysqlclient.dll"}) {
        auto dll = GetModuleHandleW(module);
        if (!dll)
            continue;
        auto version = reinterpret_cast<GetVersion>(GetProcAddress(dll, "mysql_get_client_info"));
        if (version)
            return QString::fromLatin1(version());
    }
#else
    using GetVersion = const char *(*)();
    for (const auto &dir : QCoreApplication::libraryPaths()) {
        auto plugins = QDir(dir + "/sqldrivers").entryInfoList({"*mysql*", "*mariadb*"}, QDir::Files);
        for (const auto &file : plugins) {
            auto path = file.absoluteFilePath();
            auto meta = QPluginLoader(path).metaData().value("MetaData").toObject();
            if (!meta.value("Keys").toArray().contains(driver))
                continue;
            QLibrary plugin(path);
            auto version = reinterpret_cast<GetVersion>(plugin.resolve("mysql_get_client_info"));
            if (version)
                return QString::fromLatin1(version());
        }
    }
#endif
    return {};
}

QString dateString(const QDateTime &dt, int type) {
    if (!dt.isValid())
        return {};
    switch (type) {
        case 7:
        case 12:
            return dt.toString("yyyy-MM-dd HH:mm:ss");
        case 10:
            return dt.toString("yyyy-MM-dd");
        case 11:
            return dt.toString("HH:mm:ss");
        case 13:
            return dt.toString("yyyy");
        default:
            return {};
    }
}

int fieldType(const QSqlField &field) {
    // Use the server type code when exposed by QMYSQL. Old mysql.fne
    // combines the four blob/text ranges and the enum/set/char family.
    int type = field.typeID();
    if (type >= 249 && type <= 252)
        return 252;
    if (type == 247 || type == 248)
        return 254;
    if (type == 246)
        return 0;
    if (type == 15)
        return 253;
    if (type >= 0)
        return type;
    switch (field.type()) {
        case QVariant::Int:
        case QVariant::UInt:
            return 3;
        case QVariant::LongLong:
        case QVariant::ULongLong:
            return 8;
        case QVariant::Bool:
            return 1;
        case QVariant::Date:
            return 10;
        case QVariant::Time:
            return 11;
        case QVariant::DateTime:
            return 12;
        case QVariant::Double:
            return 5;
        case QVariant::ByteArray:
            return 252;
        case QVariant::String:
            return 253;
        default:
            return -1;
    }
}

struct Field {
    QString name;
    int width, type;
};
struct Result {
    QVector<Field> fields;
    QVector<QVector<QVariant>> rows;
    int pos = 0;

    int index(const QString &name) const {
        for (int i = 0; i < fields.size(); ++i)
            if (fields.at(i).name.compare(name, Qt::CaseInsensitive) == 0)
                return i;
        return -1;
    }
    int index(const ComponentValue *selector) const {
        if (!selector)
            return -1;
        auto kind = selector->kind();
        if (kind == ir::Text)
            return index(selector->value.toString());
        if (!ir::numeric(kind))
            return -1;
        auto i = selector->value.toDouble();
        return i >= 0 && i < fields.size() && int(i) == i ? int(i) : -1;
    }
    bool current(int col) const { return col >= 0 && col < fields.size() && pos >= 0 && pos < rows.size(); }
    bool seek(i64 row) {
        if (row < 0 || row >= rows.size())
            return false;
        pos = int(row);
        return true;
    }
    bool read(int column, ComponentValue **target) const {
        if (!current(column))
            return false;
        auto v = rows.at(pos).at(column);
        if (!v.isValid())
            return writeBoxedValue(target, {});
        const auto kind = target && *target ? (*target)->kind() : ir::Void;
        auto type = fields.at(column).type;
        if (kind == ir::Date) {
            if (type == 11)
                v = civil(QDate(2000, 1, 1), v.toTime());
            else if (type == 13)
                v = civil(QDate(v.toInt(), 1, 1));
            else if (type == 10)
                v = civil(v.toDate());
            else if (type == 7 || type == 12)
                v = v.toDateTime();
        } else if (kind == ir::Text || kind == ir::Binary) {
            if (v.type() == QVariant::Date)
                v = v.toDate().toString("yyyy-MM-dd");
            else if (v.type() == QVariant::Time)
                v = v.toTime().toString("HH:mm:ss");
            else if (v.type() == QVariant::DateTime)
                v = dateString(v.toDateTime(), 12);
            else if (v.type() == QVariant::Bool)
                v = v.toBool() ? "1" : "0";
        }
        return writeBoxedValue(target, v);
    }
};

struct Connection {
    QSqlDatabase db;
    QString error;
    std::shared_ptr<Result> pending;
    i64 affected = 0;

    ~Connection() {
        auto name = db.connectionName();
        db.close();
        db = QSqlDatabase{};
        if (!name.isEmpty())
            QSqlDatabase::removeDatabase(name);
    }
    bool fail(const QString &reason) {
        error = reason;
        return false;
    }
    bool ok() {
        error.clear();
        return true;
    }
    bool execute(const QString &sql, const QVariantList &parameters = {}) {
        pending.reset();
        affected = -1;
        QSqlQuery query(db);
        query.setForwardOnly(true);
        query.setNumericalPrecisionPolicy(QSql::HighPrecision);
        if (parameters.isEmpty()) {
            if (!query.exec(sql))
                return fail(query.lastError().text());
        } else {
            if (!query.prepare(sql))
                return fail(query.lastError().text());
            for (const auto &arg : parameters)
                query.addBindValue(arg);
            if (!query.exec())
                return fail(query.lastError().text());
        }
        if (!query.isSelect()) {
            affected = query.numRowsAffected();
            return ok();
        }
        auto result = std::make_shared<Result>();
        auto record = query.record();
        for (int i = 0; i < record.count(); ++i) {
            auto field = record.field(i);
            result->fields.append({field.name(), field.length(), fieldType(field)});
        }
        while (query.next()) {
            QVector<QVariant> row;
            row.reserve(record.count());
            for (int i = 0; i < record.count(); ++i)
                row.append(query.isNull(i) ? QVariant{} : query.value(i));
            result->rows.append(std::move(row));
        }
        if (query.lastError().isValid())
            return fail(query.lastError().text());
        affected = result->rows.size();
        pending = std::move(result);
        return ok();
    }
    bool exists(const QString &sql, const QString &name) {
        QSqlQuery query(db);
        if (!query.prepare(sql))
            return fail(query.lastError().text());
        query.addBindValue(name);
        if (!query.exec())
            return fail(query.lastError().text());
        ok();
        return query.next();
    }
};

// Keep Qt connections confined to their owning thread. A shared counter
// avoids ambiguous connection/result IDs and never casts pointers to i32.
thread_local QHash<i32, std::shared_ptr<Connection>> connections;
thread_local QHash<i32, std::shared_ptr<Result>> results;
thread_local QString lastError;
i32 nextId() {
    static std::atomic<quint32> sequence{1};
    for (;;) {
        auto id = i32(sequence.fetch_add(1, std::memory_order_relaxed) & 0x7fffffff);
        if (id && !connections.contains(id) && !results.contains(id))
            return id;
    }
}
Connection *connection(i32 id) {
    return connections.value(id).get();
}
Result *result(i32 id) {
    return results.value(id).get();
}

QString unquote(QString name) {
    const QChar tick(0x60);
    name = name.trimmed();
    if (name.size() >= 2 && name.startsWith(tick) && name.endsWith(tick))
        name = name.mid(1, name.size() - 2).replace(QString(2, tick), QString(tick));
    return name;
}
QString identifier(QString name) {
    const QChar tick(0x60);
    name = unquote(name);
    if (name.isEmpty() || name.contains(QChar::Null))
        return {};
    return tick + name.replace(QString(tick), QString(2, tick)) + tick;
}
QString columns(const QString &names) {
    QStringList list;
    for (const auto &name : names.split(',')) {
        auto id = identifier(name);
        if (id.isEmpty())
            return {};
        list << id;
    }
    return list.join(',');
}
QString tableName(Object *name) {
    auto parts = str(name).split('.');
    if (parts.size() > 2)
        return {};
    for (auto &part : parts) {
        part = identifier(part);
        if (part.isEmpty())
            return {};
    }
    return parts.join('.');
}
QString clause(const char *prefix, Object *expression) {
    auto value = str(expression).trimmed();
    return value.isEmpty() ? QString{} : prefix + value;
}

QString literal(QString value) {
    return '\'' + value.replace("\\", "\\\\").replace("'", "''") + '\'';
}

QString enumValues(QString text) {
    text = text.trimmed();
    if (text.startsWith('(') && text.endsWith(')'))
        text = text.mid(1, text.size() - 2);
    QStringList values;
    for (auto item : text.split(',')) {
        item = item.trimmed();
        if (item.size() >= 2 && item.startsWith('\'') && item.endsWith('\''))
            item = item.mid(1, item.size() - 2).replace("''", "'");
        values << literal(item);
    }
    return values.join(',');
}

// The platform command accepts a record from an .ecc implementation.
// Check managed slots before reading them as text, even for a custom library.
bool matchesRecord(const Record *record, size_t count, std::initializer_list<size_t> strings) {
    if (!record || record->fields.size() != count)
        return false;
    for (size_t i = 0; i < count; ++i) {
        const bool string = std::find(strings.begin(), strings.end(), i) != strings.end();
        if (string != bool(record->kinds[i]))
            return false;
        if (string && record->fields[i].object && !dynamic_cast<Text *>(record->fields[i].object))
            return false;
    }
    return true;
}
bool fieldRecord(const Record *record) {
    return matchesRecord(record, 10, {1, 4, 7, 8, 9});
}

QString definition(const Record *record) {
    static const QHash<int, QString> types{
        {0, "DECIMAL"},      {101, "TINYINT"},    {102, "BOOLEAN"},      {2, "SMALLINT"},
        {3, "INT"},          {4, "FLOAT"},        {5, "DOUBLE"},         {7, "TIMESTAMP"},
        {8, "BIGINT"},       {9, "MEDIUMINT"},    {10, "DATE"},          {11, "TIME"},
        {12, "DATETIME"},    {13, "YEAR"},        {25201, "TINYBLOB"},   {25202, "TINYTEXT"},
        {25203, "TEXT"},     {25204, "BLOB"},     {25205, "MEDIUMBLOB"}, {25206, "MEDIUMTEXT"},
        {25207, "LONGBLOB"}, {25208, "LONGTEXT"}, {253, "VARCHAR"},      {25401, "ENUM"},
        {25402, "SET"},      {25403, "CHAR"}};
    if (!fieldRecord(record))
        return {};
    auto &f = record->fields;
    int type = i32(f[2].value), flags = i32(f[6].value);
    auto name = identifier(str(f[1].object)), extra = str(f[7].object).trimmed();
    if (name.isEmpty() || !types.contains(type) || (flags & ~15))
        return {};
    auto sql = name + ' ' + types.value(type);
    if (type == 25401 || type == 25402) {
        if (extra.isEmpty())
            return {};
        sql += '(' + enumValues(extra) + ')';
    } else if ((flags & 1) || type == 253) {
        static const QRegularExpression size(R"(^[0-9]+(?:\s*,\s*[0-9]+)?$)");
        if (!size.match(extra).hasMatch())
            return {};
        sql += '(' + extra + ')';
    }
    if (flags & 2)
        sql += " UNSIGNED";
    if (flags & 4)
        sql += " ZEROFILL";
    if (flags & 8)
        sql += " BINARY";
    sql += (f[3].value & 1) ? " NULL" : " NOT NULL";
    auto initial = str(f[4].object);
    if (!initial.isEmpty()) {
        if ((type == 7 || type == 12) && initial.compare("CURRENT_TIMESTAMP", Qt::CaseInsensitive) == 0)
            sql += " DEFAULT CURRENT_TIMESTAMP";
        else
            sql += " DEFAULT " + literal(initial);
    }
    if (f[5].value & 1)
        sql += " AUTO_INCREMENT";
    return sql;
}
} // namespace

extern "C" {
i32 e_mysql_connect(Object *address, Object *user, Object *password, Object *database, i32 port) {
    lastError.clear();
    if (port < 0 || port > 65535) {
        lastError = "MySQL 端口号超出范围";
        return 0;
    }
    auto driver = mysqlDriver();
    if (driver.isEmpty()) {
        lastError = "未安装 Qt QMYSQL 驱动，请安装与 Qt 版本匹配的 MySQL 驱动插件和客户端库";
        return 0;
    }
    auto c = std::make_shared<Connection>();
    auto name = "ecc-mysql-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    c->db = QSqlDatabase::addDatabase(driver, name);
    if (!c->db.isValid()) {
        lastError = "Qt QMYSQL 驱动无法加载，请检查客户端库";
        return 0;
    }
    auto host = str(address);
    c->db.setHostName(host.isEmpty() ? "localhost" : host);
    c->db.setDatabaseName(str(database));
    if (port)
        c->db.setPort(port);
    c->db.setConnectOptions("MYSQL_OPT_CONNECT_TIMEOUT=10");
    if (!c->db.open(str(user), str(password))) {
        auto code = c->db.lastError().nativeErrorCode();
        lastError = "无法连接 MySQL，请检查服务器、客户端配置和连接参数";
        if (!code.isEmpty())
            lastError += " (" + code + ")";
        return 0;
    }
    auto id = nextId();
    connections.insert(id, std::move(c));
    return id;
}
void e_mysql_close(i32 id) {
    connections.remove(id);
}
i32 e_mysql_query(i32 id, Object *sql) {
    auto c = connection(id);
    return c && c->execute(str(sql));
}
i32 e_mysql_store(i32 id) {
    auto c = connection(id);
    if (!c || !c->pending)
        return 0;
    auto rid = nextId();
    results.insert(rid, c->pending);
    c->pending.reset();
    return rid;
}
void e_mysql_free(i32 id) {
    results.remove(id);
}
i32 e_mysql_read(i32 id, const ComponentValue *selector, ComponentValue **target) {
    auto r = result(id);
    return r && r->read(r->index(selector), target);
}
i64 e_mysql_count(i32 id) {
    auto r = result(id);
    return r ? r->rows.size() : 0;
}
i32 e_mysql_next(i32 id) {
    auto r = result(id);
    if (!r || r->pos >= r->rows.size())
        return false;
    return ++r->pos < r->rows.size();
}
i32 e_mysql_seek(i32 id, i64 row) {
    auto r = result(id);
    return r && r->seek(row);
}
i32 e_mysql_columns(i32 id) {
    auto r = result(id);
    return r ? r->fields.size() : 0;
}
i32 e_mysql_field_name(i32 id, i32 index, Object **out) {
    auto r = result(id);
    if (!r || index < 0 || index >= r->fields.size())
        return false;
    replace(out, r->fields.at(index).name);
    return true;
}
i32 e_mysql_field_index(i32 id, Object *name, i32 *out) {
    auto r = result(id);
    int index = r ? r->index(str(name)) : -1;
    if (index < 0)
        return false;
    *out = index;
    return true;
}
i32 e_mysql_select(i32 id, Object *table, Object *fields, Object *condition, Object *sort) {
    auto c = connection(id);
    if (!c)
        return 0;
    auto name = tableName(table), columns = str(fields).trimmed();
    if (name.isEmpty() || columns.isEmpty())
        return c->fail("表名和字段名不能为空");
    auto sql =
        "SELECT " + columns + " FROM " + name + clause(" WHERE ", condition) + clause(" ORDER BY ", sort);
    return c->execute(sql) ? e_mysql_store(id) : 0;
}
i32 e_mysql_insert(i32 id, Object *table, Object *values) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table);
    if (name.isEmpty() || str(values).trimmed().isEmpty())
        return c->fail("表名和赋值语句不能为空");
    return c->execute("INSERT INTO " + name + " SET " + str(values));
}
i32 e_mysql_update(i32 id, Object *table, Object *values, Object *condition) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table);
    if (name.isEmpty() || str(values).trimmed().isEmpty())
        return c->fail("表名和赋值语句不能为空");
    return c->execute("UPDATE " + name + " SET " + str(values) + clause(" WHERE ", condition));
}
i32 e_mysql_delete(i32 id, Object *table, Object *condition) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table);
    if (name.isEmpty())
        return c->fail("表名不能为空");
    return c->execute("DELETE FROM " + name + clause(" WHERE ", condition));
}
i32 e_mysql_width(i32 id, i32 index) {
    auto r = result(id);
    return r && index >= 0 && index < r->fields.size() ? r->fields.at(index).width : -1;
}
i32 e_mysql_type(i32 id, const ComponentValue *selector) {
    auto r = result(id);
    auto index = r ? r->index(selector) : -1;
    return index < 0 ? -1 : r->fields.at(index).type;
}
i32 e_mysql_server(i32 id, Object **out) {
    auto c = connection(id);
    if (!c)
        return false;
    QSqlQuery query(c->db);
    if (!query.exec("SELECT VERSION()") || !query.next())
        return c->fail(query.lastError().text());
    replace(out, query.value(0).toString());
    return c->ok();
}
i32 e_mysql_client(Object **out) {
    auto version = clientVersion();
    replace(out, version);
    if (version.isEmpty()) {
        lastError = mysqlDriver().isEmpty() ? "未安装 Qt QMYSQL 驱动" : "QMYSQL 驱动未提供客户端版本";
        return false;
    }
    lastError.clear();
    return true;
}
i32 e_mysql_create_database(i32 id, Object *database) {
    auto c = connection(id);
    auto name = identifier(str(database));
    return c && !name.isEmpty() && c->execute("CREATE DATABASE " + name);
}
i32 e_mysql_drop_database(i32 id, Object *database) {
    auto c = connection(id);
    auto name = identifier(str(database));
    return c && !name.isEmpty() && c->execute("DROP DATABASE " + name);
}
i32 e_mysql_find_database(i32 id, Object *database) {
    auto c = connection(id);
    return c && c->exists("SELECT 1 FROM information_schema.SCHEMATA WHERE SCHEMA_NAME=?",
                          unquote(str(database)));
}
i32 e_mysql_databases(i32 id) {
    auto c = connection(id);
    return c && c->execute("SHOW DATABASES");
}
i32 e_mysql_create_table(i32 id, Object *table, Array *fields) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table);
    if (!fields || name.isEmpty())
        return c->fail("需要表名和字段信息");
    QStringList definitions;
    const Record *extra = nullptr;
    for (const auto &slot : fields->data) {
        auto row = dynamic_cast<const Record *>(slot.object);
        if (!fieldRecord(row))
            return c->fail("字段信息无效");
        int type = i32(row->fields[0].value);
        if (type == 2) {
            if (extra)
                return c->fail("只能使用一个字段附加类型");
            extra = row;
        } else {
            // The SDK defaults 类型 to 字段基本类型 (1). Zero-initialized
            // records from the native frontend use the same default.
            auto sql = definition(row);
            if ((type != 0 && type != 1) || sql.isEmpty())
                return c->fail("字段类型、名称或长度无效");
            definitions << sql;
        }
    }
    if (definitions.isEmpty())
        return c->fail("必须提供至少一个字段");
    if (extra) {
        auto &f = extra->fields;
        auto primary = str(f[8].object), index = str(f[9].object);
        if (!primary.isEmpty()) {
            auto keys = columns(primary);
            if (keys.isEmpty())
                return c->fail("主键字段无效");
            definitions << "PRIMARY KEY (" + keys + ')';
        }
        if (!index.isEmpty()) {
            auto keys = columns(index);
            if (keys.isEmpty())
                return c->fail("索引字段无效");
            definitions << "INDEX " + identifier(str(f[7].object)) + " (" + keys + ')';
        }
    }
    return c->execute("CREATE TABLE " + name + " (" + definitions.join(',') + ')');
}
i32 e_mysql_alter_table(i32 id, Object *table, Record *change, Record *field, i32 operation) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table);
    if (name.isEmpty() || !matchesRecord(change, 4, {0, 1, 2, 3}))
        return c->fail("表更改信息无效");
    auto &f = change->fields;
    auto old = identifier(str(f[0].object)), index = identifier(str(f[2].object));
    auto keys = columns(str(f[1].object)), primary = columns(str(f[3].object));
    QString action;
    switch (operation) {
        case 1:
        case 2: {
            auto column = definition(field);
            if (!column.isEmpty() && (operation == 1 || !old.isEmpty()))
                action = operation == 1 ? "ADD COLUMN " + column : "CHANGE COLUMN " + old + ' ' + column;
            break;
        }
        case 3:
            if (!old.isEmpty())
                action = "DROP COLUMN " + old;
            break;
        case 4:
            if (!keys.isEmpty() && !index.isEmpty())
                action = "ADD INDEX " + index + " (" + keys + ')';
            break;
        case 5:
            if (!index.isEmpty())
                action = "DROP INDEX " + index;
            break;
        case 6:
            if (!primary.isEmpty())
                action = "ADD PRIMARY KEY (" + primary + ')';
            break;
        case 7:
            action = "DROP PRIMARY KEY";
            break;
    }
    if (action.isEmpty())
        return c->fail("修改类型或表更改信息无效");
    return c->execute("ALTER TABLE " + name + ' ' + action);
}
i32 e_mysql_drop_table(i32 id, Object *table) {
    auto c = connection(id);
    auto name = tableName(table);
    return c && !name.isEmpty() && c->execute("DROP TABLE " + name);
}
i32 e_mysql_find_table(i32 id, Object *table) {
    auto c = connection(id);
    return c &&
           c->exists(
               "SELECT 1 FROM information_schema.TABLES WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME=?",
               unquote(str(table)));
}
i32 e_mysql_tables(i32 id) {
    auto c = connection(id);
    return c && c->execute("SHOW TABLES");
}
i32 e_mysql_create_index(i32 id, Object *table, Object *names, Object *index) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table), keys = columns(str(names)), key = identifier(str(index));
    if (name.isEmpty() || keys.isEmpty() || key.isEmpty())
        return c->fail("表名、列名或索引名无效");
    return c->execute("CREATE INDEX " + key + " ON " + name + " (" + keys + ')');
}
i32 e_mysql_drop_index(i32 id, Object *table, Object *index) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table), key = identifier(str(index));
    if (name.isEmpty() || key.isEmpty())
        return c->fail("表名或索引名无效");
    return c->execute("DROP INDEX " + key + " ON " + name);
}
i32 e_mysql_error(i32 id, Object **out) {
    auto c = connection(id);
    QString message = !id ? lastError : c ? c->error : "MySQL 连接句柄无效";
    replace(out, message);
    return !message.isEmpty();
}
i32 e_mysql_begin(i32 id) {
    auto c = connection(id);
    return c && (c->db.transaction() ? c->ok() : c->fail(c->db.lastError().text()));
}
i32 e_mysql_commit(i32 id) {
    auto c = connection(id);
    return c && (c->db.commit() ? c->ok() : c->fail(c->db.lastError().text()));
}
i32 e_mysql_rollback(i32 id) {
    auto c = connection(id);
    return c && (c->db.rollback() ? c->ok() : c->fail(c->db.lastError().text()));
}
Object *e_mysql_text(const ComponentValue *input, i32 type) {
    if (input && input->kind() == ir::Bool)
        return text(input->value.toBool() ? "1" : "0");
    return text(input && input->kind() == ir::Date ? dateString(input->value.toDateTime(), type)
                                                   : QString{});
}
i32 e_mysql_write_binary(i32 id, Object *table, Object *field, Object *condition, Object *data,
                         i32 supplied) {
    auto c = connection(id);
    if (!c)
        return false;
    auto name = tableName(table), column = identifier(str(field)), where = clause(" WHERE ", condition);
    if (name.isEmpty() || column.isEmpty())
        return c->fail("表名或字段名无效");
    auto sql = (where.isEmpty() ? "INSERT INTO " : "UPDATE ") + name + " SET " + column + '=';
    if (!supplied)
        return c->execute(sql + "NULL" + where);
    auto raw = bytes(data);
    if (raw.isEmpty())
        return c->execute(sql + "X''" + where);
    return c->execute(sql + '?' + where, {raw});
}
i32 e_mysql_null(i32 id, const ComponentValue *selector) {
    auto r = result(id);
    int index = r ? r->index(selector) : -1;
    return r && r->current(index) && !r->rows.at(r->pos).at(index).isValid();
}
i32 e_mysql_use(i32 id, Object *database) {
    auto c = connection(id);
    auto name = identifier(str(database));
    return c && !name.isEmpty() && c->execute("USE " + name);
}
i64 e_mysql_affected(i32 id) {
    auto c = connection(id);
    return c ? c->affected : -1;
}
} // extern "C"
