#include "variant.hpp"
#include "sql_session.hpp"
#include <memory>
#include <QtEndian>
#include <cmath>
#include "datasource_sqlite.hpp"

using namespace e::rt;
namespace ir = e::ir;
namespace {
using sql::Session;
using sql::path;
using sql::quoted;

struct Connection : NativeObject {
    std::shared_ptr<Session> session;
    explicit Connection(std::shared_ptr<Session> data = std::make_shared<Session>())
        : session(std::move(data)) {}
    Connection *clone() const override { return new Connection(*this); }
    bool same(const NativeObject *other) const override {
        const auto *rhs = dynamic_cast<const Connection *>(other);
        return rhs && rhs->session == session;
    }
    QVariant property(const QString &name) const override {
        if (name == "最后错误")
            return session->error;
        if (name == "是否已连接")
            return session->connected();
        if (name == "对象提供者")
            return session->provider;
        if (name == "引擎版本")
            return session->version;
        return {};
    }
};

// These are ADO DataTypeEnum values exposed by the eDB constants.
int adoType(QVariant::Type type) {
    switch (type) {
        case QVariant::Bool:
            return 11;
        case QVariant::Int:
            return 3;
        case QVariant::UInt:
            return 19;
        case QVariant::LongLong:
            return 20;
        case QVariant::ULongLong:
            return 21;
        case QVariant::Double:
            return 5;
        case QVariant::ByteArray:
            return 205;
        case QVariant::Date:
            return 133;
        case QVariant::Time:
            return 134;
        case QVariant::DateTime:
            return 135;
        case QVariant::String:
            return 202;
        default:
            return 12;
    }
}

int width(int type) {
    switch (type) {
        case 16:
        case 17:
            return 1;
        case 2:
        case 11:
        case 18:
            return 2;
        case 3:
        case 4:
        case 10:
        case 19:
            return 4;
        case 133:
        case 134:
            return 6;
        case 5:
        case 6:
        case 7:
        case 20:
        case 21:
            return 8;
        case 14:
        case 72:
        case 135:
            return 16;
        case 131:
            return 19;
        default:
            return 0;
    }
}

struct Field {
    QString name;
    int type = 12, length = 0, attrs = 0, precision = 0, scale = 0;
    void declared(QString typeName) {
        typeName = typeName.toUpper().trimmed();
        auto base = typeName.section('(', 0, 0).trimmed();
        if (base == "BOOLEAN" || base == "BOOL" || base == "BIT")
            type = 11;
        else if (base == "GUID" || base == "UNIQUEIDENTIFIER")
            type = 72;
        else if (base == "MONEY" || base == "CURRENCY")
            type = 6;
        else if (base == "TINYINT")
            type = 17;
        else if (base == "BIGINT" || base == "INT64")
            type = 20;
        else if (base == "SMALLINT")
            type = 2;
        else if (base.contains("INT"))
            type = 3;
        else if (base == "DATE")
            type = 133;
        else if (base == "TIME")
            type = 134;
        else if (base == "DATETIME" || base == "TIMESTAMP")
            type = 135;
        else if (base == "FLOAT")
            type = 4;
        else if (base == "REAL" || base.startsWith("DOUBLE"))
            type = 5;
        else if (base == "BLOB")
            type = 205;
        else if (base == "BINARY")
            type = 128;
        else if (base == "VARBINARY")
            type = 204;
        else if (base == "TEXT")
            type = 203;
        else if (base == "CHAR")
            type = 129;
        else if (base == "VARCHAR")
            type = 200;
        else if (base == "NCHAR")
            type = 130;
        else if (base == "NVARCHAR")
            type = 202;
        else if (base == "NUMERIC")
            type = 131;
        else if (base == "DECIMAL")
            type = 14;
        if (typeName.contains('(')) {
            auto dimensions = typeName.section('(', 1).section(')', 0, 0);
            length = dimensions.section(',', 0, 0).toInt();
            if (type == 14 || type == 131) {
                precision = length;
                scale = dimensions.section(',', 1, 1).toInt();
            }
        }
    }
    int actual(const QVariant &value) const {
        if (value.isNull())
            return 0;
        if (width(type))
            return width(type);
        if (value.type() == QVariant::ByteArray)
            return value.toByteArray().size();
        if (type == 129 || type == 200 || type == 201)
            return ansi(value.toString()).size();
        return value.toString().size() * 2;
    }
};

QVariant temporal(const QVariant &source, int type) {
    if (source.isNull())
        return {};
    if (type == 134) {
        auto time = source.toTime();
        if (!time.isValid())
            time = QTime::fromString(source.toString(), Qt::ISODate);
        return civil(QDate(1899, 12, 30), time);
    }
    auto date = source.toDateTime();
    if (!date.isValid())
        date = QDateTime::fromString(source.toString(), Qt::ISODate);
    if (!date.isValid())
        date = parseDate(source.toString());
    if (!date.isValid())
        return {};
    return civil(date.date(), type == 133 ? QTime(0, 0) : date.time());
}

using Row = QVector<QVariant>;
struct Grid {
    QVector<Field> fields;
    QVector<Row> rows;
    int field(const QString &name) const {
        for (int i = 0; i < fields.size(); ++i)
            if (fields.at(i).name.compare(name, Qt::CaseInsensitive) == 0)
                return i;
        return -1;
    }
    int index(const ComponentValue *selector) const {
        if (!selector)
            return -1;
        const auto kind = selector->kind();
        const auto &arg = selector->value;
        if (kind == ir::Text)
            return field(arg.toString());
        if (kind < i32(ir::Byte) || kind > i32(ir::Real))
            return -1;
        auto number = arg.toDouble();
        return number >= 0 && number < fields.size() && number == int(number) ? int(number) : -1;
    }
};

#include "edb_adtg.hpp"

struct XmlType {
    int code;
    const char *name;
};
constexpr XmlType xmlTypes[]{{3, "int"},     {20, "i8"},          {2, "i2"},         {16, "i1"},
                             {17, "ui1"},    {18, "ui2"},         {19, "ui4"},       {21, "ui8"},
                             {5, "float"},   {4, "r4"},           {5, "r8"},         {11, "boolean"},
                             {14, "number"}, {6, "fixed.14.4"},   {135, "dateTime"}, {133, "date"},
                             {134, "time"},  {205, "bin.base64"}, {202, "string"}};
QString xmlType(int type) {
    for (auto &entry : xmlTypes)
        if (entry.code == type)
            return entry.name;
    if (type == 128 || type == 204)
        return "bin.base64";
    if (type == 7)
        return "dateTime";
    return "string";
}

QString xmlValue(int type, const QVariant &value) {
    if (value.type() == QVariant::ByteArray)
        return QString::fromLatin1(value.toByteArray().toBase64());
    if (type == 11)
        return value.toBool() ? "1" : "0";
    if (type == 7 || type == 133 || type == 134 || type == 135) {
        auto dt = temporal(value, type).toDateTime();
        if (type == 133)
            return dt.date().toString(Qt::ISODate);
        if (type == 134)
            return dt.time().toString(Qt::ISODate);
        return dt.toString("yyyy-MM-dd'T'HH:mm:ss");
    }
    if (value.type() == QVariant::Double)
        return QString::number(value.toDouble(), 'g', 17);
    return value.toString();
}

bool xmlValue(int type, const QString &s, QVariant &value) {
    bool ok = true;
    switch (type) {
        case 2:
        case 3:
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
            value = s.toLongLong(&ok);
            break;
        case 21:
            value = s.toULongLong(&ok);
            break;
        case 4:
        case 5:
        case 6:
        case 14:
            value = s.toDouble(&ok);
            break;
        case 11:
            value = s == "1" || s == "-1" || s.compare("true", Qt::CaseInsensitive) == 0;
            break;
        case 7:
        case 133:
        case 134:
        case 135:
            value = temporal(s, type);
            return value.toDateTime().isValid();
        case 205: {
            auto data = QByteArray::fromBase64Encoding(s.simplified().remove(' ').toLatin1(),
                                                       QByteArray::AbortOnBase64DecodingErrors);
            if (!data)
                return false;
            value = *data;
            break;
        }
        default:
            value = s;
            break;
    }
    return ok;
}

// ADO's XML rowset format consists of an XDR schema and z:row elements.
// Export the current values only, without a provider-specific change log.
bool writeXml(const Grid &grid, const QVector<int> &view, const QString &filename) {
    if (grid.fields.size() > adtg::maxColumns || view.size() > adtg::maxRows ||
        qint64(view.size()) * grid.fields.size() > adtg::maxCells)
        return false;
    QSaveFile file(filename);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QXmlStreamWriter writer(&file);
    writer.writeStartDocument();
    writer.writeStartElement("xml");
    writer.writeNamespace("uuid:BDC6E3F0-6DA3-11d1-A2A3-00AA00C14882", "s");
    writer.writeNamespace("uuid:C2F41010-65B3-11d1-A29F-00AA00C14882", "dt");
    writer.writeNamespace("urn:schemas-microsoft-com:rowset", "rs");
    writer.writeNamespace("#RowsetSchema", "z");
    writer.writeStartElement("s:Schema");
    writer.writeAttribute("id", "RowsetSchema");
    writer.writeStartElement("s:ElementType");
    writer.writeAttribute("name", "row");
    writer.writeAttribute("content", "eltOnly");
    writer.writeAttribute("rs:updatable", "true");
    QStringList names;
    static const QRegularExpression identifier(R"(^[_\p{L}][_\p{L}\p{N}.-]*$)");
    for (const auto &field : grid.fields) {
        auto name = field.name;
        if (!identifier.match(name).hasMatch() || name == "xmlns" || names.contains(name)) {
            name = "field" + QString::number(names.size() + 1);
            while (names.contains(name))
                name += '_';
        }
        names << name;
        writer.writeStartElement("s:AttributeType");
        writer.writeAttribute("name", name);
        if (name != field.name)
            writer.writeAttribute("rs:name", field.name);
        writer.writeAttribute("rs:number", QString::number(names.size()));
        writer.writeAttribute("rs:write", "true");
        writer.writeEmptyElement("s:datatype");
        writer.writeAttribute("dt:type", xmlType(field.type));
        if (field.length > 0)
            writer.writeAttribute("dt:maxLength", QString::number(field.length));
        writer.writeAttribute("rs:maybenull", (field.attrs & 64) ? "true" : "false");
        writer.writeEndElement();
    }
    writer.writeEmptyElement("s:extends");
    writer.writeAttribute("type", "rs:rowbase");
    writer.writeEndElement();
    writer.writeEndElement();
    writer.writeStartElement("rs:data");
    for (int i : view) {
        writer.writeEmptyElement("z:row");
        const auto &row = grid.rows.at(i);
        for (int j = 0; j < names.size(); ++j)
            if (!row.at(j).isNull())
                writer.writeAttribute(names.at(j), xmlValue(grid.fields.at(j).type, row.at(j)));
        if (writer.hasError() || file.pos() > adtg::maxFile)
            return false;
    }
    writer.writeEndElement();
    writer.writeEndElement();
    writer.writeEndDocument();
    return !writer.hasError() && file.pos() <= adtg::maxFile && file.commit();
}

bool readPersisted(Grid &grid, const QString &filename) {
    if (!local_sql::filePath(filename))
        return false;
    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > adtg::maxFile)
        return false;
    if (file.peek(1) == QByteArray(1, 1))
        return adtg::load(grid, file.read(adtg::maxFile + 1));
    QXmlStreamReader reader(&file);
    reader.setNamespaceProcessing(false);
    reader.setEntityExpansionLimit(0);
    QStringList names;
    bool schema = false, data = false, rows = false;
    while (!reader.atEnd()) {
        auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference)
            return false;
        if (reader.isEndElement() && reader.qualifiedName() == "rs:data")
            rows = false;
        if (!reader.isStartElement())
            continue;
        auto name = reader.qualifiedName();
        auto attrs = reader.attributes();
        if (name == "s:Schema")
            schema = attrs.value("id") == "RowsetSchema";
        else if (name == "s:AttributeType" && schema && !data) {
            auto attr = attrs.value("name").toString();
            if (attr.isEmpty() || names.contains(attr) || names.size() >= adtg::maxColumns)
                return false;
            names << attr;
            Field field;
            field.name = attrs.hasAttribute("rs:name") ? attrs.value("rs:name").toString() : attr;
            field.type = 202;
            field.attrs = 4;
            grid.fields << field;
        } else if (name == "s:datatype" && !grid.fields.isEmpty() && !data) {
            auto &field = grid.fields.last();
            auto type = attrs.value("dt:type").toString();
            for (const auto &entry : xmlTypes)
                if (type.compare(entry.name, Qt::CaseInsensitive) == 0)
                    field.type = entry.code;
            field.length = attrs.value("dt:maxLength").toInt();
            if (attrs.value("rs:maybenull") != "false")
                field.attrs |= 32 | 64;
            if (width(field.type))
                field.attrs |= 16;
            if (field.type == 205)
                field.attrs |= 128;
        } else if (name == "rs:data") {
            if (data || names.isEmpty())
                return false;
            rows = data = true;
        } else if (rows && (name == "rs:delete" || name == "rs:original")) {
            reader.skipCurrentElement();
        } else if (rows && name == "z:row") {
            Row row(names.size());
            for (int j = 0; j < names.size(); ++j)
                if (attrs.hasAttribute(names.at(j))) {
                    if (!xmlValue(grid.fields.at(j).type, attrs.value(names.at(j)).toString(), row[j]))
                        return false;
                }
            if (grid.rows.size() >= adtg::maxRows ||
                qint64(grid.rows.size() + 1) * names.size() > adtg::maxCells)
                return false;
            grid.rows.append(std::move(row));
        }
    }
    return schema && data && !reader.hasError();
}

