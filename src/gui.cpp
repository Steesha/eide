#include "frontend.hpp"
#include "hierarchy.hpp"

namespace e::ir {
void Generator::initForms() {
    const QStringList supported{"按钮","图形按钮","标签","编辑框","选择框","单选框","分组框","组合框","列表框",
        "进度条","滑块条","纵向滚动条","横向滚动条","画板","图片框","时钟","颜色选择器","选择夹","高级选择夹"};
    widgetTypes=QSet<Str>(supported.cbegin(),supported.cend());
    widgetTypes.insert("窗口");
    for(auto &path:project.paths("窗口")) {
        auto f=json(project.files[path]);
        auto name=f["名称"].toString(),unit=key(f["程序集"].toString());
        require(!name.isEmpty() && !windows.contains(key(name)),"缺少窗口名称或窗口名重复 "+path);
        windows[key(name)]=unit;
        controls[key(name)]={name,"窗口",unit};
        require(Hierarchy(f["组件"].toArray()).valid,path+" 组件父子关系循环");
        List widgets;
        for(auto item:f["组件"].toArray()) {
            auto c=item.toObject();
            Str type=c["类型"].toString(),n=c["名称"].toString();
            require(supported.contains(type),path+" 尚未移植组件 "+type+" "+n);
            auto k=key(name+"."+n);
            require(!n.isEmpty() && !controls.contains(k),path+" 缺少组件名称或名称重复 "+n);
            controls[k]={name+"."+n,type,unit};
            if(type=="图片框" || type=="图形按钮" || type=="按钮") {
                Str ref=c["图片"].toString();
                if(ref.isEmpty()) {
                    for(auto field:{"属性","前"}) if(ref.isEmpty())
                        for(auto v:c["原格式"].toObject()[field].toArray())
                            if(v.isObject()) {ref=v.toObject()["资源"].toString();break;}
                }
                if(!ref.isEmpty()) {
                    require(project.paths("资源").contains(ref),"找不到图片 "+ref);
                    c["图像"]=Str::fromLatin1(project.files[ref].toBase64());
                }
            }
            c.remove("原格式");
            widgets.append(c);
        }
        f.remove("原格式");
        f["组件"]=widgets;
        forms.append(f);
    }
}
bool Generator::isControl(const Expr &x) {
    auto k=key(x.format());
    if(k=="本窗口" || controls.contains(k)) return true;
    for(auto &c:controls) if(key(c.path.section('.',-1))==k) return true;
    return false;
}
Control Generator::control(const Expr &x) {
    auto n=key(x.format());
    if(proc && n=="本窗口") {
        for(auto &c:controls) if(c.kind=="窗口" && c.unit==proc->unit) return c;
    }
    if(controls.contains(n)) return controls[n];
    Control result;
    for(auto &c:controls) {
        if(key(c.path.section('.',-1))!=n) continue;
        if(proc && proc->unit==c.unit) return c;
        require(result.path.isEmpty(),"组件名称不唯一 "+n);
        result=c;
    }
    require(!result.path.isEmpty(),"找不到组件 "+n);
    return result;
}
V Generator::get(const Expr &x) {
    auto c=expr(x.args[0]);
    if(c.t!=Widget) return load(field(c,x.text));
    auto s=managedCall("e_get",{c.v,str(x.text)});
    if(x.text=="标题" || x.text=="内容" || x.text=="标记") return s;
    if(x.text=="可视" || x.text=="禁止" || x.text=="选中") return binary("＝",s,literal("真"));
    if(QStringList{"左边","顶边","宽度","高度","现行选中项","现行子夹","位置","时钟周期","颜色","刷子颜色","画笔颜色",
                 "文本颜色","文本背景颜色","背景颜色","画板背景色","画笔粗细","画板宽度","画板高度"}.contains(x.text))
        return convert({Real,runtime("e_to_number",type(Real),{s.v})},Int);
    fail("未移植属性 "+x.text);
}
V Generator::command(const Expr &call) {
    auto args=call.args.mid(1);
    auto name=call.text;
    auto object=expr(call.args[0]);
    if(object.t>=Named) {
        auto f=member(object.t,name);
        require(f,"未声明方法 "+typeName(object.t)+"."+name);
        require(f->method->head.fields.value(2)=="公开" || (proc && derives(proc->owner,f->owner)),
            "不能访问未公开的方法 "+name);
        return invoke(*f,args,object.v);
    }
    require(object.t==Widget,"需要类对象或组件 "+name);
    if(isControl(call.args[0])) {
        auto ctl=control(call.args[0]);
        auto f=methods.find(ctl.unit+"."+key(name));
        if(ctl.kind=="窗口" && f!=methods.end()) return invoke(f.value(),args);
    }
    if(name=="画矩形" || name=="画椭圆") {
        require(args.size()==4,"绘图需要四个坐标");
        SmallVector<Value*,6> params{object.v,b.getInt32(name=="画椭圆")};
        for(auto &x:args) params.push_back(convert(expr(x),Int).v);
        runtime("e_draw",type(Void),params);
        return {};
    }
    if(name=="定位写出" || name=="定位写行") {
        require(args.size()>=2,"定位写出需要坐标");
        auto x=convert(expr(args[0]),Int).v;
        auto y=convert(expr(args[1]),Int).v;
        auto text=literal("");
        for(int i=2;i<args.size();++i) if(!args[i].empty()) text=binary("＋",text,toText(expr(args[i])));
        runtime("e_draw_text",type(Void),{object.v,x,y,text.v});
        return {};
    }
    static const QStringList names{"滚动写行","写文本行","写出","滚动写出","加入文本","加入项目","清空","清除","获取焦点","销毁","关闭","刷新显示","调整层次"};
    require(names.contains(name),"尚未移植组件命令 "+name);
    auto value=literal("");
    for(auto &x:args) {
        if(x.empty()) continue;
        value=binary("＋",value,toText(expr(x)));
        if(name=="加入项目") break;
    }
    runtime("e_command",type(Void),{object.v,str(name),value.v});
    return {};
}
void Generator::bind() {
    for(auto &c:controls) {
        auto prefix="_"+key(c.path.section('.',-1))+"_";
        for(auto &f:methods) {
            if(f.unit!=c.unit || !key(f.method->name()).startsWith(prefix)) continue;
            auto event=f.method->name().mid(prefix.size());
            if(!f.params.isEmpty() || f.ret!=Void)
                f.method->head.error("暂不支持带参数或有返回值的事件 "+event);
            runtime("e_bind",type(Void),{str(c.path),str(event),f.fn});
        }
    }
}
} // namespace e::ir
