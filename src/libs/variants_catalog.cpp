#include "catalog.hpp"

namespace e::catalog {
void addVariants(Catalog &c) {
    constexpr Id com=48,object=49,kind=50,number=0x80000601,any=0x80000000;
    while(c.types.size()<47) c.types<<Str{};
    c.types<<"对象"<<"变体型"<<"变体类型";
    c.nativeTypes[object]="e_variant_new";
    // Reuse the core SDK's enum order and English names. The binary library
    // is never needed, including when compiling a source library itself.
    static const auto sdk=[] {
        Library lib;
        while(lib.types.size()<47) lib.types<<Str{};
        lib.types<<"对象"<<"变体型"<<"变体类型";
        coreSymbols(lib);
        return lib;
    }();
    c.enums[kind]=sdk.enums.value(kind);
    c.enumOrder[kind]=sdk.enumOrder.value(kind);
    c.memberEnglish[kind]=sdk.memberEnglish.value(kind);
    for(int i:{47,48,49}) c.typeEnglish[i]=sdk.typeEnglish.value(i);
    c.members[com]=sdk.members.value(com);
    c.unavailableTypes[com]=sdk.unavailableTypes.value(com);
    for(auto entry=sdk.unavailableCommands.cbegin();entry!=sdk.unavailableCommands.cend();++entry) {
        const int id=entry.key();
        c.commands[id]=sdk.commands.value(id);
        c.group[id]=sdk.group.value(id);
        c.signatures[id]=sdk.signatures.value(id);
        c.unavailableCommands[id]=entry.value();
    }
    Parameter index{"成员索引",integer,optional|presence};
    c.method(object,608,"复制","e_variant_copy",0,{{"欲复制的对象",object}});
    c.group[608]=0;
    c.method(object,609,"清除","e_variant_clear",0);
    c.method(object,610,"取类型","e_variant_type",kind);
    c.method(object,611,"取数组成员数","e_variant_count",integer);
    c.method(object,612,"取文本","e_variant_text",string,{index});
    c.method(object,613,"取数值","e_variant_number",number,{index});
    c.method(object,614,"取逻辑值","e_variant_bool",boolean,{index});
    c.method(object,615,"取日期","e_variant_date",date,{index});
    c.members[object].append(616);
    c.method(object,617,"取变体型","e_variant_get",object,{index});
    c.method(object,618,"赋值","e_variant_set",boolean,
             {{"欲写入数据",any,optional|64|tagged},index});
    c.method(object,619,"创建数组","e_variant_array",boolean,{{"成员类型",integer},{"成员数目",integer}});
    c.help[619]="成员类型 9 是原版 COM 对象，原生程序请求该类型会返回假。";
    c.method(object,627,"置类型","e_variant_reset",boolean,{{"欲设置的类型",kind}});
    c.method(object,628,"取字节集","e_variant_binary",binary,{index});
    for(int id:c.members.value(object)) c.signatures[id].english=sdk.signatures.value(id).english;
}
} // namespace e::catalog