// Evaluate ADO-style conditions over the already fetched rows. A private
// read-only in-memory database keeps filters independent of the source
// driver's SQL dialect and supports disconnected recordsets too.
bool matches(const Grid &grid, QString condition, QVector<int> &result, Session &owner) {
    if (condition.trimmed().isEmpty()) {
        for (int i = 0; i < grid.rows.size(); ++i)
            result << i;
        return true;
    }
    static const QRegularExpression pattern(R"(\bLIKE\s*'((?:[^']|'')*)')",
                                            QRegularExpression::CaseInsensitiveOption);
    auto found = pattern.globalMatch(condition);
    while (found.hasNext()) {
        auto match = found.next();
        auto value = match.captured(1).replace('*', '%').replace('?', '_');
        condition.replace(match.capturedStart(1), match.capturedLength(1), value);
    }
    // Filtering a file needs no Qt SQL plugin, connection string or access
    // to the original data source. Only bind the fields the condition uses.
    local_sql::Target target;
    target.name = ":memory:";
    target.readOnly = true;
    local_sql::Database evaluator;
    if (!evaluator.open(target))
        return owner.fail("无法创建内存筛选器");
    QStringList fields;
    QVector<int> indices;
    for (int i = 0; i < grid.fields.size(); ++i) {
        auto &field = grid.fields.at(i);
        if (!condition.contains(field.name, Qt::CaseInsensitive))
            continue;
        const bool decimal = field.type == 6 || field.type == 14 || field.type == 131;
        fields << (decimal ? "CAST(? AS NUMERIC) AS " : "? AS ") + quoted(field.name);
        indices << i;
    }
    QString sql = "SELECT CASE WHEN (" + condition + ") THEN 1 ELSE 0 END";
    if (!fields.isEmpty())
        sql += " FROM (SELECT " + fields.join(',') + ")";
    auto query = evaluator.prepare(sql, true, indices.size());
    if (!query || sqlite3_column_count(query.get()) != 1)
        return owner.fail("无效的筛选条件或引用的字段过多");
    for (int i = 0; i < grid.rows.size(); ++i) {
        const auto &row = grid.rows.at(i);
        for (int j = 0; j < indices.size(); ++j) {
            auto value = row.at(indices.at(j));
            if (value.isNull())
                value = QVariant{};
            else if (value.type() == QVariant::Date)
                value = value.toDate().toString(Qt::ISODate);
            else if (value.type() == QVariant::Time)
                value = value.toTime().toString(Qt::ISODate);
            if (sqlite_value::bind(query.get(), j + 1, value) != SQLITE_OK)
                return owner.fail("无法绑定筛选字段");
        }
        if (sqlite3_step(query.get()) != SQLITE_ROW)
            return owner.fail("无法计算筛选条件");
        if (sqlite3_column_int(query.get(), 0))
            result << i;
        if (sqlite3_step(query.get()) != SQLITE_DONE || sqlite3_reset(query.get()) != SQLITE_OK)
            return owner.fail("筛选条件必须返回单一逻辑结果");
    }
    return true;
}

