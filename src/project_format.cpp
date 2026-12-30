#include "wire.hpp"

namespace e {
namespace {
// The compiler and the legacy writer always see named fields. A positional
// row exists only on disk, inside a known table in 原格式. All four kinds
// of variables (including parameters and members) use the same columns.
struct Table {
    Str name;
    QStringList fields;
    QVector<QJsonValue> defaults; // after the first two required columns
    QMap<Str,const Table *> children{};
};
const Table variables{"变量",{"编号","名称","标志","数组"},{0,""}};
const Table constants{"常量资源",{"编号","名称","标志"},{0}};
const Table imports{"DLL命令",{"编号","名称","标志","参数"},{0,List{}},{{"参数",&variables}}};
const Table types{"数据类型",{"编号","名称","标志","成员"},{0,List{}},{{"成员",&variables}}};
const Table methods{"子程序",{"编号","名称","标志","参数","变量","行属性","所属"},
                    {0,List{},List{},QJsonValue::Null,QJsonValue::Null},{{"参数",&variables},{"变量",&variables}}};
const Table units{"程序集",{"编号","名称","文件","子程序","变量","基类","窗口","方法顺序"},
                  {"",List{},List{},0,0,QJsonValue::Null},{{"子程序",&methods},{"变量",&variables}}};
const Table patches{"修正",{"输入","长度","差异"},{List{}}};
const QStringList patchFields{"索引","块","命令引用","变量引用","常量引用","指令"};
const QMap<Str,const Table *> groups{{"全局变量",&variables},{constants.name,&constants},
    {imports.name,&imports},{types.name,&types},{units.name,&units}};

Json columns() {
    Json result;
    for(auto table:{&variables,&constants,&imports,&types,&methods,&units,&patches})
        result[table->name]=List::fromStringList(table->fields);
    return result;
}
bool number(const QJsonValue &v) {
    const auto n=v.toDouble(-1);
    return n>=0 && n<=0xffffffffu && n==Id(n);
}
bool valid(const Str &key,const QJsonValue &value) {
    if(key=="名称" || key=="数组" || key=="输入" || key=="文件" || key=="方法顺序") return value.isString();
    if(key=="参数" || key=="成员" || key=="变量" || key=="差异" || key=="子程序") return value.isArray();
    if(key=="行属性") return value.isArray() || value.isNull();
    return number(value);
}
QJsonValue fallback(const Table &table,int i,const QJsonValue &owner,const List &row) {
    const auto &key=table.fields[i];
    if(key=="所属") return owner;
    if(key=="方法顺序") {
        // The normal order duplicates the method identifiers. A missing,
        // duplicated or differently ordered binary list stays explicit.
        Bytes order;
        for(const auto &method:row.at(table.fields.indexOf("子程序")).toArray()) {
            auto id=method.isArray()?method.toArray().at(0):method.toObject().value("编号");
            if(!number(id)) return QJsonValue::Undefined;
            order+=wire::dword(Id(id.toDouble()));
        }
        return wire::bin(order);
    }
    return table.defaults.at(i-2);
}
QJsonValue pack(const Table &table,const Json &record,const QJsonValue &owner) {
    // Unusual old records (notably missing fields) retain their exact shape.
    // Absence, null, the empty string and zero are not interchangeable.
    List row;
    // Treat nested JSON as immutable. Qt 5.15.2 can modify the parent
    // object when take() is used on an implicitly shared child object.
    for(const auto &key:table.fields) {
        const auto value=record.value(key);
        if(!valid(key,value)) return record;
        row.append(value);
    }
    while(row.size()>2 && row.last()==fallback(table,row.size()-1,owner,row)) row.removeLast();
    // None of the positional fields is an object. This keeps rarely used
    // extensions named without forcing placeholder cells in every row.
    if(record.size()>table.fields.size()) {
        Json extra;
        for(auto it=record.constBegin();it!=record.constEnd();++it)
            if(!table.fields.contains(it.key())) extra.insert(it.key(),it.value());
        row.append(extra);
    }
    return row;
}
Json unpack(const Table &table,const List &row,const QJsonValue &owner,int position) {
    Json record;
    int count=row.size();
    if(count && row.last().isObject()) record=row.at(--count).toObject();
    auto error=[&] {fail(Str("工程原格式的%1表第 %2 行无效").arg(table.name).arg(position));};
    if(count<2 || count>table.fields.size()) error();
    for(int i=0;i<table.fields.size();++i) {
        const auto &key=table.fields[i];
        const auto value=i<count?row.at(i):fallback(table,i,owner,row);
        if(record.contains(key) || !valid(key,value)) error();
        record[key]=value;
    }
    return record;
}

enum class Mode { Write, Read };
void convert(Json &parent,const Str &key,const Table &table,Mode mode) {
    if(!parent.contains(key)) return;
    const auto source=parent.value(key);
    require(source.isArray(),"工程原格式的 "+key+" 应为数组");
    const auto rows=source.toArray();
    if(rows.isEmpty()) return;
    const auto owner=parent.value("编号");
    List result;
    for(int i=0;i<rows.size();++i) {
        const auto row=rows.at(i);
        // A named row is an untouched v1 record, including its descendants.
        if(mode==Mode::Read && row.isObject()) {result.append(row);continue;}
        require(mode==Mode::Write?row.isObject():row.isArray(),
                Str("工程原格式的%1表第 %2 行无效").arg(key).arg(i+1));
        auto record=mode==Mode::Read?unpack(table,row.toArray(),owner,i+1):row.toObject();
        bool keepOriginal=false;
        for(auto it=table.children.cbegin();it!=table.children.cend();++it)
            convert(record,it.key(),*it.value(),mode);
        if(&table==&methods) {
            for(const auto &field:patchFields) {
                const auto value=record.value(field);
                if(mode==Mode::Write && value.isObject())
                    record[field]=pack(patches,value.toObject(),{});
                else if(mode==Mode::Read && value.isArray())
                    record[field]=unpack(patches,value.toArray(),{},i+1);
                else if(mode==Mode::Write && value.isArray()) keepOriginal=true;
            }
        }
        if(mode==Mode::Read) result.append(record);
        else {
            const auto packed=pack(table,record,owner);
            result.append(!keepOriginal && packed.isArray()?packed:row);
        }
    }
    parent[key]=result;
}
void convertLayout(Json &layout,Mode mode) {
    for(auto it=groups.cbegin();it!=groups.cend();++it)
        convert(layout,it.key(),*it.value(),mode);
}

// Use Qt's JSON encoder for all strings and numbers, including embedded
// newlines and quotes. Keep the editable configuration above the layout.
Bytes compact(const QJsonValue &value) {
    auto bytes=QJsonDocument(List{value}).toJson(QJsonDocument::Compact);
    return bytes.mid(1,bytes.size()-2);
}
class Writer {
    enum Section { Index, Layout, Columns, Reference, Interface };
    Bytes out;
    void line(int depth) {out+='\n';out+=Bytes(depth*2,' ');}
    void object(const Json &obj,int depth,Section section,const QStringList &first={},const QStringList &last={}) {
        auto names=obj.keys();
        for(auto it=first.crbegin();it!=first.crend();++it)
            if(names.removeOne(*it)) names.prepend(*it);
        for(const auto &key:last) if(names.removeOne(key)) names.append(key);
        out+='{';
        for(int i=0;i<names.size();++i) {
            if(i) out+=',';
            line(depth+1);
            const auto &key=names[i];
            out+=compact(key);out+=": ";
            const auto value=obj.value(key);
            if(section==Index && key=="原格式")
                object(value.toObject(),depth+1,Layout,{"列","全局变量","数据类型","DLL命令","常量资源","程序集"});
            else if(section==Layout && key=="列") object(value.toObject(),depth+1,Columns);
            else if(section==Reference && key=="接口" && value.isObject())
                object(value.toObject(),depth+1,Interface);
            else if(section!=Columns && value.isArray() && !value.toArray().isEmpty())
                array(value.toArray(),depth+1,section,key);
            else out+=compact(value);
        }
        if(!names.isEmpty()) line(depth);
        out+='}';
    }
    // Give each parameter, field and local its own diff line, even when
    // its parent also carries long binary compatibility information.
    void record(const List &row,int depth,const Table &table) {
        out+='[';
        for(int i=0;i<row.size();++i) {
            if(i) out+=", ";
            const auto value=row.at(i);
            auto nested=table.children.value(table.fields.value(i));
            if(nested && value.isArray() && !value.toArray().isEmpty()) {
                const auto children=value.toArray();
                out+='[';
                for(int j=0;j<children.size();++j) {
                    if(j) out+=',';
                    line(depth+1);
                    const auto child=children.at(j);
                    if(child.isArray()) record(child.toArray(),depth+1,*nested);
                    else out+=compact(child);
                }
                line(depth);out+=']';
            } else out+=compact(value);
        }
        out+=']';
    }
    void array(const List &items,int depth,Section section,const Str &key) {
        const auto table=section==Layout?groups.value(key):nullptr;
        out+='[';
        for(int i=0;i<items.size();++i) {
            if(i) out+=',';
            line(depth+1);
            const auto item=items.at(i);
            if(section==Index && key=="模块" && item.isObject())
                object(item.toObject(),depth+1,Reference,{"名称","路径"},{"接口"});
            else if(table && item.isArray()) record(item.toArray(),depth+1,*table);
            else out+=compact(item);
        }
        line(depth);out+=']';
    }
public:
    Bytes write(const Json &index) {
        object(index,0,Index,{"格式","版本","名称","类型","模块名称","初始化子程序","宏定义","源码","窗口",
                        "支持库","源码支持库","资源","模块"},{"原格式"});
        out+='\n';
        return out;
    }
};
}

Bytes projectText(const Json &index) {
    auto layout=index.value("原格式").toObject();
    if(layout.isEmpty() || layout.contains("列")) return dump(index);
    convertLayout(layout,Mode::Write);
    layout["列"]=columns();
    auto disk=index;
    disk["版本"]=2;
    disk["原格式"]=layout;
    return Writer().write(disk);
}
Json readProjectIndex(const Bytes &bytes) {
    auto index=json(bytes);
    require(index.value("格式")=="易工程","不支持的工程格式或版本");
    if(index.value("版本")==1) return index;
    require(index.value("版本")==2,"不支持的工程格式或版本");
    auto layout=index.value("原格式").toObject();
    require(layout.value("列")==columns(),"工程原格式列定义缺失或不匹配");
    layout.remove("列");
    convertLayout(layout,Mode::Read);
    index["原格式"]=layout;
    index["版本"]=1;
    return index;
}
}
