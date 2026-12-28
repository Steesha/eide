#include "frontend.hpp"

namespace e::ir {
void Generator::addLibrary(const Library &lib) {
    // Link only compiled-in symbols. Neither a legacy library nor an editing
    // snapshot gets to choose a symbol or a C calling convention.
    const auto port=nativeLibrary(lib.name,lib.guid);
    QMap<Id,T> types;
    for(auto it=port.nativeTypes.cbegin();it!=port.nativeTypes.cend();++it) {
        auto name=port.types.value(it.key()-1);
        require(!name.isEmpty() && !userTypes.contains(key(name)),"支持库类型名重复 "+name);
        T t=T(Native+nativeTypes.size());
        require(t<Named,"支持库类型数量超限");
        auto &native=nativeTypes[t];
        native.name=name;
        auto factory=it.value().toLatin1();
        auto signature=FunctionType::get(b.getPtrTy(),{},false);
        native.create=cast<Function>(module.getOrInsertFunction(factory.constData(),signature).getCallee());
        userTypes[key(name)]=t;
        types[it.key()]=t;
    }
    for(auto it=types.cbegin();it!=types.cend();++it) {
        auto &methods=nativeTypes[it.value()].methods;
        for(auto i:port.members.value(it.key())) {
            auto symbol=port.nativeSymbols.value(i);
            if(symbol.isEmpty()) continue;
            auto name=port.commands.value(i);
            auto sig=port.signatures.value(i);
            require(sig.abi.has_value(),"支持库方法缺少命令原型 "+name);
            methods.insert(key(name),{symbol,port.name,name,*sig.abi,types});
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
            if(!ref && (t==Int || t==Bool)) values.push_back(b.getInt32(p.initial));
            else values.push_back(zero(ref?Pointer:t));
        } else if(ref) {
            auto dst=address(args.at(i));
            require(dst.t==t,message+" 需要 "+typeName(t)+" 变量");
            values.push_back(dst.addr);
        } else if(selector) {
            auto v=expr(args.at(i));
            require(v.t==Text || numeric(v.t),message+" 需要索引或名称");
            values.push_back(toText(v).v);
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
