#include "frontend.hpp"
#include "hierarchy.hpp"

namespace e::ir {
void Generator::initForms() {
    const QStringList supported{"按钮","图形按钮","标签","编辑框","选择框","单选框","分组框","组合框","列表框",
        "进度条","滑块条","纵向滚动条","横向滚动条","画板","图片框","时钟","颜色选择器","选择夹","高级选择夹",
        "农历日期框","农历月历","日期框","月历","状态条","超级按钮","分隔条","透明标签","超级编辑框","IP编辑框","外形框"};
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
    if(QStringList{"今天","公历日期","首选择日","尾选择日","最小日期","最大日期"}.contains(x.text))
        return {Date,runtime("e_date",type(Date),{s.v})};
    if(QStringList{"农历年份","农历月份","农历日份","属相","节气","格式化文本","显示文本","日期文本"}.contains(x.text)) return s;
    if(x.text=="是否闰月" || x.text=="是否显示表头") return binary("＝",s,literal("真"));
    if(x.text=="标题" || x.text=="内容" || x.text=="标记" || x.text=="地址") return s;
    if(x.text=="只读" || x.text=="是否已更改" || x.text=="自动换行") return binary("＝",s,literal("真"));
    if(x.text=="可视" || x.text=="禁止" || x.text=="选中") return binary("＝",s,literal("真"));
    if(QStringList{"农历年","农历月","农历日","星期","主视图","农历本月天数","农历本年天数",
                 "左边","顶边","宽度","高度","现行选中项","现行子夹","位置","时钟周期","颜色","刷子颜色","画笔颜色",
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
        if(ctl.kind=="状态条") {
            static const auto api=nativeLibrary("iext");
            int op=-1;
            for(auto idx:api.members.value(2)) if(api.commands[idx]==name) op=idx;
            require(op>=19 && op<=36,"未知状态条命令 "+name);
            auto num=[&](int i,int def=0)->Value* {
                return i<args.size() && !args[i].empty()?convert(expr(args[i]),Int).v:b.getInt32(def);
            };
            auto string=[&](int i)->Value* {
                return i<args.size() && !args[i].empty()?toText(expr(args[i])).v:zero(Text);
            };
            auto v=managedCall("e_status_cmd",{object.v,b.getInt32(op),op==20?b.getInt32(0):num(0),
                string(op==20?0:1),op==20?num(1):b.getInt32(0),string(2),num(3,-1),num(4)});
            if(op==23 || op==24) return v;
            if(op==20 || (op>=22 && op<=31)) return convert({Real,runtime("e_to_number",type(Real),{v.v})},Int);
            return {};
        }
    }
    static const QStringList calendar{"置农历日期","置公历日期","增减日期","打开选择窗口","关闭选择窗口"};
    if(calendar.contains(name)) {
        auto cmd=calendar.indexOf(name);
        int min=cmd<2?3:0,max=cmd==0?4:cmd==1?3:cmd==2?1:0;
        require(args.size()>=min && args.size()<=max,name+" 参数数量不正确");
        SmallVector<Value*,6> values{object.v,b.getInt32(cmd)};
        for(int i=0;i<4;++i) values.push_back(i<args.size() && !args[i].empty()?
            convert(expr(args[i]),Int).v:b.getInt32(cmd==2 && i==0));
        auto result=runtime("e_calendar_cmd",type(Int),values);
        return cmd>2?V{}:convert({Int,result},Bool);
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
            if(f.ret!=Void && f.ret!=Bool && !numeric(f.ret))
                f.method->head.error("事件返回值应为逻辑或数值类型 "+event);
            // One ABI for all event callbacks. The adapter converts each Qt
            // value to the declared Easy Language type before calling the body.
            auto outer=b.saveIP();
            auto signature=FunctionType::get(type(Int),{b.getPtrTy()},false);
            auto adapter=Function::Create(signature,Function::InternalLinkage,"event."+event.toStdString(),module);
            b.SetInsertPoint(BasicBlock::Create(ctx,"dispatch",adapter));
            SmallVector<Value*,8> parameters;
            auto context=adapter->getArg(0);
            for(int i=0;i<f.params.size();++i) {
                auto &p=f.params.at(i);
                if(p.ref || p.t>Text) f.method->params[i].error("不支持此事件参数 "+p.name);
                auto index=b.getInt32(i);
                if(p.t==Text) parameters.push_back(managedCall("e_event_text",{context,index}).v);
                else {
                    auto x=runtime("e_event_number",type(Real),{context,index});
                    parameters.push_back(convert({Real,x},p.t).v);
                }
                if(p.optional) parameters.push_back(b.CreateICmpSGT(runtime("e_event_count",type(Int),{context}),index));
            }
            auto answer=b.CreateCall(f.fn,parameters);
            cleanup();
            b.CreateRet(f.ret==Void?b.getInt32(-1):convert({f.ret,answer},Int).v);
            b.restoreIP(outer);
            runtime("e_bind",type(Void),{str(c.path),str(event),adapter});
        }
    }
}
} // namespace e::ir
