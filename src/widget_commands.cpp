#include "frontend.hpp"

namespace e::ir {
bool Generator::binaryProperty(const Str &kind,const Str &name) {
    if(kind=="树型框") return name=="项目" || name=="图片组" || name=="检查框图片组";
    if(kind=="工具条") return name=="工具条按钮" || name=="图片组" || name=="热点图片组" || name=="禁止图片组";
    if(kind=="超级列表框") return name=="报表列" || name=="表项" || name=="图片组" || name=="表头图片组" || name=="状态图片组";
    return false;
}
V Generator::itemCommand(V object,const Expr &call) {
    static const auto api=nativeLibrary("iext");
    auto index=api.types.indexOf(object.widget)+1;
    int op=-1;
    for(auto i:api.members.value(index)) if(api.commands[i]==call.text) {op=i;break;}
    auto name=object.widget+"."+call.text;
    require(op>=0,"未知组件方法 "+name);
    auto signature=api.signatures.value(op);
    auto args=call.args.mid(1);
    int count=signature.args.size();
    require(args.size()<=count && count<=7,name+" 参数过多");

    // Separate 32-bit numbers from native references. Each two-bit tag is
    // omitted / integer / text / array. In particular 0 and "" are present.
    int tags=0;
    QVector<Value*> numbers;
    auto table=ArrayType::get(b.getPtrTy(),qMax(1,count));
    auto refs=alloc(table,"references");
    for(int i=0;i<count;++i) {
        auto spec=signature.args.at(i);
        Value *number=b.getInt32(0);
        if(i>=args.size() || args.at(i).empty()) {
            require(spec.startsWith('['),name+" 缺少参数 "+spec);
        } else {
            auto value=expr(args[i]);
            bool string=spec.contains("文本型");
            int tag=1;
            if(value.t==Array) {
                require(op==16 && i>=1 && (string?value.elem==Text:value.elem==Int || value.elem==Bool),
                    name+" 数组类型不符合 "+spec);
                tag=3;
            } else if(string) {
                value=toText(value);
                tag=2;
            } else number=convert(value,Int).v;
            if(tag!=1)
                b.CreateStore(value.v,b.CreateInBoundsGEP(table,refs,{b.getInt32(0),b.getInt32(i)}));
            tags|=tag<<(i*2);
        }
        numbers<<number;
    }
    SmallVector<Value*,6> params{object.v,b.getInt32(op),b.getInt32(tags),count?indices(numbers):zero(Pointer),refs};
    if(signature.result=="整数型[]") return managedCall("e_item_object",params,Array,Int);
    if(signature.result=="文本型") return managedCall("e_item_object",params);
    auto result=runtime("e_item_number",type(Int),params);
    if(signature.result.isEmpty()) return {};
    require(signature.result=="逻辑型" || signature.result=="整数型","未知返回类型 "+signature.result);
    return signature.result=="逻辑型"?convert({Int,result},Bool):V{Int,result};
}
} // namespace e::ir
