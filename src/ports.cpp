#include "frontend.hpp"

namespace e::ir {
void Generator::addLibrary(const Library &lib) {
    // Link only compiled-in symbols. Neither a legacy library nor an editing
    // snapshot gets to choose a symbol or a C calling convention.
    const auto port=nativeLibrary(lib.name,lib.guid);
    for(int i=0;i<lib.commands.size();++i) {
        const auto &name=lib.commands.at(i);
        if(name.isEmpty() || lib.group.value(i)<=0 || nativeCommands.contains(key(name))) continue;
        auto symbol=port.nativeSymbols.value(i);
        if(!symbol.isEmpty() && port.commands.value(i)==name) {
            auto sig=port.signatures.value(i);
            require(sig.abi.has_value(),"支持库缺少命令原型 "+name);
            nativeCommands.insert(key(name),{symbol,lib.name,name,*sig.abi});
        } else if(lib.name.compare("krnln",Qt::CaseInsensitive)) unported.insert(key(name),lib.name);
    }
    for(auto it=port.constantValues.cbegin();it!=port.constantValues.cend();++it)
        libraryConstants[key(it.key())]=it.value();
    for(auto it=lib.enums.cbegin();it!=lib.enums.cend();++it)
        for(auto e=it->cbegin();e!=it->cend();++e)
            libraryConstants[key(lib.types.value(it.key()-1)+"."+e.key())]=e.value();
}

V Generator::invokeNative(const NativeCommand &cmd,const QVector<Expr> &args) {
    const auto &params=cmd.abi.parameters;
    auto location=cmd.lib+"."+cmd.name;
    require(args.size()<=params.size(),location+" 参数过多");
    SmallVector<Value*,8> values;
    for(int i=0;i<params.size();++i) {
        const auto &p=params.at(i);
        auto t=resolve(basicType(p.type));
        auto message=location+" 的第 "+Str::number(i+1)+" 个参数";
        auto ref=p.flags&4;
        if(i>=args.size() || args.at(i).empty()) {
            require(p.flags&3,message+" 不可省略");
            values.push_back(zero(ref?Pointer:(t==Bool?Int:t)));
        } else if(ref) {
            auto dst=address(args.at(i));
            require(dst.t==t,message+" 需要 "+typeName(t)+" 变量");
            values.push_back(dst.addr);
        } else {
            auto v=convert(expr(args.at(i)),t);
            values.push_back(t==Bool?convert(v,Int).v:v.v);
        }
    }
    auto ret=resolve(basicType(cmd.abi.result),true);
    auto symbol=cmd.symbol.toLatin1();
    if(managed(ret)) return managedCall(symbol.constData(),values,ret);
    auto abiType=ret==Bool?Int:ret;
    auto result=runtime(symbol.constData(),type(abiType),values);
    if(ret==Void) return {};
    if(ret==Bool) return convert({Int,result},Bool);
    return {ret,result};
}
} // namespace e::ir
