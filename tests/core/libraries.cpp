#include "fixtures.hpp"
#include "suite.hpp"
#include <QFile>
#include <QScopeGuard>

namespace e::tests {
namespace {
void testSpecial() {
    const auto spec = nativeLibrary("spec");
    test(!spec.sourceProject.isEmpty() && spec.compilerCommands == QSet<int>{4, 5, 12} &&
             spec.nativeSymbols.size() == 6 && spec.implementations.size() == 3 &&
             spec.implementations.contains(13) && spec.unavailableCommands.size() == 10,
         "特殊功能库区分变参内建命令与易语言实现");
    if (QFileInfo::exists("installed/e/lib/spec.fne")) {
        const auto sdk = Library::fromFile("installed/e/lib/spec.fne");
        test(spec.commands == sdk.commands && spec.categories == sdk.categories && spec.group == sdk.group,
             "特殊功能支持库的命令、隐藏编号和分类");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            const auto &a = sdk.signatures.value(i), &b = spec.signatures.value(i);
            test(a.args == b.args && a.result == b.result && a.variadic == b.variadic &&
                     a.english == b.english,
                 "特殊功能支持库原版参数和英文名 " + sdk.commands.at(i));
        }
    }
    auto program = Project::create("格式化", false);
    program.files[program.paths("源码").first()] = R"ecc(.版本 2
.支持库 spec
.程序集 格式化
.子程序 _启动子程序, 整数型
.局部变量 项, 文本型, , "2"
.局部变量 参数, 文本型
.局部变量 数据, 字节集
项 [1] ＝ “甲”
项 [2] ＝ “乙”
数据 ＝ {0, 127, 255}
调试输出 (“易”, 数据, 项)
调试输出 (取文本 (“~%s~ 第%d次%n%T和%t”, “测试”, 8, 项))
调试输出 (取文本_属性设置 (, “(”, “)”, “@”))
取文本_属性读取 (, , , 参数)
调试输出 (参数, 取文本 (“(@s)”, “示例”))
调试输出 (取文本_属性设置 (“12345678901”, , , ))
调试输出 (取文本_属性设置 (, “|”, , ))
调试输出 (取文本 (“|@s)”, “保留”))
调试输出 (取文本_属性设置 (, , , “”))
取文本_属性读取 (, , , 参数)
调试输出 (取文本长度 (参数), 取文本 (“@s”, 8))
调试输出 (取文本_属性设置 (“|”, , , “!”))
取文本_属性读取 (, , , 参数)
调试输出 (取文本长度 (参数))
验证 (真, 1, 项)
延迟 (0)
返回 (0)
)ecc";
    auto raw = encodeLegacy(program, {});
    auto restored = decodeLegacy(raw, {});
    test(encodeLegacy(restored, {}) == raw, "特殊功能支持库的变长参数往返");
    auto out = run(restored);
    test(out == "“易” | 字节集:3{0,127,255} | 数组:2{“甲”,“乙”}\n"
                "““测试” 第8次\n“甲”和\"乙\"”\n真\n“@” | ““示例””\n假\n"
                "真\n““保留””\n真\n0 | “@s”\n假\n0\n",
         "取文本属性、数组与字节集 " + out);
    auto config = console(R"ecc(.局部变量 路径, 文本型
.局部变量 分组, 文本型, , "0"
路径 ＝ 取运行目录 () ＋ “\中文.ini”
调试输出 (写配置项 (路径, “应用程序”, “版本”, “1.2.3”), 写配置项 (路径, “Group”, “Name”, “'易语言'”))
分组 ＝ 取配置节名 (路径)
调试输出 (取数组成员数 (分组), 分组 [1], 分组 [2], 读配置项 (路径, “group”, “NAME”, “没有”))
调试输出 (写配置项 (路径, “Group”, “Name”, ), 读配置项 (路径, “Group”, “Name”, “没有”))
调试输出 (写配置项 (路径, “应用程序”, , ), 读配置项 (路径, “应用程序”, “版本”, “已删除”))
调试输出 (写到文件 (路径, {255, 254, 91, 0, 65, 0, 93, 0, 10, 0, 75, 0, 61, 0, 67, 0, 10, 0}))
调试输出 (读配置项 (路径, “A”, “K”, ), 写配置项 (路径, “A”, “K”, “测试”), 读配置项 (路径, “a”, “k”, ))
置剪辑板文本 (“你好”)
调试输出 (剪辑板中可有文本 (), 取剪辑板文本 (), 取屏幕宽度 () ＞ 0, 取屏幕高度 () ＞ 0)
清除剪辑板 ()
调试输出 (剪辑板中可有文本 ())
返回 (0))ecc");
    out = run(config);
    test(out == "真 真\n2 应用程序 Group 易语言\n真 没有\n真 已删除\n真\nC 真 测试\n真 你好 真 真\n假\n",
         "配置项、UTF-16、桌面和剪辑板 " + out);
}

