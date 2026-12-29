#include "frontend.hpp"
#include "font.hpp"

namespace e::ir {
void Generator::declareTypes() {
    auto add=[&](const Line &head,bool isClass) {
        auto name=head.name();
        // A wrapper class can have the same name as its SDK type. Keep
        // the qualified library name while the local class owns the short one.
        if(name.isEmpty() || name.contains('.') || userTypes.value(key(name))>=Named || basicId(name)!=~Id(0))
            head.error("类型名称为空或重复 "+name);
        auto t=T(Named+aggregates.size());
        userTypes[key(name)]=t;
        auto &a=aggregates[t];
        a.name=name; a.head=head; a.isClass=isClass;
        return t;
    };
    auto font=add(splitLine(".数据类型 字体",1,"系统核心支持库"),false);
    for(int i=0;i<fontFields.size();++i)
        aggregates[font].members.append(splitLine(".成员 "+fontFields[i]+", "+fontTypes[i],i+2,"系统核心支持库"));
    T current=Void;
    for(const auto &l:source.declarations) {
        if(l.directive=="数据类型") current=add(l,false);
        else if(l.directive=="成员") {
            if(!current) l.error("请先声明数据类型");
            aggregates[current].members.append(l);
        } else current=Void;
    }
    for(auto &u:source.units) if(u.head.directive=="类")
        aggregates[add(u.head,true)].members=u.fields;
    for(auto &a:aggregates) {
        auto base=a.head.fields.value(1);
        if(a.isClass && !base.isEmpty()) {
            a.base=userTypes.value(key(base));
            if(a.base<Named || !aggregates[a.base].isClass) a.head.error("未找到基类 "+base);
        }
    }
}
bool Generator::derives(T t,T parent) const {
    for(int i=0;t>=Named && i<=aggregates.size();++i) {
        if(t==parent) return true;
        t=aggregates.constFind(t)->base;
    }
    return false;
}
Proc *Generator::member(T t,const Str &name) {
    for(int i=0;t>=Named && i<=aggregates.size();++i) {
        auto &a=aggregates[t];
        auto it=methods.find(key(a.name+"."+name));
        if(it!=methods.end()) return &it.value();
        t=a.base;
    }
    return nullptr;
}
Slot Generator::field(V object,const Str &name) {
    require(object.t>=Named,"不能访问 "+typeName(object.t)+" 的成员 "+name);
    auto &a=aggregates[object.t];
    auto index=a.index.value(key(name),-1);
    if(index<0 && a.name=="字体" && name.startsWith("_属性_00010004_"))
        index=name.section('_',3).toInt(nullptr,16)-1;
    require(index<a.fields.size(),a.name+" 成员索引无效 "+name);
    require(index>=0,a.name+" 没有成员 "+name);
    auto s=a.fields[index];
    s.addr=runtime("e_field",b.getPtrTy(),{object.v,b.getInt32(index)});
    return s;
}
V Generator::copyValue(V x) {
    // Class instances have identity. User data types and arrays have value
    // semantics. Immutable strings may share their underlying storage.
    if(x.t==Array || x.t==Binary || nativeObject(x.t) || (x.t>=Named && !aggregates[x.t].isClass))
        return managedCall("e_copy",{x.v},x.t,x.elem);
    return x;
}
namespace {
bool sameSignature(const Proc &a,const Proc &b) {
    if(a.ret!=b.ret || a.params.size()!=b.params.size()) return false;
    for(int i=0;i<a.params.size();++i) {
        auto &x=a.params[i],&y=b.params[i];
        if(x.t!=y.t || x.ref!=y.ref || x.elem!=y.elem || x.optional!=y.optional) return false;
    }
    return true;
}
}
void Generator::layout(T t,QSet<T> &active) {
    auto &a=aggregates[t];
    if(a.create) return;
    if(active.contains(t) || active.size()>=128) a.head.error("类型循环包含或嵌套过深 "+a.name);
    active.insert(t);
    if(a.base) {
        layout(a.base,active);
        auto &base=aggregates[a.base];
        a.fields=base.fields;
        a.index=base.index;
        a.vtable=base.vtable;
    }
    for(const auto &l:a.members) {
        auto n=key(l.name());
        if(a.index.contains(n)) l.error("成员重复 "+n);
        auto s=shape(l);
        if(!s.refField && s.t>=Named) layout(s.t,active);
        if(s.elem>=Named && !s.dims.contains(0)) layout(s.elem,active);
        a.index[n]=a.fields.size();
        a.fields.append(s);
    }
    for(auto &f:methods) {
        if(f.owner!=t) continue;
        auto name=f.method->name();
        if(name=="_初始化" || name=="_销毁") {
            if(f.ret!=Void || !f.params.isEmpty()) f.method->head.error("初始化与销毁方法不接受参数和返回值");
            continue;
        }
        auto prior=member(a.base,name);
        if(prior) {
            if(!sameSignature(f,*prior)) f.method->head.error("覆盖方法与基类签名不一致 "+name);
            f.dispatch=prior->dispatch;
            a.vtable[f.dispatch]=&f;
        } else {
            f.dispatch=a.vtable.size();
            a.vtable.append(&f);
        }
    }
    a.table=zero(Pointer);
    if(!a.vtable.isEmpty()) {
        SmallVector<Constant*,16> functions;
        for(auto f:a.vtable) functions.push_back(f->fn);
        auto type=ArrayType::get(b.getPtrTy(),functions.size());
        a.table=new GlobalVariable(module,type,true,GlobalValue::InternalLinkage,
              ConstantArray::get(type,functions),"vtable."+a.name.toStdString());
    }
    auto make=FunctionType::get(b.getPtrTy(),{},false);
    a.create=Function::Create(make,Function::InternalLinkage,"new."+a.name.toStdString(),module);
    if(a.isClass) {
        auto drop=FunctionType::get(b.getVoidTy(),{b.getPtrTy()},false);
        a.destroy=Function::Create(drop,Function::InternalLinkage,"drop."+a.name.toStdString(),module);
    }
    active.remove(t);
}
void Generator::constructor(T t) {
    auto &a=aggregates[t];
    fn=a.create;
    at(block("entry"));
    auto drop=a.destroy?static_cast<Value*>(a.destroy):zero(Pointer);
    std::string kinds;
    for(const auto &s:a.fields)
        kinds.push_back(managed(s.t)?(s.refField?2:1):0);
    auto object=runtime("e_record",b.getPtrTy(),{b.getInt32(a.fields.size()),b.CreateGlobalString(kinds),
                         a.table,b.getInt32(a.vtable.size()),drop});
    QVector<T> chain;
    for(auto n=t;n;n=aggregates[n].base) chain.prepend(n);
    auto special=[&](T n,const Str &name,Value *instance) {
        auto f=methods.find(key(aggregates[n].name+"."+name));
        if(f!=methods.end()) b.CreateCall(f->fn,{instance});
    };
    // A base constructor (or destructor) may call a helper that calls a
    // virtual method. Dispatch must never reach an uninitialized or already
    // destroyed derived subobject, including through such indirect calls.
    auto select=[&](const Aggregate &part,Value *instance) {
        if(a.base) runtime("e_set_vtable",type(Void),{instance,part.table,b.getInt32(part.vtable.size())});
    };
    for(auto n:chain) {
        auto &part=aggregates[n];
        select(part,object);
        for(int i=part.fields.size()-part.members.size();i<part.fields.size();++i) {
            auto s=part.fields[i];
            if(s.t!=Array && s.t<Native) continue;
            s.addr=runtime("e_field",b.getPtrTy(),{object,b.getInt32(i)});
            initialize(s);
        }
        if(a.isClass) special(n,"_初始化",object);
    }
    b.CreateRet(object);
    if(a.destroy) {
        fn=a.destroy;
        at(block("entry"));
        auto instance=fn->getArg(0);
        for(auto it=chain.crbegin();it!=chain.crend();++it) {
            auto &part=aggregates[*it];
            select(part,instance);
            special(*it,"_销毁",instance);
            // The runtime releases the root class's fields after this
            // callback. Derived fields must go before their base destructor.
            if(!part.base) continue;
            int first=part.fields.size()-part.members.size();
            for(int i=part.fields.size()-1;i>=first;--i)
                if(managed(part.fields[i].t)) releaseSlot(runtime("e_field",b.getPtrTy(),{instance,b.getInt32(i)}));
        }
        b.CreateRetVoid();
    }
    fn=nullptr;
}
void Generator::defineTypes() {
    QSet<T> active;
    auto ids=aggregates.keys();
    for(auto t:ids) layout(t,active);
    for(auto t:ids) constructor(t);
}
} // namespace e::ir
