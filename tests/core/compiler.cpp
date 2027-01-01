#include "fixtures.hpp"
#include "suite.hpp"

namespace e::tests {
namespace {
void testCode() {
    auto p = console(R"ecc(.局部变量 计数，整数型
.局部变量 文本, 文本型
.局部变量 结果, 长整数型
结果 = 5000000000
.变量循环首 (8, 2, -2, 计数)
    .如果真 (计数 ＝ 6)
        到循环尾 ()
    .如果真结束
    加入 (文本, 到文本 (计数))
.变量循环尾 ()
调试输出 (文本, 结果 ＋ 1, 递归 (5))
返回 (0)
.子程序 加入
.参数 目标, 文本型, 参考
.参数 内容, 文本型
目标 ＝ 目标 ＋ 内容
.子程序 递归, 整数型
.参数 n, 整数型
.如果真 (n ≤ 1)
    返回 (1)
.如果真结束
返回 (n × 递归 (n - 1)))ecc");
    auto ir = compile(p, Output::IR);
    test(ir.contains("define i32 @main") && ir.contains("i64") && ir.contains("loop.test"), "LLVM IR");
    test(!ir.contains("@e_trace_") && compile(p, Output::IR, true).contains("@e_trace_bind"),
         "调试构建插入变量绑定，发布程序没有调试接口");
    test(run(p) == "842 5000000001 120\n", "递归、参考参数、长整数、变量循环");
    test(run(console("调试输出 (取文本长度 (“春风”), 取文本左边 (“春风”, 2))")) == "4 春\n",
         "易文本长度和子串");
    auto bad = console(".局部变量 a, 整数型, , \"3\"\n调试输出 (a[0])");
    test(run(bad, {}, 1).contains("越界"), "数组下标检查");
    reject([] { compile(console("缺少命令 ()"), Output::Check); }, "程序集1.ecc:4");
    reject([] { compile(console(".如果真 (真)"), Output::Check); }, "缺少 .如果真结束");
    reject([] { compile(console("返回 (“文本”)"), Output::Check); }, "不能将");
    reject([] { compile(console("到循环尾 ()"), Output::Check); }, "循环内");
    reject([] { compile(console(".如果 (真)\n.否则\n.否则\n.如果结束"), Output::Check); }, "重复");
}

void testTypes() {
    auto p = console(R"ecc(.局部变量 原件, 清单
.局部变量 副本, 清单
.局部变量 方法, 子程序指针
原件.名称 ＝ “原件”
原件.明细[2].数 ＝ 42
副本 ＝ 原件
更改 (副本)
方法 ＝ ＆类型测试
调试输出 (原件.名称, 原件.明细[2].数, 副本.名称, 副本.明细[2].数)
调试输出 (类型测试 (), 类型测试 (0), 指针是否有效 (方法))
.子程序 更改
.参数 清单项, 清单, 参考
清单项.名称 ＝ “副本”
清单项.明细[2].数 ＝ 73
.子程序 类型测试, 整数型
.参数 数值, 整数型, 可空
.如果真 (是否为空 (数值))
    返回 (15)
.如果真结束
返回 (数值))ecc");
    p.add(
        "源码", "源码/类型.ecc",
        ".版本 2\n.数据类型 清单\n.成员 名称, 文本型\n.成员 明细, 行, , \"2\"\n.数据类型 行\n.成员 数, 整数型\n");
    test(run(p) == "原件 42 副本 73\n15 0 真\n", "嵌套数据类型、参考参数、可空参数和子程序指针");
    auto copy = decodeLegacy(encodeLegacy(p, {}), {});
    test(run(copy) == run(p), "自定义数据类型导出后编译");
    // Verified independently in the original Windows parameter table.
    auto methods = copy.index["原格式"].toObject()["程序集"].toArray()[0].toObject()["子程序"].toArray();
    auto flag = [&](int m) {
        return methods.at(m).toObject()["参数"].toArray().at(0).toObject()["标志"].toInt();
    };
    test(flag(1) == 2 && flag(2) == 4, "参考和可空使用原版标志位");
    auto classes = console(R"ecc(.局部变量 众人, 人, , "0"
.局部变量 老师, 教师
.局部变量 学生, 人
加入成员 (众人, 老师)
加入成员 (众人, 学生)
调试输出 (众人[1].称呼 (), 众人[2].称呼 ())
.类 教师, 人
.子程序 称呼, 文本型, 公开
返回 (名字 () ＋ “老师”)
.类 人
.程序集变量 姓, 文本型
.子程序 _初始化
姓 ＝ “张”
.子程序 名字, 文本型
返回 (姓)
.子程序 称呼, 文本型, 公开
返回 (名字 () ＋ “同学”)
.子程序 _销毁
调试输出 (姓))ecc");
    test(run(classes) == "张老师 张同学\n张\n张\n张\n张\n", "数组持有独立副本，构造、销毁及虚方法分派");
    reject(
        [&] {
            compile(console(R"ecc(.局部变量 目标, 整数型, , "2"
写入 (目标)
返回 (0)
.子程序 写入
.参数 资料, 文本型, 数组
调试输出 (“匹配”))ecc"),
                    Output::Check);
        },
        "数组参数类型不符合");
    auto cyclic = console("返回 (0)\n.类 甲, 乙\n.类 乙, 甲");
    reject([&] { compile(cyclic, Output::Check); }, "循环包含");
    reject([&] { compile(console("返回 (0)\n.数据类型 圈\n.成员 成员1, 圈"), Output::Check); }, "循环包含");
    reject(
        [&] {
            compile(console("返回 (0)\n.类 甲\n.子程序 测试\n.类 乙, 甲\n.子程序 测试, 整数型"),
                    Output::Check);
        },
        "签名不一致");
}

void testBuildTypes() {
    auto app = console(R"ecc(.局部变量 类型值, 整数型
调试输出 (是否为调试版 ())
.计次循环首 (8, 类型值)
    调试输出 (取数据类型尺寸 (类型值))
.计次循环尾 ()
调试输出 (取数据类型尺寸 (#子程序指针型), 取数据类型尺寸 (#文本型), 取数据类型尺寸 (0))
返回 (0))ecc");
    auto expected = Str("\n1\n2\n4\n8\n4\n8\n4\n8\n%1 0 0\n").arg(sizeof(void *));
    test(run(app) == "假" + expected, "发布编译和原生指针尺寸");
    auto restored = decodeLegacy(encodeLegacy(app, {}), {});
    test(run(restored, {}, 0, {}, true) == "真" + expected, "调试编译和原版类型尺寸");
    reject([&] { compile(console("是否为调试版 (1)"), Output::Check); }, "参数数量");
    reject([&] { compile(console("取数据类型尺寸 ()"), Output::Check); }, "参数数量");
}

void testPackageConstants() {
    auto app = console(R"ecc(.局部变量 原数据, 字节集
.局部变量 副本, 字节集
.局部变量 原文, 文本型, , "0"
.局部变量 文本表, 文本型, , "0"
.局部变量 数值表, 整数型, , "0"
原数据 ＝ 复制易包常量 ({0, 127, 255})
副本 ＝ 复制易包常量 (原数据)
原数据 [1] ＝ 88
原文 ＝ {“甲”, “乙”}
文本表 ＝ 复制易包常量 (原文)
原文 [1] ＝ “丙”
数值表 ＝ 复制易包常量 ({5, 7})
调试输出 (复制易包常量 (“文本”), 原数据 [1], 副本 [1], 副本 [3], 文本表 [1], 文本表 [2], 数值表 [2], 复制易包常量 (40) ＋ 2)
返回 (0))ecc");
    auto original = encodeLegacy(app, {});
    auto restored = decodeLegacy(original, {});
    test(encodeLegacy(restored, {}) == original, "复制易包常量的命令编号及参数往返");
    test(run(app) == "文本 88 0 255 甲 乙 7 42\n" && run(restored) == "文本 88 0 255 甲 乙 7 42\n",
         "复制易包常量保留数据类型、数组元素和独立内容");
    for (auto call : {"载入易包文件 (“示例”)", "载入易包数据 (“示例”, {})", "卸载易包 (“示例”)",
                      "易包是否被载入 (“示例”)"})
        reject([&] { compile(console(Str(call) + "\n返回 (0)"), Output::Check); }, ".epk 易包");
    reject([&] { compile(console("复制易包常量 ()\n返回 (0)"), Output::Check); }, "参数数量");
}
} // namespace

void compilerTests() {
    testCode();
    testTypes();
    testBuildTypes();
    testPackageConstants();
}
} // namespace e::tests
