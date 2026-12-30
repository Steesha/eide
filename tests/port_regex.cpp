#include "port_test.hpp"

namespace e::test {
void regexTests() {
    const auto api=nativeLibrary("RegEx");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size()==11 &&
            api.writableProperties.value(1).contains("多行模式"),"正则表达式源码和多行属性");
    const Str sdkFile="installed/e/lib/RegEx.fne";
    if(QFileInfo::exists(sdkFile)) {
        const auto sdk=Library::fromFile(sdkFile);
        require(api.guid==sdk.guid && api.major==sdk.major && api.minor==sdk.minor &&
                api.types==sdk.types && api.props==sdk.props && api.propTypes==sdk.propTypes &&
                api.typeEnglish==sdk.typeEnglish && api.memberEnglish==sdk.memberEnglish,
                "正则表达式 SDK 类型、属性和别名");
        for(int i=0;i<sdk.commands.size();++i) {
            if(sdk.group[i]==0) continue;
            const auto a=api.signatures.value(i),b=sdk.signatures.value(i);
            require(api.commands.value(i)==sdk.commands[i] && api.group.value(i)==sdk.group[i] &&
                    api.nativeSymbols.contains(i) && api.implementations.value(i).line>0 &&
                    a.result==b.result && a.english==b.english && a.args==b.args &&
                    a.defaults==b.defaults && a.abi && b.abi &&
                    a.abi->result==b.abi->result && (a.abi->flags&64)==(b.abi->flags&64),
                    "正则表达式 SDK 命令 "+Str::number(i)+" "+sdk.commands[i]);
        }
    }
    expectRun("RegEx",R"ecc(.局部变量 甲, 正则表达式
.局部变量 乙, 搜索结果
.局部变量 副本, 正则表达式
.局部变量 全部, 搜索结果, , "0"
.局部变量 原文, 文本型
.局部变量 位, 整数型
原文 ＝ “X” ＋ #换行符 ＋ “ABC”
调试输出 (甲.多行模式, 甲.是否为空 (), 甲.创建 (“^abc”, 假))
乙 ＝ 甲.搜索 (原文)
调试输出 (乙.是否为空 (), 乙.取匹配文本 (原文, 位), 位)
副本 ＝ 甲
甲.多行模式 ＝ 假
乙 ＝ 甲.搜索 (原文)
调试输出 (甲.多行模式, 副本.多行模式, 乙.是否为空 ())
调试输出 (甲.创建 (“^X.*ABC”), 甲.多行模式, 甲.匹配 (原文))
调试输出 (甲.创建 (“(x”), 甲.创建 (“”), 甲.取文本 (), 甲.是否为空 ())
原文 ＝ “中xbxAb”
调试输出 (甲.创建 (“x(a)?b”, 假), 甲.取子表达式个数 ())
全部 ＝ 甲.搜索全部 (原文)
位 ＝ 25
调试输出 (取数组成员数 (全部), 全部 [1].取子匹配文本 (原文, 1, 位) ＝ “”, 位)
调试输出 (全部 [1].取子匹配文本 (原文, 0, 位), 位, 全部 [2].取子匹配文本 (原文, 1, 位), 位)
调试输出 (甲.替换 (原文, “[$1]”), 甲.替换 (原文, “M”, , , 假, 假), 甲.替换 (原文, “N”, 3, 3))
乙 ＝ 甲.搜索 (原文, 0)
调试输出 (乙.是否为空 (), 甲.替换 (原文, “X”, 3, 6) ＝ “”, 甲.替换 (原文, “X”, 1, -1) ＝ “”)
乙 ＝ 甲.搜索 (原文, 5, 3)
调试输出 (乙.取匹配文本 (原文, 位), 位)
甲.创建 (“a*”)
乙 ＝ 甲.搜索 (“bb”, 1, 0)
调试输出 (乙.是否为空 (), 乙.取匹配文本 (“bb”, 位) ＝ “”, 位)
乙 ＝ 甲.搜索 (“bb”, 3)
调试输出 (乙.是否为空 ())
甲.创建 (“.”)
乙 ＝ 甲.搜索 (原文, 2, 1)
调试输出 (到字节集 (乙.取匹配文本 (原文, 位)) ＝ {208}, 位, 到字节集 (甲.替换 (原文, “$&”, 1, 1)) ＝ {214})
返回 (0))ecc","真 真 真\n假 ABC 3\n假 真 真\n真 假 真\n假 假 ^X.*ABC 假\n真 1\n2 真 25\n"
            "xb 2 A 5\n中[][A] M Nx\n真 真 真\nxAb 4\n假 真 0\n真\n真 1 真\n");
}
} // namespace e::test