struct Records : NativeObject {
    std::shared_ptr<Session> session = std::make_shared<Session>();
    int generation = -1;
    Grid grid;
    QVector<int> view, primary;
    QVector<QVariant> rowids;
    QString sql, table, rowid, filter, persistentPath;
    QMap<int, QVariant> edits;
    QSet<int> hits;
    int pos = 0, direction = 0;
    bool byName = false, adding = false, detached = false;

    Records *clone() const override { return new Records(*this); }
    bool opened() const { return generation == session->generation && session->connected(); }
    bool writable() const { return opened() && !session->readOnly() && (detached || !table.isEmpty()); }
    bool current() const { return opened() && pos >= 0 && pos < view.size(); }
    int position() const {
        if (!opened() || view.isEmpty())
            return -2;
        return pos < 0 ? -3 : pos >= view.size() ? -4 : pos;
    }
    QVariant property(const QString &name) const override {
        if (name == "是否已打开")
            return opened();
        if (name == "操作状态")
            return !opened() ? 0 : adding ? 1 : edits.isEmpty() ? 0 : 2;
        if (name == "记录数量")
            return opened() ? view.size() : 0;
        if (name == "字段数量")
            return opened() ? grid.fields.size() : 0;
        if (name == "首记录前")
            return !opened() || view.isEmpty() || pos < 0;
        if (name == "尾记录后")
            return !opened() || view.isEmpty() || pos >= view.size();
        if (name == "当前位置")
            return position();
        return {};
    }
    bool setProperty(const QString &name, const QVariant &value) override {
        return name == "当前位置" && move(value.toInt());
    }
    void close() {
        generation = -1;
        grid = {};
        view.clear();
        primary.clear();
        rowids.clear();
        edits.clear();
        hits.clear();
        sql.clear();
        table.clear();
        rowid.clear();
        filter.clear();
        persistentPath.clear();
        pos = direction = 0;
        byName = adding = detached = false;
    }
    bool canSave(const QString &target) const {
        if (!opened() || !local_sql::filePath(target))
            return false;
        const QFileInfo output(target);
        if (session->readOnly() && detached && output == QFileInfo(persistentPath))
            return false;
        // Never replace an open database file with a serialized recordset.
        return !session->sqlite() || output != QFileInfo(session->db.databaseName());
    }
    bool applyFilter(const QString &condition) {
        if (!opened())
            return false;
        QVector<int> selected;
        if (!matches(grid, condition, selected, *session))
            return false;
        filter = condition;
        view = std::move(selected);
        hits.clear();
        direction = pos = 0;
        return session->ok();
    }
    bool find(const QString &condition, int step) {
        if (!opened() || (step != 1 && step != -1) || condition.trimmed().isEmpty())
            return false;
        QVector<int> selected;
        if (!matches(grid, condition, selected, *session))
            return false;
        hits = QSet<int>(selected.begin(), selected.end());
        direction = step;
        return findNext(true);
    }
    bool findNext(bool first = false) {
        if (!opened() || !direction || view.isEmpty())
            return false;
        int start = first ? qBound(0, pos, view.size() - 1) : pos + direction;
        for (int i = start; i >= 0 && i < view.size(); i += direction) {
            if (hits.contains(view.at(i)))
                return move(i);
        }
        return false;
    }
    bool move(int target) {
        if (!opened() || view.isEmpty())
            return false;
        if ((adding || !edits.isEmpty()) && !update())
            return false;
        pos = qBound(-1, target, view.size());
        return current();
    }

