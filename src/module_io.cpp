#include "legacy.hpp"
#include "dependencies.hpp"
#include <QDateTime>

namespace e::legacy {
namespace {
Str pathName(const Str &file,const Json &ref) {
    auto path=ref["路径"].toString();
    if(path.startsWith('$')) return path;
    auto installed=libraryPath(file);
    auto info=QFileInfo(file);
    if(!installed.isEmpty() && info.canonicalPath()==QFileInfo(installed+"/../ecom").canonicalFilePath()) return "$"+info.fileName();
    // Portable projects keep the module next to the original program or in
    // a subdirectory. Paths are written using the Windows separator.
    if(path.isEmpty() || path.startsWith('/') || path.startsWith("../")) return info.fileName();
    return path.replace('/','\\');
}
Bytes fileStamp(const Str &file) {
    auto info=QFileInfo(file);
    quint64 time=(info.lastModified().toMSecsSinceEpoch()+11644473600000LL)*10000;
    return dword(info.size())+dword(time)+dword(time>>32)+dword(0);
}
int findRecord(const List &order,int tag) {
    for(int i=0;i<order.size();++i) if(order[i].toObject()["段"].toInt()==tag) return i;
    return -1;
}
void updateRecord(List &order,int tag,const Bytes &content) {
    int i=findRecord(order,tag);
    if(i<0) {
        if(content.isEmpty()) return;
        auto after=tag==11?findRecord(order,12):-1;
        if(after<0) after=findRecord(order,8);
        i=after>=0?after+1:order.size()-1;
        order.insert(i,Json{{"段",tag}});
    }
    auto record=order.at(i).toObject();
    record["内容"]=bin(content);order[i]=record;
}
}
void ModuleImports::declare(Project &p,Source &src) {
    auto refs=p.index.value("模块").toArray();
    bool fresh=false;
    for(auto value:refs) if(!value.toObject().contains("原路径")) fresh=true;
    if(!fresh) return;
    auto deps=Dependencies::inspect(p);
    require(deps.legacyErrors.isEmpty(),deps.legacyErrors.join("\n"));
    QMap<Str,int> count;
    for(auto &line:src.declarations) {
        auto table=declarationTable(line.directive);
        if(!table.isEmpty()) ++count[table];
    }
    for(auto &dep:deps.items) {
        if(dep.kind!=DependencyKind::Module || !dep.owner.isEmpty()) continue;
        auto ref=refs.at(dep.key.toInt()).toObject();
        if(ref.contains("原路径")) continue;
        require(!dep.missing(),dep.problem);
        auto it=std::find_if(deps.modules.cbegin(),deps.modules.cend(),[&](const auto &m){return m.path==dep.path;});
        require(it!=deps.modules.cend(),"易模块未定位 "+dep.name);
        auto &project=it->project;
        auto module=Source::parse(project);
        Pending record;
        record.title=project.index.value("模块名称").toString(dep.name);
        record.path=pathName(dep.path,ref);
        record.stamp=fileStamp(dep.path);
        Unit plain;
        plain.head=splitLine(".程序集 __HIDDEN_TEMP_MOD__",1,dep.name);
        auto append=[&](Unit &u) {
            record.units<<src.units.size();
            stubs.insert(src.units.size());src.units<<u;
        };
        Str child;
        for(const auto &d:module.declarations) {
            if(!child.isEmpty() && d.directive==child) {
                src.declarations<<d;
                continue;
            }
            child.clear();
            auto table=declarationTable(d.directive);
            if(table.isEmpty()) continue;
            int visibility=d.directive=="数据类型"?1:d.directive=="DLL命令"?4:2;
            if(!d.fields.value(visibility).contains("公开")) continue;
            auto item=d;
            // Imported types retain their public flag. The other record
            // kinds have distinct forwarding flags in the legacy tables.
            if(d.directive!="数据类型") item.fields[visibility].clear();
            if(d.directive=="数据类型") child="成员";
            if(d.directive=="DLL命令") child="参数";
            if(d.directive=="图片" || d.directive=="声音") {
                auto path=unfield(item.fields.value(1));
                require(project.paths("资源").contains(path),"易模块缺少资源 "+path);
                auto info=QFileInfo(path);
                auto dest=p.uniquePath("资源",info.completeBaseName(),"."+info.suffix());
                p.add("资源",dest,project.files.value(path));
                item.fields[1]=quote(dest);
            }
            record.declarations[table]<<count[table]++;
            src.declarations<<item;
        }
        for(auto &unit:module.units) {
            bool cls=unit.head.directive=="类";
            if(cls && !unit.head.fields.value(2).contains("公开")) continue;
            Unit klass;klass.head=unit.head;
            if(cls) klass.head.fields[2].clear();
            for(auto &method:unit.methods) {
                if(!method.head.fields.value(2).contains("公开")) continue;
                Method stub;
                stub.head=method.head;
                if(!cls) stub.head.fields[2].clear();
                stub.params=method.params;
                stub.body.append(splitLine({},0,dep.name));
                (cls?klass:plain).methods<<stub;
            }
            if(cls) append(klass);
        }
        if(!plain.methods.isEmpty()) append(plain);
        require(!record.units.isEmpty() || !record.declarations.isEmpty(),"易模块没有可供原格式引用的公开声明 "+dep.name);
        added<<record;
    }
}
void ModuleImports::markDeclarations(Json &layout) const {
    if(added.isEmpty()) return;
    const QMap<Str,int> flags{{"全局变量",0x200},{"DLL命令",4},{"常量资源",4}};
    for(auto it=flags.cbegin();it!=flags.cend();++it) {
        auto records=layout.take(it.key()).toArray();
        for(const auto &module:added) for(int i:module.declarations.value(it.key())) {
            auto entry=records.at(i).toObject();
            entry["标志"]=entry["标志"].toInt()|it.value();
            records[i]=entry;
        }
        layout[it.key()]=records;
    }
}
void ModuleImports::sections(List &order,const Source &src,const State &st,const List &originalUnits) const {
    auto units=st.layout["程序集"].toArray();
    if(!added.isEmpty()) {
        int index=findRecord(order,12);
        Bytes old=index<0?Bytes{}:bytes(order[index].toObject()["内容"]);
        Id count=old.size()>=4?qFromLittleEndian<Id>(old.constData()):0;
        Bytes data=dword(count+added.size())+old.mid(4);
        for(auto &record:added) {
            QVector<Id> first,length;
            auto range=[&](Id n) {
                if(!first.isEmpty() && first.last()+length.last()==n) ++length.last();
                else {first<<n;length<<1;}
            };
            for(auto table:{"数据类型","全局变量","DLL命令","常量资源"}) {
                auto records=st.layout[table].toArray();
                for(auto i:record.declarations.value(table)) range(id(records.at(i).toObject()["编号"]));
            }
            for(auto i:record.units) range(id(units[i].toObject()["编号"]));
            for(auto i:record.units) for(auto m:units[i].toObject()["子程序"].toArray()) range(id(m.toObject()["编号"]));
            data+=dword(2)+record.stamp+string(record.title)+string(record.path)+blob(pack(first))+blob(pack(length));
        }
        updateRecord(order,12,data);
    }
    // Preserve auxiliary rows byte-for-byte unless a known declaration
    // changed. Old projects can include unknown IDs, zeroes or duplicates.
    QSet<Id> removed;
    for(auto row:originalUnits) {
        const auto unit=row.toObject();
        // A new source project may store only method folding preferences.
        // Such a unit has no previous class ID to remove.
        if(row.isObject() && !unit.contains("编号")) continue;
        auto n=id(unit["编号"]);
        if((n>>24)==0x49) removed.insert(n);
    }
    QMap<Id,Id> flags,changed;
    QVector<QPair<Id,Id>> sequence;
    int index=findRecord(order,11);
    if(index>=0) {
        Reader in(bytes(order[index].toObject()["内容"]));
        if(in.left()%8) return;
        while(in.left()) {
            auto n=in.u32(),value=in.u32();
            sequence.append({n,value});
            flags[n]|=value;
        }
    }
    Bytes extra;
    for(int i=0;i<units.size();++i) {
        auto n=id(units[i].toObject()["编号"]);
        removed.remove(n);
        auto value=flags.value(n);
        if(src.units[i].head.directive=="类") {
            value&=~1u;
            if(src.units[i].head.fields.value(2).contains("公开")) value|=1;
        }
        if(stubs.contains(i)) value|=2;
        if(!flags.contains(n)) {
            if(value) extra+=dword(n)+dword(value);
        } else if(value!=flags.value(n)) changed[n]=value;
    }
    Bytes data;
    for(auto row:sequence) {
        auto n=row.first,value=row.second;
        if(removed.contains(n)) continue;
        if(changed.contains(n)) {
            auto mask=flags.value(n)^changed.value(n);
            value=(value&~mask)|(changed.value(n)&mask);
            if(!value) continue;
        }
        data+=dword(n)+dword(value);
    }
    updateRecord(order,11,data+extra);
}
} // namespace e::legacy
