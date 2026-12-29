#include "../rt_record.hpp"
#include "variant.hpp"
#ifdef ECC_WINSQLITE
#include <winsqlite3.h>
#else
#include <sqlite3.h>
#endif
#include <memory>
#include <utility>

using namespace e::rt;
namespace ir=e::ir;
namespace {
using Row=QVector<QVariant>;

QString quoted(QString name) {
    return '"'+name.replace("\"","\"\"")+'"';
}

// A field name such as "2" is distinct from position 2. Positions in the
// language start at one, whereas the runtime stores rows from zero.
int indexOf(const QStringList &names,const void *slot,i32 type) {
    auto value=readValue(slot,type);
    if (type==ir::Text) {
        auto name=value.toString();
        if (name.isEmpty()) return -1;
        int exact=names.indexOf(name);
        if (exact>=0) return exact;
        for (int i=0;i<names.size();++i)
            if (!names.at(i).compare(name,Qt::CaseInsensitive)) return i;
    } else if (type>=i32(ir::Byte) && type<=i32(ir::Real)) {
        auto index=value.toLongLong();
        if (index>=1 && index<=names.size() && value.toDouble()==double(index)) return int(index)-1;
    }
    return -1;
}

Array *strings(const QStringList &names={}) {
    auto result=new Array(true);
    i32 size=names.size();
    result->resize(false,1,&size);
    for (int i=0;i<size;++i) result->data[i].object=text(names.at(i));
    return result;
}

struct Grid {
    QStringList fields;
    QVector<Row> rows;

    Array *contents(bool header) const {
        if (rows.isEmpty()) return strings();
        auto result=new Array(true);
        i32 sizes[]={rows.size()+int(header),fields.size()};
        result->resize(false,2,sizes);
        size_t index=0;
        if (header) for (const auto &name:fields) result->data[index++].object=text(name);
        for (const auto &row:rows)
            for (const auto &cell:row) result->data[index++].object=text(valueString(cell));
        return result;
    }
};

QVariant column(sqlite3_stmt *stmt,int i) {
    switch (sqlite3_column_type(stmt,i)) {
    case SQLITE_INTEGER: return qlonglong(sqlite3_column_int64(stmt,i));
    case SQLITE_FLOAT: return sqlite3_column_double(stmt,i);
    case SQLITE_BLOB: {
        auto data=static_cast<const char *>(sqlite3_column_blob(stmt,i));
        return QByteArray(data,sqlite3_column_bytes(stmt,i));
    }
    case SQLITE_TEXT: {
        auto data=reinterpret_cast<const char *>(sqlite3_column_text(stmt,i));
        return QString::fromUtf8(data,sqlite3_column_bytes(stmt,i));
    }
    default: return {}; // SQL NULL
    }
}

int bind(sqlite3_stmt *stmt,int index,const QVariant &value) {
    if (!value.isValid()) return sqlite3_bind_null(stmt,index);
    switch (value.userType()) {
    case QMetaType::QByteArray: {
        auto bytes=value.toByteArray();
        // The C API treats a null buffer as SQL NULL even with length zero.
        if (bytes.isEmpty()) return sqlite3_bind_zeroblob(stmt,index,0);
        return sqlite3_bind_blob(stmt,index,bytes.constData(),bytes.size(),SQLITE_TRANSIENT);
    }
    case QMetaType::QDateTime:
    case QMetaType::QString: {
        auto bytes=(value.type()==QVariant::DateTime?
                    value.toDateTime().toString("yyyy-MM-dd HH:mm:ss"):value.toString()).toUtf8();
        return sqlite3_bind_text(stmt,index,bytes.isEmpty()?"":bytes.constData(),bytes.size(),SQLITE_TRANSIENT);
    }
    case QMetaType::Double:
    case QMetaType::Float: return sqlite3_bind_double(stmt,index,value.toDouble());
    default: return sqlite3_bind_int64(stmt,index,value.toLongLong());
    }
}

using Statement=std::unique_ptr<sqlite3_stmt,decltype(&sqlite3_finalize)>;
struct Connection {
    sqlite3 *handle=nullptr;
    i32 code=SQLITE_OK;
    QString message;
    quint64 revision=0;

