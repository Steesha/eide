#include "fixtures.hpp"
#include "suite.hpp"
#include "syntax.hpp"

namespace e::tests {
namespace {
void testReferenceValues() {
    auto dates =
        console("调试输出 ([100年1月1日], [2024年2月29日8时], 到时间 (“1970.01.01 08:00:00”))\n返回 (0)");
    auto dateBytes = encodeLegacy(dates, {});
    auto dateRound = decodeLegacy(dateBytes, {});
    test(encodeLegacy(dateRound, {}) == dateBytes &&
             run(dateRound) == "100年1月1日 2024年2月29日8时 1970年1月1日8时\n",
         "原格式和 LLVM 日期解析一致");
    auto call = console(R"ecc(.局部变量 数字, 整数型
.局部变量 原文, 文本型
.局部变量 原数据, 字节集
数字 ＝ 4
原文 ＝ “原文”
原数据 ＝ {1, 2}
修改 (数字 ＋ 1, 原文 ＋ “甲”, {7, 8}, 真)
调试输出 (数字, 原文, 原数据 [1])
修改 (数字, 原文, 原数据, 3.5)
调试输出 (数字, 原文, 原数据 [1])
返回 (0)
.子程序 修改
.参数 数, 整数型, 参考
.参数 文, 文本型, 参考
.参数 数据, 字节集, 参考
.参数 类型值, 通用型, 参考
调试输出 (数, 文, 数据 [1], 到文本 (类型值))
数 ＝ 12
文 ＝ “结果”
数据 ＝ {9}
类型值 ＝ 8)ecc");
    const auto values = run(call);
    test(values == "5 原文甲 7 真\n4 原文 1\n4 原文 1 3.5\n12 结果 9\n",
         "表达式引用临时槽与原变量写回 " + values);
    auto objects = console(R"ecc(.局部变量 行, 清单项
.局部变量 变体, 变体型
行.名称 ＝ “甲”
变体.赋值 (15)
检查 (行, 取运行时数据类型 (行))
检查 (变体, 取运行时数据类型 (变体))
更新 (行, 行)
更新变体 (变体)
调试输出 (行.名称, 变体.取数值 ())
返回 (0)
.子程序 检查
.参数 值, 通用型
.参数 类型号, 整数型
调试输出 (类型号 ＝ 取运行时数据类型 (值))
.子程序 更新
.参数 甲, 通用型, 参考
.参数 乙, 通用型, 参考
.局部变量 项, 清单项
项 ＝ 甲
项.名称 ＝ 项.名称 ＋ “乙”
甲 ＝ 项
项 ＝ 乙
调试输出 (项.名称)
.子程序 更新变体
.参数 值, 通用型, 参考
.局部变量 项, 变体型
项 ＝ 值
项.赋值 (项.取数值 () ＋ 2)
值 ＝ 项)ecc");
    objects.add("源码", "记录.ecc", ".数据类型 清单项\n.成员 名称, 文本型\n");
    test(run(objects) == "真\n真\n甲乙\n甲乙 17\n", "通用型结构和变体参数应保留真实类型、别名及所有权");
    objects.files[objects.paths("源码").first()].replace("更新变体 (变体)", "更新变体 (行)");
    test(run(objects, {}, 1).contains("对象类型不匹配"), "不能将通用型中的结构误作变体使用");
    auto rows = console(R"ecc(.局部变量 明细, 清单项, , "2,2"
.局部变量 包装, 变体型, , "1"
.局部变量 名称, 文本型, , "2"
明细 [2].名称 ＝ “原值”
传递 (明细, 明细)
调试输出 (取数组下标 (明细, 2), 明细 [1].名称, 明细 [2].名称, 明细 [6].名称 ＝ “”)
数组清零 (明细)
明细 [5].名称 ＝ “新值”
调试输出 (取数组成员数 (明细), 明细 [2].名称 ＝ “”, 明细 [5].名称)
包装 [1].赋值 (42)
读变体 (包装)
数组清零 (包装)
名称 [2] ＝ “文本”
数组清零 (名称)
调试输出 (包装 [1].取数值 (), 取数组成员数 (名称), 名称 [2] ＝ “”)
返回 (0)
.子程序 传递
.参数 甲, 通用型, 参考 数组
.参数 乙, 通用型, 参考 数组
.局部变量 项, 清单项
调试输出 (取数组下标 (甲, 1), 取运行时数据类型 (乙 [2]) ＝ 取运行时数据类型 (项))
重定义数组 (甲, 真, 2, 3)
项 ＝ 乙 [2]
项.名称 ＝ 项.名称 ＋ “甲”
甲 [1] ＝ 项
项 ＝ 乙 [1]
项.名称 ＝ 项.名称 ＋ “乙”
乙 [2] ＝ 项
.子程序 读变体
.参数 值, 通用型, 数组
.局部变量 项, 变体型
项 ＝ 值 [1]
调试输出 (项.取数值 ()))ecc");
    rows.add("源码", "表.ecc", ".数据类型 清单项\n.成员 名称, 文本型\n");
    auto rowsResult = run(rows);
    test(rowsResult == "2 真\n3 原值甲 原值甲乙 真\n6 真 新值\n42\n0 2 真\n",
         "通用型记录数组别名、扩容初始化、写回和数组清零 " + rowsResult);
    rows.files[rows.paths("源码").first()].replace("乙 [2] ＝ 项", "乙 [2] ＝ 1");
    test(run(rows, {}, 1).contains("对象类型不匹配"), "通用型数组不得写回错误的成员类型");
    auto chain = console(R"ecc(.局部变量 工厂, 工厂类
调试输出 (工厂.产生 ().读值 (), 新对象 ().读值 ())
返回 (0)
.子程序 新对象, 实例类
.局部变量 项, 实例类
返回 (项)
.类 工厂类
.子程序 产生, 实例类, 公开
返回 (新对象 ())
.类 实例类
.子程序 读值, 整数型, 公开
返回 (42))ecc");
    auto bytes = encodeLegacy(chain, {});
    auto round = decodeLegacy(bytes, {});
    test(bytes.contains(QByteArray::fromHex("38feff00053a")) &&
             !round.files[round.paths("源码").first()].contains("_符号_0500fffe") &&
             encodeLegacy(round, {}) == bytes && run(round) == "42 42\n",
         "以调用结果为接收者的原格式编码、解码、运行");
    chain.files[chain.paths("源码").first()].replace("工厂.产生 ().读值 ()",
                                                     "_符号_0500fffe[工厂.产生 ()].读值 ()");
    test(run(chain) == "42 42\n" && encodeLegacy(chain, {}) == bytes, "旧版导出工程的调用结果占位符");
    QTemporaryDir temp;
    auto mod = Project::createModule("工厂");
    auto source = chain.files[chain.paths("源码").first()];
    source.replace(".子程序 _启动子程序, 整数型", ".子程序 使用工厂, 整数型, 公开");
    mod.files[mod.paths("源码").first()] = source;
    auto file = temp.filePath("工厂/工厂.eproj");
    mod.write(file);
    auto entry = console("返回 (使用工厂 ())");
    Dependencies::addModule(entry, file, true);
    test(run(entry) == "42 42\n", "引用旧源码工程时保留调用接收者标记");
    auto narrow = console(R"ecc(.局部变量 数, 整数型
数 ＝ 65536
写低位 (数, 数)
调试输出 (数)
返回 (0)
.子程序 写低位
.参数 低字节, 字节型, 参考
.参数 低两字节, 短整数型, 参考
低两字节 ＝ 256
低字节 ＝ 7)ecc");
    test(run(narrow) == "65799\n", "较窄的参考整数在原位写入，保留高位和别名");
    auto cb = console("返回 (到整数 (&回调) ≠ 0)\n.子程序 回调");
    test(compile(cb, Output::Object, false, MacroTarget::parse("win32")).left(2).toHex() == "4c01",
         "Win32 子程序指针转换");
    reject([&] { compile(cb, Output::Check, false, MacroTarget::parse("win64")); }, "截断");
    auto stored = console(R"ecc(.局部变量 回调, 子程序指针
回调 ＝ &接收
返回 (到长整数 (回调) ＝ 到长整数 (&接收))
.子程序 接收, 逻辑型
.参数 参数, 整数型
.参数 成功, 逻辑型
返回 (成功))ecc");
    auto win32 = compile(stored, Output::IR, false, MacroTarget::parse("win32"));
    test(win32.count("define internal x86_stdcallcc i32 @win32.callback(") == 1 &&
             win32.contains("i32 %0, i32 %1") && win32.contains("zext i1"),
         "Win32 回调按值传递 32 位逻辑型，同一子程序只生成一个入口");
    for (auto target : {"win64", "linux-x86"})
        test(!compile(stored, Output::IR, false, MacroTarget::parse(target)).contains("win32.callback"),
             "非 Windows x86 目标保留本机调用约定");
    auto forwarding = console(R"ecc(.局部变量 过程, 子程序指针
过程 ＝ &定时
返回 (转交 (过程))
.子程序 转交, 整数型, 公开
.参数 回调, 子程序指针
返回 (到整数 (回调) ≠ 0)
.子程序 定时
.参数 数据, 整数型
.参数 完成, 逻辑型)ecc");
    forwarding.index["类型"] = "易模块";
    test(compile(forwarding, Output::IR, false, MacroTarget::parse("win32")).contains("x86_stdcallcc void"),
         "易模块公开方法可转交已保存的双参数回调");
    auto notifier = console(R"ecc(.局部变量 监听, 通知类
监听.设置 (1, &完成)
监听.设置 (, )
返回 (0)
.子程序 完成
.子程序 收到
.参数 回调, 无参回调, 可空
.类 通知类
.子程序 设置, , 公开
.参数 次数, 整数型, 可空
.参数 回调, 无参回调, 可空
收到 (回调))ecc");
    for (auto target : {"win32", "win64", "linux-x86"})
        compile(notifier, Output::Check, false, MacroTarget::parse(target));
    auto invalid = notifier;
    invalid.files[invalid.paths("源码").first()].replace(".子程序 完成", ".子程序 完成, 整数型");
    reject([&] { compile(invalid, Output::Check); }, "无参无返回值");
    invalid = notifier;
    invalid.files[invalid.paths("源码").first()].replace(".子程序 完成", ".子程序 完成\n.参数 值, 整数型");
    reject([&] { compile(invalid, Output::Check); }, "无参无返回值");
    invalid = notifier;
    invalid.files[invalid.paths("源码").first()].replace("无参回调, 可空", "无参回调, 参考");
    reject([&] { compile(invalid, Output::Check); }, "只能作为按值传递");
    invalid = notifier;
    invalid.files[invalid.paths("源码").first()].replace("1, &完成", "1, 0");
    reject([&] { compile(invalid, Output::Check); }, "编译时核对");
    auto obsolete = console("返回 (取子程序地址 (&接收, 1))\n.子程序 接收");
    reject([&] { compile(obsolete, Output::Check, false, MacroTarget::parse("win32")); },
           "原版核心库不支持取子程序地址");
}

void testPointerValues() {
    auto callbacks = console(R"ecc(.局部变量 数据, 字节集
.局部变量 方法, 子程序指针
.局部变量 位置, 整数型
数据 ＝ 到字节集 (&测试)
调试输出 (取字节集长度 (数据) ＝ 取数据类型尺寸 (#子程序指针型))
位置 ＝ 2
方法 ＝ 取字节集数据 ({0} ＋ 数据, #子程序指针型, 位置)
调试输出 (方法 ＝ &测试, 位置)
调试输出 (指针是否有效 (取字节集数据 ({1, 2, 3, 4, 5, 6, 7, 8}, #子程序指针型, )))
调试输出 (指针是否有效 (取字节集数据 (取字节集左边 (数据, 3), #子程序指针型, )))
返回 (0)
.子程序 测试
返回 ())ecc");
    test(run(callbacks) == "真\n真 -1\n假\n假\n", "只恢复本程序的完整子程序引用，拒绝未知和截断值");
    for (auto target : {"win32", "win64"}) {
        auto ir = compile(callbacks, Output::IR, false, MacroTarget::parse(target));
        test(ir.contains("procedure.lookup") && !ir.contains("inttoptr"), "不能把字节集直接解释成执行地址");
    }
    auto p = console(R"ecc(.局部变量 地址, 长整数型
.局部变量 数据, 字节集
地址 ＝ 取测试数据 ()
数据 ＝ 指针到字节集 (地址, 8)
调试输出 (指针到文本 (地址), 数据 ＝ {214, 208, 206, 196, 0, 255, 0, 128})
调试输出 (指针到整数 (地址 ＋ 8), 指针到小数 (地址 ＋ 12), 指针到双精度小数 (地址 ＋ 16))
调试输出 (取字节集数据 (指针到字节集 (地址 ＋ 8, 4), #整数型, ), 指针到文本 (地址 ＋ 4) ＝ “”)
数据 [1] ＝ 0
调试输出 (krnln.指针到字节集 (地址, 2) ＝ {214, 208}, 到字节集 (指针到文本 (地址)) ＝ {214, 208, 206, 196})
调试输出 (指针到整数 (0), 指针到文本 (0) ＝ “”, 取字节集长度 (指针到字节集 (0, 32)))
调试输出 (取字节集长度 (指针到字节集 (地址, -1)), 取字节集长度 (指针到字节集 (地址, 0)), 取字节集长度 (指针到字节集 (地址, 4294967297)))
调试输出 (指针到整数 (1), 取字节集长度 (指针到字节集 (1, 4)))
返回 (0))ecc");
    const Str fixture = ".外部命令 取测试数据, 长整数型, %1, “pointer_sample”, %2\n";
    p.add("源码", "测试数据.ecc", fixture.arg(quote(ECC_FOREIGN_FIXTURE), hostPlatform()).toUtf8());
    auto actual = run(p);
    test(actual == "中文 真\n-1234567 1.25 -2.75\n-1234567 真\n真 真\n0 真 0\n0 0 0\n0 0\n",
         "本进程缓冲区取值、未对齐数值、带零字节和地址边界 " + actual);
    p.files["测试数据.ecc"] = fixture.arg("“fixture.dll”", "Windows").toUtf8();
    test(compile(p, Output::Object, false, MacroTarget::parse("win32")).left(2).toHex() == "4c01",
         "指针命令生成 x86 对象");
    auto address = console("调试输出 (指针到整数 (-1))\n返回 (0)");
    test(compile(address, Output::IR, false, MacroTarget::parse("win32"))
             .contains("e_pointer_integer(i64 4294967295)"),
         "高位为 1 的 32 位地址按原始位模式传入运行库");
    reject([&] { compile(console("指针到字节集 (0)"), Output::Check); }, "参数数量");
    reject([&] { compile(console("指针到文本 (“零”)"), Output::Check); }, "地址");
    reject([&] { compile(console("指针到字节集 (0, )"), Output::Check); }, "缺少第 2 个参数");
    auto packed = console(R"ecc(调试输出 (到字节 ({255, 0}), 到短整数 ({254, 255}), 到整数 ({0, 0, 0, 128}))
调试输出 (到长整数 (到字节集 (4294967298)), 到小数 ({0, 0, 160, 63}), 到双精度小数 (到字节集 (-2.75)))
调试输出 (到整数 (到短整数 (取字节集中间 ({0, 24, 0, 0}, 2, 2))), 到整数 ({}))
返回 (0))ecc");
    test(run(packed) == "255 -2 -2147483648\n4294967298 1.25 -2.75\n24 0\n",
         "字节集按目标宽度转换为整数和浮点数");
    auto boxed = console(
        R"ecc(调试输出 (转换 (到字节 (255)) ＝ {255}, 转换 (到短整数 (-2)) ＝ {254, 255}, 转换 (1234567) ＝ 到字节集 (1234567))
调试输出 (转换 (4294967298) ＝ 到字节集 (4294967298), 转换 (到小数 (-2.5)) ＝ 到字节集 (到小数 (-2.5)), 转换 (3.125) ＝ 到字节集 (3.125))
调试输出 (转换 (真) ＝ {1, 0, 0, 0}, 转换 ([2024年2月29日]) ＝ 到字节集 ([2024年2月29日]))
调试输出 (转换 (“中文”) ＝ {214, 208, 206, 196}, 转换 (取文本左边 (“中”, 1)) ＝ {214}, 转换 (到字节集 (42)) ＝ {42, 0, 0, 0})
返回 (0)
.子程序 转换, 字节集
.参数 值, 通用型
返回 (到字节集 (值)))ecc");
    test(run(boxed) == "真 真 真\n真 真 真\n真 真\n真 真 真\n", "通用型保留数值的原始宽度和文本的原始字节");
    auto writable = console(R"ecc(.局部变量 字节, 字节型, , "5"
.局部变量 数据, 字节集
.局部变量 文字, 文本型
.局部变量 颜色, 整数型, , "2,3"
.局部变量 样本, 双精度小数型, , "3,2,1"
调试输出 (数据起点 (数据) ≠ 0, 文本起点 (文字) ≠ 0)
数据 ＝ {9, 9, 9, 9, 9, 9}
文字 ＝ “12345678”
写到内存 ({1, 0, 2, 3, 4, 5}, 数组起点 (字节) ＋ 1)
写到内存 (字节, 数据起点 (数据), 4)
写到内存 (“abc”, 文本起点 (文字), )
调试输出 (到字节集 (字节) ＝ {0, 1, 0, 2, 3}, 数据 ＝ {0, 1, 0, 2, 9, 9}, 文字)
调试输出 (指针到字节集 (数据起点 ({0, 255, 1}), 3) ＝ {0, 255, 1}, 指针到文本 (文本起点 (“a” ＋ “b”)))
调试输出 (指针到整数 (数组起点 (字节) － 8), 指针到整数 (数组起点 (字节) － 4))
颜色[2][3] ＝ 1729
调试输出 (指针到整数 (颜色起点 (颜色) － 12), 指针到整数 (颜色起点 (颜色) － 8), 指针到整数 (颜色起点 (颜色) － 4), 指针到整数 (颜色起点 (颜色) ＋ 20))
写到内存 ({33,0,0,0,99}, 颜色起点 (颜色) ＋ 20)
调试输出 (颜色[2][3], 取数组下标 (颜色, 1), 取数组下标 (颜色, 2))
重定义数组 (颜色, 假, 7, 1)
调试输出 (指针到字节集 (颜色起点 (颜色) － 12, 12) ＝ {2,0,0,0,7,0,0,0,1,0,0,0})
样本[3][2][1] ＝ -4.25
调试输出 (样本起点 (样本) ％ 8, 指针到整数 (样本起点 (样本) － 16), 指针到双精度小数 (样本起点 (样本) ＋ 40))
回写错误 (文字, 543)
调试输出 (文字, 取最后错误 (), krnln.取最后错误 ())
回写错误 (文字, 0)
调试输出 (取最后错误 ())
返回 (0))ecc");
    const Str pointers = R"ecc(.外部命令 数组起点, 长整数型, %1, “buffer_start”, %2
.参数 数据, 字节型, 数组
.外部命令 颜色起点, 长整数型, %1, “buffer_start”, %2
.参数 数据, 整数型, 数组
.外部命令 样本起点, 长整数型, %1, “buffer_start”, %2
.参数 数据, 双精度小数型, 数组
.外部命令 数据起点, 长整数型, %1, “buffer_start”, %2
.参数 数据, 字节集, 参考
.外部命令 文本起点, 长整数型, %1, “buffer_start”, %2
.参数 数据, 文本型, 参考
.外部命令 回写错误, , %1, “set_buffer_error”, %2
.参数 数据, 文本型, 参考
.参数 错误码, 整数型
)ecc";
    writable.add("源码", "缓冲.ecc", pointers.arg(quote(ECC_FOREIGN_FIXTURE), hostPlatform()).toUtf8());
    test(run(writable) ==
             "真 真\n真 真 abc\n真 ab\n1 5\n2 2 3 1729\n33 2 3\n真\n0 3 -4.25\nok 543 543\n0\n",
         "外部命令缓冲区保留数组维数、对齐和错误码，写入按元素区长度截断");
    auto borrowed = console(R"ecc(.局部变量 甲, 字节集
.局部变量 乙, 字节集
甲 ＝ 取重复字节集 (32769, {1,0,3,255})
乙 ＝ 取重复字节集 (32769, {2,0,4,254})
调试输出 (比较 (借用 (甲), 借用 (乙), 甲, 乙))
调试输出 (指针到字节集 (借用 ({1,2,3}) ＋ 1, 2) ＝ {2,3})
调试输出 (比较 (转交 (, 甲), 转交 (, 乙), 甲, 乙))
调试输出 (指针到字节集 (转交 (乙, {1,2,3}, 1), 2) ＝ {2,3})
返回 (0)
.子程序 转交, 长整数型
.参数 留空, 字节集, 可空
.参数 内容, 字节集
.参数 偏移, 整数型, 可空
返回 (借用 (内容) ＋ 偏移)
.子程序 借用, 长整数型
.参数 数据, 字节集
返回 (数据起点 (数据))
.子程序 比较, 逻辑型
.参数 左, 长整数型
.参数 右, 长整数型
.参数 甲, 字节集
.参数 乙, 字节集
.如果真 (左 ＝ 右)
    返回 (假)
.如果真结束
返回 (指针到字节集 (左, 取字节集长度 (甲)) ＝ 甲 且 指针到字节集 (右, 取字节集长度 (乙)) ＝ 乙))ecc");
    borrowed.add("源码", "缓冲.ecc", pointers.arg(quote(ECC_FOREIGN_FIXTURE), hostPlatform()).toUtf8());
    test(run(borrowed) == "真\n真\n真\n真\n",
         "按值字节集返回的地址可在表达式内转交，多个参数和偏移互不影响");
    borrowed.files[borrowed.paths("源码").first()].replace("调试输出 (比较 (借用 (甲), 借用 (乙), 甲, 乙))",
                                                           "写到内存 ({42}, 借用 (甲))");
    test(run(borrowed, {}, 1).contains("有效缓冲区"), "保留返回的数据不允许回写已退出的栈帧");
    auto readonly = writable;
    readonly.files[readonly.paths("源码").first()].replace("颜色起点 (颜色) ＋ 20)\n调试输出 (颜色[2]",
                                                           "颜色起点 (颜色) － 4)\n调试输出 (颜色[2]");
    test(run(readonly, {}, 1).contains("有效缓冲区"), "不得把数组维度当作可写的元素");
    auto invalid = writable;
    invalid.files[invalid.paths("源码").first()].replace("写到内存 (字节, 数据起点 (数据), 4)",
                                                         "写到内存 (字节, 数据起点 ({1, 2, 3}), 4)");
    test(run(invalid, {}, 1).contains("有效缓冲区"), "禁止向字节集常量的临时地址写入");
    writable.files[writable.paths("源码").first()] = R"ecc(.版本 2
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 数据, 字节集
.局部变量 地址, 长整数型
数据 ＝ {1, 2}
地址 ＝ 数据起点 (数据)
写到内存 (42, 地址)
返回 (0))ecc";
    test(run(writable, {}, 1).contains("有效缓冲区"), "不接受已经释放的外部参数缓冲区");
}

void testForeignLayout() {
    auto p = console(R"ecc(.局部变量 项目, 外部记录
.局部变量 偏移, 坐标记录, , "2"
.局部变量 选中, 逻辑型
.局部变量 缓冲, 文本型
.局部变量 数据, 字节集
项目.编号 ＝ 7
项目.权重 ＝ 1.25
项目.位置 [2].横 ＝ -6
项目.有效 ＝ 真
项目.名称 [1] ＝ 65
项目.标签 ＝ “中文”
项目.多行 [1] ＝ “abc”
项目.多行 [2] ＝ “clear”
项目.数据 ＝ {1, 0, 255}
缓冲 ＝ 取空白文本 (8)
数据 ＝ {2, 0, 1}
偏移 [1].纵 ＝ 17
调试输出 (更新项目 (项目, 项目, 偏移, 选中, , 缓冲, 缓冲, 数据))
调试输出 (项目.权重)
调试输出 (项目.位置 [1].纵)
调试输出 (项目.有效)
调试输出 (到文本 (项目.名称))
调试输出 (偏移 [2].横)
调试输出 (选中)
调试输出 (项目.标签, 项目.多行 [1], 项目.多行 [2] ＝ “”, 项目.数据 ＝ {1, 0, 7})
调试输出 (缓冲, 数据 ＝ {2, 0, 2})
返回 (0))ecc");
    const Str layout = R"ecc(.数据类型 坐标记录
.成员 横, 短整数型
.成员 纵, 短整数型
.数据类型 外部记录
.成员 编号, 字节型
.成员 权重, 双精度小数型
.成员 位置, 坐标记录, , "2"
.成员 有效, 逻辑型
.成员 名称, 字节型, , "5"
.成员 标签, 文本型
.成员 多行, 文本型, , "2"
.成员 数据, 字节集
.外部命令 更新项目, 整数型, %1, “update_entry”, %2
.参数 第一项, 外部记录, 参考
.参数 第二项, 外部记录
.参数 偏移, 坐标记录, 数组
.参数 标志, 逻辑型, 参考
.参数 可空值, 整数型, 参考 可空
.参数 缓冲, 文本型, 参考
.参数 同一缓冲, 文本型, 参考
.参数 数据, 字节集, 参考
)ecc";
    p.add("源码", "布局.ecc", layout.arg(quote(ECC_FOREIGN_FIXTURE), hostPlatform()).toUtf8());
    const auto actual = run(p);
    test(actual == "42\n2.5\n47\n假\nAB\n-13\n真\nnew ab! 真 真\n测试 真\n",
         "外部命令的嵌套记录、数组、别名、逻辑型和文本缓冲区写回 " +
             Str::fromLatin1(actual.toUtf8().toHex()));
    p.files["布局.ecc"] = layout.arg("“测试.dll”", "Windows").toUtf8();
    test(compile(p, Output::Object, false, MacroTarget::legacy()).left(2).toHex() == "4c01",
         "Win32 目标结构布局");
    p.files["布局.ecc"].replace(".成员 标签, 文本型", ".成员 标签, 文本型, 参考");
    reject([&] { compile(p, Output::Check, false, MacroTarget::legacy()); }, "参考成员");
    auto refs = console(R"ecc(.局部变量 首项, 传址记录
.局部变量 次项, 传址记录
首项.标签 ＝ 7
首项.整数 ＝ -9
首项.数值 ＝ 1.25
首项.逻辑 ＝ 真
首项.可空值 ＝ 10
首项.尾部 ＝ 300
调试输出 (修改记录 (首项, 次项, 3 ＋ 2))
调试输出 (首项.整数, 首项.数值, 首项.逻辑, 首项.可空值, 次项.整数, 首项.尾部)
返回 (0))ecc");
    const Str spec = R"ecc(.数据类型 传址记录
.成员 标签, 短整数型
.成员 整数, 整数型, 参考
.成员 数值, 双精度小数型, 参考
.成员 逻辑, 逻辑型, 参考
.成员 可空值, 短整数型, 参考
.成员 尾部, 整数型
.外部命令 修改记录, 整数型, %1, “update_references”, %2
.参数 首项, 传址记录, 参考
.参数 次项, 传址记录, 参考
.参数 常量, 整数型, 参考
)ecc";
    refs.add("源码", "传址.ecc", spec.arg(quote(ECC_FOREIGN_FIXTURE), hostPlatform()).toUtf8());
    auto updated = run(refs);
    test(updated == "1\n42 -1.75 真 0 -7 300\n", "参考成员的目标布局、读写、置空和指针替换 " + updated);
    auto nested = console(R"ecc(.局部变量 值, 明细项
.局部变量 记录, 外层
值.数量 ＝ 2
值.文本 ＝ “abc”
值.索引 ＝ 4
值.末项 ＝ 7
记录.内容 ＝ 值
记录.后续 ＝ 5
调试输出 (更新嵌套 (记录))
调试输出 (值.数量, 值.文本, 值.索引, 记录.内容.末项, 记录.后续)
返回 (0))ecc");
    const Str nestedSpec = R"ecc(.数据类型 明细项
.成员 数量, 整数型
.成员 文本, 文本型
.成员 索引, 整数型, 参考
.成员 末项, 整数型
.数据类型 外层
.成员 内容, 明细项, 参考
.成员 未设置, 明细项, 参考
.成员 后续, 整数型, 参考
.外部命令 更新嵌套, 整数型, %1, “update_nested”, %2
.参数 记录, 外层, 参考
)ecc";
    nested.add("源码", "嵌套.ecc", nestedSpec.arg(quote(ECC_FOREIGN_FIXTURE), hostPlatform()).toUtf8());
    auto value = run(nested);
    test(value == "1\n3 Abc 8 9 6\n", "嵌套参考记录、空指针、文本和下一参考成员写回 " + value);
    nested.files["嵌套.ecc"] = nestedSpec.arg("“fixture.dll”", "Windows")
                                   .toUtf8()
                                   .replace(".成员 文本, 文本型", ".成员 文本, 文本型, 参考")
                                   .replace(".外部命令", ".DLL命令");
    test(compile(nested, Output::Object, false, MacroTarget::parse("win32")).left(2).toHex() == "4c01",
         "DLL 的文本型参考成员及嵌套记录生成 Win32 对象");
}
} // namespace

void foreignTests() {
    testReferenceValues();
    testPointerValues();
    testForeignLayout();
}
} // namespace e::tests