    void metadata(const QSqlRecord &record, int skip) {
        auto &db = session->db;
        QMap<QString, QString> declarations;
        QSet<QString> required;
        if (!table.isEmpty() && session->sqlite()) {
            // Qt SQLite reports most declared types as strings, including
            // BIGINT and DATETIME. Use the table declaration for ADO metadata.
            QSqlQuery info(db);
            if (info.exec("PRAGMA table_info(" + quoted(table) + ")"))
                while (info.next()) {
                    auto key = info.value(1).toString().toCaseFolded();
                    declarations[key] = info.value(2).toString();
                    if (info.value(3).toBool() || info.value(5).toBool())
                        required.insert(key);
                }
        }
        for (int i = skip; i < record.count(); ++i) {
            auto source = record.field(i);
            Field field{source.name(), adoType(source.type()), qMax(0, source.length()), 0};
            auto key = field.name.toCaseFolded();
            if (declarations.contains(key))
                field.declared(declarations.value(key));
            if (width(field.type)) {
                field.attrs |= 16;
                field.length = width(field.type);
            }
            if (field.type == 128 || field.type == 129 || field.type == 130)
                field.attrs |= 16;
            if (field.type == 201 || field.type == 203 || field.type == 205)
                field.attrs |= 128;
            if (!required.contains(key) && source.requiredStatus() != QSqlField::Required)
                field.attrs |= 32 | 64;
            if (!table.isEmpty() && !session->readOnly() && !source.isReadOnly())
                field.attrs |= 4;
            grid.fields << field;
        }
        if (!table.isEmpty()) {
            auto index = db.primaryIndex(table);
            for (int i = 0; i < index.count(); ++i) {
                int field = grid.field(index.fieldName(i));
                if (field < 0) {
                    primary.clear();
                    break;
                }
                primary << field;
                grid.fields[field].attrs |= 256;
            }
        }
    }
    bool fetch() {
        generation = -1;
        grid = {};
        rowids.clear();
        primary.clear();
        QSqlQuery query(session->db);
        query.setForwardOnly(true);
        if (!query.exec(sql))
            return session->fail(query.lastError().text());
        if (!query.isSelect())
            return session->fail("指定的命令没有返回记录集");
        int skip = rowid.isEmpty() ? 0 : 1;
        auto record = query.record();
        if (record.count() <= skip)
            return session->fail("记录集不含可用字段");
        while (query.next()) {
            Row row;
            row.reserve(record.count() - skip);
            if (skip)
                rowids << query.value(0);
            for (int i = skip; i < record.count(); ++i)
                row << query.value(i);
            grid.rows.append(std::move(row));
        }
        if (query.lastError().isValid())
            return session->fail(query.lastError().text());
        query.finish();
        metadata(record, skip);
        generation = session->generation;
        return applyFilter(filter);
    }
    bool open(const QString &command, int kind, int cursor = 3, const QString &sort = {}) {
        close();
        if (!session->connected())
            return session->fail("尚未连接数据库");
        if (command.trimmed().isEmpty())
            return session->fail("命令文本为空");
        if ((session->mode & 3) == 2)
            return session->fail("只写连接不能打开记录集");
        if (cursor < 1 || cursor > 3)
            return session->fail("无效游标类型");
        if (kind == 256) {
            if (!readPersisted(grid, path(command))) {
                grid = {};
                return session->fail("无法读取本地 ADO XML 或 ADTG 行集，请检查文件格式和字段类型");
            }
            persistentPath = QFileInfo(path(command)).absoluteFilePath();
            detached = true;
            generation = session->generation;
            return applyFilter({});
        }
        if (!session->db.isOpen())
            return session->fail("持久文件连接只能打开 XML 或 ADTG 行集");
        if (kind == 2) {
            byName = true;
            table = command;
            auto fields = session->db.record(table);
            if (!fields.count())
                return session->fail("找不到数据表或不能读取数据表结构");
            if (session->sqlite() && !session->db.primaryIndex(table).count()) {
                for (auto name : {"rowid", "_rowid_", "oid"})
                    if (fields.indexOf(name) < 0) {
                        rowid = name;
                        break;
                    }
            }
            sql = "SELECT ";
            if (!rowid.isEmpty())
                sql += rowid + ", ";
            sql += "* FROM " + session->identifier(table, true);
            if (!sort.trimmed().isEmpty()) {
                static const QRegularExpression order(R"(^\s*(.+?)(?:\s+(ASC|DESC))?\s*$)",
                                                      QRegularExpression::CaseInsensitiveOption);
                QStringList parts;
                for (auto term : sort.split(',')) {
                    auto match = order.match(term);
                    auto name = match.captured(1);
                    if ((name.startsWith('[') && name.endsWith(']')) ||
                        (name.startsWith('"') && name.endsWith('"')))
                        name = name.mid(1, name.size() - 2);
                    if (fields.indexOf(name) < 0)
                        return session->fail("排序字段不存在");
                    parts << session->identifier(name) + ' ' + match.captured(2);
                }
                sql += " ORDER BY " + parts.join(',');
            }
        } else if (kind == 1) {
            sql = command;
            // Only a direct SELECT * has an unambiguous edit target. Other
            // projections and joins remain readable without guessing keys.
            static const QRegularExpression direct(R"(^\s*SELECT\s+\*\s+FROM\s+([\p{L}\p{N}_]+)\s*;?\s*$)",
                                                   QRegularExpression::CaseInsensitiveOption);
            auto match = direct.match(command);
            if (match.hasMatch())
                table = match.captured(1);
        } else if (kind == 4 && !session->sqlite()) {
            static const QRegularExpression bare(R"(^[\p{L}\p{N}_.]+$)");
            sql = bare.match(command).hasMatch() ? "{CALL " + command + "}" : command;
        } else
            return session->fail("此驱动不支持指定的命令类型");
        return fetch();
    }

