#include "legacy.hpp"
#include <array>

namespace e::legacy {
namespace {
Str extension(const Bytes &b) {
    if(b.startsWith("BM")) return ".bmp";
    if(b.startsWith("\x89PNG\r\n\x1a\n")) return ".png";
    if(b.startsWith("GIF87a") || b.startsWith("GIF89a")) return ".gif";
    if(b.startsWith("\xff\xd8\xff")) return ".jpg";
    if(b.startsWith("RIFF") && b.mid(8,4)=="WAVE") return ".wav";
    if(b.startsWith("MThd")) return ".mid";
    if(b.startsWith("ID3")) return ".mp3";
    if(b.startsWith(Bytes("\0\0\1\0",4)) && b.size()>22) return ".ico";
    return ".bin";
}
Id at(const Bytes &b,int i) {
    require(i>=0 && i<=b.size()-4,"窗口属性长度无效");
    return qFromLittleEndian<Id>(b.constData()+i);
}

// Serialized control data is private to each library. Preserve unrecognised
// fields in sequence. Only split length-prefixed payloads with known layouts.
List parts(Project &p,const Str &name,const Bytes &data) {
    List output;
    int prev=0;
    for(int i=0; i+16<=data.size(); ++i) {
        Id n=at(data,i);
        if(n<12 || n>Id(data.size()-i-4)) continue;
        auto kind=extension(data.mid(i+4,qMin(32,int(n))));
        if(kind==".bin") continue;
        if(kind==".ico" && (n<40 || at(data,i+22)>=n || at(data,i+18)>n || !at(data,i+18))) continue;
        if(kind==".bmp" && at(data,i+6)!=n) continue;
        if(i>prev) output.append(bin(data.mid(prev,i-prev)));
        auto path=addResource(p,name,data.mid(i+4,n));
        output.append(Json{{"资源",path}});
        prev=i+4+n;
        i=prev-1;
    }
    if(prev<data.size()) output.append(bin(data.mid(prev)));
    return output;
}
Bytes join(const Project &p,const List &list) {
    Bytes b;
    for(auto v:list) {
        if(v.isString()) b+=bytes(v);
        else {
            auto ref=v.toObject()["资源"].toString();
            require(p.files.contains(ref),"找不到组件资源 "+ref);
            b+=blob(p.files[ref]);
        }
    }
    return b;
}

int caption(const Bytes &q,Id type) {
    if(q.size()<=77 || (type>>16)!=1) return -1;
    int kind=type&65535;
    int trail;
    switch(kind) {
        case 1:trail=4;break;
        case 10:trail=8;break;
        case 11:case 9:case 12:case 13:trail=0;break;
        case 5:trail=0;break;
        default:return -1;
    }
    int end=q.size()-trail;
    for(int i=qMax(77,end-65540);i+4<=end;++i) {
        int n=end-i-4;
        if(at(q,i)!=Id(n)) continue;
        auto data=q.mid(i+4,n);
        if(kind==5 && data.endsWith('\0')) data.chop(1);
        if(data.contains('\0') || toGb(gb(data))!=data) continue;
        return i;
    }
    return -1;
}

Json control(State &st, Project &p, Id id, const Bytes &payload, const Str &window, Id unit) {
    Reader r(payload);
    auto type=r.u32();
    auto header=r.take(20);
    auto rawName=r.zero(), rawDoc=r.zero();
    auto name=gb(rawName);
    if(id>>24==6 && name.isEmpty()) name=window;
    if(id>>24!=6) name=st.names.define(id,name,unit,type);
    auto kind=st.names.type(type);
    Json c{{"编号",double(id)},{"类型",kind},{"名称",name},{"备注",gb(rawDoc)}};
    Json layout{{"类型号",double(type)}};
    if(rawName.isEmpty()) layout["匿名"]=true;
    if(header!=Bytes(20,0)) layout["头"]=bin(header);
    if(toGb(gb(rawName))!=rawName) layout["名称原值"]=bin(rawName);
    if(toGb(gb(rawDoc))!=rawDoc) layout["备注原值"]=bin(rawDoc);
    auto q=r.take(r.left());
    if(id>>24==0x26 || q.size()<20) {
        layout["菜单"]=bin(q);
        if(id>>24==0x26 && q.size()>=13) {
            int end=q.indexOf('\0',12);
            if(end>=12) c["标题"]=gb(q.mid(12,end-12));
        }
    } else {
        layout["句柄"]=bin(q.left(4));
        c["左边"]=qint32(at(q,4));
        c["顶边"]=qint32(at(q,8));
        c["宽度"]=qint32(at(q,12));
        c["高度"]=qint32(at(q,16));
        int i=caption(q,type);
        auto textKey=type==0x10005?"内容":"标题";
        if(i>=0) {
            int n=int(at(q,i));
            auto data=q.mid(i+4,n);
            if(data.endsWith('\0')) { data.chop(1);layout["尾零"]=true; }
            c[textKey]=gb(data);
            layout["前"]=parts(p,window+"_"+name,q.mid(20,i-20));
            layout["后"]=parts(p,window+"_"+name,q.mid(i+4+n));
        } else {
            c[textKey]=type==0x1000b?"按钮":"";
            layout["属性"]=parts(p,window+"_"+name,q.mid(20));
        }
    }
    c["原格式"]=layout;
    return c;
}

Bytes standardProps(Id type,const Str &text) {
    Bytes props;
    switch(type) {
        case 0x10001:
            props=pack({5,2,1,0xff000000,0,0,1,1,1,0,0,1,0,0,1,0,0,0,0,0,0,0});
            return props+string(text)+dword(0);
        case 0x1000b: return pack({1,0,1,1,0,0})+string(text);
        case 0x1000a: return pack({2,0,8,0,0x808080,0xffffff,0x808080,0,0xff000000,1,0,
                            0x808080,0xffffff,0x808080,1,1,0,0,0})+string(text)+dword(0)+dword(0);
        case 0x10005: return pack({1,1,0,0xffffff,1,0,0,0,0,0,42,0})+
                word(0)+pack({0,100,0,0,0})+blob(zstr(text));
        default:fail("该组件尚不支持写入标题");
    }
}
Bytes emitControl(const State &st,const Project &p,const Json &c,bool main) {
    const auto meta=c["原格式"].toObject();
    Id type=meta.contains("类型号")?id(meta["类型号"]):st.names.findType(c["类型"].toString());
    require(st.names.type(type)==c["类型"].toString(),"更改组件类型需要新建组件");
    auto name=c["名称"].toString();
    auto rawName=(main || meta["匿名"].toBool())?Str{}:physicalName(name,id(c["编号"]));
    auto head=bytes(meta["头"]).leftJustified(20,'\0');
    auto doc=c["备注"].toString();
    auto getZ=[&](const Str &key,const Str &s) {
        if(meta.contains(key) && gb(bytes(meta[key]))==s) return bytes(meta[key])+'\0';
        return zstr(s);
    };
    Bytes b=dword(type)+head+getZ("名称原值",rawName)+getZ("备注原值",doc);
    auto title=c[type==0x10005?"内容":"标题"].toString();
    if(meta.contains("菜单")) {
        Bytes data=bytes(meta["菜单"]);
        int end=data.indexOf('\0',12);
        if(c.contains("标题") && end>=12 && title!=gb(data.mid(12,end-12)))
            data.replace(12,end-12,toGb(title));
        return b+data;
    }
    b+=bytes(meta["句柄"]).leftJustified(4,'\0');
    for(auto key:{"左边","顶边","宽度","高度"}) b+=dword(c[key].toInt());
    if(meta.contains("前")) {
        auto data=toGb(title);
        if(meta["尾零"].toBool()) data+='\0';
        return b+join(p,meta["前"].toArray())+blob(data)+join(p,meta["后"].toArray());
    }
    auto props=join(p,meta["属性"].toArray());
    if(meta.isEmpty()) {
        props=Bytes(57,0);
        props.replace(12,4,dword(4));
        props[25]=type==0x1000b || type==0x10005?5:1;
    }
    Str original=type==0x1000b?"按钮":"";
    if(title!=original) {
        require(props.size()==57, "尚未识别该组件的标题字段 "+name);
        props+=standardProps(type,title);
    }
    return b+props;
}
}
Str addResource(Project &project,const Str &name,const Bytes &data) {
    auto file=project.uniquePath("资源",name,extension(data));
    project.add("资源",file,data);
    return file;
}
void readForms(State &st,Project &p,Reader &r) {
    Directory dir(r);
    st.layout["窗口指针"]=bin(dir.pointers);
    for(auto wid:dir.ids) {
        ++st.stats.windows;
        auto raw=r.u32(),unit=r.u32();
        auto n=r.text(), doc=r.text();
        auto name=st.names.define(wid,n,unit,0x10001);
        List controls;
        Json form;
        for(auto &item:table(r)) {
            auto c=control(st,p,item.first,item.second,name,unit?unit:wid);
            if(item.first>>24==6 && form.isEmpty()) form=c;
            else {controls.append(c);++st.stats.controls;}
        }
        if(form.isEmpty()) form["无窗体"]=true;
        else {
            auto ctrl=id(form["编号"]);
            st.names.formOfUnit[unit]=ctrl;
            st.names.define(ctrl,"本窗口",unit,wid);
        }
        if(form["名称"].toString()!=name) form["窗体名"]=form["名称"];
        if(!form["备注"].toString().isEmpty()) form["窗体备注"]=form["备注"];
        form["窗口编号"]=double(wid);
        form["程序集编号"]=double(unit);
        form["程序集"]=unit?st.names.name(unit):Str{};
        form["原标志"]=double(raw);
        form["名称"]=name; form["备注"]=doc;
        form["组件"]=controls;
        p.add("窗口",p.uniquePath("窗口",name,".efrm"),dump(form));
    }
}
void registerForms(State &st,Project &p) {
    for(auto &path:p.paths("窗口")) {
        auto f=json(p.files[path]);
        auto name=f["名称"].toString();
        Id unit=f.contains("程序集编号")?id(f["程序集编号"]):st.names.find(f["程序集"].toString());
        if(!f.contains("窗口编号")) f["窗口编号"]=double(st.allocate(0x52));
        if(!f.contains("编号")) f["编号"]=double(0x06010000);
        if(!f.contains("类型")) f["类型"]="窗口";
        f["程序集编号"]=double(unit);
        st.names.define(id(f["窗口编号"]),name,unit,0x10001);
        if(!f["无窗体"].toBool()) {
            auto ctrl=id(f["编号"]);
            st.names.formOfUnit[unit]=ctrl;
            st.names.define(ctrl,"本窗口",unit,id(f["窗口编号"]));
        }
        List controls;
        for(auto value:f["组件"].toArray()) {
            Json c=value.toObject();
            if(!c.contains("编号")) c["编号"]=double(st.allocate(0x16));
            auto meta=c["原格式"].toObject();
            auto type=meta.contains("类型号")?id(meta["类型号"]):st.names.findType(c["类型"].toString());
            st.names.define(id(c["编号"]),c["名称"].toString(),unit?unit:id(f["窗口编号"]),type);
            controls.append(c);
        }
        f["组件"]=controls;
        p.files[path]=dump(f);
    }
}
Bytes writeForms(State &st,const Project &p) {
    QVector<Id> ids;
    Bytes data;
    for(auto &file:p.paths("窗口")) {
        Json f=json(p.files[file]);
        Id wid=id(f["窗口编号"]);
        ids<<wid;
        data+=dword(f.contains("原标志")?id(f["原标志"]):0)+dword(id(f["程序集编号"]));
        data+=string(physicalName(f["名称"].toString(),wid))+string(f["备注"].toString());
        Table controls;
        if(!f["无窗体"].toBool()) {
            f["备注"]=f["窗体备注"];
            if(f.contains("窗体名")) f["名称"]=f["窗体名"];
            controls.append({id(f["编号"]),emitControl(st,p,f,true)});
        }
        for(auto item:f["组件"].toArray()) {
            auto c=item.toObject();
            controls.append({id(c["编号"]),emitControl(st,p,c,false)});
        }
        data+=table(controls);
    }
    return Directory::write(ids,bytes(st.layout["窗口指针"]))+data;
}
} // namespace e::legacy