    Connection()=default;
    Connection(const Connection &)=delete;
    ~Connection() {if (handle) sqlite3_close_v2(handle);}

    bool status(int rc,QString reason={}) {
        code=rc;
        if (rc==SQLITE_OK) message.clear();
        else if (!reason.isEmpty()) message=std::move(reason);
        else message=QString::fromUtf8(handle?sqlite3_errmsg(handle):sqlite3_errstr(rc));
        return rc==SQLITE_OK;
    }
    bool ready() {return handle || status(SQLITE_MISUSE,"数据库尚未打开");}
    bool close() {
        if (handle) {
            int rc=sqlite3_close_v2(handle);
            if (rc!=SQLITE_OK) return status(rc);
            handle=nullptr;
        }
        return status(SQLITE_OK);
    }
    bool open(QString path,bool create) {
        if (path.contains(QChar::Null)) return status(SQLITE_CANTOPEN,"数据库文件名无效");
        if (path.isEmpty() || path==":memory:") {
            if (!create) return status(SQLITE_CANTOPEN,"需要允许创建内存数据库");
            path=":memory:";
        }
        int flags=SQLITE_OPEN_READWRITE|(create?SQLITE_OPEN_CREATE:0);
        int rc=sqlite3_open_v2(path.toUtf8().constData(),&handle,flags,nullptr);
        if (rc!=SQLITE_OK) {
            status(rc);
            if (handle) sqlite3_close_v2(handle);
            handle=nullptr;
            return false;
        }
        return status(SQLITE_OK);
    }

    // Only 执行SQL语句 accepts a script. A record set owns the SQL and its
    // bound values. It never leaves a live statement holding a read lock.
    bool prepare(const char *&sql,Statement &stmt,bool script) {
        sqlite3_stmt *raw=nullptr;
        const char *tail=nullptr;
        int rc=sqlite3_prepare_v2(handle,sql,-1,&raw,&tail);
        stmt.reset(raw);
        if (rc!=SQLITE_OK) return status(rc);
        sql=tail;
        if (!script && (!stmt || !QString::fromUtf8(tail).trimmed().isEmpty()))
            return status(SQLITE_ERROR,"需要一条 SQL 语句");
        return true;
    }
    bool run(const QString &sql,const Row &values={},Grid *result=nullptr,bool script=false) {
        if (!ready()) return false;
        if (sql.contains(QChar::Null)) return status(SQLITE_ERROR,"SQL 语句包含空字符");
        const auto utf8=sql.toUtf8();
        auto next=utf8.constData();
        do {
            Statement stmt(nullptr,sqlite3_finalize);
            if (!prepare(next,stmt,script)) return false;
            if (!stmt) continue;
            auto s=stmt.get();
            if (sqlite3_bind_parameter_count(s)!=values.size())
                return status(SQLITE_RANGE,"SQL 参数个数不符");
            for (int i=0;i<values.size();++i) {
                int rc=bind(s,i+1,values.at(i));
                if (rc!=SQLITE_OK) return status(rc);
            }
            // Include transaction boundaries: rolling back can change what
            // an open table should see without affecting total_changes().
            if (!sqlite3_stmt_readonly(s) || script || !sqlite3_column_count(s)) ++revision;
            int rc=sqlite3_step(s);
            if (result) {
                result->fields.clear();
                result->rows.clear();
                for (int i=0;i<sqlite3_column_count(s);++i)
                    result->fields.append(QString::fromUtf8(sqlite3_column_name(s,i)));
            }
            while (rc==SQLITE_ROW) {
                if (result) {
                    Row row;
                    row.reserve(result->fields.size());
                    for (int i=0;i<result->fields.size();++i) row.append(column(s,i));
                    result->rows.append(std::move(row));
                }
                rc=sqlite3_step(s);
            }
            if (rc!=SQLITE_DONE) return status(rc);
        } while (script && *next);
        return status(SQLITE_OK);
    }
};

struct Database: NativeObject {
    std::shared_ptr<Connection> conn=std::make_shared<Connection>();
    Database *clone() const override {return new Database(*this);}
};

struct Cursor: NativeObject {
    std::shared_ptr<Connection> conn;
    bool active=false;
    Grid grid;
    int position=0;