void testDesktopLibrary() {
    auto desktop = [](const Str &body) {
        auto p = console(body);
        p.files[p.paths("源码").first()].prepend(".支持库 shell\n");
        return p;
    };
    QTemporaryDir temp;
    test(temp.isValid(), "操作系统界面支持库临时目录");
    QDir base(temp.path());
    for (auto name : {"输入", "复制", "移动", "输入/子目录"})
        test(base.mkpath(name), "创建文件操作测试目录");
    saveFile(base.filePath("输入/甲.txt"), "abc");
    saveFile(base.filePath("输入/乙.txt"), "def");
    saveFile(base.filePath("输入/子目录/丙.bin"), Bytes("0\0a", 3));
    auto p = desktop(Str(R"ecc(.局部变量 源, 文本型, , "2"
.局部变量 临时, 文本型
临时 ＝ 取特定目录 (#临时文件目录)
调试输出 (取文本长度 (临时) ＞ 0, 取文本右边 (临时, 1), 取特定目录 (200) ＝ “”)
调试输出 (进度复制文件 (“@root@/复制”, “@root@/输入/*.txt”), 进度复制文件 (“@root@/复制”, “@root@/输入/甲.txt”))
源 [1] ＝ “@root@/复制/甲.txt”
源 [2] ＝ “@root@/复制/乙.txt”
调试输出 (进度移动文件 (“@root@/移动”, 源), 进度复制文件 (“@root@/复制”, “@root@/输入/子目录”))
调试输出 (进度复制文件 (“@root@/输入/子目录”, “@root@/输入”), 浏览文件夹 (“测试”) ＝ “”)
执行 (, “@root@/输入/甲.txt”, , )
返回 (0))ecc")
                         .replace("@root@", temp.path()));
    test(Dependencies::inspect(p).nativeTargets() == allPlatforms(), "跨平台的文件和目录命令");
    auto actual = run(p, {"--ecc-test"});
    test(actual == "真 " + Str(QDir::separator()) + " 真\n真 假\n真 真\n假 真\n" &&
             !QFileInfo::exists(base.filePath("复制/甲.txt")) &&
             readFile(base.filePath("移动/甲.txt")) == "abc" &&
             readFile(base.filePath("移动/乙.txt")) == "def" &&
             readFile(base.filePath("复制/子目录/丙.bin")) == Bytes("0\0a", 3),
         "文件名、通配符、文本数组和目录操作\n" + actual);
    auto shortcut = desktop(Str("调试输出 (创建快捷方式 (“%1/快捷”, “%1/输入/甲.txt”))\n"
                                "调试输出 (查询快捷方式 (“%1/快捷”))\n返回 (0)")
                                .arg(temp.path()));
    auto allowed = Dependencies::inspect(shortcut);
    test(allowed.nativeTargets() == QStringList{"Windows"} &&
             allowed.summary().contains("查询快捷方式 需要 Windows") &&
             allowed.problems("Linux").join(" ").contains("创建快捷方式"),
         "按实际使用的命令限制平台");
#ifdef Q_OS_WIN
    auto linked = run(shortcut, {"--ecc-test"});
    test(linked.startsWith("真\n") &&
             QFileInfo(linked.section('\n', 1, 1)) == QFileInfo(base.filePath("输入/甲.txt")),
         "Windows 快捷方式往返 " + linked);
#endif
    auto win = desktop("调试输出 (取特定目录 (#Windows系统目录))");
    test(Dependencies::inspect(win).nativeTargets() == QStringList{"Windows"}, "Windows 专用目录");
    auto idle = desktop("' 查询快捷方式 (“无效”)\n.禁用 删除到回收站 (#不显示进度, “无效”)\n"
                        ".禁用 查询快捷方式 (“无效”)\n调试输出 (“#Windows系统目录”)");
    test(Dependencies::inspect(idle).nativeTargets() == allPlatforms(), "注释、禁用语句和文本不约束平台");
    auto missing = desktop("关闭系统 (#关机, 假)");
    test(Dependencies::inspect(missing).nativeTargets().isEmpty(), "未移植的命令应在编译前报告");
    reject([&] { compile(desktop("进度复制文件 (“目录”, 123)"), Output::Check); }, "需要文本或文本数组");
}
} // namespace

void libraryTests() {
    QTemporaryDir empty;
    test(empty.isValid(), "空库目录");
    auto previous = qgetenv("ECC_LIB");
    qputenv("ECC_LIB", empty.path().toUtf8());
    const auto restore = qScopeGuard([&] {
        if (previous.isNull())
            qunsetenv("ECC_LIB");
        else
            qputenv("ECC_LIB", previous);
    });
    textLibraryTests();
    testSpecial();
    mathLibraryTests();
    testDesktopLibrary();
    auto binary = console(R"ecc(.局部变量 数据, 字节集
.局部变量 另存, 字节集
.局部变量 下标, 整数型
.局部变量 字组, 字节集, , "0"
.局部变量 整组, 短整数型, , "3"
数据 ＝ 到字节集 (“AB”) ＋ 取空白字节集 (1) ＋ 到字节集 (67)
下标 ＝ 1
调试输出 (取字节集数据 (数据, #文本型, 下标), 下标, 取字节集数据 (数据, #整数型, 下标), 下标)
调试输出 (取字节集长度 (数据), 取字节集数据 (数据, #短整数型), 数据[4])
另存 ＝ 数据
另存[2] ＝ 68
调试输出 (数据[2], 另存[2], 取字节集数据 (另存, #字节型, 2))
调试输出 (取字节集长度 (到字节集 (真)), 取字节集数据 (到字节集 (真), #逻辑型), 取字节集数据 (到字节集 (1.25), #双精度小数型))
数据 ＝ 取重复字节集 (3, 到字节集 (“ab”))
调试输出 (倒找字节集 (数据, 到字节集 (“ab”), 3), 寻找字节集 (数据, 到字节集 (“ab”), 2))
调试输出 (到文本 (字节集替换 (数据, 7, 2, 到字节集 (“C”))), 到文本 (子字节集替换 (数据, 到字节集 (“ab”), 到字节集 (“C”), 2, 1)))
复制数组 (字组, 分割字节集 (数据, 到字节集 (“b”), 2))
调试输出 (取数组成员数 (字组), 到文本 (字组[1]), 到文本 (取字节集中间 (数据, 2, 3)))
整组 ＝ {1, 2, -1}
数据 ＝ 到字节集 (整组)
调试输出 (取字节集长度 (数据), 取字节集数据 (数据, #短整数型, 5), 数据[6])
返回 (0))ecc");
    auto byteResult = run(binary);
    test(byteResult ==
             "AB 4 67 -1\n7 16961 67\n66 68 68\n4 真 1.25\n1 3\nabababC abCab\n2 a bab\n6 -1 255\n",
         "字节集读写、索引、复制与切片 " + byteResult);
    auto data = console(R"ecc(.局部变量 缓冲, 字节集
.局部变量 编码器, 整数型
.局部变量 成功, 逻辑型
缓冲 ＝ 到字节集 (“abc”)
调试输出 (到文本 (解压数据 (#原版压缩包)), 压缩数据 (缓冲) ＝ #原版压缩包, 取数据摘要 (缓冲))
调试输出 (取字节集长度 (压缩数据 (到字节集 (“”))), 取字节集长度 (解压数据 (缓冲)))
缓冲 ＝ 到字节集 (“A易”)
编码器 ＝ 编码转换_打开 (#编码_GBK, #编码_UTF_16)
调试输出 (编码转换_转换 (编码器, 缓冲, 成功) ＝ #有标记, 成功)
调试输出 (编码转换_转换 (编码器, 缓冲, 成功) ＝ #无标记, 成功)
调试输出 (编码转换_关闭 (编码器), 编码转换_关闭 (编码器))
调试输出 (取字节集长度 (编码转换_转换 (编码器, 缓冲, 成功)), 成功)
调试输出 (编码转换 (缓冲, #编码_GBK, #编码_UTF_8) ＝ #八位)
调试输出 (到文本 (编码转换 (#八位, #编码_UTF_8, #编码_GBK, 成功)), 成功)
调试输出 (取字节集长度 (编码转换 (#八位, #编码_UTF_8, #编码_ASCII, 成功)), 成功)
调试输出 (取字节集长度 (编码转换 (#断字, #编码_UTF_8, #编码_GBK, 成功)), 成功)
调试输出 (编码转换_打开 (“not_an_encoding”, #编码_GBK))
返回 (0))ecc");
    Str assets = ".支持库 dp1\n.支持库 iconv\n";
    auto blob = [&](const Str &name, const Bytes &hex) {
        auto file = "资源/" + name + ".bin";
        data.add("资源", file, Bytes::fromHex(hex));
        assets += ".图片 " + name + ", “" + file + "”\n";
    };
    blob("原版压缩包", "0D0F3E0303000000789C4B4C4A0600024D0127");
    blob("有标记", "FEFF00416613");
    blob("无标记", "00416613");
    blob("八位", "41E69893");
    blob("断字", "E5");
    data.add("源码", "库.ecc", assets.toUtf8());
    auto content = compile(data, Output::IR);
    auto iconv = nativeLibrary("iconv");
    auto usesEncoding = [&](const Bytes &ir, int index) {
        const auto symbol = iconv.nativeSymbols.value(index).toLatin1();
        return !symbol.isEmpty() && ir.contains("@" + symbol + "(");
    };
    const auto dp1 = nativeLibrary("dp1");
    const auto compress = dp1.nativeSymbols.value(0).toLatin1();
    test(!dp1.sourceProject.isEmpty() && dp1.implementations.size() == 3 && !compress.isEmpty() &&
             content.contains("@" + compress + "(") && usesEncoding(content, 2) &&
             !content.contains("@e_native_symbol(") && !content.contains(".fne"),
         "支持库使用本机 ABI");
    auto output = run(data);
    test(
        output ==
            "abc 真 900150983cd24fb0d6963f7d28e17f72\n8 0\n真 真\n真 真\n真 假\n0 假\n真\nA易 真\n0 假\n0 假\n-1\n",
        "原版压缩格式和编码转换  " + output);
    auto offline = encodeLegacy(data, {});
    auto restored = decodeLegacy(offline, {});
    test(encodeLegacy(restored, {}) == offline && usesEncoding(compile(restored, Output::IR), 0),
         "多库离线常量及命令编号往返");
    auto p = Project::read("examples/农历日期/农历日期.eproj");
    auto deps = Dependencies::inspect(p);
    test(deps.targets == allPlatforms() && deps.problems().isEmpty() && deps.items.last().builtin,
         "无原版 FNE 时解析原生支持库");
    const auto calendar = nativeLibrary("CnCalendar");
    const auto lunar = calendar.nativeSymbols.value(0).toLatin1();
    test(!calendar.sourceProject.isEmpty() && !lunar.isEmpty() && calendar.implementations.size() == 15 &&
             calendar.nativeWidgetCommands == QSet<int>{30, 31, 32, 33, 34, 50, 51, 52},
         "农历支持库同时保留源码命令与日期控件");
    if (QFileInfo::exists("installed/e/lib/CnCalendar.fne")) {
        auto original = Library::fromFile("installed/e/lib/CnCalendar.fne");
        test(calendar.guid == original.guid && calendar.types == original.types &&
                 calendar.typeEnglish == original.typeEnglish && calendar.enums == original.enums &&
                 calendar.enumOrder == original.enumOrder &&
                 calendar.constantEnglish == original.constantEnglish &&
                 calendar.memberEnglish == original.memberEnglish,
             "农历支持库的类型、枚举和英文别名");
        test(calendar.events == original.events && calendar.members == original.members,
             "农历控件的成员与事件顺序");
        for (int i = 0; i < original.commands.size(); ++i) {
            if (original.commands[i].isEmpty() || original.commands[i] == "???")
                continue;
            auto local = calendar.signatures.value(i), sdk = original.signatures.value(i);
            test(calendar.commands.value(i) == original.commands[i] && local.result == sdk.result &&
                     local.args == sdk.args && local.defaults == sdk.defaults &&
                     local.english == sdk.english,
                 "农历支持库原版原型 " + Str::number(i));
        }
    }
    auto ir = compile(p, Output::IR);
    test(ir.contains("@" + lunar + "(") && !ir.contains("@e_native_symbol(") && !ir.contains(".fne"),
         "LLVM 直接调用编译后的农历支持库");
    auto original = encodeLegacy(p, {});
    auto standalone = empty.filePath("春节.ecc");
    saveFile(standalone, p.files.value(p.paths("源码").first()));
    auto standaloneFile = encodeLegacy(e::open(standalone), {});
    auto explicitRefs = decodeLegacy(standaloneFile, {});
    test(explicitRefs.paths("支持库").size() == 2 &&
             json(explicitRefs.files[explicitRefs.paths("支持库").at(1)])["名称"] == "CnCalendar" &&
             compile(explicitRefs, Output::IR).contains("@" + lunar + "(") &&
             encodeLegacy(explicitRefs, {}) == standaloneFile,
         "独立 .ecc 的支持库声明编入旧格式");
    auto q = decodeLegacy(original, {});
    test(encodeLegacy(q, {}) == original, "无原版库时重新读取及写出农历工程");
    test(run(q) == "甲辰年(龙)正月初一 2024-2-10\n甲辰 丙寅 甲辰 甲子\n立春 2024年2月4日16时26分47秒 龙\n",
         "原生农历日期支持库");
    auto a = console(R"ecc(.局部变量 年, 整数型
.局部变量 月, 整数型
.局部变量 日, 整数型
.局部变量 闰, 逻辑型
.局部变量 序号, 整数型
.局部变量 值, 日期时间型
公历转农历 ([2023年3月22日], 年, 月, 日, 闰)
调试输出 (年, 月, 日, 闰, 取农历闰月 (年), 取农历月总天数 (年, 月, 闰))
调试输出 (取农历年总天数 (2024), 取农历年总天数 (2023), 取农历闰月 (2100))
调试输出 (取属相 ([2024年2月4日16时26分46秒]), 取属相 ([2024年2月4日16时26分47秒], 序号), 序号)
调试输出 (取农历节气 (2024, 1, 10, 假, 序号), 序号, 取年属相 (2023))
调试输出 (取天干地支 (2, 4), 取六十甲子 (60), 取六十甲子纳音 (取六十甲子 (1)))
调试输出 (农历转公历 (2024, 1, 30, 假, 值), 农历转公历 (年, 月, 日, 闰, 值), 格式化日期 (值, “%M%D”))
取四柱序号 ([2024年2月10日23时0分0秒], 年, 月, 日, 序号)
调试输出 (年, 月, 日, 序号)
返回 (0))ecc");
    a.add("源码", "库.ecc", ".支持库 CnCalendar\n");
    test(
        run(a) ==
            "2023 2 1 真 2 29\n354 384 -1\n兔 龙 5\n雨水 2 兔\n乙卯 癸亥 海中金\n假 真 闰二月初一\n41 3 42 13\n",
        "命令返回值、可选参数、参考参数、闰月、立春和子时");
    auto partial = console(R"ecc(.局部变量 文字, 文本型
调试输出 (取四柱 ([2024年2月10日], , , 文字, ), 文字, 取四柱 ([2024年2月10日]))
调试输出 (取四柱 ([1880年1月1日], 文字), 文字, 取农历年总天数 (2100))
调试输出 (取六十甲子 (0) ＝ “”, 取六十甲子 (61) ＝ “”, 取六十甲子 (11), 取六十甲子 (13))
返回 (0))ecc");
    partial.add("源码", "日期库.ecc", ".支持库 CnCalendar\n");
    test(run(partial) == "真 甲辰 真\n假 甲辰 0\n真 真 甲戌 丙子\n",
         "农历库可选输出、失败时保留值、干支循环边界");
    auto invalid = console("取年属相 (2024, 1)");
    invalid.add("源码", "库.ecc", ".支持库 CnCalendar\n");
    reject([&] { compile(invalid, Output::Check); }, "不可赋值");
    auto dir = Str("installed/e/lib/CnCalendar/samples/");
    if (QFileInfo::exists(dir + "农历日期查询.e")) {
        auto date = e::open(dir + "农历日期查询.e");
        test(date.files[date.paths("源码").last()].contains("#节气.立春"), "读取支持库枚举名称");
        auto output = run(date, {"--ecc-test", "--set=公历日期框.今天=2024-02-10", "--read=属相编辑框.内容",
                                 "--read=立春编辑框.内容", "--read=农历日期框.显示文本"});
        test(output == "龙\n2024年2月4日16时26分47秒\n甲辰年(龙)正月初一 2024-2-10\n",
             "日期框联动 " + output);
        date.files[date.paths("源码").last()].replace("#节气.立春", "#节气.雨水");
        auto edited = decodeLegacy(encodeLegacy(date, {}), {});
        test(edited.files[edited.paths("源码").last()].contains("#节气.雨水"), "修改支持库枚举后导出");
        auto grid = e::open(dir + "农历月历框.e");
        output = run(grid, {"--ecc-test", "--read=超级按钮2.标题", "--set=日期框1.今天=2024-02-10",
                            "--click=按钮3", "--click=按钮1", "--read=编辑框2.内容", "--read=状态条1.栏目1",
                            "--read=状态条1.栏目2", "--click=超级按钮2", "--read=农历月历1.日期文本"});
        test(
            output ==
                "后一月\n甲辰年(龙)正月初一 2024-2-10\n星期六\n农历年天数:354\n甲辰年(龙)二月初一 2024-3-10\n",
            "无原版 FNE 的月历、状态条与超级按钮 " + output);
    }
    auto mouse = windowWithControls("鼠标");
    mouse.files[mouse.paths("源码").first()] += R"ecc(
.子程序 _标签1_鼠标左键被按下, 逻辑型
.参数 横向位置, 整数型
.参数 纵向位置, 整数型
.参数 功能键状态, 整数型
标签1.标题 ＝ 到文本 (横向位置) ＋ “,” ＋ 到文本 (纵向位置) ＋ “,” ＋ 到文本 (功能键状态)
返回 (真)
)ecc";
    test(run(mouse, {"--ecc-test", "--mouse=标签1,25,9", "--read=标签1.标题"}) == "25,9,0\n",
         "带参数及返回值的鼠标事件");
}
} // namespace e::tests
