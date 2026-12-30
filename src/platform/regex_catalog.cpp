#include "../libs/catalog.hpp"

namespace e::catalog {
void addRegexPlatform(Catalog &c) {
    c.types<<"平台正则表达式"<<"平台搜索结果";
    const Id result=c.types.size(),expression=result-1;
    c.nativeTypes[expression]="e_legacy_regex_new";
    c.nativeTypes[result]="e_regex_match_new";
    // The first slot of both SDK objects is hidden. Keep the real property
    // at index 1 when exporting an expression to the Windows format.
    c.props[expression]<<Str{}<<"多行模式";
    c.propTypes[expression]<<Str{}<<"逻辑型";
    c.writableProperties[expression].insert("多行模式");
    c.props[result]<<Str{};
    c.propTypes[result]<<Str{};
    Parameter re{"实例",expression},match{"实例",result},input{"文本片段",string};
    c.command(1510,"平台编译正则","e_regex_create",boolean,
              {re,{"正则表达式文本",string},{"区分大小写",boolean}});
    c.command(1511,"平台正则为空","e_regex_empty",boolean,{re});
    c.command(1512,"平台正则文本","e_legacy_regex_pattern",string,{re});
    c.command(1513,"平台正则分组数","e_regex_groups",integer,{re});
    c.command(1514,"平台正则完整匹配","e_regex_test",boolean,{re,input});
    c.command(1515,"平台正则搜索片段","e_regex_find_slice",result,{re,input,{"原文偏移",integer}});
    c.command(1516,"平台正则替换片段","e_regex_replace_slice",string,
              {re,input,{"替换格式",string},{"次数",integer},{"包含不匹配部分",boolean}});
    c.command(1517,"平台正则搜索全部","e_regex_all",result,{re,{"原文",string}});
    c.signatures[1517].abi->flags|=64;
    c.signatures[1517].result+="[]";
    c.command(1518,"平台正则结果为空","e_regex_match_empty",boolean,{match});
    c.command(1519,"平台正则捕获范围","e_regex_range",boolean,
              {match,{"索引",integer},{"偏移",integer,ref},{"长度",integer,ref}});
}
} // namespace e::catalog