    bool opened() const {return active && conn && conn->handle;}
    virtual bool sync() {return opened();}
    virtual int count() {return sync()?grid.rows.size():0;}
    bool current() const {return position>=1 && position<=grid.rows.size();}
    bool move(i64 target) {
        if (!sync()) return false;
        position=int(qBound<i64>(0,target,i64(grid.rows.size())+1));
        return current();
    }
    bool read(const void *selector,i32 type,void *out,i32 outType) {
        if (!sync() || !current()) return false;
        int index=indexOf(grid.fields,selector,type);
        if (index<0) return conn->status(SQLITE_RANGE,"无效的字段名称或位置");
        if (!writeValue(out,outType,grid.rows.at(position-1).at(index)))
            return conn->status(SQLITE_MISMATCH,"字段值类型转换失败");
        return conn->status(SQLITE_OK);
    }
    void clear() {
        conn.reset();
        active=false;
        grid={};
        position=0;
    }
};

struct Dataset: Cursor {
    QString sql;
    QStringList parameters;
    Row values;
    Dataset *clone() const override {return new Dataset(*this);}
    void close() {
        clear();
        sql.clear();
        parameters.clear();
        values.clear();
    }
    bool setSql(const QString &statement,Database *db) {
        close();
        auto &c=*db->conn;
        if (!c.ready()) return false;
        if (statement.contains(QChar::Null)) return c.status(SQLITE_ERROR,"SQL 语句包含空字符");
        const auto utf8=statement.toUtf8();
        auto next=utf8.constData();
        Statement stmt(nullptr,sqlite3_finalize);
        if (!c.prepare(next,stmt,false)) return false;
        conn=db->conn;
        sql=statement;
        for (int i=1;i<=sqlite3_bind_parameter_count(stmt.get());++i)
            parameters.append(QString::fromUtf8(sqlite3_bind_parameter_name(stmt.get(),i)));
        values.resize(parameters.size());
        return c.status(SQLITE_OK);
    }
    bool open() {
        active=false;
        position=0;
        grid={};
        if (conn && conn->run(sql,values,&grid)) active=true;
        return active;
    }
};

Row schema(Connection &db,const QString &name) {
    // SQLite resolves unqualified temporary names before names in main.
    const auto filter=" WHERE type IN ('table','view') AND name=?1 COLLATE NOCASE";
    auto query=QString("SELECT type,sql FROM sqlite_temp_master")+filter+
               " UNION ALL SELECT type,sql FROM sqlite_master"+filter+" LIMIT 1";
    Grid result;
    if (!db.run(query,{name},&result) || result.rows.isEmpty()) return {};
    return result.rows.first();
}

struct Table: Cursor {
    QString name,order;
    QStringList keys;
    QVector<QVariant> rowids;
    quint64 revision=0;
    enum Mode {Idle,Adding,Editing} mode=Idle;
    QMap<QString,QVariant> changes;
    QString target;
    Row targetValues;

