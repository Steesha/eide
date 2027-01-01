#include "../libs/catalog.hpp"

namespace e::catalog {
void addRegexPlatform(Catalog &c) {
    c.types << "平台正则表达式" << "平台搜索结果";
    const Id result = c.types.size(), expression = result - 1;
    c.nativeTypes[expression] = "e_legacy_regex_new";
    c.nativeTypes[result] = "e_regex_match_new";
    // The first slot of both SDK objects is hidden. Keep the real property
    // at index 1 when exporting an expression to the Windows format.
    c.props[expression] << Str{} << "多行模式";
    c.propTypes[expression] << Str{} << "逻辑型";
    c.writableProperties[expression].insert("多行模式");
    c.props[result] << Str{};
    c.propTypes[result] << Str{};
    Parameter re{"实例", expression}, match{"实例", result}, input{"文本片段", string};
    c.command(1510, "平台编译正则", "e_regex_create", boolean,
              {re, {"正则表达式文本", string}, {"区分大小写", boolean}});
    c.command(1511, "平台正则为空", "e_regex_empty", boolean, {re});
    c.command(1512, "平台正则文本", "e_legacy_regex_pattern", string, {re});
    c.command(1513, "平台正则分组数", "e_regex_groups", integer, {re});
    c.command(1514, "平台正则完整匹配", "e_regex_test", boolean, {re, input});
    c.command(1515, "平台正则搜索片段", "e_regex_find_slice", result, {re, input, {"原文偏移", integer}});
    c.command(1516, "平台正则替换片段", "e_regex_replace_slice", string,
              {re, input, {"替换格式", string}, {"次数", integer}, {"包含不匹配部分", boolean}});
    c.command(1517, "平台正则搜索全部", "e_regex_all", result, {re, {"原文", string}});
    c.signatures[1517].abi->flags |= 64;
    c.signatures[1517].result += "[]";
    c.command(1518, "平台正则结果为空", "e_regex_match_empty", boolean, {match});
    c.command(1519, "平台正则捕获范围", "e_regex_range", boolean,
              {match, {"索引", integer}, {"偏移", integer, ref}, {"长度", integer, ref}});
    c.types << "平台宽正则" << "平台宽匹配";
    const Id captures = c.types.size(), unicode = captures - 1;
    c.nativeTypes[unicode] = "e_regex_new";
    c.nativeTypes[captures] = "e_deelx_match_new";
    Parameter pattern{"表达式", unicode}, found{"结果", captures}, wide{"宽文本", binary};
    Parameter offset{"起始", integer}, end{"结束", integer}, count{"数量", integer}, group{"分组", integer};
    auto array = [&](int i) {
        auto &sig = c.signatures[i];
        sig.abi->flags |= 64;
        sig.result += "[]";
    };
    c.command(1520, "平台编译宽正则", "e_deelx_create_w", boolean, {pattern, wide, {"模式", integer}});
    c.command(1521, "平台宽正则文本", "e_deelx_pattern_w", binary, {pattern});
    c.command(1522, "平台宽正则搜索", "e_deelx_find_w", captures, {pattern, wide, offset});
    c.command(1523, "平台宽正则全部", "e_deelx_all_w", captures, {pattern, wide, offset});
    array(1523);
    c.command(1524, "平台宽正则继续", "e_deelx_next", captures, {pattern});
    c.command(1525, "平台宽正则完整匹配", "e_deelx_full_w", captures, {pattern, wide});
    c.command(1526, "平台宽正则测试", "e_deelx_test_w", boolean, {pattern, wide});
    c.command(1527, "平台宽正则组号", "e_deelx_id", integer, {pattern, {"名称", string}});
    c.command(1528, "平台宽正则原文片段", "e_deelx_slice_w", binary, {pattern, offset, end});
    c.command(1529, "平台宽正则替换", "e_deelx_replace_w", binary,
              {pattern, wide, {"替换格式", binary}, offset, count});
    c.command(1530, "平台宽正则分段", "e_deelx_pieces_w", binary,
              {pattern, wide, count, {"返回间隔", boolean}});
    array(1530);
    c.command(1531, "平台宽匹配有效", "e_deelx_ok", boolean, {found});
    c.command(1532, "平台宽匹配起始", "e_deelx_group_begin", integer, {found, group});
    c.command(1533, "平台宽匹配结束", "e_deelx_group_end", integer, {found, group});
    c.command(1534, "平台宽匹配组数", "e_deelx_groups", integer, {found});
    c.command(1535, "平台宽匹配内容", "e_deelx_capture_w", binary, {found, {"名称或索引", string}});
}
} // namespace e::catalog
