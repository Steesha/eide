#include "port_test.hpp"

namespace e::test {
void xmlTests() {
    auto lib = nativeLibrary("EXMLParser");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.size() == 1 && lib.nativeSymbols.size() == 34 &&
                lib.members.value(1).size() == 33,
            "XML 解析库源码和成员数量");
    const Str file = "installed/e/lib/EXMLParser.fne";
    if (QFileInfo::exists(file)) {
        const auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.members == sdk.members && lib.commands.size() == sdk.commands.size(),
                "XML 解析库成员编号和类型");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            if (sdk.commands.at(i) == "???") {
                require(!lib.nativeSymbols.contains(i) && lib.commands.at(i).isEmpty(),
                        "XML 解析库保留编号");
                continue;
            }
            const auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
            require(lib.commands.at(i) == sdk.commands.at(i) && lib.group.at(i) == sdk.group.at(i) &&
                        lib.implementations.value(i).line > 0 && a.english == b.english &&
                        a.args == b.args && a.result == b.result && a.defaults == b.defaults && a.abi &&
                        b.abi && a.abi->result == b.abi->result && !((a.abi->flags ^ b.abi->flags) & 64),
                    "XML 解析库接口 " + Str::number(i) + " " + sdk.commands[i]);
        }
    }
    expectRun(
        "EXMLParser", R"ecc(.局部变量 树, XML树
.局部变量 成功, 逻辑型
.局部变量 名称, 文本型
.局部变量 数量, 整数型
.局部变量 数据, 字节集
.局部变量 内容, 文本型, , "0"
调试输出 (树.创建 (“根”), 树.取根节点名 (名称), 名称, 树.取根节点名文本 (成功), 成功)
调试输出 (树.插入节点 (“根”, “项”, “a&b”), 树.插入节点 (“@1”, “项”, “”), 树.修改二进制值 (“根/@2”, {0, 1, 2, 250, 255}))
调试输出 (到文本 (树.取XML数据 (, 成功, “”, “”)), 成功)
调试输出 (树.取子节点数 (“根”, 数量), 数量, 树.取子节点个数 (“@1”, 成功), 成功, 树.取子节点个数 (“Root”, 成功), 成功)
调试输出 (树.取子节点名 (“根”, 内容), 取数组成员数 (内容), 内容 [1], 内容 [2])
调试输出 (树.取节点值 (“根/项”, 名称), 名称, 树.取节点值文本 (“@1/@2”))
调试输出 (树.取二进制值 (“根/@2”, 数据), 数据 ＝ {0, 1, 2, 250, 255}, 数据 ＝ 树.取节点值字节集 (“根/@2”, 成功), 成功)
调试输出 (树.插入属性 (“根”, “k”, “v”), 树.插入属性 (“根”, “k”, “v2”), 树.插入属性 (“根”, “j”, “w”))
调试输出 (树.取全部属性名 (“@1”, 内容), 内容 [1], 内容 [2], 树.取属性个数 (“根”, 成功), 成功)
调试输出 (树.取属性值 (“根”, “@1”, 名称), 名称, 树.修改属性名 (“根”, “@1”, “key”), 树.修改属性值 (“根”, “key”, “值”))
内容 ＝ 树.取所有属性名 (“根”, 成功)
调试输出 (成功, 内容 [1], 内容 [2], 树.取属性值文本 (“根”, “@1”), 树.删除属性 (“根”, “@2”))
调试输出 (树.批量取节点值 (“根/项”, 内容), 内容 [1], 内容 [2])
调试输出 (树.修改节点名 (“根/@2”, “第二”), 树.取节点名文本 (“@1/@2”))
内容 ＝ 树.取所有子节点名 (“根”, 成功)
调试输出 (成功, 内容 [1], 内容 [2], 树.修改节点值 (“根/第二”, “x<y”, 真))
调试输出 (到文本 (树.取XML数据 (“UTF-8”, 成功, “|”, “_”)))
调试输出 (树.删除节点 (“根”), 树.批量删除节点 (“根”), 树.删除节点 (“根/@1”), 树.取节点名文本 (“根/@1”))
调试输出 (树.批量取节点值 (“根/不存在”, 内容), 取数组成员数 (内容), 树.批量删除节点 (“根/不存在”), 树.批量修改节点值 (“根/不存在”, “n”))
调试输出 (匹配通配符 (“a?”, “Ab”), 匹配通配符 (“?”, “汉”), 匹配通配符 (“??”, “汉”), 匹配通配符 (“*”, “”), 匹配通配符 (“a*b?”, “a123bc”))
返回 (0))ecc",
        "真 真 根 根 真\n真 真 真\n"
        "<?xml version=\"1.0\" encoding=\"gb18030\"?><根><项>a&amp;b</项><项>AAEC+v8=</项></根> 真\n"
        "真 2 2 真 0 假\n真 2 项 项\n真 a&b AAEC+v8=\n真 真 真 真\n真 假 真\n真 k j 2 真\n"
        "真 v 真 真\n真 key j 值 真\n真 a&b AAEC+v8=\n真 第二\n真 项 第二 真\n"
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>|<根 key=\"值\">|_<项>a&amp;b</项>|_<第二><![CDATA[x<y]]></第二>|</根>\n"
        "假 假 真 第二\n真 0 真 真\n假 假 真 真 真\n");

    expectRun(
        "EXMLParser", R"ecc(.局部变量 树, XML树
.局部变量 副本, XML树
.局部变量 成功, 逻辑型
.局部变量 数据, 字节集
.局部变量 内容, 文本型, , "0"
数据 ＝ 到字节集 (“<r k='v'>pre<a><i1>甲</i1><i2>乙</i2></a>post<b><i1>丙</i1></b>end</r>”)
调试输出 (树.导入 (数据), 树.取节点值文本 (“r”), 树.取属性值文本 (“r”, “k”))
调试输出 (树.批量取节点值 (“r/*/i?”, 内容), 取数组成员数 (内容), 内容 [1], 内容 [2], 内容 [3])
调试输出 (树.批量修改节点值 (“r/*/@1”, “<值>”, 真), 树.批量删除节点 (“r/*/i2”))
数据 ＝ 树.取XML数据 (, 成功, “”, “”)
调试输出 (到文本 (数据))
调试输出 (树.导出到文件 (“示例.xml”, , “”, “”), 数据 ＝ 读入文件 (“示例.xml”))
调试输出 (副本.导入 (“示例.xml”), 副本.取节点值文本 (“r/@2/i1”, 成功), 成功, 副本.取XML数据 (, , “”, “”) ＝ 数据)
调试输出 (副本.导入 (数据), 副本.取节点值文本 (“@1/a/@1”))
调试输出 (副本.导入 (到字节集 (“<r><a></r>”)), 取字节集长度 (副本.取XML数据 (, 成功)), 成功)
调试输出 (副本.导入 (到字节集 (“<!DOCTYPE r><r/>”)), 副本.导入 (到字节集 (“<r>&unknown;</r>”)))
调试输出 (副本.导入 ({60, 114, 47, 62}), 副本.取根节点名文本 ())
调试输出 (到文本 (副本.取XML数据 ()))
树.释放 ()
调试输出 (取文本长度 (树.取根节点名文本 (成功)), 成功, 树.导入 (“找不到.xml”))
调试输出 (树.导入 (到字节集 (“<?xml version="1.0" encoding="GB18030"?><r>𠀀🙂</r>”)), 树.取节点值文本 (“r”))
调试输出 (副本.导入 (到字节集 (“<r>𐀀𠀀</r>”)), 副本.取节点值文本 (“r”))
返回 (0))ecc",
        "真 pre v\n真 3 甲 乙 丙\n真 真\n"
        "<?xml version=\"1.0\" encoding=\"gb18030\"?><r k=\"v\">pre<a><i1><![CDATA[<值>]]></i1></a><b><i1><![CDATA[<值>]]></i1></b></r>\n"
        "真 真\n真 <值> 真 真\n真 <值>\n假 0 假\n假 假\n真 r\n"
        "<?xml version=\"1.0\" encoding=\"gb18030\"?>\n<r/>\n0 假 假\n真 𠀀🙂\n真 𐀀𠀀\n");
    expectRun(
        "EXMLParser", R"ecc(.局部变量 树, XML树
.局部变量 副本, XML树
.局部变量 成功, 逻辑型
.局部变量 内容, 文本型, , "0"
树.创建 (“根”)
树.插入节点 (“根”, “叶”, “旧”)
副本 ＝ 树
副本.修改节点值 (“根/叶”, “新”)
调试输出 (树.取节点值文本 (“根/叶”), 副本.取节点值文本 (“根/叶”))
调试输出 (树.导出到文件 (“默认格式.xml”), 读入文件 (“默认格式.xml”) ＝ 树.取XML数据 ())
调试输出 (到文本 (树.取XML数据 ()))
内容 ＝ 副本.取所有属性名 (“无”, 成功)
调试输出 (成功, 取数组成员数 (内容))
树.释放 ()
调试输出 (树.导出到文件 (“默认格式.xml”), 取字节集长度 (读入文件 (“默认格式.xml”)) ＞ 0)
返回 (0))ecc",
        "旧 新\n真 真\n<?xml version=\"1.0\" encoding=\"gb18030\"?>\n<根>\n\t<叶>旧</叶>\n</根>\n假 0\n假 真\n");
}
} // namespace e::test