    bool add() {
        if (!writable())
            return session->fail("记录集不可添加记录");
        if ((adding || !edits.isEmpty()) && !update())
            return false;
        adding = true;
        return session->ok();
    }
    bool write(const ComponentValue *selector, const QVariant &value) {
        int index = grid.index(selector);
        if (!writable() || (!adding && !current()) || index < 0)
            return session->fail("字段不存在或当前记录不可写");
        edits[index] = value;
        return session->ok();
    }
    QVariant value(int index) const {
        if (index < 0 || index >= grid.fields.size() || !opened())
            return {};
        if (edits.contains(index))
            return edits.value(index);
        if (adding || !current())
            return {};
        return grid.rows.at(view.at(pos)).at(index);
    }
    bool read(const ComponentValue *selector, ComponentValue **dst) {
        int index = grid.index(selector);
        auto cell = value(index);
        if (!cell.isValid() || cell.isNull())
            return false;
        int type = grid.fields.at(index).type;
        if (type == 7 || type == 133 || type == 134 || type == 135) {
            auto dt = temporal(cell, type);
            if (dt.isValid())
                cell = dt;
        } else if (type == 11)
            cell = cell.toBool();
        if (dst && *dst && (*dst)->kind() == ir::Int) {
            bool ok;
            auto integer = cell.toLongLong(&ok);
            if (ok && (integer < INT_MIN || integer > INT_MAX))
                return false;
        }
        return writeBoxedValue(dst, cell);
    }