    Table *clone() const override {return new Table(*this);}
    void resetEdit() {
        mode=Idle;
        changes.clear();
        target.clear();
        targetValues.clear();
    }
    void close() {
        resetEdit();
        clear();
        name.clear();
        order.clear();
        keys.clear();
        rowids.clear();
    }
    bool refresh() {
        if (!opened()) return false;
        auto info=schema(*conn,name);
        if (info.isEmpty()) return conn->status(SQLITE_ERROR,"表不存在");
        auto from=" FROM "+quoted(name);
        Grid next;
        if (!conn->run("SELECT *"+from+" LIMIT 0",{},&next)) return false;

        // Prefer a hidden rowid for ordinary tables. WITHOUT ROWID tables
        // always have a non-null primary key, possibly spanning many columns.
        QString rowid;
        QStringList primary;
        if (info.first().toString()=="table") {
            Grid columns;
            if (!conn->run("PRAGMA table_info("+quoted(name)+")",{},&columns)) return false;
            QMap<int,QString> pk;
            bool nonNull=true;
            for (const auto &column:std::as_const(columns.rows)) {
                int part=column.at(5).toInt();
                if (!part) continue;
                pk[part]=column.at(1).toString();
                nonNull&=column.at(3).toBool();
            }
            if (nonNull) primary=pk.values();
            if (primary.isEmpty())
                for (auto alias:{"rowid","_rowid_","oid"})
                    if (!next.fields.contains(alias,Qt::CaseInsensitive)) {rowid=alias;break;}
        }
        QStringList sort;
        if (!rowid.isEmpty()) sort<<rowid;
        for (const auto &key:primary) sort<<quoted(key);
        auto ordering=sort.isEmpty()?QString{}:" ORDER BY "+sort.join(',');
        auto select=rowid.isEmpty()?QString("SELECT *"):"SELECT *,"+rowid;
        if (!conn->run(select+from+ordering,{},&next)) return false;
        rowids.clear();
        if (!rowid.isEmpty()) {
            next.fields.removeLast();
            rowids.reserve(next.rows.size());
            for (auto &row:next.rows) rowids.append(row.takeLast());
            primary<<rowid;
        }
        keys=std::move(primary);
        order=std::move(ordering);
        grid=std::move(next);
        position=qMin(position,grid.rows.size()+1);
        revision=conn->revision;
        return true;
    }
    bool open(const QString &table,Database *db) {
        close();
        if (!db->conn->ready()) return false;
        name=table;
        conn=db->conn;
        active=true;
        if (refresh()) return true;
        close();
        return false;
    }
    bool sync() override {return opened() && (conn->revision==revision || refresh());}
    int count() override {
        if (!opened()) return 0;
        if (revision==conn->revision) return grid.rows.size();
        // Bulk inserts often check the count after every post. Do not copy
        // the entire table for each of those checks.
        Grid n;
        if (!conn->run("SELECT count(*) FROM "+quoted(name),{},&n)) return 0;
        return n.rows.first().first().toInt();
    }
    bool locate(const QString &condition) {
        if (!sync() || condition.trimmed().isEmpty()) return false;
        Grid matches;
        auto statement="SELECT CASE WHEN ("+condition+") THEN 1 ELSE 0 END FROM "+quoted(name)+order;
        if (!conn->run(statement,{},&matches)) return false;
        for (int i=qMax(position-1,0);i<matches.rows.size();++i) {
            if (matches.rows.at(i).first().toBool()) return move(i+1);
        }
        return false;
    }
    bool identify() {
        if (mode!=Idle || !sync() || !current()) return false;
        if (keys.isEmpty()) return conn->status(SQLITE_READONLY,"无法唯一标识当前记录");
        QStringList parts;
        targetValues.clear();
        for (const auto &key:std::as_const(keys)) {
            parts<<quoted(key)+"=?";
            if (!rowids.isEmpty()) targetValues<<rowids.at(position-1);
            else {
                auto i=grid.fields.indexOf(key);
                if (i<0) return conn->status(SQLITE_SCHEMA,"主键字段已改变");
                targetValues<<grid.rows.at(position-1).at(i);
            }
        }
        target=" WHERE "+parts.join(" AND ");
        return true;
    }
    bool remove() {
        if (!identify()) return false;
        bool ok=conn->run("DELETE FROM "+quoted(name)+target,targetValues);
        resetEdit();
        if (!ok || !sqlite3_changes(conn->handle)) return false;
        position=0;
        return true;
    }
    bool post() {
        if (!opened() || mode==Idle) return false;
        QStringList columns,params;
        Row values;
        for (auto it=changes.cbegin();it!=changes.cend();++it) {
            columns<<quoted(it.key())+(mode==Adding?"":"=?");
            params<<"?";
            values<<it.value();
        }
        if (mode==Adding) {
            auto sql="INSERT INTO "+quoted(name);
            if (columns.isEmpty()) sql+=" DEFAULT VALUES";
            else sql+=" ("+columns.join(',')+") VALUES ("+params.join(',')+")";
            if (!conn->run(sql,values)) return false;
            position=0;
        } else if (!columns.isEmpty()) {
            auto sql="UPDATE "+quoted(name)+" SET "+columns.join(',')+target;
            if (!conn->run(sql,values+targetValues) || !sqlite3_changes(conn->handle)) return false;
        }
        resetEdit();
        return true;
    }
};

bool addField(QStringList &definitions,Object *object) {
    auto record=dynamic_cast<Record *>(object);
    if (!record || record->fields.size()!=3) return false;
    auto name=str(record->fields[0].object);
    if (name.isEmpty()) return false;
    auto definition=quoted(name);
    auto length=i32(record->fields[2].value);
    switch (i32(record->fields[1].value)) {
    case -1: definition+=" INTEGER PRIMARY KEY AUTOINCREMENT";break;
    case 0: break;
    case 1: case 2: case 3: case 4: case 7: definition+=" INTEGER";break;
    case 5: case 6: definition+=" NUMERIC";break;
    case 8: definition+=" DATETIME";break;
    case 10: definition+=length>0?" VARCHAR("+QString::number(length)+")":QString(" TEXT");break;
    case 11: definition+=" BLOB";break;
    case 12: definition+=" TEXT";break;
    default: return false;
    }
    definitions<<definition;
    return true;
}

bool transaction(Database *db,const char *op,Object *name) {
    auto sql=QString(op)+" TRANSACTION";
    auto token=str(name);
    if (!token.isEmpty()) sql+=' '+quoted(token);
    return db->conn->run(sql);
}

template<typename T> T fieldAs(Cursor *cursor,const void *selector,i32 type,quint8 *success,i32 target) {
    T value{};
    auto ok=cursor->read(selector,type,&value,target);
    if (success) *success=ok;
    return value;
}
} // namespace

