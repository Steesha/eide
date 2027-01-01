#include "catalog.hpp"

namespace e::catalog {
void addCommobjPlatform(Catalog &c) {
    constexpr Id any = 0x80000000, byte = 0x80000101;
    for (bool text : {true, false}) {
        c.types << (text ? "平台快速文本" : "平台快速字节集");
        const Id type = c.types.size(), part = text ? string : binary;
        c.nativeTypes[type] = text ? "e_rapid_string_new" : "e_rapid_binary_new";
        const int base = text ? 1870 : 1900;
        auto command = [&](int offset, const char *action, const char *symbol, Id result,
                           std::initializer_list<Parameter> params) {
            auto name = (c.types.last() + action).toUtf8();
            c.command(base + offset, name.constData(), symbol, result, params);
        };
        Parameter r{"实例", type}, start{"位置", integer}, size{"长度", integer};
        Parameter sensitive{"区分大小写", boolean}, reverse{"倒向", boolean}, limit{"上限", integer};
        Parameter file{"文件名", string};
        command(0, "取长度", "e_rapid_length", integer, {r});
        command(1, "切片", "e_rapid_slice", part, {r, start, size});
        command(2, "写入", "e_rapid_series", boolean, {r, {"数据", any, 32}, start, {"覆盖", boolean}});
        command(3, "清空", "e_rapid_clear", boolean, {r});
        command(4, "删除", "e_rapid_delete", boolean, {r, start, size});
        if (text) {
            Parameter find{"查找内容", string}, replace{"新内容", string};
            command(5, "查找", "e_rapid_find_text", integer, {r, find, start, sensitive, reverse});
            command(6, "替换", "e_rapid_replace_text", boolean, {r, start, size, replace});
            command(7, "批量替换", "e_rapid_sub_text", integer,
                    {r, find, replace, start, limit, sensitive});
            command(8, "转换大小写", "e_rapid_case", boolean, {r, start, size, {"大写", boolean}});
            command(9, "转换宽度", "e_rapid_width", boolean, {r, {"全角", boolean}});
            command(10, "修剪", "e_rapid_trim", boolean, {r, {"首部", boolean}, {"尾部", boolean}});
            command(11, "删全部空", "e_rapid_trim_all", boolean, {r});
        } else {
            Parameter find{"查找内容", any, boxed}, replace{"新内容", any, boxed | optional};
            command(5, "查找", "e_rapid_find_bytes", integer, {r, find, start, reverse});
            command(6, "替换", "e_rapid_replace_bytes", boolean, {r, start, size, replace});
            command(7, "批量替换", "e_rapid_sub_bytes", integer, {r, find, replace, start, limit});
            command(8, "取字节", "e_rapid_byte", byte, {r, start});
        }
        command(12, "分割", "e_rapid_split", part, {r, {"分隔符", part}, limit});
        c.signatures[base + 12].abi->flags |= 64;
        c.signatures[base + 12].result += "[]";
        command(13, "从文件读", "e_rapid_read", boolean, {r, file});
        command(14, "写到文件", "e_rapid_write", boolean, {r, file});
        command(15, "置可用内存", "e_rapid_limits", boolean,
                {r, {"下限", integer}, {"指定下限", boolean}, limit, {"指定上限", boolean}});
        command(16, "置内存增量", "e_rapid_growth", boolean, {r, {"增量", integer}});
    }
}
} // namespace e::catalog