    bool predicate(QString &statement, QVariantList &params) {
        // Never substitute an arbitrary row or update all identical records
        // if a provider cannot identify the current row.
        if (!current())
            return session->fail("没有当前记录");
        QStringList conditions;
        int index = view.at(pos);
        if (!rowid.isEmpty() && !rowids.at(index).isNull()) {
            conditions << rowid + "=?";
            params << rowids.at(index);
        } else
            for (int key : primary) {
                auto id = grid.rows.at(index).at(key);
                if (id.isNull())
                    return session->fail("主键为空，不能定位记录");
                conditions << session->identifier(grid.fields.at(key).name) + "=?";
                params << id;
            }
        if (conditions.isEmpty())
            return session->fail("缺少可用于定位记录的主键");
        statement += " WHERE " + conditions.join(" AND ");
        return true;
    }
    bool change(const QString &statement, const QVariantList &params, QVariant *newId = nullptr) {
        QSqlQuery query(session->db);
        if (!query.prepare(statement))
            return session->fail(query.lastError().text());
        for (const auto &arg : params)
            query.addBindValue(arg);
        if (!query.exec())
            return session->fail(query.lastError().text());
        if (newId)
            *newId = query.lastInsertId();
        return session->ok();
    }
    bool update() {
        if (!writable() || (!adding && !current()))
            return false;
        if (!adding && edits.isEmpty())
            return session->ok();
        int previous = pos;
        QVariant newId;
        if (detached) {
            if (adding) {
                if (grid.rows.size() >= adtg::maxRows ||
                    qint64(grid.rows.size() + 1) * grid.fields.size() > adtg::maxCells)
                    return session->fail("持久记录集的行数超限");
                grid.rows.append(Row(grid.fields.size()));
            }
            auto &row = grid.rows[adding ? grid.rows.size() - 1 : view.at(pos)];
            for (auto it = edits.cbegin(); it != edits.cend(); ++it)
                row[it.key()] = it.value();
        } else {
            QStringList columns, marks;
            QVariantList params;
            for (auto it = edits.cbegin(); it != edits.cend(); ++it) {
                auto column = session->identifier(grid.fields.at(it.key()).name);
                columns << (adding ? column : column + "=?");
                marks << "?";
                params << it.value();
            }
            auto target = session->identifier(table, true);
            QString statement;
            if (adding) {
                statement = "INSERT INTO " + target;
                if (columns.isEmpty())
                    statement += " DEFAULT VALUES";
                else
                    statement += " (" + columns.join(',') + ") VALUES (" + marks.join(',') + ')';
            } else {
                statement = "UPDATE " + target + " SET " + columns.join(',');
                if (!predicate(statement, params))
                    return false;
            }
            if (!change(statement, params, adding ? &newId : nullptr))
                return false;
        }
        bool inserted = adding;
        adding = false;
        edits.clear();
        if (!(detached ? applyFilter(filter) : fetch()))
            return false;
        pos = inserted ? qMax(0, view.size() - 1) : qMin(previous, view.size());
        if (inserted && newId.isValid() && (!rowid.isEmpty() || primary.size() == 1)) {
            for (int i = 0; i < view.size(); ++i) {
                auto key =
                    !rowid.isEmpty() ? rowids.at(view.at(i)) : grid.rows.at(view.at(i)).at(primary.first());
                if (key == newId) {
                    pos = i;
                    break;
                }
            }
        }
        return true;
    }
    bool remove(int option) {
        if (!writable() || adding || (option != 1 && option != 3))
            return false;
        if (option == 3 && !byName)
            return session->fail("仅按表名打开时可删除全部记录");
        if (option == 1 && !current())
            return false;
        int previous = pos;
        if (detached)
            grid.rows.removeAt(view.at(pos));
        else {
            QVariantList params;
            QString statement = "DELETE FROM " + session->identifier(table, true);
            if (option == 1 && !predicate(statement, params))
                return false;
            if (!change(statement, params))
                return false;
        }
        edits.clear();
        if (!(detached ? applyFilter(filter) : fetch()))
            return false;
        pos = qBound(0, previous, view.size());
        return true;
    }
};
} // namespace

