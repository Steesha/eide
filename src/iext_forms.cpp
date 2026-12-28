#include "legacy.hpp"
#include "libs/iext_rows.hpp"

// The first extended controls library uses a fixed property block followed
// by independent length-prefixed objects. Keep old versions, private bits and
// unedited strings verbatim, including files with noncanonical GBK bytes.
namespace e::legacy {
namespace {
struct Format {
    QStringList keys;
    QVector<Id> defaults;
    QStringList blobs;
};
const Format *format(const Str &type) {
    static const Format tree{
        Str("边框 文本颜色 背景颜色 +显示加减框 +显示连线 +显示根部线 +允许编辑 +始终显示选择项 现行选中项 行高").split(' '),
        {1,0,0xffffff,1,1,0,0,0,0,0xffffffff},
        {"字体","图片组","项目"}};
    static const Format bar{
        Str("背景颜色 位置 +平面 +上边线 +列表方式 +允许多行 起始空白").split(' '),
        {0xff000000,0,1,1,0,1,0},
        {"字体","图片组","热点图片组","禁止图片组","工具条按钮"}};
    static const Format list{
        Str("边框 文本颜色 文本背景色 背景颜色 类型值 图标对齐方式 +自动排列图标 +标题自动换行 +无表头 "
            "+表头可单击 +整行选择 +显示表格线 +表列可拖动 +热点跟踪 +手形指针 +标注非热点 +标注热点 "
            "+允许编辑 排序方式 +是否有检查框 +平面滚动条 +单一选择 现行选中项 +始终显示选择项").split(' '),
        {1,0,0xffffff,0xffffff,0,0,1,1,0,1,0,0,0,0,1,1,1,0,0,0,0,1,0xffffffff,0},
        {"字体","表头图片组","图片组","报表列","状态图片组","表项"}};
    static const Format status{
        Str("背景颜色 位置 +尺寸调节器").split(' '),{0xff000000,0,1},{"字体","图片组","状态栏数据"}};
    if(type=="树型框") return &tree;
    if(type=="工具条") return &bar;
    if(type=="超级列表框") return &list;
    if(type=="状态条") return &status;
    return nullptr;
}
bool collection(const Str &key) {
    return key=="项目" || key=="表项" || key=="报表列" || key=="工具条按钮";
}
struct Block {
    Id version=1;
    QVector<Id> values;
    QMap<Str,Bytes> parts;
    Bytes extra;
    bool check=false;
    int states=2;
    bool parse(const Format &spec,const Bytes &data) {
        if(data.isEmpty()) {values=spec.defaults;return true;}
        try {
            Reader r(data);
            version=r.u32();
            if(version!=1 && !(version==0 && spec.blobs.contains("项目"))) return false;
            for(int i=0;i<spec.keys.size();++i) values.append(r.u32());
            for(auto &key:spec.blobs) parts[key]=r.blob();
            if(version==0) {
                if(r.u32()!=1) return false;
                check=r.u32()!=0;
                states=qint32(r.u32());
                parts["检查框图片组"]=r.blob();
            }
            extra=r.take(r.left());
            return true;
        } catch(const Error &) {return false;}
    }
};
} // namespace
void readExtended(Json &c,const Bytes &data,const Project &p,const List &refs) {
    auto spec=format(c["类型"].toString());
    Block block;
    if(!spec || data.isEmpty() || !block.parse(*spec,data)) return;
    for(int i=0;i<spec->keys.size();++i) {
        auto key=spec->keys[i];
        if(key.startsWith('+')) c[key.mid(1)]=bool(block.values[i]);
        else c[key]=qint32(block.values[i]);
    }
    if(spec->blobs.contains("项目")) {
        c["是否有检查框"]=block.check;
        c["检查框状态数"]=block.states;
    }
    for(auto it=block.parts.cbegin();it!=block.parts.cend();++it) {
        if(collection(it.key())) {
            try { c[it.key()]=unpackRows(it.key(),it.value()); }
            catch(const Error &) { /* A different private record layout stays opaque. */ }
        } else if(it.value().startsWith("MITL")) {
            for(auto ref:refs) {
                auto name=ref.toObject()["资源"].toString();
                if(!name.isEmpty() && p.files.value(name)==it.value()) {c[it.key()]=name;break;}
            }
        }
    }
}
Bytes writeExtended(const Json &c,const Project &p,const Bytes &data) {
    auto spec=format(c["类型"].toString());
    Block block;
    if(!spec || !block.parse(*spec,data)) return data;
    bool changed=!c.contains("原格式");
    for(int i=0;i<spec->keys.size();++i) {
        auto key=spec->keys[i];
        bool flag=key.startsWith('+');
        if(flag) key=key.mid(1);
        if(!c.contains(key)) continue;
        auto &n=block.values[i];
        auto v=c[key];
        if(flag && v.toBool()==bool(n)) continue;
        Id next=flag?Id(v.toBool()):Id(v.toInt());
        changed|=n!=next;
        n=next;
    }
    auto keys=spec->blobs;
    if(keys.contains("项目")) {
        bool check=c["是否有检查框"].toBool(block.check);
        int states=c["检查框状态数"].toInt(block.states);
        if(check!=block.check || states!=block.states || c.contains("检查框图片组")) {
            changed|=check!=block.check || states!=block.states || block.version!=0;
            block.version=0;block.check=check;block.states=states;
        }
        if(!block.version) keys<<"检查框图片组";
    }
    for(auto &key:keys) {
        if(!c.contains(key)) continue;
        auto &part=block.parts[key];
        if(collection(key)) {
            auto rows=c[key].toArray();
            if(unpackRows(key,part)==rows) continue;
            part=packRows(key,rows);
            changed=true;
        } else if(key.endsWith("图片组")) {
            auto ref=c[key].toString();
            require(ref.isEmpty() || p.files.contains(ref),"缺少组件图片组 "+ref);
            auto value=p.files.value(ref);
            changed|=part!=value;
            part=value;
        }
    }
    if(!changed) return data;
    Bytes out=dword(block.version)+pack(block.values);
    for(auto &key:spec->blobs) out+=blob(block.parts[key]);
    if(!block.version) out+=dword(1)+dword(block.check)+dword(block.states)+blob(block.parts["检查框图片组"]);
    return out+block.extra;
}
} // namespace e::legacy
