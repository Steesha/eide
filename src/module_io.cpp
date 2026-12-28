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
    int type=0;
    for(auto &line:src.declarations) if(line.directive=="数据类型") ++type;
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
        bool exporting=false;
        for(auto &d:module.declarations) {
            if(d.directive=="数据类型") {
                exporting=d.fields.value(1).contains("公开");
                if(exporting) {
                    auto item=d;
                    item.fields[1].clear();
                    record.types<<type++;src.declarations<<item;
                }
            } else if(exporting && d.directive=="成员") src.declarations<<d;
            else exporting=false;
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
        require(!record.units.isEmpty() || !record.types.isEmpty(),"易模块没有可供原格式引用的公开声明 "+dep.name);
        added<<record;
    }
}
void ModuleImports::sections(List &order,const Source &src,const State &st) const {
    auto units=st.layout["程序集"].toArray();
    auto types=st.layout["数据类型"].toArray();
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
            for(auto i:record.types) range(id(types[i].toObject()["编号"]));
            for(auto i:record.units) range(id(units[i].toObject()["编号"]));
            for(auto i:record.units) for(auto m:units[i].toObject()["子程序"].toArray()) range(id(m.toObject()["编号"]));
            data+=dword(2)+record.stamp+string(record.title)+string(record.path)+blob(pack(first))+blob(pack(length));
        }
        updateRecord(order,12,data);
    }
    QMap<Id,Id> flags;
    QVector<Id> sequence;
    int index=findRecord(order,11);
    if(index>=0) {
        Reader in(bytes(order[index].toObject()["内容"]));
        if(in.left()%8) return;
        while(in.left()) {
            auto n=in.u32();sequence<<n;flags[n]=in.u32();
        }
    }
    for(int i=0;i<units.size();++i) {
        auto n=id(units[i].toObject()["编号"]);
        auto value=flags.value(n);
        if(src.units[i].head.directive=="类") {
            value&=~1u;
            if(src.units[i].head.fields.value(2).contains("公开")) value|=1;
        }
        if(stubs.contains(i)) value|=2;
        if(value && !flags.contains(n)) sequence<<n;
        flags[n]=value;
    }
    Bytes data;
    for(auto id:sequence) if(flags.value(id)) data+=dword(id)+dword(flags[id]);
    updateRecord(order,11,data);
}
} // namespace e::legacy