extern "C" {
Object *e_edb_connection() {
    return new Connection;
}
Object *e_edb_records() {
    return new Records;
}
i32 e_edb_connect(Connection *c, Object *spec) {
    return c->session->connect(str(spec));
}
i32 e_edb_access(Connection *c, Object *name, Object *password) {
    return c->session->access(str(name), str(password));
}
i32 e_edb_sqlserver(Connection *c, Object *server, Object *database, Object *user, Object *password) {
    return c->session->sqlServer(str(server), str(database), str(user), str(password));
}
i32 e_edb_persist(Connection *c) {
    c->session->close();
    c->session->provider = "MSPersist";
    c->session->persistent = true;
    return true;
}
i32 e_edb_close(Connection *c) {
    return c->session->close();
}
i32 e_edb_exec(Connection *c, Object *sql, i32 seconds) {
    return c->session->execute(str(sql), seconds);
}
i32 e_edb_mode(Connection *c) {
    return c->session->mode;
}
i32 e_edb_set_mode(Connection *c, i32 mode) {
    auto &db = *c->session;
    if (db.connected())
        return db.fail("设置权限前须先断开连接");
    if ((mode & ~31) || ((mode & 16) && (mode & 12)))
        return db.fail("访问模式无效");
    db.mode = mode;
    return db.ok();
}
i32 e_edb_login_timeout(Connection *c) {
    return c->session->loginTimeout;
}
i32 e_edb_set_login_timeout(Connection *c, i32 seconds) {
    if (seconds < 0)
        return c->session->fail("连接超时不能为负数");
    c->session->loginTimeout = seconds;
    return c->session->ok();
}
i32 e_edb_timeout(Connection *c) {
    return c->session->timeout;
}
i32 e_edb_set_timeout(Connection *c, i32 seconds) {
    if (seconds < 0)
        return c->session->fail("命令超时不能为负数");
    if (c->session->db.isOpen() && !c->session->busyTimeout(seconds))
        return false;
    c->session->timeout = seconds;
    return c->session->ok();
}
i32 e_edb_begin(Connection *c) {
    return c->session->begin();
}
i32 e_edb_commit(Connection *c) {
    return c->session->finish(true);
}
i32 e_edb_rollback(Connection *c) {
    return c->session->finish(false);
}

i32 e_edb_attach(Records *r, Connection *c) {
    if (!c)
        return false;
    r->close();
    r->session = c->session;
    return true;
}
Object *e_edb_get_connection(Records *r) {
    return new Connection(r->session);
}
i32 e_edb_open(Records *r, Object *command, i32 kind, i32 cursor) {
    return r->open(str(command), kind, cursor);
}
i32 e_edb_sort(Records *r, Object *table, Object *order) {
    return r->open(str(table), 2, 3, str(order));
}
i32 e_edb_open_filter(Records *r, Object *table, Object *condition) {
    return r->open(str(table), 2) && r->applyFilter(str(condition));
}
void e_edb_records_close(Records *r) {
    r->close();
}
i32 e_edb_add(Records *r) {
    return r->add();
}
i32 e_edb_update(Records *r) {
    return r->update();
}
i32 e_edb_delete(Records *r, i32 option) {
    return r->remove(option);
}
i32 e_edb_write(Records *r, const ComponentValue *selector, const ComponentValue *input, i32 part) {
    if (!input)
        return false;
    QVariant value = input->value;
    switch (input->kind()) {
        case ir::Text:
            if (value.isNull())
                value = QStringLiteral("");
            break;
        case ir::Binary:
            if (value.isNull())
                value = QByteArray("");
            break;
        case ir::Date: {
            auto dt = value.toDateTime();
            if (!dt.isValid())
                return false;
            if (part == 1)
                value = dt.date();
            else if (part == 2)
                value = dt.time();
            break;
        }
        case ir::Void:
            return false;
        default:
            break;
    }
    return r->write(selector, value);
}
i32 e_edb_read(Records *r, const ComponentValue *selector, ComponentValue **out) {
    return r->read(selector, out);
}
i32 e_edb_save_xml(Records *r, Object *name) {
    auto filename = path(str(name));
    if (!r->canSave(filename) || !writeXml(r->grid, r->view, filename))
        return r->session->fail("无法保存 XML 行集");
    return r->session->ok();
}
i32 e_edb_save_adtg(Records *r, Object *name) {
    auto filename = path(str(name));
    if (!r->canSave(filename) || !adtg::save(r->grid, r->view, filename))
        return r->session->fail("无法保存 ADTG 行集，请检查字段类型和文件名");
    return r->session->ok();
}
i32 e_edb_move(Records *r, i32 index, i32 relative) {
    const i64 target = relative ? i64(r->pos) + index : index;
    return r->move(int(qBound<i64>(INT_MIN, target, INT_MAX)));
}
Object *e_edb_field_name(Records *r, i32 index) {
    return text(r->opened() && index >= 0 && index < r->grid.fields.size() ? r->grid.fields.at(index).name
                                                                           : QString{});
}
i32 e_edb_field_attrs(Records *r, const ComponentValue *selector) {
    auto index = r->grid.index(selector);
    return r->opened() && index >= 0 ? r->grid.fields.at(index).attrs : 0;
}
i32 e_edb_field_length(Records *r, const ComponentValue *selector) {
    auto index = r->grid.index(selector);
    return r->opened() && index >= 0 ? r->grid.fields.at(index).length : 0;
}
i32 e_edb_field_size(Records *r, const ComponentValue *selector) {
    auto index = r->grid.index(selector);
    return r->opened() && index >= 0 ? r->grid.fields.at(index).actual(r->value(index)) : 0;
}
i32 e_edb_field_type(Records *r, const ComponentValue *selector) {
    auto index = r->grid.index(selector);
    return r->opened() && index >= 0 ? r->grid.fields.at(index).type : 0;
}
i32 e_edb_is_null(Records *r, const ComponentValue *selector) {
    auto index = r->grid.index(selector);
    return r->opened() && index >= 0 && r->value(index).isNull();
}
i32 e_edb_find(Records *r, Object *condition, i32 direction) {
    return r->find(str(condition), direction);
}
i32 e_edb_find_next(Records *r) {
    return r->findNext();
}
i32 e_edb_filter(Records *r, Object *condition) {
    return r->applyFilter(str(condition));
}
} // extern "C"
