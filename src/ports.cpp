#include "frontend.hpp"

namespace e::ir {
void Generator::addLibrary(const Library &lib) {
    // Link only compiled-in symbols. Neither a legacy library nor an editing
    // snapshot gets to choose a symbol or a C calling convention.
    const auto port=nativeLibrary(lib.name,lib.guid);
    QMap<Id,T> types;
    for(auto it=port.nativeTypes.cbegin();it!=port.nativeTypes.cend();++it) {
        auto name=port.types.value(it.key()-1);
        auto qualified=key(lib.name+"."+name);
        require(!name.isEmpty() && !userTypes.contains(qualified),"支持库类型名重复 "+qualified);
        T t=T(Native+nativeTypes.size());
        require(t<Named,"支持库类型数量超限");
        auto &native=nativeTypes[t];
        native.name=name;
        auto factory=it.value().toLatin1();
        auto signature=FunctionType::get(b.getPtrTy(),{},false);
        native.create=cast<Function>(module.getOrInsertFunction(factory.constData(),signature).getCallee());
        userTypes[qualified]=t;
        if(!userTypes.contains(key(name))) userTypes[key(name)]=t;
        types[it.key()]=t;
    }
    for(auto it=types.cbegin();it!=types.cend();++it) {
        auto &members=nativeTypes[it.value()].methods;
        for(auto i:port.members.value(it.key())) {
            auto symbol=port.nativeSymbols.value(i);
            if(symbol.isEmpty()) continue;
            auto name=port.commands.value(i);
            auto sig=port.signatures.value(i);
            require(sig.abi.has_value(),"支持库方法缺少命令原型 "+name);
            members.insert(key(name),{symbol,port.name,name,*sig.abi,types});
        }
    }
    for(int i=0;i<lib.commands.size();++i) {
        const auto &name=lib.commands.at(i);
        if(name.isEmpty() || lib.group.value(i)<=0 || nativeCommands.contains(key(name))) continue;
        auto symbol=port.nativeSymbols.value(i);
        if(!symbol.isEmpty() && port.commands.value(i)==name) {
            auto sig=port.signatures.value(i);
            require(sig.abi.has_value(),"支持库缺少命令原型 "+name);
            nativeCommands.insert(key(name),{symbol,lib.name,name,*sig.abi,types});
        } else if(lib.name.compare("krnln",Qt::CaseInsensitive)) unported.insert(key(name),lib.name);
    }
    for(auto it=port.constantValues.cbegin();it!=port.constantValues.cend();++it)
        libraryConstants[key(it.key())]=it.value();
    for(auto it=lib.enums.cbegin();it!=lib.enums.cend();++it)
        for(auto e=it->cbegin();e!=it->cend();++e)
            libraryConstants[key(lib.types.value(it.key()-1)+"."+e.key())]=e.value();
}

V Generator::special(const Str &name,const QVector<Expr> &args) {
    require(args.size()<=512,name+" 参数过多");
    if(name=="验证") {
        Value *failed=b.getFalse();
        for(auto &arg:args) {
            if(arg.empty()) continue;
            auto value=expr(arg);
            Value *empty=nullptr;
            if(value.t==Text || value.t==Binary || value.t==Array) {
                auto count=runtime(value.t==Array?"e_count":"e_len",type(Int),{value.v,b.getInt32(value.t==Binary)});
                empty=b.CreateIsNull(count);
            } else if(value.t==Float || value.t==Real) {
                auto real=convert(value,Real).v;
                empty=b.CreateAnd(b.CreateFCmpOGT(real,ConstantFP::get(type(Real),-0.00001)),
                                  b.CreateFCmpOLT(real,ConstantFP::get(type(Real),0.00001)));
            } else if(value.t==Date) empty=b.CreateFCmpOEQ(value.v,zero(Date));
            else if(value.t!=Void) empty=b.CreateIsNull(value.v);
            else fail("验证不接受无返回值命令");
            failed=b.CreateOr(failed,empty);
        }
        if(debug) runtime("e_trace_break",type(Void),{b.CreateZExt(failed,type(Int)),b.getInt32(1)});
        return {};
    }
    bool write=name=="调试输出";
    require(write || (!args.isEmpty() && !args.first().empty()),"取文本需要原始文本");
    auto refs=ArrayType::get(type(Text),qMax(1,args.size()));
    auto values=alloc(refs,"format.args");
    QVector<Value*> kinds;
    for(int i=0;i<args.size();++i) {
        auto value=args[i].empty()?literal(""):expr(args[i]);
        auto t=value.t;
        if(t==Array) {
            require(value.elem>=Byte && value.elem<=Binary,"格式化数组只支持基本类型");
            kinds<<b.getInt32(256+value.elem);
        } else {
            if(t!=Binary) value=toText(value);
            kinds<<b.getInt32(t);
        }
        b.CreateStore(value.v,b.CreateInBoundsGEP(refs,values,{b.getInt32(0),b.getInt32(i)}));
    }
    auto result=managedCall("e_spec_text",{b.getInt32(write),b.getInt32(args.size()),
                            kinds.isEmpty()?zero(Pointer):indices(kinds),values});
    if(!write) return result;
    runtime("e_print",type(Void),{result.v,b.getInt32(1)});
    return {};
}
V Generator::invokeNative(const NativeCommand &cmd,const QVector<Expr> &args,Value *object) {
    const auto &params=cmd.abi.parameters;
    auto location=cmd.lib+"."+cmd.name;
    require(args.size()<=params.size(),location+" 参数过多");
    SmallVector<Value*,8> values;
    if(object) values.push_back(object);
    auto nativeType=[&](Id id) {
        if(!id) return Void;
        if(cmd.types.contains(id)) return cmd.types.value(id);
        require(!basicType(id).isEmpty(),"支持库原型中存在未知类型 "+location);
        return resolve(basicType(id));
    };
    for(int i=0;i<params.size();++i) {
        const auto &p=params.at(i);
        bool selector=p.type==0x80000000;
        auto t=selector?Text:nativeType(p.type);
        auto message=location+" 的第 "+Str::number(i+1)+" 个参数";
        auto ref=p.flags&4;
        if(i>=args.size() || args.at(i).empty()) {
            require(p.flags&3,message+" 不可省略");
            if(p.flags&64) {
                values.push_back(zero(Pointer));
                values.push_back(b.getInt32(0));
            } else if(p.flags&32) values.push_back(zero(Pointer));
            else if(!ref && (t==Int || t==Bool)) values.push_back(b.getInt32(p.initial));
            else values.push_back(zero(ref?Pointer:t));
        } else if(p.flags&64) {
            // AS_RECEIVE_ALL_TYPE_DATA can supply either text or an entire
            // array. Keep the same pointer + tag ABI for every call site.
            auto v=expr(args.at(i));
            require(t==Text && (v.t==Text || (v.t==Array && v.elem==Text)),
                    message+" 需要文本或文本数组");
            values.push_back(v.v);
            values.push_back(b.getInt32(v.t==Array));
        } else if(p.flags&32) {
            // The SDK passes array storage directly. A native routine may
            // update elements, but cannot replace the caller's array handle.
            auto v=expr(args.at(i));
            require(v.t==Array && v.elem==t,message+" 需要 "+typeName(t)+" 数组");
            values.push_back(v.v);
        } else if(ref) {
            auto dst=address(args.at(i));
            require(dst.t==t,message+" 需要 "+typeName(t)+" 变量");
            values.push_back(dst.addr);
        } else if(selector) {
            auto v=expr(args.at(i));
            if(cmd.symbol=="e_calc_number") {
                // The SDK's numeric import distinguishes integers (all 64 bits)
                // from floating point inputs (13 significant decimal digits).
                values.push_back(numeric(v.t) && !fp(v.t)?convert(v,Long).v:zero(Long));
                values.push_back(fp(v.t)?convert(v,Real).v:zero(Real));
                values.push_back(b.getInt32(!numeric(v.t)?0:fp(v.t)?2:1));
            } else {
                require(v.t==Text || numeric(v.t),message+" 需要索引或名称");
                values.push_back(toText(v).v);
            }
        } else {
            auto v=convert(expr(args.at(i)),t);
            values.push_back(t==Bool?convert(v,Int).v:v.v);
        }
    }
    auto ret=nativeType(cmd.abi.result);
    auto symbol=cmd.symbol.toLatin1();
    if(cmd.abi.flags&64) return managedCall(symbol.constData(),values,Array,ret);
    if(managed(ret)) return managedCall(symbol.constData(),values,ret);
    auto abiType=ret==Bool?Int:ret;
    auto result=runtime(symbol.constData(),type(abiType),values);
    if(ret==Void) return {};
    if(ret==Bool) return convert({Int,result},Bool);
    return {ret,result};
}
} // namespace e::ir
