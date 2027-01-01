#include "fixtures.hpp"
#include "suite.hpp"
#include "bytecode.hpp"
#include "syntax.hpp"

namespace e::tests {
namespace {
void testArchitectureGuards() {
    // Only exercise file conversion. No executable bytes are provided here.
    auto p = console(R"ecc(.局部变量 空数据, 字节集
.局部变量 数, 整数型
' 置入代码 (空数据)
调试输出 (“置入代码”)
置入代码 (空数据)
置入代码 (空数据)
调试输出 (“中间”)
.如果真 (取变量地址 (数) ≠ 0)
    调试输出 (“仅旧版”)
.如果真结束
返回 (0))ecc");
    Dependencies::addNativeLibrary(p, "spec");
    auto binary = encodeLegacy(p, {});
    Stats stats;
    auto imported = decodeLegacy(binary, {}, &stats);
    auto file = imported.editableSources().first();
    auto text = utf8(imported.files[file]);
    test(stats.x86Statements == 3 && text.count("#如果 已定义(WIN32) 且 已定义(X86)") == 2 &&
             text.count("#如果结束") == 2 && text.indexOf("#如果") > text.indexOf("“置入代码”"),
         "按记录识别指令、连续语句合并、忽略注释与字符串");
    for (auto &target : QStringList{"win64", "windows-arm64", "linux-x86", "macos-arm64"}) {
        auto view = preprocess(imported, MacroTarget::parse(target), true);
        auto source = utf8(view.files[file]);
        test(!source.contains("取变量地址") && !source.contains("仅旧版") &&
                 !source.contains("如果真结束") && source.contains("中间") && source.contains("“置入代码”"),
             "整块保护，不能留下半个流程 " + target);
    }
    test(encodeLegacy(imported, {}) == binary, "自动加入保护后仍可逐字节还原");
    QTemporaryDir dir;
    auto path = dir.filePath("保留.eproj");
    imported.write(path);
    test(encodeLegacy(Project::read(path), {}) == binary, "保护指令落盘后仍逐字节还原");
    auto named = console(".局部变量 WIN32, 字节集\n.局部变量 X86, 整数型\n置入代码 (WIN32)\n返回 (X86)");
    named.add("源码", "源码/另一个.ecc",
              ".版本 2\n.程序集 其它\n.子程序 WIN64, 整数型\n.局部变量 X86, 整数型\n返回 (X86)\n");
    auto namedOriginal = encodeLegacy(named, {});
    auto namedProject = decodeLegacy(namedOriginal, {});
    test(encodeLegacy(namedProject, {}) == namedOriginal, "架构保护不能改变与内置宏同名的原版变量或方法");
    auto sameName = console("置入代码 ()\n返回 (0)\n.子程序 置入代码\n返回 ()");
    auto local = decodeLegacy(encodeLegacy(sameName, {}), {});
    test(!usesMacros(local), "同名用户方法不加架构保护");
}

void testInheritedNames() {
    Symbols symbols;
    const Id unrelated = 0x49000001, base = 0x49000002, middle = 0x49000003, derived = 0x49000004;
    symbols.unit = derived;
    symbols.method = 0x04000007;
    symbols.baseClasses[derived] = middle;
    symbols.baseClasses[middle] = base;
    symbols.define(0x04000001, "同名", unrelated);
    symbols.define(0x04000003, "同名", base);
    test(symbols.findCommand("同名", 0).second == 0x04000003 &&
             symbols.findCommand("同名", unrelated).second == 0x04000001,
         "隐式接收者优先按继承链选择方法编号");
    symbols.define(0x04000005, "同名", middle);
    test(symbols.findCommand("同名", 0).second == 0x04000005 && symbols.find("同名", 0, 4) == 0x04000005,
         "最近的基类方法编号和子程序指针");
    symbols.define(0x1500000a, "属性", unrelated);
    symbols.define(0x1500000c, "属性", base);
    test(symbols.find("属性") == 0x1500000c, "诊断时定位基类的字段而非其他类的同名成员");
    symbols.define(0x05000011, "属性");
    test(symbols.find("属性") == 0x05000011, "基类私有字段不会遮蔽可访问的全局变量");
    symbols.define(0x2500000e, "属性", symbols.method);
    test(symbols.find("属性") == 0x2500000e, "局部变量仍优先于继承的字段");
    Library core;
    coreSymbols(core);
    symbols.libs.append(core);
    symbols.define(0x04000008, "写到文件", unrelated);
    test(symbols.findCommand("写到文件", 0) == qMakePair(0, Id(155)) &&
             symbols.findCommand("写到文件", unrelated) == qMakePair(-2, Id(0x04000008)),
         "未指定实例时不能把核心库命令编码为无关类方法");
    symbols.unit = unrelated;
    test(symbols.findCommand("写到文件", 0) == qMakePair(-2, Id(0x04000008)), "当前类的同名方法仍然优先");
    symbols.unit = 0x09000009;
    symbols.define(0x0400000a, "写到文件", 0x0900000b);
    test(symbols.findCommand("写到文件", 0) == qMakePair(-2, Id(0x0400000a)),
         "普通程序集的同名子程序优先于核心库");
}

void testLongIntegers() {
    auto p = console(R"ecc(.局部变量 长值, 长整数型
长值 ＝ 12345678901234567
调试输出 (长值, -12345678901234567, 9007199254740993, 9007199254740992)
调试输出 (9223372036854775807, -9223372036854775808)
调试输出 (到长整数 (“１２３”), 到长整数 (“－１２”), 到长整数 (“12E3”), 到长整数 (“+ 21”), 到长整数 (“1.9”))
调试输出 (到长整数 (“9223372036854775808”), 到长整数 (“-9223372036854775809”), 到长整数 (“18446744073709551616”))
返回 (0))ecc");
    const Str expected =
        "12345678901234567 -12345678901234567 9007199254740993 9007199254740992\n"
        "9223372036854775807 -9223372036854775808\n123 -12 12 0 1\n-9223372036854775808 9223372036854775807 0\n";
    test(run(p) == expected, "长整数边界和原版十进制文本转换");
    auto raw = encodeLegacy(p, {});
    auto restored = decodeLegacy(raw, {});
    test(run(restored) == expected && encodeLegacy(restored, {}) == raw,
         "导出 .e 时长整数不经过双精度舍入");
    reject([&] { encodeLiteral(expression("12345678901234567")); }, "无法精确保存长整数");
}

void testIntegerTables() {
    auto p = console(R"ecc(.局部变量 表, 整数型, , "0"
.局部变量 短表, 短整数型, , "18"
.局部变量 字节, 字节型, , "0"
.局部变量 长表, 长整数型, , "0"
.局部变量 次数, 整数型
.局部变量 i, 整数型
.计次循环首 (2, i)
    表 ＝ {10, 7, 10, 10, 8, 10, 9, 11, 17, 14, 13, 5, 13, 10, 12, 255}
    调试输出 (取数组成员数 (表), 表[1], 表[16])
    表[1] ＝ 42
.计次循环尾 ()
短表[18] ＝ 92
短表 ＝ {-1, 32768, 65535, 65537, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}
字节 ＝ {256, -1, 257, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17}
长表 ＝ {-1, -2147483648, 4294967297, -4294967299, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}
调试输出 (短表[1], 短表[2], 短表[3], 短表[4], 短表[18], 字节[1], 字节[2], 字节[3])
调试输出 (长表[1], 长表[2], 长表[3], 长表[4])
表 ＝ {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, -1, -32768}
调试输出 (表[15], 表[16], 尾项 ({0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 41000}))
表 ＝ {递增 (次数), 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 递增 (次数)}
调试输出 (表[1], 表[16], 次数)
返回 (0)
.子程序 尾项, 整数型
.参数 整数表, 整数型, 数组
返回 (整数表[16])
.子程序 递增, 整数型
.参数 次数, 整数型, 参考
次数 ＝ 次数 ＋ 1
返回 (次数))ecc");
    const Str expected = "16 10 255\n16 10 255\n-1 -32768 -1 1 92 0 255 1\n"
                         "-1 -2147483648 4294967297 -4294967299\n-1 -32768 41000\n1 2 2\n";
    const auto raw = encodeLegacy(p, {});
    auto old = decodeLegacy(raw, {});
    for (auto &project : {p, old}) {
        auto ir = compile(project, Output::IR, false, MacroTarget::parse("win32"));
        test(ir.contains("constant [16 x i8]") && ir.contains("constant [16 x i64]") &&
                 ir.count("call ptr @e_slot(") < 60,
             "整数表按宽度收紧，避免逐项展开");
        auto output = run(project);
        test(output == expected, "整数表截断、固定数组尾部和函数求值次数\n" + output);
    }
    test(encodeLegacy(old, {}) == raw, "整数表原格式再编码");
}

void testArrayOperations() {
    testIntegerTables();
    auto p = console(R"ecc(.局部变量 矩阵, 整数型, , "2,2"
.局部变量 一行, 整数型, , "2"
.局部变量 空行, 整数型, , "0"
.局部变量 索引, 整数型
.局部变量 文本, 文本型, , "0"
.局部变量 片段, 字节集, , "0"
.局部变量 人, 人员, , "1"
.局部变量 名单, 人员, , "0"
.局部变量 字节组, 字节型, , "0"
.局部变量 短数组, 短整数型, , "0"
.局部变量 浮点组, 小数型, , "2,2"
.计次循环首 (4, 索引)
    矩阵 [索引] ＝ 索引
.计次循环尾 ()
一行 [1] ＝ 5
一行 [2] ＝ 6
索引 ＝ 0
调试输出 (取数组成员数 (矩阵), 取数组下标 (矩阵), 取数组下标 (矩阵, 2), 取数组下标 (矩阵, 3), 取数组下标 (矩阵, 索引))
调试输出 (取数组成员数 (索引), 取数组下标 (索引))
加入成员 (矩阵, 一行)
一行 [2] ＝ -1
调试输出 (取数组成员数 (矩阵), 取数组下标 (矩阵), 取数组下标 (矩阵, 2), 矩阵 [5], 矩阵 [6])
插入成员 (矩阵, 2, 矩阵)
调试输出 (取数组成员数 (矩阵), 矩阵 [1], 矩阵 [2], 矩阵 [7], 矩阵 [8], 矩阵 [12])
加入成员 (矩阵, 空行)
调试输出 (删除成员 (矩阵, 2, 6), 删除成员 (矩阵, 5, 100), 取数组成员数 (矩阵), 矩阵 [4])
重定义数组 (矩阵, 真, 2, 2)
调试输出 (删除成员 (矩阵, 2), 取数组下标 (矩阵), 矩阵 [2])
重定义数组 (矩阵, 假, 1, 1)
加入成员 (矩阵, 7)
调试输出 (取数组下标 (矩阵), 矩阵 [2])
加入成员 (文本, 分割文本 (“甲/乙”, “/”, ))
加入成员 (文本, 文本)
文本 [1] ＝ “改”
调试输出 (取数组成员数 (文本), 文本 [1], 文本 [3], 文本 [4])
加入成员 (片段, {0, 255, 2})
加入成员 (片段, 片段)
调试输出 (取数组成员数 (片段), 片段 [2] ＝ {0, 255, 2})
人 [1].名字 ＝ “林”
加入成员 (名单, 人)
人 [1].名字 ＝ “周”
插入成员 (名单, 1, 名单)
名单 [1].名字 ＝ “许”
调试输出 (人 [1].名字, 名单 [1].名字, 名单 [2].名字)
加入成员 (字节组, {255, 1, 128})
数组排序 (字节组, )
插入成员 (短数组, 1, {2, -1, 0})
数组排序 (短数组, 假)
浮点组 [1] ＝ -0.75
浮点组 [2] ＝ 0.5
浮点组 [3] ＝ -0.125
数组排序 (浮点组, 真)
调试输出 (字节组 [1], 字节组 [3], 短数组 [1], 短数组 [3], 浮点组 [1][1], 浮点组 [2][2])
返回 (0)
.数据类型 人员
.成员 名字, 文本型)ecc");
    auto binary = encodeLegacy(p, {});
    auto old = decodeLegacy(binary, {});
    const Str expected =
        "4 2 2 0 2\n-1 0\n6 6 0 5 6\n12 1 1 6 2 6\n6 2 4 4\n1 3 3\n2 7\n4 改 甲 乙\n2 真\n周 许 林\n1 255 2 -1 -0.75 0.5\n";
    for (auto &project : {p, old}) {
        auto output = run(project);
        test(output == expected, "数组整批插入、展开、复制和删除数量\n" + output);
    }
    test(encodeLegacy(old, {}) == binary, "数组操作旧格式重编码");
    reject(
        [] { compile(console(".局部变量 行, 整数型, , \"2\"\n返回 (取数组下标 (行, 0))"), Output::Check); },
        "数组维索引必须大于或等于 1");
    reject(
        [] {
            compile(
                console(
                    ".局部变量 行, 整数型, , \"2\"\n.局部变量 列, 短整数型, , \"1\"\n加入成员 (行, 列)"),
                Output::Check);
        },
        "数组成员类型不匹配");
}

void testCorePrimitives() {
    auto host =
        console("调试输出 (取主机名 () ＝ krnln.取主机名 (), 取文本长度 (取主机名 ()) ＞ 0)\n返回 (0)");
    auto expectedHost = QSysInfo::machineHostName().isEmpty() ? "真 假\n" : "真 真\n";
    auto hostBytes = encodeLegacy(host, {});
    test(run(host) == expectedHost && run(decodeLegacy(hostBytes, {})) == expectedHost,
         "取主机名的普通调用、核心库限定调用和原版往返");
    for (auto target : {"win32", "win64"})
        test(compile(host, Output::IR, false, MacroTarget::parse(target)).contains("e_host_name"),
             "本机名在两个 Windows 目标都由运行时读取");
    auto p = console(R"ecc(.局部变量 数, 整数型
.局部变量 浮, 小数型
.局部变量 列, 字节集
.局部变量 副, 字节集
.局部变量 字, 文本型
.局部变量 另, 文本型
数 ＝ -8
调试输出 (左移 (9, 2), 左移 (数, 31), 右移 (数, 1), 右移 (数, 31))
调试输出 (左移 (1, 32), 左移 (1, 34), 右移 (数, 33), 左移 (1, -1), 右移 (数, -2))
调试输出 (合并整数 (65537, 2), 合并短整数 (257, 130), 二进制 (“10000001”), 反转整数字节序 (16909060))
调试输出 (二进制 (#位串), 合并短整数 (-1, -1), 反转整数字节序 (-2147483648))
调试输出 (取核心库版本 (), 取系统语言 () ≥ 1 且 取系统语言 () ≤ 4)
调试输出 (取运行时数据类型 (数), 取运行时数据类型 (列), 取运行时数据类型 (真), 取运行时数据类型 (1), 取运行时数据类型 (“文本”))
调试输出 (取运行时数据类型 (到长整数 (2)), 取运行时数据类型 (到短整数 (2)), 取运行时数据类型 (浮), 取运行时数据类型 ({1, 2}))
数 ＝ 1065353216
浮 ＝ -2
强制交换变量 (数, 浮)
调试输出 (数, 浮)
字 ＝ “甲”
另 ＝ “乙”
强制交换变量 (字, 另)
强制交换变量 (另, 另)
调试输出 (字, 另)
调试输出 (文本到UTF8 (“中A”) ＝ {228,184,173,65}, 文本到UTF16 (“中A”) ＝ {45,78,65,0,0,0}, 取字节集长度 (文本到UTF8 (“”)), 文本到UTF16 (“”) ＝ {0,0})
调试输出 (取统一文本 (“中A”) ＝ 文本到UTF16 (“中A”), 取统一文本 (“中A”, 真, 假) ＝ {45,78,65,0}, 取统一文本 (“中A”, 假) ＝ {228,184,173,65,0})
调试输出 (取统一文本 (“中A”, 假, 假) ＝ 文本到UTF8 (“中A”), 取统一文本长度 (“中A”), 取统一文本长度 (“中A”, 真), 取统一文本长度 (“中A”, 假))
调试输出 (UTF8到文本 ({228,184,173,65,0,66,0}), UTF16到文本 ({45,78,65,0,0,0,66,0}), UTF16到文本 ({45,78,65}), UTF16到文本 ({65}) ＝ “”)
列 ＝ {1,2,3,4,5,6,7,8}
副 ＝ 列
调试输出 (取字节集内整数 (列, 0), 取字节集内整数 (列, 1), 取字节集内整数 (列, 4), 取字节集内整数 (列, 2, 真))
置字节集内整数 (列, 2, 16909060, 真)
置字节集内整数 (列, -1, -1)
置字节集内整数 (列, 2147483647, -1)
调试输出 (列 ＝ {1,2,1,2,3,4,7,8}, 副 ＝ {1,2,3,4,5,6,7,8}, 取字节集内整数 (列, -1), 取字节集内整数 (列, 5))
置字节集内整数 (列, 1, -2147483648)
强制交换变量 (列, 副)
调试输出 (取字节集内整数 (副, 1), 取字节集内整数 (列, 1))
调试输出 (取代码 (“中ab”, ), 取代码 (“中ab”, 2), 取代码 (“中ab”, 3), 取代码 (“中ab”, 4))
调试输出 (取代码 (“”, 1), 取代码 (“中”, -1), 取代码 (“中”, 0), 取代码 (“中”, 3))
调试输出 (取运行时数据类型 (取代码 (“中”, 1)), 到字节 (取代码 (“中”, 1)), 取代码 (取文本左边 (“中”, 1), ))
返回 (0))ecc");
    p.add("源码", "源码/常量.ecc", ".版本 2\n.常量 位串, “11111111111111111111111111111111”\n");
    const Str expected =
        "36 0 -4 -1\n1 4 -4 -2147483648 -1\n131073 -32255 129 67305985\n"
        "-1 -1 128\n5.7 真\n-2147482879 -2147483643 -2147483646 -2147482879 -2147483644\n"
        "-2147482623 -2147483135 -2147482367 -2147483643\n-1073741824 1\n乙 甲\n"
        "真 真 0 真\n真 真 真\n真 2 2 4\n中A 中A 中 真\n67305985 84148994 134678021 50595078\n"
        "真 真 0 0\n-2147483648 84148994\n-42 -48 97 98\n0 0 0 0\n-2147482879 214 -42\n";
    auto actual = run(p);
    test(actual == expected, "原版移位、类型、Unicode 和字节集偏移\n" + actual);
    auto raw = encodeLegacy(p, {});
    auto restored = decodeLegacy(raw, {});
    test(run(restored) == expected && encodeLegacy(restored, {}) == raw, "新增核心库命令无损往返");
    auto extra = console(R"ecc(.局部变量 变值, 通用型
变值 ＝ 到字节 (2)
调试输出 (取运行时数据类型 (变值))
变值 ＝ 到小数 (2)
调试输出 (取运行时数据类型 (变值))
变值 ＝ “示例”
调试输出 (取运行时数据类型 (变值))
调试输出 (取统一文本长度 (“𠀀”), 取统一文本长度 (“𠀀”, 假), 文本到UTF16 (“𠀀”) ＝ {64,216,0,220,0,0}, UTF16到文本 (文本到UTF16 (“𠀀”)) ＝ “𠀀”)
返回 (0))ecc");
    test(run(extra) == "-2147483391\n-2147482367\n-2147483644\n2 4 真 真\n",
         "通用型保留装箱位宽，UTF-16 保留代理对");
    auto generic = console(R"ecc(.局部变量 表, 整数型, , "2,2"
.局部变量 标题, 文本型, , "1"
.局部变量 布尔, 逻辑型, , "1"
.局部变量 值, 整数型
.局部变量 数组, 通用型, , "1"
表 [2] ＝ 7
传递 (表, 表)
调试输出 (取数组下标 (表, 1), 取数组下标 (表, 2), 表 [1], 表 [2], 表 [6])
标题 [1] ＝ “原文”
替换 (标题, “新文字”)
调试输出 (标题 [1])
替换 (布尔, 真)
调试输出 (布尔 [1])
改值 (值, 值)
调试输出 (值)
替换 (数组, 8)
调试输出 (到整数 (数组 [1]))
调试输出 (成员数 (分割文本 (“甲-乙-丙”, “-”, )))
返回 (0)
.子程序 传递
.参数 甲, 通用型, 参考 数组
.参数 乙, 通用型, 参考 数组
调试输出 (取数组下标 (甲, 1), 取数组下标 (甲, 2))
甲 [1] ＝ 到整数 (乙 [2]) ＋ 1
乙 [2] ＝ 到整数 (甲 [1]) ＋ 1
重定义数组 (甲, 真, 2, 3)
甲 [6] ＝ 10
.子程序 替换
.参数 目标, 通用型, 参考 数组
.参数 输入, 通用型
目标 [1] ＝ 输入
.子程序 改值
.参数 甲, 通用型, 参考
.参数 乙, 通用型, 参考
甲 ＝ 1
乙 ＝ 到整数 (甲) ＋ 2
.子程序 成员数, 整数型
.参数 数据, 通用型, 数组
返回 (取数组成员数 (数据)))ecc");
    const Str result = "2 2\n2 3 8 9 10\n新文字\n真\n3\n8\n3\n";
    test(run(generic) == result, "通用型数组参数保留维度，重定义、同一变量重复传参和文本写回");
    auto legacy = encodeLegacy(generic, {});
    auto recovered = decodeLegacy(legacy, {});
    test(encodeLegacy(recovered, {}) == legacy && run(recovered) == result, "通用型作为原版参数和数组往返");
    auto choices = console(R"ecc(.局部变量 数据, 字节集
数据 ＝ 选择 (真, {0, 0}, 到字节集 (“abc”))
调试输出 (数据 ＝ {0, 0}, 选择 (假, 数据, {1, 2}) ＝ {1, 2})
数据 ＝ 多项选择 (2, {0}, 选择 (假, {2}, {3, 0, 4}))
调试输出 (数据 ＝ {3, 0, 4}, 取数组成员数 (选择 (真, {9, 8}, {7})))
返回 (0))ecc");
    test(run(choices) == "真 真\n真 2\n", "嵌套选择继承字节集上下文，普通数组保持数组类型");
    reject(
        [&] {
            compile(console(".局部变量 值, 字节集\n值 ＝ 选择 (真, {0}, {256})\n返回 (0)"), Output::Check);
        },
        "0 至 255");
    for (auto bad : QStringList{"", "111111111111111111111111111111111", "1 01", "2"})
        reject([&] { compile(console("返回 (二进制 (" + quote(bad) + "))"), Output::Check); },
               "二进制文本常量");
    reject([&] { compile(console(".局部变量 文, 文本型\n返回 (二进制 (文))"), Output::Check); },
           "需要文本常量");
    reject(
        [&] {
            compile(
                console(".局部变量 甲, 整数型\n.局部变量 乙, 长整数型\n强制交换变量 (甲, 乙)\n返回 (0)"),
                Output::Check);
        },
        "等宽");
    reject(
        [&] {
            compile(
                console(".局部变量 甲, 文本型\n.局部变量 乙, 长整数型\n强制交换变量 (甲, 乙)\n返回 (0)"),
                Output::Check);
        },
        "等宽");
}

void testCompileTimeValues() {
    auto p = console(
        R"ecc(调试输出 (条件宏是否存在 (“工程宏”), 条件宏是否存在 (“本地”), 条件宏是否存在 (#平台名))
#定义 本地 0
#ifdef 未定义
#undef 本地
#endif
调试输出 (条件宏是否存在 (“本地”), 条件宏是否存在 (“工程宏”))
#undef 工程宏
#undef 本地
调试输出 (条件宏是否存在 (“本地”), 条件宏是否存在 (“工程宏”))
辅助 ()
返回 (0))ecc");
    p.index["宏定义"] = Json{{"工程宏", false}};
    p.add("源码", "源码/辅助.ecc", R"ecc(.版本 2
.程序集 辅助集
.子程序 辅助
调试输出 (条件宏是否存在 (“工程宏”), 条件宏是否存在 (“本地”))
)ecc");
    p.add("源码", "源码/常量.ecc", ".版本 2\n.常量 平台名, “WIN32”\n");
    auto expected = Str("真 假 %1\n真 真\n假 假\n真 假\n");
    test(run(p) == expected.arg(MacroTarget::host().builtins().contains("WIN32") ? "真" : "假"),
         "条件宏按当前文件和行查询");
    auto raw = encodeLegacy(p, {});
    auto restored = decodeLegacy(raw, {});
    test(run(restored) == expected.arg("真") && encodeLegacy(restored, {}) == raw,
         "导出时按 Windows x86 折叠条件宏查询");
    auto names = console(R"ecc(.局部变量 记录, 资料
调试输出 (取程序名称 (1), 取程序名称 (2), 取程序名称 (3), 取程序名称 (4), 取程序名称 (6))
调试输出 (取运行时数据类型 (记录))
返回 (0))ecc");
    names.files[names.paths("源码").first()].replace("主程序", "Main程序集");
    names.add("源码", "源码/记录.ecc", ".版本 2\n.数据类型 资料\n.成员 号码, 整数型\n");
    BuildDirectory dir;
    auto file = dir.filePath("独立文件.eproj");
    auto project = decodeLegacy(encodeLegacy(names, {}), {});
    auto id = project.index.value("原格式")
                  .toObject()
                  .value("数据类型")
                  .toArray()
                  .first()
                  .toObject()
                  .value("编号")
                  .toDouble();
    project.index["名称"] = "程序标题";
    project.write(file, true);
    auto reopened = Project::read(file);
    test(!readFile(file).contains(dir.path().toUtf8()) &&
             run(reopened) == "_启动子程序 Main程序集 " + QDir::toNativeSeparators(file) +
                                  " 独立文件 程序标题\n" + Str::number(Id(id)) + "\n",
         "取程序名称、导入的数据类型编号与路径不持久化");
}
} // namespace

void valueTests() {
    testArchitectureGuards();
    testInheritedNames();
    testLongIntegers();
    testArrayOperations();
    testCorePrimitives();
    testCompileTimeValues();
}
} // namespace e::tests