extern "C" {
Object *e_sqlite_db_new() {return new Database;}
Object *e_sqlite_table_new() {return new Table;}
Object *e_sqlite_dataset_new() {return new Dataset;}

i32 e_sqlite_db_opened(Database *db) {return db->conn->handle!=nullptr;}
i32 e_sqlite_db_open(Database *db,Object *filename,i32 create) {
    if (!db->conn->close()) return false;
    // Old cursors must not silently start addressing the next database.
    db->conn=std::make_shared<Connection>();
    return db->conn->open(str(filename),create);
}
i32 e_sqlite_db_close(Database *db) {return db->conn->close();}
i32 e_sqlite_exec(Database *db,Object *sql) {return db->conn->run(str(sql),{},nullptr,true);}
Object *e_sqlite_query(Database *db,Object *sql) {
    auto dataset=new Dataset;
    dataset->setSql(str(sql),db);
    return dataset;
}
i32 e_sqlite_timeout(Database *db,i32 seconds) {
    auto &c=*db->conn;
    if (!c.ready()) return false;
    int ms=int(qBound<i64>(0,i64(seconds)*1000,std::numeric_limits<int>::max()));
    return c.status(sqlite3_busy_timeout(c.handle,ms));
}
i32 e_sqlite_error_code(Database *db) {return db->conn->code;}
Object *e_sqlite_error_text(Database *db) {return text(db->conn->message);}
i64 e_sqlite_last_id(Database *db) {
    return db->conn->ready()?sqlite3_last_insert_rowid(db->conn->handle):0;
}
i32 e_sqlite_begin(Database *db,Object *name) {return transaction(db,"BEGIN",name);}
i32 e_sqlite_commit(Database *db,Object *name) {return transaction(db,"COMMIT",name);}
i32 e_sqlite_rollback(Database *db,Object *name) {return transaction(db,"ROLLBACK",name);}
i32 e_sqlite_exists(Database *db,Object *name) {return !schema(*db->conn,str(name)).isEmpty();}
Object *e_sqlite_tables(Database *db,i32 tables,i32 views,i32 temporary) {
    QStringList names;
    Grid result;
    auto filter=QString(" WHERE ((?1 AND type='table') OR (?2 AND type='view')) AND name NOT GLOB 'sqlite_*'");
    auto sql="SELECT name FROM sqlite_master"+filter;
    if (temporary) sql+=" UNION ALL SELECT name FROM sqlite_temp_master"+filter;
    if (db->conn->run(sql,{tables,views},&result))
        for (const auto &row:std::as_const(result.rows)) names<<row.first().toString();
    return strings(names);
}
Object *e_sqlite_contents(Database *db,Object *name,i32 header) {
    Grid grid;
    if (!db->conn->run("SELECT * FROM "+quoted(str(name)),{},&grid)) return strings();
    return grid.contents(header);
}
Object *e_sqlite_schema(Database *db,Object *name) {
    return text(schema(*db->conn,str(name)).value(1).toString());
}
i32 e_sqlite_db_read(Database *db,Object *name,const void *selector,i32 type,Object *condition,
                     void *out,i32 outType) {
    auto sql="SELECT * FROM "+quoted(str(name));
    auto filter=str(condition).trimmed();
    if (!filter.isEmpty()) sql+=" WHERE ("+filter+")";
    Grid result;
    auto &c=*db->conn;
    if (!c.run(sql+" LIMIT 1",{},&result) || result.rows.isEmpty()) return false;
    int index=indexOf(result.fields,selector,type);
    if (index<0) return c.status(SQLITE_RANGE,"无效的字段名称或位置");
    if (!writeValue(out,outType,result.rows.first().at(index)))
        return c.status(SQLITE_MISMATCH,"字段值类型转换失败");
    return true;
}
i32 e_sqlite_create(Database *db,Object *name,Object *fields,i32 array) {
    QStringList definitions;
    auto invalid=[&]{return db->conn->status(SQLITE_MISMATCH,"无效的字段信息");};
    if (array) {
        auto items=static_cast<Array *>(fields);
        if (!items || items->data.empty()) return invalid();
        for (auto &item:items->data) if (!addField(definitions,item.object)) return invalid();
    } else if (!addField(definitions,fields)) return invalid();
    return db->conn->run("CREATE TABLE "+quoted(str(name))+" ("+definitions.join(',')+")");
}
i32 e_sqlite_drop(Database *db,Object *name) {return db->conn->run("DROP TABLE "+quoted(str(name)));}
i32 e_sqlite_clear(Database *db,Object *name) {return db->conn->run("DELETE FROM "+quoted(str(name)));}
i32 e_sqlite_vacuum(Database *db) {return db->conn->run("VACUUM");}

i32 e_sqlite_table_open(Table *t,Object *name,Database *db) {return t->open(str(name),db);}
i32 e_sqlite_table_close(Table *t) {t->close();return true;}
i32 e_sqlite_first(Table *t) {return t->move(1);}
i32 e_sqlite_last(Table *t) {return t->sync() && t->move(t->grid.rows.size());}
i32 e_sqlite_previous(Table *t) {return t->move(i64(t->position)-1);}
i32 e_sqlite_skip(Table *t,i32 delta) {return t->move(i64(t->position)+delta);}
i32 e_sqlite_goto(Table *t,i32 position) {return t->move(position);}
i32 e_sqlite_edit(Table *t) {
    if (!t->identify()) return false;
    t->mode=Table::Editing;
    return true;
}
i32 e_sqlite_insert(Table *t) {
    if (!t->opened() || t->mode!=Table::Idle) return false;
    t->mode=Table::Adding;
    return true;
}
i32 e_sqlite_delete(Table *t) {return t->remove();}
i32 e_sqlite_post(Table *t) {return t->post();}
i32 e_sqlite_cancel(Table *t) {
    if (!t->opened() || t->mode==Table::Idle) return false;
    t->resetEdit();
    return true;
}
i32 e_sqlite_refresh(Table *t) {return t->refresh();}
i32 e_sqlite_locate(Table *t,Object *condition) {return t->locate(str(condition));}
i32 e_sqlite_write(Table *t,const void *selector,i32 type,const void *slot,i32 valueType) {
    if (!t->opened() || t->mode==Table::Idle) return false;
    int index=indexOf(t->grid.fields,selector,type);
    if (index<0) return t->conn->status(SQLITE_RANGE,"无效的字段名称或位置");
    t->changes[t->grid.fields.at(index)]=readValue(slot,valueType);
    return t->conn->status(SQLITE_OK);
}
Object *e_sqlite_name(Table *t) {return text(t->opened()?t->name:QString{});}
i32 e_sqlite_position(Table *t) {return t->opened()?t->position:0;}
Object *e_sqlite_table_contents(Table *t,i32 header) {
    return t->sync()?t->grid.contents(header):strings();
}

i32 e_sqlite_set_sql(Dataset *d,Object *sql,Database *db) {return d->setSql(str(sql),db);}
i32 e_sqlite_parameter_count(Dataset *d) {return d->parameters.size();}
Object *e_sqlite_parameters(Dataset *d) {return strings(d->parameters);}
i32 e_sqlite_bind(Dataset *d,const void *selector,i32 type,const void *slot,i32 valueType) {
    if (!d->conn || !d->conn->ready()) return false;
    int index=indexOf(d->parameters,selector,type);
    if (index<0) return d->conn->status(SQLITE_RANGE,"无效的 SQL 参数名称或位置");
    d->values[index]=readValue(slot,valueType);
    return d->conn->status(SQLITE_OK);
}
i32 e_sqlite_dataset_open(Dataset *d) {return d->open();}
i32 e_sqlite_dataset_close(Dataset *d) {d->close();return true;}
Object *e_sqlite_dataset_contents(Dataset *d,i32 header) {
    if (!d->opened()) return strings();
    d->position=0;
    return d->grid.contents(header);
}

i32 e_sqlite_opened(Cursor *c) {return c->opened();}
i32 e_sqlite_next(Cursor *c) {return c->move(i64(c->position)+1);}
i32 e_sqlite_bof(Cursor *c) {return c->sync() && (c->grid.rows.isEmpty() || c->position==0);}
i32 e_sqlite_eof(Cursor *c) {return c->sync() && (c->grid.rows.isEmpty() || c->position>c->grid.rows.size());}
i32 e_sqlite_count(Cursor *c) {return c->count();}
i32 e_sqlite_field_count(Cursor *c) {return c->sync()?c->grid.fields.size():0;}
Object *e_sqlite_fields(Cursor *c) {return c->sync()?strings(c->grid.fields):strings();}
i32 e_sqlite_read(Cursor *c,const void *sel,i32 type,void *out,i32 outType) {
    return c->read(sel,type,out,outType);
}
Object *e_sqlite_text(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<Object *>(c,sel,type,ok,ir::Text);
}
Object *e_sqlite_binary(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<Object *>(c,sel,type,ok,ir::Binary);
}
i32 e_sqlite_int(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<i32>(c,sel,type,ok,ir::Int);
}
i64 e_sqlite_long(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<i64>(c,sel,type,ok,ir::Long);
}
qint16 e_sqlite_short(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<qint16>(c,sel,type,ok,ir::Short);
}
quint8 e_sqlite_byte(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<quint8>(c,sel,type,ok,ir::Byte);
}
i32 e_sqlite_bool(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<quint8>(c,sel,type,ok,ir::Bool);
}
float e_sqlite_float(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<float>(c,sel,type,ok,ir::Float);
}
double e_sqlite_double(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<double>(c,sel,type,ok,ir::Real);
}
double e_sqlite_date(Cursor *c,const void *sel,i32 type,quint8 *ok) {
    return fieldAs<double>(c,sel,type,ok,ir::Date);
}
} // extern "C"
