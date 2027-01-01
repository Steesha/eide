#include "port_test.hpp"

namespace e::test {
namespace {
void deelxTests() {
    const auto api = nativeLibrary("DeelxRegEx");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size() == 38 && api.group.value(14) == 0 &&
                api.group.value(16) == 0,
            "DEELX 公开与隐藏成员");
    const Str file = "installed/e/lib/DeelxRegEx.fne";
    if (QFileInfo::exists(file)) {
        const auto sdk = Library::fromFile(file);
        require(api.types == sdk.types && api.guid == sdk.guid && api.major == sdk.major &&
                    api.minor == sdk.minor && api.typeEnglish == sdk.typeEnglish &&
                    api.memberEnglish == sdk.memberEnglish && api.enumOrder == sdk.enumOrder &&
                    api.enums == sdk.enums,
                "DEELX 原版枚举顺序及中英文名称");
        for (int i : api.nativeSymbols.keys()) {
            const auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(api.group.value(i) == sdk.group.value(i) &&
                        api.commands.value(i) == sdk.commands.value(i) &&
                        sdk.members.value(api.sourceOwners.value(i)).contains(i) &&
                        api.implementations.value(i).line > 0 && a.result == b.result &&
                        a.english == b.english && a.args == b.args && a.defaults == b.defaults && a.abi &&
                        b.abi && a.abi->result == b.abi->result && !((a.abi->flags ^ b.abi->flags) & 68),
                    "DEELX 原版方法 " + Str::number(i) + " " + sdk.commands[i]);
        }
    }
    expectRun("DeelxRegEx", R"ecc(.局部变量 正则, 正则表达式DEELX
.局部变量 当前, 搜索结果DEELX
.局部变量 全部, 搜索结果DEELX, , "0"
.局部变量 文, 文本型
.局部变量 宽文, 字节集
.局部变量 片段, 文本型, , "0"
.局部变量 宽片段, 字节集, , "0"
文 ＝ “中a12,b3”
调试输出 (正则.创建 (“(?<n>[a-z])(\d+)”), 正则.获取命名分组编号 (“n”))
当前 ＝ 正则.搜索 (文)
调试输出 (当前.获取开始位置 (), 当前.获取结束位置 (), 当前.取子匹配文本 (1), 当前.取子匹配文本 (“n”))
调试输出 (当前.是否匹配 (), 当前.取最大分组编号 (), 当前.取子表达式个数 ())
调试输出 (正则.取结果文本 () ＝ “”, 正则.取结果文本 (1), 正则.取结果文本 (1, 3))
调试输出 (正则.取结果文本 (3, 2), 正则.取结果文本 (2, 2) ＝ “”, 正则.取结果文本 (0, 2))
当前 ＝ 正则.搜索下一个 ()
调试输出 (当前.取匹配文本 (), 当前.获取分组开始位置 (1), 当前.获取分组结束位置 (2))
当前 ＝ 正则.搜索下一个 ()
调试输出 (当前.是否为空 (), 当前.是否匹配 (), 当前.取最大分组编号 (), 当前.取子表达式个数 ())
全部 ＝ 正则.搜索全部 (文)
调试输出 (取数组成员数 (全部), 全部 [2].取匹配文本 ())
片段 ＝ 正则.取所有匹配文本 (文, 1)
调试输出 (取数组成员数 (片段), 片段 [1])
调试输出 (正则.创建 (“x#换行符Y”, , 真), 正则.测试匹配 (“x” ＋ #换行符 ＋ “Y”))
文 ＝ “ab1,c2”
正则.创建 (“[0-9]”)
调试输出 (正则.替换 (文) ＝ “”, 正则.替换 (文, “”), 正则.替换 (文, “X”, 0, 0), 正则.替换 (文, “X”))
调试输出 (正则.替换 (文, “X”, 3, 1), 正则.替换 (文, “X”, , -1), 正则.替换 (“ab”, “X”))
宽文 ＝ {61,216,0,222,65,0,51,0,66,0,52,0,0,0}
调试输出 (正则.创建W (文本到UTF16 (“([a-z])(\d)” ), #正则常量.忽略大小写))
当前 ＝ 正则.搜索W (宽文)
调试输出 (当前.获取开始位置 (), 当前.获取结束位置 (), 当前.取子匹配文本W (2) ＝ {51,0,0,0})
宽片段 ＝ 正则.取所有匹配文本W (宽文)
调试输出 (取数组成员数 (宽片段), UTF16到文本 (宽片段 [2]), 正则.取结果文本W (0, 2) ＝ {61,216,0,222,0,0})
调试输出 (正则.替换W (宽文, 文本到UTF16 (“$2”)) ＝ {61,216,0,222,51,0,52,0,0,0})
返回 (0))ecc",
              "真 2\n1 4 12 a\n1 2 2\n真 a12,b3 a1\n2,b3 真 中a\nb3 6 6\n真 0 0 0\n2 b3\n"
              "1 a12\n真 真\n真 ab,c ab1,c2 abX,cX\nab1,cX abX,cX ab\n真\n2 4 真\n2 B4 真\n真\n");
}
} // namespace
void regexTests() {
    deelxTests();
    const auto api = nativeLibrary("RegEx");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size() == 11 &&
                api.writableProperties.value(1).contains("多行模式"),
            "正则表达式源码和多行属性");
    const Str sdkFile = "installed/e/lib/RegEx.fne";
    if (QFileInfo::exists(sdkFile)) {
        const auto sdk = Library::fromFile(sdkFile);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.types == sdk.types && api.props == sdk.props && api.propTypes == sdk.propTypes &&
                    api.typeEnglish == sdk.typeEnglish && api.memberEnglish == sdk.memberEnglish,
                "正则表达式 SDK 类型、属性和别名");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            if (sdk.group[i] == 0)
                continue;
            const auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(api.commands.value(i) == sdk.commands[i] && api.group.value(i) == sdk.group[i] &&
                        api.nativeSymbols.contains(i) && api.implementations.value(i).line > 0 &&
                        a.result == b.result && a.english == b.english && a.args == b.args &&
                        a.defaults == b.defaults && a.abi && b.abi && a.abi->result == b.abi->result &&
                        (a.abi->flags & 64) == (b.abi->flags & 64),
                    "正则表达式 SDK 命令 " + Str::number(i) + " " + sdk.commands[i]);
        }
    }
    expectRun("RegEx", R"ecc(.局部变量 甲, 正则表达式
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
返回 (0))ecc",
              "真 真 真\n假 ABC 3\n假 真 真\n真 假 真\n假 假 ^X.*ABC 假\n真 1\n2 真 25\n"
              "xb 2 A 5\n中[][A] M Nx\n真 真 真\nxAb 4\n假 真 0\n真\n真 1 真\n");
}
} // namespace e::test
