#include "catalog.hpp"

namespace e::catalog {
void addVariants(Catalog &c) {
    constexpr Id com = 48, object = 49, kind = 50, number = 0x80000601, any = 0x80000000;
    while (c.types.size() < 47)
        c.types << Str{};
    c.types << "对象" << "变体型" << "变体类型";
    c.nativeTypes[object] = "e_variant_new";
    // Reuse the core SDK's enum order and English names. The binary library
    // is never needed, including when compiling a source library itself.
    static const auto sdk = [] {
        Library lib;
        while (lib.types.size() < 47)
            lib.types << Str{};
        lib.types << "对象" << "变体型" << "变体类型";
        coreSymbols(lib);
        return lib;
    }();
    c.enums[kind] = sdk.enums.value(kind);
    c.enumOrder[kind] = sdk.enumOrder.value(kind);
    c.memberEnglish[kind] = sdk.memberEnglish.value(kind);
    for (int i : {47, 48, 49})
        c.typeEnglish[i] = sdk.typeEnglish.value(i);
    c.nativeTypes[com] = "e_com_new";
    c.method(com, 582, "复制", "e_com_copy", 0, {{"欲复制的对象", com}});
    c.group[582] = 0;
    c.method(com, 583, "创建", "e_com_create", boolean,
             {{"对象类型", string}, {"类型库文件名", string, optional}});
    c.method(com, 584, "获取", "e_com_active", boolean, {{"对象类型", string}});
    c.method(com, 585, "清除", "e_com_clear", 0);
    c.method(com, 586, "是否为空", "e_com_empty", boolean);
    c.method(com, 587, "是否相等", "e_com_equal", boolean, {{"欲检查的对象", com}});
    auto invoke = [&](int ordinal, const char *symbol, Id type) {
        const auto name = sdk.commands.value(ordinal).toUtf8();
        c.method(
            com, ordinal, name.constData(), symbol, type,
            {{ordinal < 595 ? "属性名称" : "方法名称", string}, {"参数数据", any, optional | 64 | tagged}});
        auto &sig = c.signatures[ordinal];
        sig.abi->flags |= 32;
        sig.variadic = true;
    };
    invoke(588, "e_com_get_text", string);
    invoke(589, "e_com_get_number", number);
    invoke(590, "e_com_get_bool", boolean);
    invoke(591, "e_com_get_date", date);
    invoke(592, "e_com_get_object", com);
    invoke(593, "e_com_get", object);
    invoke(594, "e_com_put", boolean);
    invoke(595, "e_com_call", 0);
    invoke(596, "e_com_invoke", object);
    invoke(597, "e_com_text", string);
    invoke(598, "e_com_number", number);
    invoke(599, "e_com_bool", boolean);
    invoke(600, "e_com_date", date);
    invoke(601, "e_com_dispatch", com);
    c.method(com, 602, "创建图片对象", "e_com_picture", boolean, {{"图片数据", binary}});
    c.method(com, 603, "创建字体对象", "e_com_font", boolean, {{"字体数据", 0x10004}});
    c.method(com, 604, "取回图片", "e_com_get_picture", binary);
    c.method(com, 605, "取回字体", "e_com_get_font", 0x10004);
    c.method(com, 606, "取错误", "e_com_error", string);
    c.method(com, 607, "查看", "e_com_view", 0);
    c.method(com, 621, "取接口", "e_com_query", boolean,
             {{"对象或窗口组件", any, tagged}, {"接口标志符", string, optional}});
    for (int i : c.members.value(com)) {
        c.signatures[i].english = sdk.signatures.value(i).english;
        c.commandPlatforms[i] = QStringList{"Windows"};
        c.help[i] = "使用 Windows COM 自动化接口。";
    }
    Parameter index{"成员索引", integer, optional | presence};
    c.method(object, 608, "复制", "e_variant_copy", 0, {{"欲复制的对象", object}});
    c.group[608] = 0;
    c.method(object, 609, "清除", "e_variant_clear", 0);
    c.method(object, 610, "取类型", "e_variant_type", kind);
    c.method(object, 611, "取数组成员数", "e_variant_count", integer);
    c.method(object, 612, "取文本", "e_variant_text", string, {index});
    c.method(object, 613, "取数值", "e_variant_number", number, {index});
    c.method(object, 614, "取逻辑值", "e_variant_bool", boolean, {index});
    c.method(object, 615, "取日期", "e_variant_date", date, {index});
    c.method(object, 616, "取对象", "e_variant_dispatch", com, {index});
    c.commandPlatforms[616] = QStringList{"Windows"};
    c.help[616] = "返回变体中的 Windows COM 自动化对象。";
    c.method(object, 617, "取变体型", "e_variant_get", object, {index});
    c.method(object, 618, "赋值", "e_variant_set", boolean,
             {{"欲写入数据", any, optional | 64 | tagged}, index});
    c.method(object, 619, "创建数组", "e_variant_array", boolean,
             {{"成员类型", integer}, {"成员数目", integer}});
    c.method(object, 627, "置类型", "e_variant_reset", boolean, {{"欲设置的类型", kind}});
    c.method(object, 628, "取字节集", "e_variant_binary", binary, {index});
    for (int id : c.members.value(object))
        c.signatures[id].english = sdk.signatures.value(id).english;
}
} // namespace e::catalog
