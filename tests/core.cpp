#include "compiler.hpp"
#include "dependencies.hpp"
#include "preprocessor.hpp"
#include "syntax.hpp"
#include "wire.hpp"
#include "bytecode.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>
#ifdef Q_OS_WIN
#include <chrono>
#include <future>
#endif

using namespace e;
namespace {
QTextStream logOut(stdout);
void test(bool ok, const Str &s) {
    require(ok, "测试失败  " + s);
}
template <class F> void reject(F f, const Str &s) {
    try {
        f();
    } catch (const Error &e) {
        test(e.message.contains(s), s + "  实际为 " + e.message);
        return;
    }
    fail("没有报告预期错误 " + s);
}
Project windowWithControls(const Str &name) {
    auto p = Project::create(name);
    auto file = p.paths("窗口").first();
    auto form = json(p.files[file]);
    form["组件"] = List{Json{{"类型", "按钮"},
                             {"名称", "按钮1"},
                             {"标题", "按钮"},
                             {"左边", 119},
                             {"顶边", 120},
                             {"宽度", 136},
                             {"高度", 48}},
                        Json{{"类型", "标签"},
                             {"名称", "标签1"},
                             {"标题", ""},
                             {"左边", 51},
                             {"顶边", 24},
                             {"宽度", 272},
                             {"高度", 40}}};
    p.files[file] = dump(form);
    p.files[p.paths("源码").first()] += ".子程序 _按钮1_被单击\n标签1.标题 ＝ “测试”\n";
    return p;
}
Project console(const Str &body) {
    auto p = Project::create("例程", false);
    p.files[p.paths("源码").first()] =
        (".版本 2\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n" + body + "\n").toUtf8();
    return p;
}
Str run(const Project &p, QStringList arguments = {}, int code = 0, Bytes input = {}, bool debug = false) {
    BuildDirectory temp;
    test(temp.isValid(), "创建临时目录");
    auto file = temp.filePath("本机程序");
#ifdef Q_OS_WIN
    file += ".exe";
#endif
    build(p, file, debug);
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("ECC_DEBUG_PIPE");
    env.insert("QT_QPA_PLATFORM", "offscreen");
    process.setProcessEnvironment(env);
    process.start(file, arguments);
    test(process.waitForStarted(), "启动失败 " + process.errorString());
    if (!input.isEmpty())
        process.write(input);
    process.closeWriteChannel();
    if (!process.waitForFinished(15000)) {
        process.kill();
        process.waitForFinished();
        fail("程序执行超时");
    }
    auto err = Str::fromUtf8(process.readAllStandardError());
    test(process.exitStatus() == QProcess::NormalExit && process.exitCode() == code,
         Str("退出码 %1 ").arg(process.exitCode()) + err);
    return (code ? err : Str::fromUtf8(process.readAllStandardOutput())).replace("\r\n", "\n");
}
void testLexer() {
    using K = TokenKind;
    Str text = "．子程序 例子，整数型\r\n  宽度＝１２．５＊(3＋4) ＇ 全角\n"
               "标签.标题 ＝ “引号内的'符号，换行😀” ' 备注\r"
               "命令 (数组[1][下标],, [2020年2月3日], &例子, #常量, 真, 0.85e-2)\n";
    auto tokens = Lexer(text).all();
    int off = 0, byte = 0;
    auto bytes = text.toUtf8();
    QMap<K, int> counts;
    for (auto &t : tokens) {
        test(t.offset == off && t.byteOffset == byte, "token 偏移连续");
        test(text.mid(off, t.length) == t.raw && bytes.mid(byte, t.byteLength) == t.raw.toUtf8(),
             "token 原文");
        off += t.length;
        byte += t.byteLength;
        counts[t.kind]++;
        if (t.raw == "宽度")
            test(t.line == 2 && t.column == 3, "行列坐标");
        if (t.raw == "１２．５")
            test(t.spelling == "12.5", "全角数值");
    }
    test(tokens.first().kind == K::Directive && tokens.first().spelling == ".子程序" &&
             tokens.last().kind == K::End && tokens.last().line == 5,
         "指令和 EOF");
    test(off == text.size() && byte == bytes.size(), "token 无损重建输入");
    test(counts[K::Comment] == 2 && counts[K::Newline] == 4 && counts[K::Date] == 1 &&
             counts[K::LeftBracket] == 2 && counts[K::Hash] == 1 && counts[K::Text] == 1 &&
             !counts[K::Invalid],
         "词类");
    auto lines = sourceLines(text, "例.ecc");
    test(lines.size() == 4 && lines[0].fields == QStringList{"例子", "整数型"}, "全角声明与换行");
    test(lines[1].parse().format() == "宽度 ＝ 12.5 × (3 ＋ 4)", "表达式优先级");
    test(lines[2].comment == "备注" && lines[2].parse().args.last().text.endsWith("😀"), "引号和注释");
    for (const auto &head :
         {Str(".子程序 获取, 文本型, 公开, "), Str(".参数 参数名, 整数型, 参考, "),
          Str(".程序集 窗口程序集1, , , "), Str(".类 计数, 基类, 终结, "), Str(".数据类型 数据, 公开, "),
          Str(".成员 项目, 整数型, , \"2,3\", "), Str(".DLL命令 名称, , \"lib\", \"entry\", , "),
          Str(".外部命令 名称, , \"lib\", \"entry\", linux, , "), Str(".常量 数值, 1, 公开, ")}) {
        const Str note = "首段，第二段,  第三段，";
        const auto line = splitLine(head + note + "  ' 行注释", 1, {});
        test(line.fields.last() == note && line.comment == "行注释" &&
                 declaration(line.directive, line.fields) == head + note,
             "备注中的逗号不产生新字段 " + head);
    }
    auto args = lines[3].parse().args;
    test(args.size() == 8 && args[2].empty() && args[4].kind == Expr::Pointer, "省略参数与子程序指针");
    test(expression("“字” ＋ \"a\\\"b\"").args.last().text == "a\"b", "双引号转义");
    reject([] { splitLine("  调用(“未闭合)", 8, "语法.ecc"); }, "语法.ecc:8  第 6 列");
    auto condition = statement("选中[1] = 数量 >= 2 且 计数 = 4");
    test(condition.text == "＝" && condition.args[1].text == "且" &&
             condition.args[1].args[0].text == "≥" && expression("a = b 且 c = d").text == "且",
         "赋值应保留整个逻辑表达式，条件中的等号仍是比较");
    auto compare = console(
        ".局部变量 通过, 逻辑型, , , 兼容，保留, 全文\n通过 = 1 < 2 且 4 = 2 + 2\n调试输出 (通过)\n返回 (0)");
    auto original = encodeLegacy(compare, {});
    auto decoded = decodeLegacy(original, {});
    test(decoded.files.value(decoded.paths("源码").first()).contains("兼容，保留, 全文"),
         "声明备注无损写入原版格式");
    test(run(compare) == "真\n" && run(decoded) == "真\n" && encodeLegacy(decoded, {}) == original,
         "赋值右侧的比较和逻辑表达式运行及原格式往返");
    reject([] { expression("1 + )"); }, "第 5 列");
    reject([] { expression(Str(2000, '(') + "1"); }, "嵌套过深");
    auto partial = Lexer("“漏引号\n.子程序 后续").all();
    test(partial[0].kind == K::Invalid && partial[2].kind == K::Directive, "词法错误可恢复");
}
void testProjectFormat() {
    auto p = Project::create("列式工程", false);
    test(projectText(p.index) ==
             ".易工程 3, 程序, 列式工程\n\n.源码\n源码/程序集1.ecc\n\n.支持库\n支持库/krnln.elib\n",
         "纯源码工程直接列出路径");
    const Json arg{{"编号", 1157697601}, {"名称", "hwnd"}, {"标志", 0}, {"数组", ""}};
    auto extra = arg;
    extra["编号"] = 4294967295.0;
    extra["名称"] = "中文，\"引号\"\n第二行";
    extra["数组"] = "4,0";
    extra["标志"] = 6;
    extra["附加数据"] = "00000000";
    extra["长度含头"] = true;
    auto missing = arg;
    missing.remove("数组");
    auto single = [](const QJsonValue &value) {
        return List{value};
    };
    const Json patch{{"输入", "ab"}, {"长度", 7}, {"差异", single(List{1, "01"})}};
    const Json call{
        {"编号", 167841856}, {"名称", "BringWindowToTop"}, {"标志", 2}, {"参数", List{arg, extra}}};
    Json sub{{"编号", 2},
             {"名称", "测试"},
             {"所属", 1},
             {"标志", 0},
             {"参数", List{arg}},
             {"变量", List{extra}},
             {"行属性", QJsonValue::Null},
             {"变量引用", patch}};
    auto other = sub;
    other["编号"] = 3;
    other["名称"] = "异形记录";
    other["所属"] = 4294967295.0;
    other["行属性"] = single(List{0, 1, 0});
    other["索引"] = Json{{"输入", "cd"}, {"长度", 0}, {"差异", List{}}};
    Json unit{{"编号", 1},
              {"名称", "调试"},
              {"文件", "源码/调试.ecc"},
              {"子程序", List{sub, other}},
              {"变量", List{arg}},
              {"基类", 0},
              {"窗口", 0},
              {"方法顺序", "0200000003000000"}};
    auto irregular = unit;
    irregular["编号"] = 8;
    irregular["基类"] = 4294967295.0;
    irregular["方法顺序"] = "0300000002000000";
    Json layout{{"程序集", List{unit, irregular}},
                {"DLL命令", List{call}},
                {"常量资源", List{Json{{"编号", 42}, {"名称", "甲"}, {"标志", 0}}}},
                {"全局变量", List{missing, extra}},
                {"数据类型", List{Json{{"编号", 13}, {"名称", "结构"}, {"标志", 1}, {"成员", List{arg}}}}},
                {"未知字段", Json{{"变量", List{arg}}, {"数组", false}}}};
    p.index["原格式"] = layout;
    p.index["其他设置"] = List{"一", 42, false};
    const auto plain = dump(p.index);
    const auto text = projectText(p.index);
    test(dump(p.index) == plain, "写入工程不改变内存中的原始字段");
    test(text.startsWith(".易工程 3, 程序, 列式工程\n") &&
             text.indexOf("\n.源码\n") < text.indexOf("\n.原格式\n") && !text.contains("\"格式\"") &&
             !text.contains("\"名称\""),
         "工程配置在前且无重复字段名");
    test(text.contains("  .DLL命令\n  167841856, BringWindowToTop, 2\n    1157697601, hwnd\n") &&
             text.contains("  13, 结构, 1\n    1157697601, hwnd\n"),
         "参数和成员跟随所属记录，默认标志与维度省略");
    test(text.contains("  1, 调试, 源码/调试.ecc\n    2, 测试\n      1157697601, hwnd\n") &&
             text.contains("0300000002000000") && !text.contains("0200000003000000") &&
             text.contains(".变量引用 ab, 7, {{1, “01”}}"),
         "声明顺序由子程序推导，特殊顺序和修正保留");
    test(readProjectIndex(text) == p.index && projectText(readProjectIndex(text)) == text,
         "保留编号、所属、空值、扩展字段与字节差异");
    auto dos = text;
    dos = "\xef\xbb\xbf" + dos.replace("\n", "\r\n");
    test(readProjectIndex(dos) == p.index, "带 BOM 和 CRLF 的工程");
    reject([&] { readProjectIndex(plain); }, ".易工程");
    auto invalid = [](const Bytes &data, const Str &reason) {
        reject([&] { readProjectIndex(data); }, reason);
    };
    invalid(".易工程 2, 程序, 旧工程\n", "不支持的工程格式或版本");
    const Bytes header = ".易工程 3, 程序, 示例\n";
    invalid(header + ".源码\n启动.ecc\n.源码\n", "第 4 行");
    invalid(header + "  .源码\n", "缩进");
    invalid(header + ".窗口\n 窗口.efrm\n", "第 3 行");
    invalid(header + ".模块\n, 缺少路径\n", "模块需要工程路径");
    invalid(header + ".支持库\n“未闭合\n", "引号");
    invalid(header + ".支持库\n路径, 库\n", "一项");
    invalid(header + ".宏定义\nX, 1\nX, 2\n", "重复名称");
    invalid(header + ".映射 甲, 甲\n", "重复");
    invalid(header + ".项 (甲, 甲)\n", "列名");
    invalid(header + ".选项 ~abc\n", "二进制");
    invalid(header + ".选项 {1, 2\n", "花括号");
    invalid(header + ".选项 abc\\\n", "续行");
    invalid(header + ".选项 " + Bytes(70, '{') + Bytes(70, '}') + "\n", "嵌套");
    const auto section = header + "\n.原格式\n  .DLL命令\n";
    invalid(section + "  , 名称\n", "记录需要编号");
    auto stripped = section + "  42\n    43,, 2\n    44, _符号_0000002b\n";
    const auto restored = readProjectIndex(stripped);
    const auto dll = restored["原格式"].toObject()["DLL命令"].toArray().first().toObject();
    test(dll["名称"] == "_符号_0000002a" &&
             dll["参数"].toArray().first().toObject()["名称"] == "_符号_0000002b" &&
             projectText(restored) == stripped,
         "仅省略能从本行编号精确推导的占位名");
    invalid(section + "  42, 甲, 1, 2\n", "列数");
    invalid(section + "  42, 甲\n    -1, 参数\n", "编号");
    invalid(section + "  4294967296, 甲\n", "编号");
    invalid(section + "  42, 甲\n    .标志 2\n", "重复分段");
    QTemporaryDir temp;
    auto file = temp.filePath("工程.eproj");
    p.write(file);
    test(readFile(file) == text && Project::read(file).index == p.index, "新建工程写出分段文本");
    saveFile(file, dos);
    auto reopened = Project::read(file);
    test(reopened.index == p.index && readFile(file) == dos, "打开工程不改写内容");
    reopened.write(file, true);
    test(readFile(file) == text && Project::read(file).files == p.files, "保存时统一 UTF-8 和 LF");

    // An addition touches only its own row, including at the end of a table.
    auto appended = p;
    appended.add("源码", "源码/工具.ecc", ".版本 2\n.程序集 工具\n");
    auto expected = text;
    expected.replace("源码/程序集1.ecc\n", "源码/程序集1.ecc\n源码/工具.ecc\n");
    test(projectText(appended.index) == expected, "新增源码只新增一行");
    auto withArg = call;
    withArg["参数"] = List{arg, Json{{"编号", 19}, {"名称", "标题"}, {"标志", 0}, {"数组", ""}}, extra};
    auto withLayout = layout;
    withLayout["DLL命令"] = List{withArg};
    auto more = p.index;
    more["原格式"] = withLayout;
    expected = text;
    const auto at = expected.indexOf("    1157697601, hwnd\n", expected.indexOf(".DLL命令"));
    expected.insert(expected.indexOf('\n', at) + 1, "    19, 标题\n");
    test(projectText(more) == expected, "新增参数只新增一行");

    auto tricky = p.index;
    tricky["名称"] = "含 , 号的工程";
    tricky["宏定义"] = Json{{"调试", true}, {"开关", false}, {"版本", "1.0"}, {"序号", 1}, {"空串", ""}};
    tricky["模块"] =
        List{"../时长/时长.eproj", Json{{"路径", "无别名.eproj"}},
             Json{{"名称", "计算"},
                  {"路径", "计算/计算.eproj"},
                  {"接口", Json{{"子程序", List{Json{{"名称", "示例"}, {"参数", List{"a", "b"}}}}}}}}};
    tricky["附加 内容"] = List{"",           true,   false,      QJsonValue::Null, "真",
                               "假",         "空值", "映射",     "分组",           "~a",
                               ".",          "..",   "./foo",    ".隐藏",          "中文，顿号",
                               "中,文",      "  ",   "{甲}",     "(甲)",           "“双引号”",
                               "\"引号",     "A\\",  "A\nB\t\r", "A\\nB",          "1",
                               "01",         "-1e4", 0,          0.000032,         -14.5,
                               4294967295.0, List{}, Json{},     Str(QChar::Null), Str::fromUtf8("𠀀")};
    tricky["映射"] = Json{{"一,二", 42}, {"三,四", "3"}};
    tricky["深层"] = List{List{Json{{"/", 42}, {"./子项", List{1, 2}}}, List{false, Json{}}, true}};
    auto longBinary = layout;
    longBinary["内容"] = Str("00abff").repeated(800);
    longBinary["文本"] = Str::fromUtf8("𠀀,甲乙").repeated(200);
    tricky["原格式"] = longBinary;
    const auto encoded = projectText(tricky);
    test(encoded.contains(".内容 ~") && encoded.contains("\\\n  |") &&
             encoded.contains(".模块\n../时长/时长.eproj\n无别名.eproj,\n计算/计算.eproj, 计算\n") &&
             !encoded.contains("\"子程序\":") && readProjectIndex(encoded) == tricky &&
             projectText(readProjectIndex(encoded)) == encoded,
         "工程名、混合模块引用、文本转义、嵌套接口、长还原数据和数值类型无损");
    auto lib = Project::createSupport("示例").index;
    lib["命令编号"] = Json{{"A", 0}, {"B", 1}};
    lib["英文名"] = Json{{"A", "A1"}, {"C", "C1"}};
    lib["成员命令"] = Json{};
    const auto table = projectText(lib);
    test(table.contains(".映射 命令编号, 英文名, 成员命令\nA, 0, A1\nB, 1\nC,, C1\n") &&
             readProjectIndex(table) == lib,
         "同名命令合并成一行，缺失单元格和空映射不丢失");
    auto modules = readProjectIndex(header + ".模块\n../甲/甲.eproj\n");
    const auto base = projectText(modules);
    modules["模块"] = List{"../甲/甲.eproj", Json{{"路径", "../乙,库/乙.eproj"}, {"名称", "乙"}}};
    test(projectText(modules) == base + "“../乙,库/乙.eproj”, 乙\n" &&
             readProjectIndex(projectText(modules)) == modules,
         "新增具名模块不改变已有路径行");
}
void testProject() {
    testProjectFormat();
    QTemporaryDir temp;
    auto p = Project::create("测试");
    test(json(p.files[p.paths("窗口").first()])["组件"].toArray().isEmpty() &&
             !p.files[p.paths("源码").first()].contains(".子程序"),
         "新建窗口工程不附加示例组件和代码");
    auto file = temp.filePath("示例/工程.eproj");
    p.write(file);
    auto q = Project::read(file);
    test(p.files == q.files && p.index == q.index, "工程读写");
    auto module = Project::createModule("数学");
    auto exported = decodeLegacy(encodeLegacy(module, {}), {});
    const auto methods = Source::parse(exported).units.first().methods;
    test(exported.index["类型"] == "易模块" && exported.paths("窗口").isEmpty() &&
             exported.index["初始化子程序"] == "_启动子程序" && methods.size() == 3 &&
             methods[0].name() == "_启动子程序" && methods[0].body.value(0).text == "_临时子程序 ()" &&
             methods[1].name() == "_临时子程序" && methods[2].head.fields.value(2) == "公开",
         "新建易模块提供初始化、可编辑的测试调用和公开命令");
    reject([&] { p.write(file); }, "工程已存在");
    auto f = p.paths("源码").first();
    p.files[f] += "' 修改\n";
    p.write(file, true);
    test(p.files == Project::read(file).files, "保存修改");
    reject([&] { saveFile(temp.filePath("缺少目录/源码.ecc"), "x"); }, "无法创建临时文件");
#ifdef Q_OS_WIN
    // Model the IDE's dependency scanner still reading when a module is saved.
    const auto path = QFileInfo(file).dir().filePath(f);
    QFile scan(path);
    test(scan.open(QIODevice::ReadOnly), "后台打开模块源码");
    const auto previous = p.files[f];
    p.files[f] += "' 扫描期间修改\n";
    auto saving = std::async(std::launch::async, [&] { p.write(file, true); });
    saving.wait_for(std::chrono::milliseconds(45));
    const auto snapshot = scan.readAll();
    scan.close();
    saving.get();
    test(snapshot == previous && Project::read(file).files == p.files,
         "扫描读取完整旧稿，保存提交完整新稿");
#endif
    reject([] { utf8(Bytes("\xfc\x00", 2)); }, "UTF-8");
    p.add("资源", "../逃逸", Bytes());
    reject([&] { p.write(temp.filePath("test.eproj")); }, "工程路径无效");
    test(!QFileInfo::exists(temp.filePath("test.eproj")), "出错不留工程文件");
    auto x = Project::create("测试", false);
    x.add("源码", "源码/A.ecc", "");
    x.add("源码", "源码/a.ecc", "");
    reject([&] { x.validate(); }, "重复工程路径");
    auto bytes = encodeLegacy(q, libraryPath());
    test(bytes.startsWith("CNWTEPRG"), "易语言文件头");
    for (auto len : {0, 9, 104, bytes.size() - 1})
        reject([&] { decodeLegacy(bytes.left(len), {}); }, "越界");
    bytes[110] = char(bytes[110] ^ 1);
    reject([&] { decodeLegacy(bytes, {}); }, "校验失败");
}
void testMacros() {
    auto win32 = MacroTarget::legacy();
    auto nativeSource = console(R"ecc(
#ifdef __ECC_NATIVE__
返回 (32)
#elif __ECC_LEGACY__
返回 (5)
#else
#error 未设置输出格式
#endif
)ecc");
    auto legacy = decodeLegacy(encodeLegacy(nativeSource, {}), {});
    test(compile(nativeSource, Output::IR, false, win32).contains("ret i32 32") &&
             compile(legacy, Output::IR, false, win32).contains("ret i32 5"),
         "原生 Windows x86 和 .e/.ec 还原分支必须可以分别实现");
    auto win64 = MacroTarget::parse("win64");
    auto arm = MacroTarget::parse("windows-arm64");
    auto mac = MacroTarget::parse("macos-arm64");
    auto linux64 = MacroTarget::parse("linux-x64");
    auto tokens = Lexer("  ＃如果定义 WIN64\n#换行符\n# endif").all();
    test(tokens[1].kind == TokenKind::Preprocessor && tokens[1].spelling == "#ifdef" &&
             tokens[5].kind == TokenKind::Hash && tokens[8].spelling == "#endif",
         "识别宏指令，保留常量标记");
    auto program = console(R"ecc(#定义 求积(a, b) ((a) * (b))
#define 双倍(x) 求积(x, 2)
#define 取值 9
#如果定义 WINDOWS
#if defined(_WIN64) && !defined(WIN32) && defined(_WIN32)
#ifdef ARM64
#define 平台 “Windows ARM64”
#else
#define 平台 “Windows x64”
#endif
#否则如果 WIN32 && 已定义(_WIN32) 且 !defined(_WIN64) && !WIN64
#define 平台 “原版 x86”
#else
#error 无效的架构
#endif
#elif defined(MACOS) && (PTR_BITS == 64)
#define 平台 “Mac”
#elif LINUX
#define 平台 “Linux”
#否则
#define 平台 “其他”
#如果结束
#if 0
.未定义的语句 (
#ifdef 不生效
#error 不生效
#endif
.支持库 无此库
.外部命令 错误, , , , 错误平台
#endif
#如果未定义 未指定
调试输出 (平台, 双倍(取值 + 1))
#如果结束
返回 (0))ecc");
    auto original = program.files;
    auto src = program.paths("源码").first();
    auto active = [&](const MacroTarget &t) {
        return utf8(preprocess(program, t).files[src]);
    };
    test(active(win32).contains("“原版 x86”") && active(win64).contains("“Windows x64”") &&
             active(arm).contains("“Windows ARM64”") && active(mac).contains("“Mac”") &&
             active(linux64).contains("“Linux”"),
         "平台、位数和指令集的条件分支");
    test(!active(mac).contains("未定义的语句") && active(win32).count('\n') == original[src].count('\n'),
         "剔除无效分支且保持行号");
    auto deps = Dependencies::inspect(program);
    test(deps.nativeTargets() == allPlatforms() && deps.problems().isEmpty() && deps.legacyErrors.isEmpty(),
         "跳过不生效的依赖与语法 " + deps.summary());
    test(run(program).endsWith(" 20\n"), "函数宏展开后经 LLVM 运行");
    auto binary = encodeLegacy(program, {});
    auto old = decodeLegacy(binary, {});
    test(run(old) == "原版 x86 20\n" && encodeLegacy(old, {}) == binary && original == program.files,
         "Windows 32 位导出、未改写源代码、原件重新导出");
    auto expand = [&](Str text) {
        return expandSource(text, "宏.ecc", {}, mac, true).text;
    };
    test(expand("#define 色 11\n色 + #色 + “色” + \"色\" + 颜色 ' 色\n#undef 色\n色") ==
             "11 + #色 + “色” + \"色\" + 颜色 ' 色\n色",
         "不改写字符串、注释、常量和其他名字");
    test(expand("#define F(a, b) b + a\nF(命令 (1, 2), {3, 4})") == "{3, 4} + 命令 (1, 2)",
         "宏参数内的逗号");
    test(expand("#if (0 && (1/0)) || ((1 << 4) + 3 * 2 == 0x16 && (5 & 1))\n通过\n#endif") == "通过",
         "条件表达式优先级、位运算和短路");
    test(expand("#if 1\n甲\n#elif 2/0\n乙\n#endif") == "甲", "已命中分支不再计算后续条件");
    reject([&] { expand("#ifdef A\n#if 1\n#endif"); }, "宏.ecc:1");
    reject([&] { expand("#else"); }, "缺少匹配");
    reject([&] { expand("#ifdef A\n#else\n#else\n#endif"); }, "#else 后");
    reject([&] { expand("#if 1/0"); }, "除数为零");
    reject([&] { expand("#DEFINE A B\n#define B A\nA"); }, "递归宏");
    reject([&] { expand("#define F(a,b) a\nF (1)"); }, "需要 2 个参数");
    reject([&] { expand("#define WIN32 1"); }, "内置宏");
    reject([&] { expand("#error 应当中止"); }, "应当中止");
    auto bad = console("#if 0\n跳过 ()\n#endif\n返回 (没有的变量)");
    reject([&] { compile(bad, Output::Check); }, "程序集1.ecc:7");
    auto badExport = console("#if 0\n跳过 ()\n#else\n.作用域结束\n#endif\n返回 (0)");
    reject([&] { encodeLegacy(badExport, {}); }, "程序集1.ecc:7");
    auto features = console("#ifdef 特性\n调试输出 (特性)\n#endif\n返回 (0)");
    Json definitions;
    defineMacro(definitions, "特性=17");
    features.index["宏定义"] = definitions;
    test(run(features) == "17\n", "工程定义适用于编译");
    auto external =
        console("返回 (0)\n#ifdef WINDOWS\n.DLL命令 示例, 整数型, \"sample.dll\", \"Test\"\n#else\n"
                ".外部命令 示例, 整数型, \"libsample.so\", \"Test\", Linux\n#endif");
    auto metadata = Dependencies::inspect(external);
    test(metadata.legacyErrors.isEmpty() && metadata.nativeTargets().contains("Windows") &&
             metadata.nativeTargets().contains("Linux") && !metadata.nativeTargets().contains("macOS"),
         "各平台独立计算依赖，原格式只检查 Windows 声明 " + metadata.summary());
    test(metadata.problems("Windows").isEmpty() && metadata.problems("Linux").isEmpty() &&
             !metadata.problems("macOS").isEmpty() && metadata.problems("Windows-arm64").isEmpty(),
         "非本机的依赖诊断使用各自目标的展开结果");
    auto selected = console(
        "#if defined(WIN32)\n返回 (10)\n#elif defined(LINUX) && defined(ARM64)\n返回 (20)\n#else\n#error 此目标未实现\n#endif");
    auto filtered = Dependencies::inspect(selected);
    const auto singleTarget = Dependencies::inspectTarget(selected, win64);
    test(singleTarget.problems().isEmpty(), "宏错误不应要求重新定位支持库");
    reject([&] { singleTarget.check(win64.name()); }, "此目标未实现");
    test(filtered.legacyErrors.isEmpty() && filtered.problems("Linux-arm64").isEmpty() &&
             filtered.problems("Linux-x86_64").join(" ").contains("此目标未实现") &&
             filtered.problems("win64").join(" ").contains("此目标未实现") &&
             filtered.problems("win32").isEmpty() && filtered.summary().contains("Linux-arm64"),
         "某个目标的 #error 不影响其它平台或原格式导出");
    auto dll = console("#ifdef WIN32\n返回 (取值 (PTR_BITS))\n#else\n返回 (64)\n#endif\n"
                       ".DLL命令 取值, 整数型, “测试.dll”, “read”\n.参数 长度, 整数型");
    const auto winIR = compile(dll, Output::IR, false, win32);
    test(winIR.contains("i686-pc-windows-msvc") && winIR.contains("x86_stdcallcc") &&
             winIR.contains("(i32 32)"),
         "Win32 分支、指针宽度与 DLL stdcall 必须按目标而非宿主决定");
    test(compile(selected, Output::Object, false, win32).left(2).toHex() == "4c01" &&
             compile(dll, Output::Object, false, win64).left(2).toHex() == "6486",
         "LLVM 交叉编译应生成 i386、AMD64 两种 Windows COFF 对象");
    reject([&] { compile(selected, Output::Check, false, win64); }, "此目标未实现");
    auto converted = decodeLegacy(encodeLegacy(external, {}), {});
    test(Source::parse(converted).declarations.first().directive == "DLL命令",
         "原格式只写入 Windows DLL 声明");
}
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
void testEditBoxes() {
    auto p = windowWithControls("选区");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    auto controls = form["组件"].toArray();
    controls.append(Json{{"类型", "编辑框"},
                         {"名称", "文字"},
                         {"内容", "abcd"},
                         {"密码遮盖字符", "@"},
                         {"转换方式", 2},
                         {"调节器方式", 2},
                         {"调节器底限值", -42},
                         {"调节器上限值", 121},
                         {"起始选择位置", 1},
                         {"被选择字符数", 2},
                         {"宽度", 130},
                         {"高度", 40}});
    controls.append(Json{{"类型", "编辑框"},
                         {"名称", "多行"},
                         {"是否允许多行", true},
                         {"滚动条", 3},
                         {"对齐方式", 2},
                         {"输入方式", 1},
                         {"宽度", 140},
                         {"高度", 80}});
    controls.append(
        Json{{"类型", "组合框"}, {"名称", "可输入"}, {"类型值", 1}, {"宽度", 180}, {"高度", 26}});
    form["组件"] = controls;
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
调试输出 (文字.密码遮盖字符, 文字.转换方式, 文字.调节器方式, 文字.调节器底限值, 文字.调节器上限值, 文字.被选择文本)
文字.被选择文本 ＝ “xyz”
调试输出 (文字.内容, 文字.起始选择位置, 文字.被选择字符数)
文字.转换方式 ＝ 0
文字.内容 ＝ “A汉B字”
文字.起始选择位置 ＝ -1
调试输出 (文字.起始选择位置)
文字.起始选择位置 ＝ 1
文字.被选择字符数 ＝ 2
调试输出 (文字.被选择文本)
文字.被选择文本 ＝ “D”
调试输出 (文字.内容, 文字.起始选择位置, 文字.被选择字符数)
文字.被选择字符数 ＝ -1
调试输出 (文字.被选择文本, 文字.起始选择位置, 文字.被选择字符数)
文字.加入文本 (“追加”, “123”)
调试输出 (文字.内容, 文字.起始选择位置, 文字.被选择字符数)
文字.最大允许长度 ＝ 3
文字.内容 ＝ “abcde英”
调试输出 (文字.内容, 文字.起始选择位置, 文字.最大允许长度)
多行.内容 ＝ “abc” ＋ #换行符 ＋ “DEF”
多行.起始选择位置 ＝ -1
调试输出 (多行.是否允许多行, 多行.滚动条, 多行.对齐方式, 多行.输入方式, 多行.起始选择位置)
多行.起始选择位置 ＝ 2
多行.被选择字符数 ＝ 4
调试输出 (取文本长度 (多行.被选择文本), 多行.被选择文本 ＝ “c” ＋ #换行符 ＋ “D”)
多行.起始选择位置 ＝ 1
调试输出 (多行.起始选择位置, 多行.被选择字符数)
多行.被选择文本 ＝ “-”
多行.加入文本 (“G”)
调试输出 (多行.内容, 多行.起始选择位置)
可输入.内容 ＝ “甲乙丙”
可输入.起始选择位置 ＝ 1
可输入.被选择字符数 ＝ 1
可输入.被选择文本 ＝ “二”
调试输出 (可输入.内容, 可输入.起始选择位置)
文字.起始选择位置 ＝ 1
文字.被选择字符数 ＝ 2
文字.是否允许多行 ＝ 真
调试输出 (文字.是否允许多行, 文字.被选择文本)
文字.被选择文本 ＝ “!”
文字.是否允许多行 ＝ 假
调试输出 (文字.是否允许多行, 文字.内容, 标签1.标题)
文字.内容 ＝ “定位”
调试输出 (文字.起始选择位置)
.子程序 _文字_内容被改变
标签1.标题 ＝ 文字.内容
.如果真 (文字.内容 ＝ “定位”)
    文字.起始选择位置 ＝ -1
.如果真结束
)ecc";
    auto raw = encodeLegacy(p, libraryPath());
    auto decoded = decodeLegacy(raw, {});
    test(encodeLegacy(decoded, {}) == raw, "编辑框非对齐属性无损往返");
    auto out = run(decoded, {"--ecc-test", "--click=按钮1"});
    // The original edit accepts overlong 内容 assignments. With a limit of
    // three, deleting "bc" still leaves four characters, so "!" cannot fit.
    test(out == "@ 2 2 -42 121 BC\nAXYZD 4 0\n4\n汉B\nAD字 2 0\nAD字 0 3\nAD字追加123 8 0\nabcde英 0 3\n"
                "真 3 2 1 8\n4 真\n1 4\na-DEFG 6\n甲二丙 2\n真 bc\n假 ade英 ade英\n2\n",
         "编辑框选区、换行和事件\n" + out);
    auto failed = run(decoded, {"--ecc-test", "--set=文字.不存在=1"}, 1);
    test(failed.contains("组件属性不可写"), "窗口程序出错时应正常报告");
    auto messages = p;
    messages.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
文字.转换方式 ＝ 0
文字.内容 ＝ “A中1BCD”
文字.发送信息 (177, 5, 1)
调试输出 (文字.被选择文本, 文字.发送信息 (184, , ))
文字.发送信息 (769, , )
文字.发送信息 (177, -1, 0)
调试输出 (文字.起始选择位置, 文字.被选择字符数)
多行.内容 ＝ “开头” ＋ #换行符 ＋ “结束”
多行.发送信息 (177, 6, 4)
多行.发送信息 (768, , )
调试输出 (多行.被选择文本)
多行.发送信息 (177, -1, 0)
调试输出 (多行.起始选择位置)
多行.输入方式 ＝ 0
多行.发送信息 (177, 4, -1)
多行.发送信息 (770, , )
调试输出 (多行.内容, 多行.发送信息 (184, , ), 多行.发送信息 (198, , ))
多行.发送信息 (199, , )
调试输出 (多行.内容)
多行.发送信息 (185, 1, )
调试输出 (多行.发送信息 (184, , ))
多行.发送信息 (185, 0, )
调试输出 (多行.发送信息 (184, , ))
文字.发送信息 (177, 0, -1)
文字.发送信息 (768, , )
调试输出 (文字.被选择字符数, 文字.发送信息 (184, , ))
文字.发送信息 (770, , )
调试输出 (文字.内容)
文字.发送信息 (177, 1, 3)
文字.发送信息 (771, , )
调试输出 (文字.内容)
)ecc";
    auto output = run(decodeLegacy(encodeLegacy(messages, {}), {}), {"--ecc-test", "--click=按钮1"});
    test(output == "中1BC 0\n5 0\n结束\n4\n开头\n中1BC 1 1\n开头\n结束\n1\n0\n0 1\nA中1BCD\nABCD\n",
         "单行与多行编辑框消息、只读、修改状态及撤销\n" + output);
    auto local = windowWithControls("窗口作用域");
    local.files[local.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
载入 (窗口甲, _启动窗口, 假)
载入 (窗口乙, _启动窗口, 假)
载入 (窗口顺, _启动窗口, 假)
)ecc";
    for (auto suffix : QStringList{"甲", "乙", "顺"}) {
        auto unit = "程序集" + suffix, name = "窗口" + suffix;
        local.add(
            "窗口", "窗口/" + name + ".efrm",
            dump({{"名称", name},
                  {"程序集", unit},
                  {"宽度", 100},
                  {"高度", 100},
                  {"组件", List{Json{{"类型", "标签"}, {"名称", "结果"}, {"宽度", 50}, {"高度", 20}}}}}));
        local.add("源码", "源码/" + unit + ".ecc",
                  (".版本 2\n.程序集 " + unit + "\n.子程序 _" + name +
                   "_创建完毕\n"
                   "结果.标题 ＝ “" +
                   suffix + "”\n本窗口.结果.标题 ＝ 结果.标题 ＋ “！”\n")
                      .toUtf8());
    }
    auto order = run(local, {"--ecc-test", "--click=按钮1", "--read=窗口甲.结果.标题",
                             "--read=窗口乙.结果.标题", "--read=窗口顺.结果.标题"});
    test(order == "甲！\n乙！\n顺！\n", "所属窗口应优先于其他窗口同名组件\n" + order);
    local.files[local.paths("源码").first()] += "结果.标题 ＝ “不确定”\n";
    reject([&] { compile(local, Output::Check); }, "组件名称不唯一");
}
void testPreferences() {
    auto p = console(
        R"ecc(调试输出 (取文本注册表项 (“ECC设置示例”, “A”, “名称”, “空”), 取数值注册表项 (“ECC设置示例”, “A”, “索引”, 123))
调试输出 (写注册表项 (“ECC设置示例”, “A”, “名称”, “你好”), 写注册表项 (“ECC设置示例”, “a”, “索引”, -72), 写注册表项 (“ECC设置示例”, “A”, “字节”, {1, 0, 2, 255}))
调试输出 (取文本注册表项 (“ecc设置示例”, “a”, “名称”, ), 取数值注册表项 (“ECC设置示例”, “A”, “索引”, ), 取字节集注册表项 (“ECC设置示例”, “A”, “字节”, ) ＝ {1, 0, 2, 255})
调试输出 (取文本注册表项 (“ECC设置示例”, “A”, “索引”, “默认”), 取数值注册表项 (“ECC设置示例”, “A”, “名称”, -1), 取字节集长度 (取字节集注册表项 (“ECC设置示例”, “A”, “名称”, {0, 1})))
调试输出 (删除注册表项 (“ECC设置示例”, , ), 删除注册表项 (“ECC设置示例”, “a”, “索引”), 删除注册表项 (“ECC设置示例”, “A”, “索引”))
调试输出 (删除注册表项 (“ECC设置示例”, “a”, ), 删除注册表项 (“ECC设置示例”, , ), 删除注册表项 (“ECC设置示例”, , ))
调试输出 (写注册表项 (“”, “空”, “空”, “值”), 写注册表项 (“../越界”, “A”, “B”, 1))
返回 (0))ecc");
    auto raw = encodeLegacy(p, {});
    auto again = decodeLegacy(raw, {});
    test(encodeLegacy(again, {}) == raw &&
             Dependencies::inspect(again).summary().contains("当前用户注册表"),
         "程序设置命令往返并注明平台差异");
    auto out = run(again, {"--ecc-test"});
    test(out == "空 123\n真 真 真\n你好 -72 真\n默认 -1 2\n假 真 假\n真 真 假\n假 假\n",
         "应用设置的类型、默认值、删除和作用域\n" + out);
    auto paths = console(R"ecc(.局部变量 节, 文本型
.局部变量 编号, 文本型
节 ＝ “Software\ECC设置示例\用户习惯\”
编号 ＝ 节 ＋ “索引”
调试输出 (注册项是否存在 (#现行用户, 编号), 取数值注册项 (#现行用户, 编号, 19), 取文本注册项 (#现行用户, 节, “无”))
调试输出 (写注册项 (#现行用户, 编号, -72.25), 注册项是否存在 (#现行用户, 编号), 取数值注册表项 (“ecc设置示例”, “用户习惯”, “索引”, 19))
调试输出 (写注册表项 (“ECC设置示例”, “用户习惯”, “名称”, “甲”), 取文本注册项 (#现行用户, 节 ＋ “名称”), 取文本注册项 (#现行用户, 编号, “类型不符”))
调试输出 (写注册项 (#现行用户, 节 ＋ “字节”, {0, 255, 2}), 取字节集注册表项 (“ECC设置示例”, “用户习惯”, “字节”) ＝ {0, 255, 2})
调试输出 (取字节集注册项 (#现行用户, 节 ＋ “字节”) ＝ {0, 255, 2}, 取字节集注册项 (#现行用户, 编号, {9}) ＝ {9})
调试输出 (写注册项 (#现行用户, 节, “缺省”), 取文本注册项 (#现行用户, 节), 删除注册项 (#现行用户, 节), 注册项是否存在 (#现行用户, 节), 注册项是否存在 (#现行用户, 编号))
调试输出 (删除注册项 (#现行用户, 编号), 删除注册项 (#现行用户, 编号), 注册项是否存在 (#现行用户, 编号))
调试输出 (写注册项 (#现行用户, 编号, 真), 写注册项 (#本地机器, 编号, 1), 写注册项 (#现行用户, “Software\..\节\项”, 1), 写注册项 (#现行用户, “Software\应用\节\目录\项”, 1))
调试输出 (删除注册项 (#现行用户, “Software\ECC设置示例\用户习惯”), 取文本注册项 (#现行用户, “SOFTWARE\ecc设置示例\用户习惯\名称”), 取文本注册项 (#根类, 节 ＋ “名称”, “无”))
返回 (0))ecc");
    auto saved = encodeLegacy(paths, {});
    auto imported = decodeLegacy(saved, {});
    test(saved == encodeLegacy(imported, {}) &&
             Dependencies::inspect(imported).summary().contains("#现行用户"),
         "全路径设置保留原版命令并提示作用域");
    out = run(imported, {"--ecc-test"});
    test(out == "假 19 无\n真 真 -72\n真 甲 类型不符\n真 真\n真 真\n真 缺省 真 假 真\n真 假 假\n"
                "假 假 假 假\n假 甲 无\n",
         "两种设置写法共享类型、值和默认值，禁止越界删除\n" + out);
    auto dynamic = console(R"ecc(.局部变量 值, 通用型
值 ＝ 到短整数 (-37)
调试输出 (写注册项 (#现行用户, “Software\示例\分组\字段”, 值), 取数值注册表项 (“示例”, “分组”, “字段”))
值 ＝ “字符串”
调试输出 (写注册表项 (“示例”, “分组”, “字段”, 值), 取文本注册项 (#现行用户, “Software\示例\分组\字段”))
返回 (0))ecc");
    test(run(dynamic, {"--ecc-test"}) == "真 -37\n真 字符串\n", "通用型配置值");
    test(!Dependencies::inspect(console("调试输出 (“写注册表项”, “写注册项”)"))
              .summary()
              .contains("当前用户注册表"),
         "字面量不触发设置兼容说明");
}
void testExamples() {
    auto p = Project::read("examples/窗口问候/窗口问候.eproj");
    auto raw = encodeLegacy(p, libraryPath());
    auto q = decodeLegacy(raw, libraryPath());
    test(q.paths("源码").size() == 2 && q.paths("窗口").size() == 1, "多文件工程");
    test(encodeLegacy(q, {}) == raw, "新建工程离线往返");
    test(run(q, {"--ecc-test", "--set=编辑框1.内容= 小易 ", "--click=按钮1", "--read=标签1.标题",
                 "--set=编辑框1.内容=", "--click=按钮1", "--read=标签1.标题"}) ==
             "你好，小易！\n你好，朋友！\n",
         "跨程序集按钮事件");
    auto list = windowWithControls("项目操作");
    auto window = list.paths("窗口").first();
    auto form = json(list.files[window]);
    auto items = form["组件"].toArray();
    for (auto kind : QStringList{"组合框", "列表框", "选择列表框"})
        items.append(Json{{"类型", kind},
                          {"名称", kind + "1"},
                          {"宽度", 100},
                          {"高度", 75},
                          {"列表项目", List{"苹果", "梨子", "西瓜"}},
                          {"项目数值", List{47, -23, 88}},
                          {"字体数据", Str("f0ffffff") + Str(112, '0')}});
    form["组件"] = items;
    list.files[window] = dump(form);
    list.files[list.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 序号, 整数型
序号 ＝ 列表框1.加入项目 (“易语言”, 35)
选择列表框1.选中项目 (1, 真)
标签1.标题 ＝ 组合框1.取项目文本 (1) ＋ “/” ＋ 到文本 (列表框1.取项目数 ()) ＋ “/” ＋ 列表框1.取项目文本 (序号) ＋ “/” ＋ 到文本 (列表框1.取项目数值 (序号)) ＋ “/” ＋ 到文本 (选择列表框1.是否被选中 (1))
)ecc";
    auto sample = encodeLegacy(list, {});
    auto decoded = decodeLegacy(sample, {});
    auto widgets = json(decoded.files.value(decoded.paths("窗口").first()))["组件"].toArray();
    for (auto widget : widgets) {
        auto item = widget.toObject();
        auto kind = item["类型"].toString();
        if (kind != "组合框" && kind != "列表框" && kind != "选择列表框")
            continue;
        test(item["字体数据"].toString().startsWith("f0ffffff") &&
                 item["项目数值"].toArray() == List{47, -23, 88},
             "列表字体与项目数值 " + kind);
    }
    test(encodeLegacy(decoded, {}) == sample &&
             run(decoded, {"--ecc-test", "--item=组合框1,2", "--click=按钮1", "--read=标签1.标题"}) ==
                 "西瓜\n梨子/4/易语言/35/真\n",
         "原版列表和组合框");
    auto files = windowWithControls("文件选择");
    auto path = files.paths("窗口").first();
    auto shell = json(files.files[path]);
    auto data = shell["组件"].toArray();
    auto choices =
        QJsonDocument::fromJson(
            R"json([{"名称":"对话框1","类型":"通用对话框","类型值":1,"标题":"存储","文件名":"无标题","过滤器":"文本|*.txt|字节集|*.bin","初始过滤器":1,"初始目录":"","默认文件后缀":"txt","文件必须存在":false,"不改变目录":true,"左边":40,"顶边":90,"宽度":36,"高度":36},
{"名称":"文件框1","类型":"文件框","通配符":"*.eproj;*.ecc","允许选择多项":true,"左边":300,"顶边":87,"宽度":200,"高度":160},
{"名称":"目录框1","类型":"目录框","左边":52,"顶边":120,"宽度":190,"高度":130},
{"名称":"驱动器框1","类型":"驱动器框","左边":52,"顶边":86,"宽度":190,"高度":26}])json")
            .array();
    for (auto option : choices)
        data.append(option);
    shell["组件"] = data;
    files.files[path] = dump(shell);
    files.files[files.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
标签1.标题 ＝ 到文本 (对话框1.类型) ＋ “/” ＋ 对话框1.标题 ＋ “/” ＋ 对话框1.文件名 ＋ “/” ＋ 到文本 (对话框1.初始过滤器) ＋ “/” ＋ 对话框1.默认文件后缀 ＋ “/” ＋ 到文本 (对话框1.文件必须存在) ＋ “/” ＋ 到文本 (对话框1.不改变目录) ＋ “/” ＋ 文件框1.通配符 ＋ “/” ＋ 到文本 (文件框1.允许选择多项)
.如果真 (对话框1.打开 ())
    标签1.标题 ＝ 对话框1.文件名
.如果真结束
.子程序 _目录框1_目录被改变
文件框1.目录 ＝ 目录框1.目录
.子程序 _文件框1_选择文件被改变
标签1.标题 ＝ 文件框1.被选择文件
)ecc";
    auto saved = encodeLegacy(files, {});
    auto controls = decodeLegacy(saved, {});
    test(encodeLegacy(controls, {}) == saved, "文件框和通用对话框属性往返");
    test(run(controls,
             {"--ecc-test", "--click=按钮1", "--read=标签1.标题", "--set=目录框1.目录=examples/通讯录",
              "--set=文件框1.被选择文件=通讯录.eproj", "--read=标签1.标题"}) ==
             "1/存储/无标题/1/txt/假/真/*.eproj;*.ecc/真\n通讯录.eproj\n",
         "文件选择及事件、取消对话框");
    auto pick = run(controls, {"--ecc-test", "--file=文本示例", "--click=按钮1", "--read=标签1.标题"});
    test(QDir::fromNativeSeparators(pick).endsWith("/文本示例.txt\n"), "默认后缀与完整文件名");
    auto many = windowWithControls("文件多选");
    many.files[many.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 选择, 文本型, , "0"
选择 ＝ 多文件对话框 (“选取文档”, “源文件|*.ecc;*.cpp|文档|*.md;*.txt|所有文件|*.*”, 1, “.”, 真, _启动窗口)
调试输出 (取数组成员数 (选择))
.如果真 (取数组成员数 (选择) ＝ 2)
    调试输出 (选择 [1], 选择 [2])
.如果真结束
选择 ＝ 多文件对话框 (, , , , , -1)
调试输出 (取数组成员数 (选择))
)ecc";
    auto wire = encodeLegacy(many, {});
    many = decodeLegacy(wire, {});
    test(encodeLegacy(many, {}) == wire, "多文件对话框选择窗口参数往返");
    QStringList openFiles{"--ecc-test", "--click=按钮1"};
    auto paths = run(many, openFiles + QStringList{"--file=README.md", "--file=CMakeLists.txt"});
    test(QDir::fromNativeSeparators(paths) == "2\n" + QFileInfo("README.md").absoluteFilePath() + " " +
                                                  QFileInfo("CMakeLists.txt").absoluteFilePath() + "\n0\n",
         "多选应保持顺序、完整路径且拒绝无效父窗口 " + paths);
    test(run(many, openFiles) == "0\n0\n" &&
             run(many, openFiles + QStringList{"--file=README.md", "--file=."}) == "0\n0\n",
         "取消或无效文件返回空数组");
    test(Dependencies::inspect(console("调试输出 (取字节集长度 (快照 ()))"))
                 .summary()
                 .contains("快照仅绘制") &&
             !Dependencies::inspect(console("调试输出 (“快照”)")).summary().contains("快照仅绘制"),
         "只对实际使用快照的工程说明窗口范围");
    test(
        run(console(
                ".局部变量 选择, 文本型, , \"0\"\n选择 ＝ 多文件对话框 ()\n调试输出 (取数组成员数 (选择), 取字节集长度 (快照 ()))"),
            {"--ecc-test", "--file=README.md"}) == "1 0\n",
        "无窗口的程序也可选取文件，快照为空");
    auto contacts = Project::read("examples/通讯录/通讯录.eproj");
    auto book = encodeLegacy(contacts, {});
    auto reopened = decodeLegacy(book, {});
    test(encodeLegacy(reopened, {}) == book, "多窗口工程及菜单的标识往返");
    auto pages = reopened.paths("窗口");
    test(pages.size() == 2 &&
             json(reopened.files[pages.first()])["编号"] != json(reopened.files[pages.last()])["编号"],
         "各窗口的窗体标识互不冲突");
    QStringList actions{"--ecc-test",
                        "--read=统计标签.标题",
                        "--set=分组树.现行选中项=2",
                        "--read=统计标签.标题",
                        "--exists=名片窗口",
                        "--menu=查看菜单",
                        "--read=名片窗口.名片内容.标题",
                        "--set=名片窗口.备注框.内容=测试",
                        "--click=名片窗口.关闭按钮",
                        "--exists=名片窗口",
                        "--click=全部按钮",
                        "--set=联系人列表.现行选中项=1",
                        "--click=查看按钮",
                        "--read=名片窗口.名片内容.标题",
                        "--read=名片窗口.备注框.内容",
                        "--menu=退出菜单",
                        "--exists=名片窗口"};
    for (auto &project : {contacts, reopened})
        test(
            run(project, actions) ==
                "共 3 位联系人\n共 1 位联系人\n假\n吴悦  设计组\n分机  6201\n假\n方宁  开发组\n分机  6102\n临时备注\n假\n",
            "菜单、跨窗口引用、关闭重载及父窗口销毁");
    auto sum = Project::read("examples/循环求和/循环求和.eproj");
    test(run(sum) == "合计为 28\n", "多文件控制台程序");
    auto module = Project::create("模块", false);
    module.index["类型"] = "易模块";
    module.files[module.paths("源码").first()] =
        ".版本 2\n.程序集 计算\n.子程序 求平方, 整数型, 公开\n.参数 n, 整数型\n返回 (n × n)\n";
    auto b = encodeLegacy(module, libraryPath());
    auto imported = decodeLegacy(b, libraryPath());
    test(imported.index["类型"] == "易模块" && encodeLegacy(imported, {}) == b, "新建易模块往返");
    test(!compile(imported, Output::IR).contains("@main("), "易模块不含入口");
    test(compile(imported, Output::Object).size() > 64, "易模块目标文件");
}
void testFiles() {
    auto p = Project::create("内存文件", false);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 文件测试
.子程序 _启动子程序, 整数型
.局部变量 文件, 整数型
.局部变量 数, 整数型
.局部变量 中文, 文本型
.局部变量 逻辑, 逻辑型
.局部变量 日期, 日期时间型
.局部变量 资料, 字节集
.局部变量 顺序, 整数型, , "2,3"
.局部变量 结果, 整数型, , "2,3"
文件 ＝ 打开内存文件 ()
顺序 [2] [3] ＝ 12
调试输出 (写出数据 (文件, 12345, “易语言”, 真, [2015年10月23日], 取字节集左边 (到字节集 (197121), 3)))
调试输出 (取读写位置 (文件), 取文件长度 (文件))
移到文件首 (文件)
资料 ＝ 读入字节集 (文件, 256)
调试输出 (资料 ＝ #对照数据)
移到文件首 (文件)
调试输出 (读入数据 (文件, 数, 中文, 逻辑, 日期, 资料))
调试输出 (数, 中文, 逻辑, 日期, 取字节集长度 (资料), 是否在文件尾 (文件))
移到文件首 (文件)
调试输出 (写出数据 (文件, 顺序), 取读写位置 (文件))
移到文件首 (文件)
调试输出 (读入数据 (文件, 结果), 结果 [2] [3])
关闭文件 (文件)
文件 ＝ 打开内存文件 ()
写文本行 (文件, “你好”, “世界”, 42, 真)
移到文件首 (文件)
调试输出 (读入一行 (文件), 取读写位置 (文件), 读入一行 (文件), 读入一行 (文件), 读入一行 (文件))
调试输出 (是否在文件尾 (文件), 移动读写位置 (文件, #文件尾, -4), 读入文本 (文件, 2))
关闭所有文件 ()
返回 (0)
.图片 对照数据, “资源/格式.bin”
)ecc";
    // Same typeless byte sequence as the original SDK, including GBK text,
    // one NUL terminator, a 32-bit boolean and length-prefixed binary data.
    p.add("资源", "资源/格式.bin",
          Bytes::fromHex("39300000D2D7D3EFD1D400010000000000000080A7E44003000000010203"));
    auto memory = run(p);
    test(
        memory ==
            "真\n30 30\n真\n真\n12345 易语言 真 2015年10月23日 3 真\n真 24\n真 12\n你好 6 世界 42 真\n真 真 真\n",
        "内存文件格式 " + memory);
    auto edit = Project::create("插入与删除", false);
    edit.files[edit.paths("源码").first()] = R"ecc(.版本 2
.程序集 文件
.子程序 _启动子程序, 整数型
.局部变量 路径, 文本型
.局部变量 号, 整数型
路径 ＝ 取运行目录 () ＋ “\编辑测试.txt”
修改 (打开内存文件 ())
修改 (打开文件 (路径, #改读, ))
号 ＝ 打开文件 (路径, #读入, )
调试输出 (插入文本 (号, “禁止写入”), 删除数据 (号, 1), 读入文本 (号, 3))
关闭文件 (号)
返回 (0)
.子程序 修改
.参数 号, 整数型
写出文本 (号, “abcd”)
移动读写位置 (号, #文件首, 2)
调试输出 (插入文本 (号, “甲”, 1), 取读写位置 (号), 取文件长度 (号))
移到文件首 (号)
调试输出 (读入文本 (号, 7))
移到文件首 (号)
调试输出 (插入字节集 (号, {65}, {66}), 取读写位置 (号), 取文件长度 (号))
调试输出 (删除数据 (号, 2), 取读写位置 (号), 取文件长度 (号))
移到文件首 (号)
调试输出 (插入文本行 (号, “abc”, “xyz”), 取读写位置 (号), 取文件长度 (号))
移到文件首 (号)
调试输出 (读入一行 (号), 读入一行 (号), 读入一行 (号))
移动读写位置 (号, #文件首, 3)
调试输出 (删除数据 (号, 0), 取读写位置 (号), 删除数据 (号, -1), 取读写位置 (号), 取文件长度 (号))
调试输出 (删除数据 (号, 200), 取文件长度 (号), 删除数据 (号, 1))
关闭文件 (号)
)ecc";
    auto actual = run(edit);
    const Str changes =
        "真 5 7\nab甲1cd\n真 2 9\n真 7 7\n真 10 17\nabc xyz AB甲1cd\n真 3 真 3 17\n真 3 真\n";
    test(actual == changes + changes + "假 假 abc\n", "文件插入、删除后的位置和兼容文本字节数 " + actual);
    auto disk = Project::create("磁盘文件", false);
    disk.files[disk.paths("源码").first()] = R"ecc(.版本 2
.程序集 磁盘测试
.子程序 _启动子程序, 整数型
.局部变量 路径, 文本型
.局部变量 号, 整数型
.局部变量 新, 文本型
路径 ＝ 取运行目录 () ＋ “\数据”
调试输出 (创建目录 (路径), 文件是否存在 (路径))
新 ＝ 路径 ＋ “\中文.txt”
号 ＝ 打开文件 (新, #改读, #禁止读写)
调试输出 (号 ＞ 0, 打开文件 (新, #读入, ) ＝ 0)
调试输出 (写出文本 (号, “中文”), 写文本行 (号, 123), 取读写位置 (号), 取文件长度 (号))
调试输出 (移到文件首 (号), 读入一行 (号), 是否在文件尾 (号))
关闭文件 (号)
调试输出 (文件是否存在 (新), 取文件尺寸 (新), 位与 (取文件属性 (路径), #子目录))
调试输出 (复制文件 (新, 路径 ＋ “\二.txt”), 文件更名 (路径 ＋ “\二.txt”, 路径 ＋ “\备份.bak”))
调试输出 (寻找文件 (路径 ＋ “\*.txt”, ))
调试输出 (递归 (路径))
调试输出 (寻找文件 (路径 ＋ “\*.bak”, ))
调试输出 (删除文件 (新), 删除目录 (路径), 文件是否存在 (新))
返回 (0)
.子程序 递归, 整数型
.参数 路径, 文本型
.局部变量 项, 文本型
.局部变量 次数, 整数型
项 ＝ 寻找文件 (路径 ＋ “\*.*”, )
.判断循环首 (项 ≠ “”)
次数 ＝ 次数 ＋ 1
.如果真 (文件是否存在 (路径 ＋ “\子”) ＝ 假)
创建目录 (路径 ＋ “\子”)
结果 (路径 ＋ “\子”)
.如果真结束
项 ＝ 寻找文件 (, )
.判断循环尾 ()
返回 (次数)
.子程序 结果
.参数 路径, 文本型
寻找文件 (路径 ＋ “\*”, )
)ecc";
    auto result = run(disk);
    test(result ==
             "真 真\n真 真\n真 真 9 9\n真 中文123 真\n真 9 16\n真 真\n中文.txt\n2\n备份.bak\n真 真 假\n",
         "磁盘文件和递归查找 " + result);
}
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
void testEventTransfer() {
    auto p = windowWithControls("事件转移");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    auto controls = form["组件"].toArray();
    auto first = controls[0].toObject();
    first["标题"] = "测试";
    controls[0] = first;
    for (
        auto item :
        QJsonDocument::fromJson(
            R"json([{"类型":"按钮","名称":"普通","标题":"原始","左边":180,"顶边":60,"宽度":90,"高度":30,"标记":"33"},{"类型":"按钮","名称":"第二个","标题":"按钮2","左边":180,"顶边":100,"宽度":90,"高度":30,"标记":"22"},{"类型":"标签","名称":"标签2","标题":"","左边":20,"顶边":165,"宽度":520,"高度":38}])json")
            .array())
        controls << item;
    form["组件"] = controls;
    p.files[path] = dump(form);
    auto unit = p.paths("源码").first();
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.程序集变量 副本, 按钮
.程序集变量 轨迹, 文本型
.子程序 _按钮1_被单击
.局部变量 结果, 逻辑型
.局部变量 当前, 按钮
当前 ＝ 取事件组件 ()
轨迹 ＝ “”
普通.标题 ＝ “运行时”
普通.标记 ＝ “88”
结果 ＝ 复制窗口组件 (普通, 副本)
标签1.标题 ＝ 到文本 (结果) ＋ “/” ＋ 副本.标题 ＋ “/” ＋ 到文本 (副本.可视) ＋ “/” ＋ 副本.标记 ＋ “/” ＋ 到文本 (副本.顶边)
副本.标记 ＝ “7”
副本.可视 ＝ 真
副本.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ 到文本 (事件转移 (第二个, 普通))
第二个.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ 到文本 (事件转移 (第二个, ))
第二个.发送信息 (245, 0, 0)
副本.销毁 (真)
标签2.标题 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (副本)) ＋ “/” ＋ 当前.标题
.子程序 _普通_被单击
.局部变量 按钮, 按钮
按钮 ＝ 取事件组件 ()
轨迹 ＝ 轨迹 ＋ “A” ＋ 按钮.标记
.子程序 _第二个_被单击
.局部变量 按钮, 按钮
按钮 ＝ 取事件组件 ()
轨迹 ＝ 轨迹 ＋ “B” ＋ 按钮.标记
)ecc";
    auto execute = [&](QStringList extra) {
        auto encoded = encodeLegacy(p, {});
        auto legacy = decodeLegacy(encoded, {});
        test(encodeLegacy(legacy, {}) == encoded, "动态组件往返");
        return run(legacy, QStringList{"--ecc-test", "--click=按钮1", "--read=标签1.标题"} + extra);
    };
    // Captured on the original Windows IDE with this same .e project.
    auto result = execute({"--read=标签2.标题"});
    test(result == "真/原始/假/33/60\nA7真A22真B22/假/测试\n", "复制组件与转移及取消 " + result);
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.程序集变量 永久, 按钮
.程序集变量 临时, 按钮
.程序集变量 轨迹, 文本型
.子程序 _按钮1_被单击
.局部变量 结果, 逻辑型
.局部变量 来源, 按钮
来源 ＝ 取事件组件 ()
结果 ＝ 复制窗口组件 (试验窗口.原键, 永久)
轨迹 ＝ 到文本 (结果) ＋ 到文本 (是否已创建 (永久))
载入 (试验窗口, _启动窗口, 假)
轨迹 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (永久)) ＋ 永久.标题
复制窗口组件 (试验窗口.原键, 临时)
永久.标题 ＝ “永久”
临时.标题 ＝ “临时”
永久.发送信息 (245, 0, 0)
临时.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ “/” ＋ 试验窗口.标题
试验窗口.销毁 (真)
轨迹 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (永久)) ＋ 到文本 (是否已创建 (临时))
载入 (试验窗口, _启动窗口, 假)
轨迹 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (永久)) ＋ 到文本 (是否已创建 (临时)) ＋ 永久.标题
试验窗口.销毁 (真)
标签1.标题 ＝ 轨迹 ＋ “/” ＋ 来源.标题
)ecc";
    p.add(
        "窗口", "窗口/试验窗口.efrm",
        R"json({"名称":"试验窗口","程序集":"试验窗口程序集","宽度":310,"高度":180,"标题":"试验","组件":[{"名称":"原键","类型":"按钮","标题":"初始","左边":12,"顶边":16,"宽度":85,"高度":30}]})json");
    p.add("源码", "源码/试验窗口.ecc", R"ecc(.版本 2
.程序集 试验窗口程序集
.子程序 _原键_被单击
.局部变量 来源, 按钮
来源 ＝ 取事件组件 ()
试验窗口.标题 ＝ 试验窗口.标题 ＋ 来源.标题
)ecc");
    result = execute({});
    test(result == "真假/真初始/试验永久临时/假假/真假初始/测试\n",
         "窗口载入前复制、载入后复制和重开 " + result);
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.程序集变量 轨迹, 文本型
.子程序 _按钮1_被单击
.局部变量 当前, 按钮
.局部变量 按钮组, 按钮, , "2"
当前 ＝ 取标记组件 (33)
复制窗口组件 (当前, 按钮组 [2])
按钮组 [2].标记 ＝ “88”
按钮组 [2].发送信息 (245, , )
标签1.标题 ＝ 轨迹 ＋ 到文本 (当前 ＝ 普通 且 当前 ＝ _启动窗口.取标记组件 (33)) ＋ 到文本 (当前 ≠ 按钮组 [2]) ＋ 到文本 (按钮1 ＝ 取事件组件 ())
.子程序 _普通_被单击
.局部变量 当前, 按钮
当前 ＝ 取事件组件 ()
第二个.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ 当前.标记 ＋ 到文本 (当前 ＝ 取事件组件 ())
.子程序 _第二个_被单击
.局部变量 当前, 按钮
当前 ＝ 取事件组件 ()
轨迹 ＝ 轨迹 ＋ 当前.标记
)ecc";
    result = execute({});
    test(result == "2288真真真真\n", "组件变量数组、嵌套事件源、取标记组件 " + result);
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 当前, 按钮
.局部变量 控件组, 按钮, , "1"
当前 ＝ 普通
控件组 [1] ＝ 第二个
改名 (普通, “单名”)
改名 (_启动窗口.第二个, “限定”)
改名 (本窗口.按钮1, “自身”)
改名和切换 (当前, “改名”)
改名和切换 (控件组 [1], “组内”)
标签1.标题 ＝ 普通.标题 ＋ “/” ＋ 第二个.标题 ＋ “/” ＋ 按钮1.标题 ＋ “/” ＋ 当前.标题 ＋ “/” ＋ 控件组 [1].标题
.子程序 改名
.参数 项, 按钮, 参考
.参数 名称, 文本型
项.标题 ＝ 名称
.子程序 改名和切换
.参数 项, 按钮, 参考
.参数 名称, 文本型
项.标题 ＝ 项.标题 ＋ 名称
项 ＝ 按钮1
)ecc";
    result = execute({});
    test(result == "单名改名/限定组内/自身/自身/自身\n",
         "参考组件区分设计器控件、变量与数组元素 " + result);
    auto wrong = p;
    wrong.files[unit].replace("改名 (普通,", "改名 (标签1,");
    reject([&] { compile(wrong, Output::Check); }, "需要 按钮 组件");
}
void testPictures() {
    auto picture = Bytes::fromHex(
        "424d46000000000000003600000028000000020000000200000001001800000000001000000000000000000000000000000000000000ff0000ffffff00000000ff00ff000000");
    auto runWith = [&](const Bytes &source, const Bytes &widgets, const QStringList &queries) {
        auto p = windowWithControls("绘图");
        auto window = p.paths("窗口").first();
        auto form = json(p.files[window]);
        auto controls = form["组件"].toArray();
        for (auto c : QJsonDocument::fromJson(widgets).array())
            controls.append(c);
        form["组件"] = controls;
        p.files[window] = dump(form);
        if (widgets.contains("样图.bmp"))
            p.add("资源", "资源/样图.bmp", picture);
        p.files[p.paths("源码").first()] = ".版本 2\n.程序集 窗口程序集1\n" + source;
        auto wire = encodeLegacy(p, {});
        auto old = decodeLegacy(wire, {});
        test(encodeLegacy(old, {}) == wire, "画板、图片和列表属性往返");
        return run(old, QStringList{"--ecc-test", "--click=按钮1", "--read=标签1.标题"} + queries);
    };
    // Results from e.exe. Snapshots use 24-bit BMP, including 4-byte row
    // padding. Text is copied from the original design blobs, not live rows.
    auto result = runWith(
        R"ecc(.子程序 _按钮1_被单击
.局部变量 项, 字节集
.局部变量 值, 字节集
标签1.标题 ＝ 字节文本 (列表框1.列表项目) ＋ “/” ＋ 字节文本 (列表框1.项目数值)
列表框1.加入项目 (“甲”, 123)
列表框1.加入项目 (“ABC”, -1)
列表框1.加入项目 (“”, 88)
列表框1.项目数值 ＝ {123, 0, 0, 0, 55, 0, 0, 0, 88, 0, 0, 0}
项 ＝ 列表框1.列表项目
值 ＝ 列表框1.项目数值
标签2.标题 ＝ 到文本 (列表框1.取项目数 ()) ＋ “/” ＋ 字节文本 (项)
标签3.标题 ＝ 字节文本 (值) ＋ “/” ＋ 到文本 (列表框1.取项目数值 (0)) ＋ “/” ＋ 到文本 (列表框1.取项目数值 (1))
列表框2.列表项目 ＝ 项
列表框2.项目数值 ＝ 值
列表框1.列表项目 ＝ {}
标签4.标题 ＝ 到文本 (列表框1.取项目数 ()) ＋ “/” ＋ 到文本 (列表框2.取项目数 ()) ＋ “/” ＋ 列表框2.取项目文本 (0) ＋ “/” ＋ 到文本 (列表框2.取项目数值 (2))
.子程序 字节文本, 文本型
.参数 资料, 字节集
.局部变量 n, 整数型
.局部变量 文, 文本型
.计次循环首 (取字节集长度 (资料), n)
    文 ＝ 文 ＋ 取文本右边 (“0” ＋ 取十六进制文本 (资料 [n]), 2)
.计次循环尾 ()
返回 (到文本 (取字节集长度 (资料)) ＋ “:” ＋ 文)
)ecc",
        R"json([{"名称":"列表框1","类型":"列表框","左边":8,"顶边":43,"宽度":100,"高度":130,"列表项目":["甲","ABC",""]},{"名称":"列表框2","类型":"列表框","左边":120,"顶边":43,"宽度":100,"高度":130},{"名称":"标签2","类型":"标签","左边":5,"顶边":190,"宽度":585,"高度":50},{"名称":"标签3","类型":"标签","左边":5,"顶边":245,"宽度":585,"高度":50},{"名称":"标签4","类型":"标签","左边":5,"顶边":300,"宽度":585,"高度":50}])json",
        {"--read=标签2.标题", "--read=标签3.标题", "--read=标签4.标题"});
    test(result ==
             "19:030002000000BCD70300000041424300000000/0:\n3/19:030002000000BCD70300000041424300000000\n"
             "12:7B0000003700000058000000/123/55\n0/3/甲/88\n",
         "列表项目与项目数值 " + result);
    result = runWith(
        R"ecc(.子程序 _按钮1_被单击
.局部变量 图, 字节集
图 ＝ 图片框1.图片
标签1.标题 ＝ 到文本 (取字节集长度 (图)) ＋ “/” ＋ 到文本 (取字节集长度 (甲板.底图)) ＋ “/” ＋ 到文本 (取字节集长度 (图形按钮1.正常图片)) ＋ “/” ＋ 到文本 (取字节集长度 (标签2.底图)) ＋ “/” ＋ 到文本 (取字节集长度 (按钮2.图片)) ＋ “/” ＋ 超级链接框1.标题
图片框1.图片 ＝ {}
图形按钮1.按下图片 ＝ 图
标签1.标题 ＝ 标签1.标题 ＋ “/” ＋ 到文本 (取字节集长度 (图片框1.图片)) ＋ “/” ＋ 到文本 (取字节集长度 (图形按钮1.按下图片))
)ecc",
        R"json([{"类型":"图片框","名称":"图片框1","左边":8,"顶边":50,"宽度":85,"高度":40,"图片":"资源/样图.bmp","显示方式":1},{"类型":"画板","名称":"甲板","左边":103,"顶边":50,"宽度":85,"高度":40,"底图":"资源/样图.bmp","自动重画":true},{"类型":"图形按钮","名称":"图形按钮1","左边":198,"顶边":50,"宽度":85,"高度":40,"正常图片":"资源/样图.bmp"},{"类型":"标签","名称":"标签2","左边":293,"顶边":50,"宽度":85,"高度":40,"底图":"资源/样图.bmp"},{"类型":"按钮","名称":"按钮2","左边":388,"顶边":50,"宽度":85,"高度":40,"图片":"资源/样图.bmp"},{"类型":"超级链接框","名称":"超级链接框1","左边":483,"顶边":50,"宽度":85,"高度":40,"标题":"开发文档","Internet地址":"https://example.invalid"}])json",
        {"--pixel=甲板,0,0", "--pixel=甲板,1,1"});
    test(result == "70/70/70/70/70/开发文档/0/70\n255\n16777215\n",
         "五种组件的图像资源与超级链接 " + result);
    result = runWith(
        R"ecc(.子程序 _按钮1_被单击
.局部变量 值, 字节集
.局部变量 号, 整数型
值 ＝ 快照 (甲板.取窗口句柄 (), -50, -50)
图片框1.图片 ＝ 值
号 ＝ 载入图片 (图片框1.图片)
调试输出 (甲板.取图片宽度 (号), 甲板.取图片高度 (号))
卸载图片 (号)
调试输出 (取字节集长度 (快照 (_启动窗口.取窗口句柄 (), 15, 12)), 取字节集长度 (快照 (, 3, 2)))
调试输出 (取字节集长度 (快照 (-1, , )), 取字节集长度 (快照 (, 32769, 3)))
标签1.标题 ＝ “完毕”
)ecc",
        R"json([{"名称":"甲板","类型":"画板","左边":8,"顶边":52,"宽度":150,"高度":120,"自动重画":true},{"类型":"图片框","名称":"图片框1","左边":160,"顶边":52,"宽度":75,"高度":60}])json",
        {});
    test(result == "75 60\n630 78\n0 0\n完毕\n", "程序内窗口和控件快照与尺寸校验 " + result);
    // 通用型 is an .ecc declaration. In a legacy program this value is
    // usually produced by 读() on a WEDB binary field.
    auto boxed = windowWithControls("通用型图片");
    boxed.files[boxed.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 值, 通用型
值 ＝ 快照 (, 3, 2)
标签1.底图 ＝ 值
调试输出 (取字节集长度 (标签1.底图))
)ecc";
    test(run(boxed, {"--ecc-test", "--click=按钮1"}) == "78\n", "通用型返回的字节集可写入图像属性");
    result = runWith(
        R"ecc(.子程序 _按钮1_被单击
.局部变量 图, 字节集
.局部变量 号, 整数型
.局部变量 文, 文本型
甲板.清除 (, , , )
甲板.填充矩形 (0, 0, 20, 12)
甲板.画点 (2, 3, #绿色)
甲板.复制 (1, 2, 12, 8, 乙板, 20, 30, )
文 ＝ 到文本 (乙板.取点 (21, 31)) ＋ “,” ＋ 到文本 (乙板.取点 (22, 31)) ＋ “,” ＋ 到文本 (甲板.取点 (-1, 0))
图 ＝ 甲板.取图片 (15, 12)
号 ＝ 载入图片 (图)
文 ＝ 文 ＋ “/” ＋ 到文本 (取字节集长度 (图)) ＋ “,” ＋ 到文本 (甲板.取图片宽度 (号)) ＋ “,” ＋ 到文本 (甲板.取图片高度 (号))
乙板.画图片 (号, 2, 2, , , -16777215)
卸载图片 (号)
文 ＝ 文 ＋ “/” ＋ 到文本 (乙板.取点 (3, 2))
图 ＝ 甲板.取图片 (-50, -50)
号 ＝ 载入图片 (图)
文 ＝ 文 ＋ “/” ＋ 到文本 (甲板.取图片宽度 (号)) ＋ “,” ＋ 到文本 (甲板.取图片高度 (号))
卸载图片 (号)
乙板.画渐变矩形 (10, 50, 50, 10, 2, #红色, #蓝色)
标签1.标题 ＝ 文 ＋ “/” ＋ 到文本 (乙板.取点 (10, 51)) ＋ “,” ＋ 到文本 (乙板.取点 (35, 51)) ＋ “,” ＋ 到文本 (乙板.取点 (59, 51))
)ecc",
        R"json([{"名称":"甲板","类型":"画板","左边":8,"顶边":52,"宽度":150,"高度":120,"自动重画":true,"画板背景色":16777215,"刷子颜色":255},{"名称":"乙板","类型":"画板","左边":176,"顶边":52,"宽度":150,"高度":120,"画板背景色":16777215,"自动重画":true}])json",
        {});
    test(result == "65280,255,-1/630,15,12/255/75,60/255,8323200,16318470\n",
         "画板复制、取点、载入、缩放、渐变 " + result);
    result = runWith(
        R"ecc(.子程序 _按钮1_被单击
.局部变量 顶点, 整数型, , "6"
.局部变量 参照, 字节集
.局部变量 文本, 文本型
顶点 ＝ {3, 3, 23, 3, 3, 23}
甲板.画多边形 (顶点, 3)
数组清零 (顶点)
甲板.画椭圆 (31, 1, 61, 31)
甲板.画饼 (63, 0, 90, 30, 90, 15, 77, 0)
甲板.画笔颜色 ＝ #蓝色
甲板.画直线 (60, 33, 90, 33)
甲板.置写出位置 (10, 60)
甲板.写出 (“字”)
甲板.滚动写行 (3, 真)
甲板.定位写出 (1, 48, “示例”)
文本 ＝ 到文本 (甲板.取宽度 (“示例”) ＞ 0 且 甲板.取高度 (“示例”) ＞ 0)
甲板.绘画单位 ＝ 5
参照 ＝ {65, 66} ＋ {67}
标签1.标题 ＝ 文本 ＋ 到文本 (顶点 [3]) ＋ 到文本 (取数组成员数 (顶点)) ＋ 到文本 (参照) ＋ 到文本 (甲板.单位转换 (甲板.画板宽度, #横向绘画单位))
)ecc",
        R"json([{"名称":"甲板","类型":"画板","左边":8,"顶边":52,"宽度":150,"高度":120,"自动重画":true,"画板背景色":16777215,"刷子颜色":255},{"名称":"乙板","类型":"画板","左边":176,"顶边":52,"宽度":150,"高度":120,"画板背景色":16777215,"自动重画":true}])json",
        {"--read=甲板.内容", "--pixel=甲板,7,7", "--pixel=甲板,42,12", "--pixel=甲板,63,33"});
    test(result == "真06ABC150\n字3真\n示例\n255\n255\n16711680\n",
         "画板多边形、文字、单位及字节集运算 " + result);
    QTemporaryDir spool;
    test(spool.isValid(), "创建测试打印目录");
    auto pdf = spool.filePath("测试打印.pdf");
    result = runWith(
        R"ecc(.子程序 _按钮1_被单击
.局部变量 状态, 文本型
.局部变量 顶点, 整数型, , "6"
.局部变量 图, 整数型
打印机1.写文本行 (“未开始”)
状态 ＝ 打印机1.打印作业名 ＋ 到文本 (打印机1.取宽度 (“甲”)) ＋ 到文本 (打印机1.换页 ())
状态 ＝ 状态 ＋ 到文本 (打印机1.开始打印 (, , #A4纸, #横向))
状态 ＝ 状态 ＋ 到文本 (打印机1.开始打印 ()) ＋ 到文本 (打印机1.当前页号)
状态 ＝ 状态 ＋ 到文本 (打印机1.打印区宽度 ＞ 2600 且 打印机1.打印区宽度 ＜ 2700 且 打印机1.打印区高度 ＞ 1790 且 打印机1.打印区高度 ＜ 1810)
状态 ＝ 状态 ＋ 到文本 (打印机1.取宽度 (“甲”) ＞ 0 且 打印机1.取高度 (“乙”) ＞ 0 且 打印机1.多份打印方式)
状态 ＝ 状态 ＋ 到文本 (打印机1.单位转换 (打印机1.单位转换 (254, 1), 3))
打印机1.写文本行 (“第一页”, 1)
打印机1.定位写出 (350, 80, “定位”)
打印机1.刷子颜色 ＝ #红色
打印机1.填充矩形 (100, 200, 300, 400)
打印机1.画渐变矩形 (400, 200, 400, 200, 2, #红色, #蓝色)
打印机1.画椭圆 (900, 200, 1100, 400)
顶点 ＝ {1200, 200, 1500, 200, 1500, 400}
打印机1.画多边形 (顶点, )
图 ＝ 载入图片 (画板1.取图片 (2, 2))
打印机1.画图片 (图, 1600, 200, 200, 200, , )
卸载图片 (图)
打印机1.置写出位置 (, 打印机1.打印区高度 － 1)
打印机1.写文本行 (“自动换页”)
状态 ＝ 状态 ＋ 到文本 (打印机1.当前页号) ＋ 到文本 (打印机1.换页 ()) ＋ 到文本 (打印机1.当前页号)
打印机1.写出 (“第三页”)
状态 ＝ 状态 ＋ 到文本 (打印机1.开始下一份 ()) ＋ 到文本 (打印机1.已打印份数) ＋ 到文本 (打印机1.当前页号)
打印机1.写文本行 (“第二份”)
打印机1.结束打印 ()
状态 ＝ 状态 ＋ 到文本 (打印机1.打印被中止) ＋ 到文本 (打印机1.打印区高度)
状态 ＝ 状态 ＋ 到文本 (打印机1.开始打印 (假, 假, -1, , 700, 900))
打印机1.写文本行 (“取消不覆盖原文件”)
打印机1.取消打印 ()
标签1.标题 ＝ 状态
)ecc",
        R"json([{"名称":"打印机1","类型":"打印机","左边":40,"顶边":90,"宽度":36,"高度":36,"可视":false,"打印作业名":"报表","打印份数":2,"多份打印方式":true,"最小页号":1,"最大页号":5,"首页页号":3,"末页页号":5,"打印选择区":0,"左边空":100,"顶边空":120,"右边空":210,"底边空":180},{"名称":"画板1","类型":"画板","左边":0,"顶边":100,"宽度":20,"高度":20,"画板背景色":65280}])json",
        {"--print-pdf=" + pdf});
    test(result == "报表0假真假3真真2544真5真23假0真\n",
         "打印作业、单位、页边距、自动换页和份数 " + result);
    auto output = readFile(pdf);
    test(output.startsWith("%PDF-") && output.count("/Type /Page\n") == 4 &&
             output.trimmed().endsWith("%%EOF"),
         "取消后保留首次生成的四页 PDF");
}
void testAnimation() {
    auto p = windowWithControls("动画测试");
    auto window = p.paths("窗口").first();
    auto form = json(p.files[window]);
    auto items = form["组件"].toArray();
    auto extra =
        QJsonDocument::fromJson(
            R"json([{"名称":"舞台","类型":"动画框","左边":20,"顶边":52,"宽度":400,"高度":300,"背景颜色":16777215,"刷子颜色":255},
{"名称":"角色","类型":"动画物体","左边":450,"顶边":100,"宽度":65,"高度":40,"文字":"时间","层次":7,"类型值":8,"角度":90,"允许碰撞":true}])json")
            .array();
    for (auto item : extra)
        items.append(item);
    form["组件"] = items;
    p.files[window] = dump(form);
    auto stage = [&](const Bytes &body, QStringList options) {
        p.files[p.paths("源码").first()] = ".版本 2\n.支持库 iext2\n.程序集 窗口程序集1\n" + body + "\n";
        auto wire = encodeLegacy(p, {});
        auto restored = decodeLegacy(wire, {});
        test(encodeLegacy(restored, {}) == wire, "动画框和动画物体往返");
        auto controls = json(restored.files[restored.paths("窗口").first()])["组件"].toArray();
        test(controls.last().toObject()["文字"] == "时间" && controls.last().toObject()["角度"] == 90,
             "文字、角度属性");
        return run(restored, QStringList{"--ecc-test"} + options);
    };
    // These outputs were produced independently by the Windows controls.
    auto result = stage(R"ecc(.子程序 _按钮1_被单击
.局部变量 甲, 整数型
.局部变量 乙, 整数型
.局部变量 文, 文本型
.局部变量 图, 字节集
舞台.填充矩形 (2, 2, 22, 12)
图 ＝ 舞台.取区域图片 (2, 2, 20, 10, )
甲 ＝ 舞台.创建物体 (角色, 14, 16, , “人”)
乙 ＝ 舞台.创建物体 (, 31, 20, , )
文 ＝ 到文本 (甲) ＋ “/” ＋ 到文本 (乙) ＋ “/” ＋ 舞台.取文本 (甲) ＋ 到文本 (舞台.取层次 (甲)) ＋ “,” ＋ 到文本 (舞台.取类型 (甲)) ＋ “/” ＋ 到文本 (取字节集长度 (图))
舞台.置图片 (甲, 图, )
文 ＝ 文 ＋ “/” ＋ 到文本 (舞台.取物体宽度 (甲)) ＋ “,” ＋ 到文本 (舞台.取物体高度 (甲)) ＋ 舞台.取文本 (甲)
舞台.置图片 (乙, 图, )
文 ＝ 文 ＋ “/” ＋ 到文本 (舞台.是否重叠 (甲, 乙)) ＋ 到文本 (舞台.边界检查 (乙, 0, 0)) ＋ “,” ＋ 到文本 (舞台.边界检查 (乙, 380, 290)) ＋ “,” ＋ 到文本 (舞台.边界检查 (乙, -20, 1))
舞台.前进 (甲, 5)
文 ＝ 文 ＋ “/” ＋ 到文本 (舞台.取物体左边 (甲)) ＋ “,” ＋ 到文本 (舞台.取物体顶边 (甲))
文 ＝ 文 ＋ “/” ＋ 到文本 (舞台.置角度 (甲, -90)) ＋ “,” ＋ 到文本 (舞台.取角度 (甲))
舞台.缩放 (乙, 1500, 2000)
标签1.标题 ＝ 文 ＋ “/” ＋ 到文本 (舞台.取物体宽度 (乙)) ＋ “,” ＋ 到文本 (舞台.取物体高度 (乙)) ＋ “,” ＋ 到文本 (舞台.取物体左边 (乙))
)ecc",
                        {"--click=按钮1", "--read=标签1.标题", "--pixel=舞台,6,4", "--pixel=舞台,40,25"});
    test(result == "1/2/时间7,8/854/20,10时间/真0,0,-1/19,15/0,270/30,20,31\n255\n255\n",
         "动画框命令 " + result);
    // 3 x 2 picture. Normalize the shared resource token to 1.
    Str expected =
        "0200000000000000FFFFFF0000000000010000000C000000000000000000000001000000FF00000000000000000000FF"
        "00000000000000000100000002000000010000000100000001000000080000000000000000002C400000000000003040"
        "0100000000000000000000000100000001000000000000000000000000000000FFFFFF00000000000000000000000000"
        "E8030000E8030000070000005A0000000000000000000000000000000000000001000000000000000000000004000000"
        "CAB1BCE4020000005353010000000000000001000000000000000200000001000000030000000200000001000000FF00"
        "0000000000000000FF00FFFFFF00FFFFFF00FFFFFF00FFFFFF0000FF0000";
    result = stage(R"ecc(.子程序 _按钮1_被单击
.局部变量 甲, 整数型
.局部变量 图, 字节集
.局部变量 计次, 整数型
.局部变量 内容, 文本型
舞台.画点 (2, 2, 255)
舞台.画点 (4, 3, 65280)
图 ＝ 舞台.取区域图片 (2, 2, 3, 2, )
甲 ＝ 舞台.创建物体 (角色, 14, 16, , “SS”)
舞台.置图片 (甲, 图, -2)
图 ＝ 舞台.取布局 ()
.计次循环首 (取字节集长度 (图), 计次)
内容 ＝ 内容 ＋ 取文本右边 (“0” ＋ 取十六进制文本 (图 [计次]), 2)
.计次循环尾 ()
标签1.标题 ＝ 内容
舞台.销毁所有物体 ()
舞台.置布局 (图)
图 [1] ＝ 255
舞台.置布局 (图)
)ecc",
                   {"--click=按钮1", "--read=标签1.标题", "--pixel=舞台,14,16", "--pixel=舞台,16,17"});
    test(result == expected + "\n16777215\n65280\n", "动画布局、颜色键、拒绝破损数据 " + result);
    result = stage(R"ecc(.程序集变量 甲, 整数型
.程序集变量 乙, 整数型
.程序集变量 轨迹, 文本型
.子程序 __启动窗口_创建完毕
.局部变量 图, 字节集
.局部变量 路线, 整数型, , "3"
舞台.填充矩形 (0, 0, 6, 6)
图 ＝ 舞台.取区域图片 (0, 0, 6, 6, )
甲 ＝ 舞台.创建物体 (角色, 10, 15, 真, “A”)
舞台.置图片 (甲, 图, )
舞台.置物体位置 (甲, 99, 0, )
乙 ＝ 舞台.复制物体 (甲, 20, 15, 假, “B”)
舞台.置类型 (乙, 2)
路线 [1] ＝ 0
路线 [2] ＝ 20
路线 [3] ＝ 0
舞台.自动前进 (甲, 2, 5, , , , , , 路线, 1)
舞台.自动旋转 (乙, 15, 5, 30, )
舞台.置生存时间 (乙, 60)
.子程序 _舞台_物体位置将改变, 逻辑型
.参数 编号, 整数型
.参数 横坐标, 整数型
.参数 纵坐标, 整数型
返回 (横坐标 ≠ 99)
.子程序 _舞台_碰撞到物体
.参数 撞, 整数型
.参数 横坐标, 整数型
.参数 纵坐标, 整数型
.参数 被撞, 整数型
轨迹 ＝ 轨迹 ＋ “碰” ＋ 舞台.取附加文本 (被撞)
.子程序 _舞台_自动前进停止
.参数 编号, 整数型
轨迹 ＝ 轨迹 ＋ “停” ＋ 到文本 (舞台.取物体左边 (编号))
.子程序 _舞台_自动旋转停止
.参数 编号, 整数型
轨迹 ＝ 轨迹 ＋ “转” ＋ 到文本 (舞台.取角度 (编号))
.子程序 _舞台_物体将销毁
.参数 编号, 整数型
轨迹 ＝ 轨迹 ＋ “销” ＋ 到文本 (编号)
.子程序 _舞台_物体左键被放开
.参数 编号, 整数型
.参数 前, 整数型
轨迹 ＝ 轨迹 ＋ “点” ＋ 到文本 (前)
.子程序 _按钮1_被单击
标签1.标题 ＝ 轨迹 ＋ “/” ＋ 到文本 (舞台.取物体数 ())
)ecc",
                   {"--mouse=舞台,11,16", "--tick=舞台,70", "--click=按钮1", "--read=标签1.标题",
                    "--pixel=舞台,33,18"});
    test(result == "点1转120碰B停30销2/1\n255\n", "鼠标、自动旋转、路线、碰撞和生存时间 " + result);
    result = stage(R"ecc(.子程序 _按钮1_被单击
.局部变量 文字字体, 字体
.局部变量 新物体, 整数型
文字字体.字体名称 ＝ “黑体”
文字字体.字体大小 ＝ 18
文字字体.加粗 ＝ 真
角色.字体 ＝ 文字字体
角色.字体.倾斜 ＝ 真
角色.字体.字体大小 ＝ 24
舞台.字体 ＝ 角色.字体
新物体 ＝ 舞台.创建物体 (角色, 0, 0, , )
舞台.置文本 (新物体, “试试”, 文字字体, #红色)
标签1.标题 ＝ 角色.字体.字体名称 ＋ 到文本 (舞台.字体.字体大小) ＋ 到文本 (角色.字体.加粗) ＋ 到文本 (角色.字体.倾斜) ＋ 到文本 (文字字体.字体大小) ＋ 到文本 (文字字体.倾斜) ＋ 舞台.取文本 (新物体)
)ecc",
                   {"--click=按钮1", "--read=标签1.标题"});
    test(result == "黑体24真真18假试试\n", "字体记录、嵌套属性、按值传递 " + result);
    result = stage(R"ecc(.程序集变量 颜色, 整数型
.子程序 __启动窗口_创建完毕
.局部变量 图, 字节集
舞台.画点 (1, 1, #红色)
图 ＝ 舞台.取区域图片 (0, 0, 3, 3, )
_启动窗口.置外形图片 (图, #白色)
_启动窗口.颜色 ＝ 255
按钮1.发送信息 (245, 0, 0)
.子程序 _按钮1_被单击
标签1.标题 ＝ 到文本 (_启动窗口.颜色)
)ecc",
                   {"--read=标签1.标题", "--mask=_启动窗口,1,1", "--mask=_启动窗口,0,0"});
    test(result == "255\n真\n假\n", "窗口程序集成员、窗口消息和图片蒙版 " + result);
    auto path = Str("installed/e/lib/iext2/samples/宽度与高度.e");
    if (QFileInfo::exists(path)) {
        result = run(e::open(path), {"--ecc-test", "--click=按钮4", "--click=按钮3", "--click=按钮6",
                                     "--click=按钮5", "--read=编辑框4.内容", "--read=编辑框3.内容",
                                     "--read=编辑框6.内容", "--read=编辑框5.内容", "--read=编辑框8.内容"});
        test(result == "108\n108\n162\n162\n1500\n", "原版动画框缩放例程 " + result);
    }
}
void testExtendedControls() {
    auto p = windowWithControls("扩展控件");
    auto window = p.paths("窗口").first();
    auto form = json(p.files[window]);
    auto items = form["组件"].toArray();
    auto extended =
        QJsonDocument::fromJson(
            R"json([{"名称":"树型框1","类型":"树型框","左边":8,"顶边":90,"宽度":170,"高度":205,"是否有检查框":true,
 "项目":[{"文本":"根","层次":1,"扩展":true,"数值":100},{"文本":"甲","层次":2,"数值":101,"加粗":true},{"文本":"另一个根","层次":1}]},
{"名称":"超级列表框1","类型":"超级列表框","左边":188,"顶边":90,"宽度":360,"高度":205,"类型值":3,"整行选择":true,"单一选择":false,
 "报表列":[{"标题":"第一列","宽度":120},{"标题":"第二列","宽度":90,"对齐方式":2}],"表项":[{"标题":"首页","数值":9}]},
{"名称":"工具条1","类型":"工具条","左边":8,"顶边":50,"高度":32,"宽度":510,"位置":2,
 "工具条按钮":[{"标题":"打开","类型":0},{"标题":"目录","类型":1,"状态":1},{"类型":4},{"标题":"保存","类型":0}]}]
)json")
            .array();
    for (auto item : extended)
        items.append(item);
    form["组件"] = items;
    p.files[window] = dump(form);
    // Expected results checked with the original compiler and controls.
    auto check = [&](const Bytes &body, const Str &expected, bool toggle = false) {
        p.files[p.paths("源码").first()] = ".版本 2\n.支持库 iext\n.程序集 窗口程序集1\n" + body + "\n";
        auto file = encodeLegacy(p, {});
        auto imported = decodeLegacy(file, {});
        test(encodeLegacy(imported, {}) == file, "扩展界面控件离线无损读写");
        QStringList args{"--ecc-test", "--click=按钮1", "--read=标签1.标题"};
        if (toggle)
            args << "--tool=工具条1,1" << "--read=标签1.标题";
        auto actual = run(imported, args);
        test(actual == expected, "扩展界面控件行为不匹配  " + actual);
    };
    check(R"ecc(.子程序 _按钮1_被单击
.局部变量 新行, 整数型
.局部变量 号, 整数型
.局部变量 结果, 文本型
.局部变量 选择项, 整数型, , "0"
号 ＝ 树型框1.加入项目 (0, “乙”, , , 512, 真, 1)
树型框1.现行选中项 ＝ 号
结果 ＝ 到文本 (号) ＋ “/” ＋ 树型框1.取项目文本 (1) ＋ “/” ＋ 到文本 (树型框1.取父项目 (号)) ＋ “/” ＋ 到文本 (树型框1.取缩进层次 (号)) ＋ “/” ＋ 到文本 (树型框1.是否已加粗 (1)) ＋ “/” ＋ 到文本 (树型框1.取检查框状态 (号))
新行 ＝ 超级列表框1.插入表项 (, “新行”, , , , 887)
超级列表框1.置标题 (新行, 1, “末列”)
超级列表框1.选择表项 (0)
超级列表框1.选择表项 (新行)
选择项 ＝ 超级列表框1.取被选择表项 ()
结果 ＝ 结果 ＋ “/” ＋ 到文本 (新行) ＋ “/” ＋ 超级列表框1.取标题 (新行, 1) ＋ “/” ＋ 到文本 (超级列表框1.查找表项数值 (, 887)) ＋ “/” ＋ 到文本 (取数组成员数 (选择项)) ＋ “/” ＋ 到文本 (超级列表框1.取列数 ())
工具条1.加入状态 (0, #禁止)
标签1.标题 ＝ 结果 ＋ “/” ＋ 到文本 (工具条1.取状态 (0)) ＋ “/” ＋ 工具条1.取标题 (1) ＋ “/” ＋ 到文本 (工具条1.取类型 (2))
.子程序 _工具条1_被单击
.参数 按钮索引, 整数型
标签1.标题 ＝ 工具条1.取标题 (按钮索引) ＋ 到文本 (工具条1.取状态 (按钮索引)))ecc",
          "2/甲/0/2/真/1/1/末列/1/2/2/4/目录/4\n目录0\n", true);
    check(R"ecc(.子程序 _按钮1_被单击
.局部变量 临时, 字节集
.局部变量 文本, 文本型
.局部变量 行, 整数型
临时 ＝ 工具条1.工具条按钮
工具条1.删除按钮 (0)
工具条1.工具条按钮 ＝ 临时
批量 (树型框1)
文本 ＝ 到文本 (树型框1.取项目数 ()) ＋ “/” ＋ 树型框1.取项目文本 (2) ＋ “/” ＋ 到文本 (树型框1.取项目数值 (3)) ＋ “/” ＋ 树型框1.取项目文本 (4)
临时 ＝ 树型框1.项目
树型框1.清空 ()
树型框1.项目 ＝ 临时
文本 ＝ 文本 ＋ “/” ＋ 到文本 (树型框1.取项目数 ()) ＋ “/” ＋ 到文本 (树型框1.是否已加粗 (1))
行 ＝ 超级列表框1.插入表项 (, “新行”, 4, 1, 3, 887)
超级列表框1.置标题 (行, 1, “文本”)
临时 ＝ 超级列表框1.表项
超级列表框1.全部删除 ()
超级列表框1.表项 ＝ 临时
标签1.标题 ＝ 工具条1.取标题 (0) ＋ “/” ＋ 文本 ＋ “/” ＋ 到文本 (超级列表框1.取表项数 ()) ＋ “/” ＋ 超级列表框1.取标题 (行, 1) ＋ “/” ＋ 到文本 (超级列表框1.取表项数值 (行))
.子程序 批量
.参数 树, 树型框
.局部变量 词, 文本型, , "2"
.局部变量 数, 整数型, , "2"
词 [1] ＝ “第二项”
词 [2] ＝ “第三项”
数 [1] ＝ 21
数 [2] ＝ 22
树.加入项目 (0, 词, , , 数, 真, ))ecc",
          "打开/5/第二项/22/另一个根/5/真/1//0\n");
    check(R"ecc(.子程序 _按钮1_被单击
.局部变量 数据, 字节集
.局部变量 结果, 文本型
工具条1.删除按钮 (0)
数据 ＝ 工具条1.工具条按钮
工具条1.工具条按钮 ＝ 数据
结果 ＝ 工具条1.取标题 (0) ＋ “/” ＋ 到文本 (工具条1.取按钮数 ())
超级列表框1.插入列 (, “测试”, , , , )
数据 ＝ 超级列表框1.报表列
超级列表框1.报表列 ＝ 数据
结果 ＝ 结果 ＋ “/” ＋ 到文本 (超级列表框1.取列数 ())
超级列表框1.表项 ＝ 到字节集 (“”)
结果 ＝ 结果 ＋ “/” ＋ 到文本 (超级列表框1.取表项数 ()) ＋ “/” ＋ 到文本 (取字节集长度 (超级列表框1.表项))
树型框1.置检查框状态 (0, 1, 真)
树型框1.加粗 (0)
数据 ＝ 树型框1.项目
树型框1.项目 ＝ 数据
标签1.标题 ＝ 结果 ＋ “/” ＋ 到文本 (树型框1.取检查框状态 (1)) ＋ “/” ＋ 到文本 (树型框1.是否已加粗 (0)))ecc",
          "目录/3/2/0/0/1/真\n");
}
void testRegularExpressions() {
    auto p = console(R"ecc(.局部变量 甲, 正则表达式
.局部变量 乙, 搜索结果
.局部变量 文, 文本型
.局部变量 位, 整数型
.局部变量 结果, 文本型
.局部变量 模式, 正则表达式DEELX
.局部变量 匹配, 搜索结果DEELX
.局部变量 匹配表, 搜索结果DEELX, , "0"
.局部变量 副本, 正则表达式DEELX, , "2"
.局部变量 文本表, 文本型, , "0"
.局部变量 数组, 搜索结果, , "0"
.局部变量 宽, 字节集
.局部变量 宽表, 字节集, , "0"
.局部变量 模型, 匹配器
文 ＝ “易a12,B4a34Z”
甲.创建 (“a([0-9]+)”, )
乙 ＝ 甲.搜索 (文, , )
结果 ＝ 乙.取匹配文本 (文, 位) ＋ “:” ＋ 到文本 (位) ＋ “,” ＋ 乙.取子匹配文本 (文, 1, 位) ＋ “:” ＋ 到文本 (位) ＋ “,” ＋ 甲.替换 (文, “[$1]”, 3, 5, 真, 真)
乙 ＝ 甲.搜索 (文, 5, )
结果 ＝ 结果 ＋ “/” ＋ 乙.取匹配文本 (文, 位) ＋ “:” ＋ 到文本 (位)
模式.创建 (“(?<x>[a-z])(\d+)”, #正则常量.忽略大小写, )
匹配 ＝ 模式.搜索 (文, )
结果 ＝ 结果 ＋ “/” ＋ 到文本 (模式.获取命名分组编号 (“x”)) ＋ “:” ＋ 匹配.取子匹配文本 (1) ＋ “,” ＋ 匹配.取子匹配文本 (2) ＋ “:” ＋ 模式.取结果文本 (1, 4)
匹配 ＝ 模式.搜索下一个 ()
调试输出 (结果 ＋ “/” ＋ 匹配.取匹配文本 () ＋ “/” ＋ 模式.替换 (文, “${x}-$1”, , ))
数组 ＝ 甲.搜索全部 (文)
调试输出 (取数组成员数 (数组), 数组 [2].取子匹配文本 (文, 1, 位), 位)
匹配表 ＝ 模式.搜索全部 (文, )
副本 [2] ＝ 模式
模式.创建 (“,”, , )
调试输出 (取数组成员数 (匹配表), 匹配表 [1].取子匹配文本 (“x”), 匹配表 [2].取子匹配文本 (1), 匹配表 [3].获取结束位置 ())
调试输出 (副本 [2].测试匹配 (“A30”), 副本 [2].测试匹配 (“A30!”), 副本 [2].获取命名分组编号 (“x”))
文本表 ＝ 模式.分割 (“a,b,,c,d,”, 2)
调试输出 (取数组成员数 (文本表), 文本表 [2])
模式.创建 (“a”, , )
宽 ＝ 模式.取表达式文本W ()
调试输出 (取字节集长度 (宽), 模式.创建W (宽, ), 模式.测试匹配W (宽))
宽表 ＝ 模式.取所有匹配文本W (宽, )
调试输出 (取数组成员数 (宽表), 宽表 [1] ＝ 宽)
模式.创建 (“(\d+)”, #正则常量.从右向左, )
文 ＝ “a12b34c56”
匹配 ＝ 模式.查找匹配 (文, 9)
结果 ＝ 匹配.取匹配文本 ()
匹配 ＝ 模式.搜索下一个 ()
匹配表 ＝ 模式.搜索全部 (文, 9)
调试输出 (结果, 匹配.取匹配文本 (), 取数组成员数 (匹配表), 模式.替换 (文, “[$1]”, , 1))
甲.创建 (“(<)|(>)”, )
调试输出 (甲.替换 (“<a>”, “(?1&lt;)(?2&gt;)”, 1, , 真, 真))
模型.规则.创建 (“(abc)”, 假)
调试输出 (模型.规则.匹配 (“ABC”), 模型.规则.匹配 (“aBc123”))
调试输出 (子文本替换 (“xX”, “x”, “a”), 子文本替换 (“xX”, “x”, “a”, , , 假), 文本比较 (“A”, “a”, 假) ＝ 0)
.变量循环首 (, 2, , )
    标准输出 (, “循”)
.变量循环尾 ()
.禁用 .如果 (假)
    标准输出 (, “真”)
.否则
    标准输出 (, “假”)
.如果结束
.禁用 .计次循环首 (3, )
    标准输出 (, “次”)
.禁用 .计次循环尾 ()
调试输出 (标准输入 (假))
返回 (0))ecc");
    p.add("源码", "库.ecc",
          ".版本 2\n.支持库 RegEx\n.支持库 DeelxRegEx\n.数据类型 匹配器\n.成员 规则, 正则表达式\n");
    auto deps = Dependencies::inspect(p);
    test(deps.nativeTargets() == allPlatforms(), "两种正则支持库支持本机编译");
    auto raw = encodeLegacy(p, {});
    auto reopened = decodeLegacy(raw, {});
    bool defaultPresent = false;
    for (auto &file : reopened.paths("源码"))
        defaultPresent |= reopened.files[file].contains("甲.搜索 (文, 1, )");
    test(defaultPresent, "导出时展开支持库的非空默认参数");
    test(encodeLegacy(reopened, {}) == raw && raw.contains(Bytes::fromHex("230600030004000000")),
         "枚举按表中序号编码，忽略大小写为第 4 项，运行值为 8");
    const Str expected =
        "a12:2,12:3,[12],B/a34:8/2:12,a:a12/B4/易a-12,B-4a-34Z\n"
        "2 34 9\n3 a 4 10\n真 假 2\n2 b\n4 真 真\n1 真\n56 56 1 a12b34c[56]\n&lt;a&gt;\n真 假\naX aa 真\n循循真假次输入\n";
    for (const auto &project : {p, reopened}) {
        auto output = run(project, {}, 0, "输入\r\n");
        test(output == expected, "原版正则结果、按值复制、禁用控制语句及标准输入 " + output);
    }
    auto sample = Str("installed/e/samples/DEELX正则表达式/DEELX_搜索链接和标题.e");
    if (QFileInfo::exists(sample)) {
        auto page = e::open(sample);
        auto actual = run(page, {"--ecc-test", "--set=组合框1.内容=([A-Z]+)([0-9]+)",
                                 "--set=编辑框2.内容=AB1 和 CD22", "--click=按钮1", "--read=编辑框3.内容"});
        test(actual.contains("【匹配到文本】1：AB1") && actual.contains("【匹配到子文本】2：22"),
             "原版 DEELX 例程 " + actual);
    }
}
void testCalc() {
    auto p = console(R"ecc(.局部变量 甲, 大数
.局部变量 乙, 大数
.局部变量 丙, 大数
.局部变量 丁, 大数, , "2"
.局部变量 路径, 文本型
.局部变量 实, 复数运算
.局部变量 虚, 复数运算
.局部变量 复, 复数运算
.局部变量 项, 整数型
调试输出 (甲.导出文本 (), 甲.取类型 (), 甲.是否为零 (), 甲.是否有小数 (), 甲.取符号 ())
甲.导入文本 (“-123.45000”)
乙.导入数字 (2)
调试输出 (甲.导出文本 (), 甲.取类型 (), 甲.取长度 (), 甲.取整数长度 (), 甲.取小数长度 (), 甲.取字符 (1), 甲.取字符 (5))
丙 ＝ 甲.取小数 ()
调试输出 (丙.导出文本 (), 甲.取整数 ().导出文本 (), 甲.四舍五入 (1).导出文本 (), 甲.四舍五入 (-1).导出文本 ())
调试输出 (甲.加 (乙).导出文本 (), 甲.减 (乙).导出文本 (), 甲.乘 (乙).导出文本 (), 甲.除 (乙, ).导出文本 (), 甲.整除 (乙).导出文本 (), 甲.求余 (乙).导出文本 ())
丙 ＝ 甲
丙.负 ()
甲.复制到 (丁 [1])
调试输出 (丙.导出文本 (), 甲.导出文本 (), 丁 [1].等于 (甲), 甲.小于 (丙), 丙.大于等于 (甲))
甲.导入数字 (2)
乙.导入数字 (3)
调试输出 (甲.除 (乙, 0).导出文本 (), 甲.除 (乙, 1).导出文本 (), 甲.除 (乙, 5).导出文本 ())
甲.导入文本 (“1.00”)
调试输出 (甲.导出文本 (), 甲.是否有小数 (), 甲.导出字节 ())
甲.清除尾导零 ()
调试输出 (甲.是否有小数 (), 甲.导出字节 (), 甲.导出短整数 (), 甲.导出整数 (), 甲.导出长整数 ())
甲.导入数字 (5000000000)
调试输出 (甲.取类型 (), 甲.导出长整数 (), 甲.导出整数 ())
甲.导入数字 (1.123456789123456)
调试输出 (甲.导出文本 (), 甲.取小数长度 ())
甲.导入文本 (“123456789012345678901234567890”)
调试输出 (甲.取类型 (), 甲.导出文本 (), 甲.乘 (乙).导出文本 ())
乙.导入数字 (30)
调试输出 (乙.求正弦 ().导出文本 (), 乙.求余弦 (5).导出文本 (), 乙.求正切 (3).导出文本 (), 乙.求余切 (3).导出文本 ())
甲.导入数字 (1)
.计次循环首 (50, 项)
    乙.导入数字 (项)
    甲 ＝ 甲.乘 (乙)
.计次循环尾 ()
调试输出 (甲.导出文本 ())
路径 ＝ “@path@”
调试输出 (甲.导出文本文件 (路径, 假), 乙.导出文本文件 (路径, 假), 丙.导入文本文件 (路径, 假), 丙.等于 (甲))
调试输出 (乙.导出文本文件 (路径, ), 丙.导入文本文件 (路径, ), 丙.导出文本 ())
调试输出 (丙.导入文本 (“1234.5.6”), 丙.是否为零 (), 丙.导入文本 (“-01”))
实.置实数 (3)
实.置虚数 (4)
虚.置实数 (-1)
虚.置虚数 (2)
复 ＝ 实.复数相乘 (实, 虚)
调试输出 (复.取实数 (), 复.取虚数 (), 复.求复数长度 (实))
复 ＝ 复.复数相除 (实, 虚)
调试输出 (复.取实数 (), 复.取虚数 (), 实.取实数 (), 实.取虚数 ())
返回 (0))ecc");
    QTemporaryDir dir;
    test(dir.isValid(), "大数文件测试目录");
    auto &source = p.files[p.paths("源码").first()];
    source.prepend(".支持库 eCalc\n");
    source.replace("@path@", dir.filePath("大数.txt").toUtf8());
    test(Dependencies::inspect(p).nativeTargets() == allPlatforms(), "数值计算支持库为各平台原生实现");
    auto actual = run(p);
    test(
        actual ==
            Str("0 1 真 假 真\n-123.45 5 7 3 2 45 46\n-0.45 -0 -0.5 -0.45\n"
                "1.55 -2.45 -0.9 -0.225 -0 -0.45\n0.45 -0.45 真 真 真\n0 0.6 0.66666\n"
                "1 真 0\n假 1 1 1 1\n4 5000000000 0\n1.123456789123 12\n"
                "5 123456789012345678901234567890 370370367037037036703703703670\n0.5 0.8660254 0.577 1.732\n"
                "30414093201713378043612608166064768844377641568960512000000000000\n"
                "真 假 真 真\n真 真 50\n假 真 假\n-11 2 5\n1 -2 3 4\n"),
        "原生大数和复数运算\n" + actual);
}
Project calculation(const Str &body) {
    auto p = console(body);
    p.files[p.paths("源码").first()].prepend(".支持库 eCalc\n");
    return p;
}
void testMatrixAndFourier() {
    auto edge = calculation(R"ecc(.局部变量 算, 矩阵运算
.局部变量 向量, 双精度小数型, , "4"
.局部变量 立方, 双精度小数型, , "2,2,2"
.局部变量 结果, 双精度小数型, , "0"
.局部变量 甲, 大数
.局部变量 乙, 大数
.局部变量 一, 复数运算
.局部变量 二, 复数运算
.局部变量 和, 复数运算
.局部变量 差, 复数运算
结果 ＝ 算.矩阵转置 (向量)
调试输出 (取数组成员数 (结果), 取数组下标 (结果), 取数组下标 (结果, 2))
结果 ＝ 算.矩阵标量乘积 (立方, 2)
调试输出 (取数组成员数 (结果), 结果 [1])
调试输出 (甲.导入数字 (9007199254740993), 甲.复制到 (乙), 乙.导出文本 ())
甲.导入数字 (-1)
调试输出 (甲.小于等于 (乙), 乙.大于 (甲), 乙.导出文本 ())
调试输出 (甲.导入数字 (“文本”), 甲.是否为零 ())
一.置实数 (5)
一.置虚数 (-7)
二.置实数 (1)
二.置虚数 (2)
和 ＝ 一.复数相加 (一, 二)
差 ＝ 二.复数相减 (一, 二)
调试输出 (和.取实数 (), 和.取虚数 (), 差.取实数 (), 差.取虚数 (), 一.取虚数 (), 二.取虚数 ())
返回 (0))ecc");
    auto edgeOutput = run(edge);
    test(edgeOutput ==
             "1 1 0\n1 0\n真 真 9007199254740993\n真 真 9007199254740993\n假 真\n6 -5 4 -9 -7 2\n",
         "原版矩阵无效维度、长整数无损传递与复数分量计算\n" + edgeOutput);
    auto wrapper = calculation(R"ecc(.局部变量 包, 矩阵运算
调试输出 (包.测试 ())
返回 (0)
.类 矩阵运算
.类变量 实现, eCalc.矩阵运算
.子程序 测试, 整数型, 公开
.局部变量 甲, 双精度小数型, , "2,3"
返回 (取数组成员数 (实现.矩阵转置 (甲), 1)))ecc");
    auto raw = encodeLegacy(wrapper, {});
    auto back = decodeLegacy(raw, {});
    auto content = back.files.value(back.paths("源码").last());
    test(content.contains("eCalc.矩阵运算") && encodeLegacy(back, {}) == raw && run(back) == "3\n",
         "同名包装类用库名明确引用原生类型");
    auto p = calculation(R"ecc(.局部变量 算, 矩阵运算
.局部变量 谱, 傅立叶变换
.局部变量 方程, 联立方程
.局部变量 甲, 双精度小数型, , "2,3"
.局部变量 乙, 双精度小数型, , "0"
.局部变量 丙, 双精度小数型, , "0"
.局部变量 逆, 双精度小数型, , "2,2"
.局部变量 方, 双精度小数型, , "2,2"
.局部变量 右, 双精度小数型, , "2"
.局部变量 解, 双精度小数型, , "2"
.局部变量 行列式, 双精度小数型
.局部变量 计, 整数型
.局部变量 收敛, 逻辑型
.局部变量 实部, 双精度小数型, , "8"
.局部变量 虚部, 双精度小数型, , "8"
.局部变量 图, 双精度小数型, , "2,4"
.局部变量 虚图, 双精度小数型, , "2,4"
.计次循环首 (6, 计)
    甲 [计] ＝ 计
.计次循环尾 ()
乙 ＝ 算.矩阵转置 (甲)
丙 ＝ 算.矩阵相乘 (甲, 乙)
调试输出 (取数组成员数 (乙, 1), 取数组成员数 (乙, 2), 乙 [2][2], 丙 [1][1], 丙 [2][2])
丙 ＝ 算.矩阵标量乘积 (算.矩阵相加 (甲, 甲), -1.5)
调试输出 (丙 [2][3], 取数组成员数 (算.矩阵相乘 (甲, 甲)), 取数组成员数 (算.矩阵相加 (甲, 乙)))
方 [1][1] ＝ 2
方 [1][2] ＝ 1
方 [2][1] ＝ 1
方 [2][2] ＝ 2
丙 ＝ 算.实矩阵逆 (方, )
调试输出 (四舍五入 (丙 [1][1], 4), 四舍五入 (丙 [2][1], 4), 方 [1][1])
右 [1] ＝ 4
右 [2] ＝ 5
调试输出 (方程.线性方程组 (方, 右, 解, 逆, 行列式), 解 [1], 解 [2], 行列式, 四舍五入 (逆 [1][1], 4))
计 ＝ 10
算.求矩阵特征 (方, 解, 逆, 计, 收敛)
调试输出 (收敛, 计, 解 [1], 解 [2], 方 [1][2], 四舍五入 (逆 [1][1], 4))
数组清零 (方)
调试输出 (取数组成员数 (算.实矩阵逆 (方)), 方程.线性方程组 (方, 右, 解, 逆, 行列式))
.计次循环首 (8, 计)
    实部 [计] ＝ 计
    图 [计] ＝ 计
.计次循环尾 ()
调试输出 (谱.求傅立叶变换 (实部, 虚部, 3), 实部 [1], 谱.求傅立叶变换 (实部, 虚部, 4), 实部 [1], 实部 [2], 虚部 [2], 实部 [5])
调试输出 (谱.求傅立叶反变换 (实部, 虚部, 4), 实部 [1], 实部 [2], 实部 [4], 实部 [5])
调试输出 (谱.求能谱周期图 (实部, 虚部, 0.125), 实部 [1], 实部 [3], 虚部 [5])
调试输出 (谱.二维傅立叶变换 (图, 虚图, 假), 图 [1][1], 图 [2][1], 谱.二维傅立叶变换 (图, 虚图, 真), 图 [2][4])
调试输出 (谱.窗口傅立叶 (实部, 虚部, 8, 2), 实部 [1], 谱.窗口傅立叶 (实部, 虚部, 8, 6))
返回 (0))ecc");
    auto actual = run(p);
    test(actual == "3 2 5 14 77\n-18 1 1\n0.6667 -0.3333 2\n真 1 2 3 0.6667\n"
                   "真 2 3 1 0 0.7071\n1 假\n假 1 真 10 -2 2 5\n真 1 2 4 5\n"
                   "真 20.25 1 4\n真 36 -16 真 8\n真 0 假\n",
         "矩阵、方程组和傅立叶变换\n" + actual);
    reject(
        [] {
            compile(calculation(".局部变量 算, 矩阵运算\n.局部变量 整, 整数型, , \"3\"\n算.矩阵转置 (整)"),
                    Output::Check);
        },
        "需要 双精度小数型 数组");
}
void testCalculus() {
    auto p = calculation(R"ecc(.局部变量 积, 微积分
.局部变量 式, 算式解析
.局部变量 值, 双精度小数型
.局部变量 好, 逻辑型
.局部变量 样本, 双精度小数型, , "6"
.局部变量 序, 整数型
.局部变量 其, 其他计算
.局部变量 错, 整数型
.计次循环首 (6, 序)
    样本 [序] ＝ (序 － 1) × (序 － 1)
.计次循环尾 ()
调试输出 (四舍五入 (积.离散化数值积分 (样本, 1, 0, 5), 6), 积.离散化数值积分 (样本, 1, 1, 4), 积.离散化数值积分 (样本, 1, 2, 6))
调试输出 (四舍五入 (积.函数数值积分 (100, 0, 1), 6), 积.一阶微分方程 (0, 1, 1, 1e-9, 0.1, 1e-10, 值, 好), 好, 四舍五入 (值, 6))
调试输出 (式.求积分表达式 (“pow(x,2)+2*x+1”, 1, 0, 1e-8, 值), 四舍五入 (值, 6))
调试输出 (式.求积分表达式 (“sin(π*x)＋x^3/2-1e-1”, 1, 0, 1e-8, 值), 四舍五入 (值, 6))
调试输出 (式.求积分表达式 (“ln(x) - log(100)”, 2, 1, 1e-7, 值), 四舍五入 (值, 5))
调试输出 (式.求积分表达式 (“x+”, 2, 1, 1e-7, 值), 式.求积分表达式 (“pow(x)”, 2, 1, 1e-7, 值), 式.求积分表达式 (“sqrt(-1)”, 2, 1, 1e-7, 值), 四舍五入 (值, 5))
调试输出 (其.求双曲正切 (0), 其.求双曲余弦 (0), 其.求双曲正弦 (0), 其.求双曲正割 (0), 其.求反双曲正切 (0))
调试输出 (其.求伽玛 (5, 错), 错, 其.求伽玛对数 (1), 其.求不完全伽玛 (2, 1) ＋ 其.求不完全伽玛2 (2, 1), 四舍五入 (其.求贝它 (2, 2, 错), 6), 其.求不完全贝它 (2, 2, 0.5))
调试输出 (四舍五入 (其.求贝塞尔 (1, 0.5, 错), 6), 四舍五入 (其.求修正贝塞尔 (1, 0.5, 错), 6), 四舍五入 (其.求修正贝塞尔R (1, 0.5, 错), 6), 错)
调试输出 (其.求高斯误差 (1, 错) ＋ 其.求误差余 (1, 错), 四舍五入 (其.求误差实部 (0.5, 1, 错), 5), 四舍五入 (其.求误差虚部 (0.5, 1), 5))
调试输出 (其.求厄密多项式 (3, 0.5, 错), 其.求勒让德方程系数 (2, 0.5, 错), 其.求拉格尔 (3, 1, 0.5, 错) ＜ 0, 其.求雅各比方程 (2, 1, 1, 0.5, 错), 其.求车切多项式 (3, 0.5, 错), 错)
调试输出 (其.求伽玛 (0, 错), 错, 其.求车切多项式 (-1, 1, 错), 错, 其.求拉格尔 (1, -1, 0, 错), 错)
返回 (0))ecc");
    auto actual = run(p);
    test(actual == "41.666667 21 0\n1.718282 真 真 7.389056\n真 2.333333\n真 0.66162\n真 -1.61371\n"
                   "假 假 假 -1.61371\n0 1 0 1 0\n24 0 0 1 0.166667 0.5\n0.242268 0.257894 1.656441 0\n"
                   "1 1.20485 0.2086\n-5 -0.125 真 0.1875 -1 0\n0 1 0 3 0 4\n",
         "微积分、算式解析和特殊函数\n" + actual);
}
void testCurveFitting() {
    auto p = calculation(R"ecc(.局部变量 曲, 曲线拟合
.局部变量 回, 多重回归
.局部变量 统计, 概要统计
.局部变量 点, 双精度小数型, , "4"
.局部变量 数, 双精度小数型, , "4"
.局部变量 表, 双精度小数型, , "4,2"
.局部变量 系数, 双精度小数型, , "2"
.局部变量 估计值, 双精度小数型, , "4"
.局部变量 残差, 双精度小数型, , "4"
.局部变量 误差, 双精度小数型
.局部变量 系数差, 双精度小数型, , "2"
.局部变量 方, 双精度小数型
.局部变量 根, 双精度小数型
.局部变量 奇异, 整数型
.局部变量 式, 双精度小数型, , "4,4"
.局部变量 序, 整数型
.局部变量 量, 双精度小数型, , "2,4"
.局部变量 最小, 双精度小数型, , "2"
.局部变量 最大, 双精度小数型, , "2"
.局部变量 范围, 双精度小数型, , "2"
.局部变量 和值, 双精度小数型, , "2"
.局部变量 平均, 双精度小数型, , "2"
.局部变量 方差, 双精度小数型, , "2"
.局部变量 偏差, 双精度小数型, , "2"
.局部变量 标差, 双精度小数型, , "2"
.局部变量 众数, 双精度小数型, , "2"
.计次循环首 (4, 序)
    点 [序] ＝ 序 － 1
    表 [序][1] ＝ 1
    表 [序][2] ＝ 点 [序]
    数 [序] ＝ 2 × 点 [序] ＋ 1
    量 [序 × 2 － 1] ＝ 序
    量 [序 × 2] ＝ 10
.计次循环尾 ()
调试输出 (曲.二乘曲线拟合 (点, 数, 系数, 估计值, 残差, 误差, 系数差, 方, 根, 奇异), 系数 [1], 系数 [2], 估计值 [3], 误差, 方, 根, 奇异)
数 [3] ＝ 6
调试输出 (回.多重回归 (表, 数, 系数, 估计值, 残差, 误差, 系数差, 方, 根, 奇异), 系数 [1], 系数 [2], 估计值 [3], 四舍五入 (残差 [3], 10), 四舍五入 (误差, 5), 奇异)
数组清零 (表)
调试输出 (回.多重回归 (表, 数, 系数, 估计值, 残差, 误差, 系数差, 方, 根, 奇异), 奇异)
.计次循环首 (4, 序)
    数 [序] ＝ 点 [序] × 点 [序]
.计次循环尾 ()
调试输出 (曲.三次多项式方程 (点, 数, 式), 式 [2][3], 曲.三次样条插值 (点, 式, 1.5, 根), 根, 曲.三次样条插值 (点, 式, 5, 根))
调试输出 (统计.统计数据概要 (量, 最小, 最大, 范围, 和值, 平均, 方差, 偏差, 标差, 众数), 最小 [1], 最大 [1], 范围 [1], 和值 [1], 平均 [1], 四舍五入 (方差 [1], 4), 偏差 [2], 四舍五入 (标差 [1], 4), 众数 [1])
返回 (0))ecc");
    auto actual = run(p);
    test(actual == "真 1 2 5 0 1 1 0\n真 1.1 2.1 5.3 -0.7 0.59161 0\n假 1\n真 1.3125 真 2.2421875 假\n"
                   "真 1 4 3 10 2.5 1.6667 0 0.6455 3.5\n",
         "统计、回归和样条\n" + actual);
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
void testTextSearch() {
    const auto extremes = QByteArray::fromHex("90308130e3329a35");
    const uint scalars[] = {0x10000, 0x10ffff};
    const Str supplementary = Str::fromUcs4(scalars, 2);
    test(gb(extremes) == supplementary && toGb(supplementary) == extremes,
         "GB18030 补充平面的首尾字符必须完整往返");
    // In CP936 the second byte of this character is also the path separator.
    auto p = console(R"ecc(.局部变量 名, 文本型
.局部变量 词, 文本型, , "0"
名 ＝ 到文本 ({129,92})
调试输出 (寻找文本 (名, “\”, , ), 倒找文本 (名, “\”, , ), 寻找文本 (名, “\”, 2, ))
调试输出 (寻找文本 (名 ＋ “\” ＋ 名, “\”, , ), 倒找文本 (名 ＋ “\” ＋ 名, “\”, , ))
词 ＝ 分割文本 (名 ＋ “\” ＋ 名, “\”, )
调试输出 (取数组成员数 (词), 词[1] ＝ 名, 词[2] ＝ 名, 子文本替换 (名 ＋ “\” ＋ 名, “\”, “”, , , ) ＝ 名 ＋ 名)
调试输出 (倒找文本 (“ababa”, “ba”, ), 倒找文本 (“ababa”, “ba”, 3), 倒找文本 (“ababa”, “ba”, 4), 倒找文本 (“ababa”, “ba”, 5), 倒找文本 (“ababa”, “ba”, 6))
调试输出 (倒找文本 (“aaa”, “aa”, ), 倒找文本 (“a”, “a”, 0), 倒找文本 (“a”, “a”, -1), 倒找文本 (“a”, “a”, 999))
调试输出 (倒找文本 (“中A中”, “中”, 5), 倒找文本 (“中A中”, “中”, 6), 寻找文本 (“中A中”, “A”, 2), 寻找文本 (“中A中”, “A”, 3))
调试输出 (寻找文本 (“”, “”, , ), 倒找文本 (“”, “”, , ), 寻找文本 (“abc”, “”, 2), 倒找文本 (“abc”, “”, 2), 寻找文本 (“abc”, “”, 4))
调试输出 (寻找文本 (“AbaBa”, “ba”, 3, 真), 倒找文本 (“AbaBa”, “ba”, , 假), 子文本替换 (“AaAA”, “a”, “xy”, 2, 2, 假))
调试输出 (倒找字节集 ({1,2,1,2,1}, {2,1}, 3), 倒找字节集 ({1,2,1,2,1}, {2,1}, 5))
名 ＝ 到文本 ({149,50,130,54,149,48,133,50})
词 ＝ 分割文本 (名 ＋ “|𐀀😀”, “|”, )
调试输出 (名, 取文本长度 (名), 词[1], 词[2], 子文本替换 (名, “🙂”, “字”, , , ))
名 ＝ “𐀀𐀀”
调试输出 (寻找文本 (名, 到文本 ({129,48}), , ), 倒找文本 (名, 到文本 ({129,48}), ), 寻找文本 (名, 到文本 ({129,48}), 3))
名 ＝ 到文本 ({129,144}) ＋ “0𐀀🙂”
调试输出 (寻找文本 (名, “𐀀”, , ), 寻找文本 (名, “🙂”, , ), 倒找文本 (名, “🙂”, ))
返回 (0))ecc");
    const Str expected = "-1 -1 2\n3 3\n2 真 真 真\n4 -1 2 2 4\n2 -1 -1 1\n"
                         "1 4 -1 3\n-1 -1 1 1 -1\n4 2 AxyxyA\n2 4\n"
                         "𠀀🙂 8 𠀀🙂 𐀀😀 𠀀字\n-1 -1 3\n4 8 8\n";
    auto raw = encodeLegacy(p, {});
    auto restored = decodeLegacy(raw, {});
    test(run(p) == expected && run(restored) == expected && encodeLegacy(restored, {}) == raw,
         "文本查找与替换跳过汉字的第二个字节，倒找文本与倒找字节集的位置边界不同");
}
void testSplitCommands() {
    auto p = console(R"ecc(.局部变量 文, 文本型, , "0"
.局部变量 数, 字节集, , "0"
.局部变量 空串, 文本型
.局部变量 空码, 字节集
文 ＝ 分割文本 (“甲,乙,”)
调试输出 (取数组成员数 (文), 文[1], 文[2])
文 ＝ 分割文本 (“::甲::::乙::”, “::”, )
调试输出 (取数组成员数 (文), 文[1] ＝ “”, 文[2], 文[3] ＝ “”, 文[4])
调试输出 (取数组成员数 (分割文本 (“甲,乙”, “”, )), 取数组成员数 (分割文本 (“甲,乙”, 空串, )), 取数组成员数 (分割文本 (“”, , )))
调试输出 (取数组成员数 (分割文本 (“a,b,c”, , 0)), 取数组成员数 (分割文本 (“a,b,c”, , -1)), 取数组成员数 (分割文本 (“a,b,c”, , 2)))
数 ＝ 分割字节集 ({0,65,0,0,66,0})
调试输出 (取数组成员数 (数), 数[1] ＝ {}, 数[2] ＝ {65}, 数[3] ＝ {}, 数[4] ＝ {66})
数 ＝ 分割字节集 ({1,2,3,1,2,4,1,2}, {1,2}, )
调试输出 (取数组成员数 (数), 数[1] ＝ {}, 数[2] ＝ {3}, 数[3] ＝ {4})
调试输出 (取数组成员数 (分割字节集 ({1,0,2}, {}, )), 取数组成员数 (分割字节集 ({1,0,2}, 空码, )), 取数组成员数 (分割字节集 ({}, , )))
调试输出 (取数组成员数 (分割字节集 ({1,0,2}, , 0)), 取数组成员数 (分割字节集 ({1,0,2}, , -1)), 取数组成员数 (分割字节集 ({1,0,2}, , 1)))
返回 (0))ecc");
    const Str expected = "2 甲 乙\n4 真 甲 真 乙\n1 1 0\n0 0 2\n"
                         "4 真 真 真 真\n3 真 真 真\n1 1 0\n0 0 1\n";
    test(run(p) == expected, "分割命令保留开头和中间空项，区分省略、空分隔符和显式数量");
    auto raw = encodeLegacy(p, {});
    auto restored = decodeLegacy(raw, {});
    test(run(restored) == expected && encodeLegacy(restored, {}) == raw, "分割命令省略参数经过 .e 往返");
}
void testBinaryCursors() {
    auto strings = console(R"ecc(.局部变量 数据, 字节集
.局部变量 列, 字节型, , "5"
数据 ＝ {65, 66, 0, 67, 68}
列 ＝ {65, 66, 0, 67, 68}
调试输出 (到文本 (数据), 到文本 (列), 到文本 ({65, 66, 0, 67, 68}), 转换 (数据))
调试输出 (到文本 ({0, 65}) ＝ “”, 到文本 ({65, 0}) ＝ “A”, 到文本 ({65, 66, 67}) ＝ “ABC”, 到文本 ({}) ＝ “”)
调试输出 (取文本长度 (字符 (0)), 字符 (256) ＝ “”, 取代码 (字符 (255)), 到字节集 (到文本 (数据)) ＝ {65, 66})
数据 ＝ {214, 208, 0, 206, 196}
调试输出 (到文本 (数据), 转换 (数据), 取字节集长度 (数据), 到字节集 (数据) ＝ {214, 208, 0, 206, 196})
数据 ＝ {214, 0, 196}
调试输出 (到字节集 (转换 (数据)) ＝ {214}, 到字节集 (到文本 (数据)) ＝ {214})
返回 (0)

.子程序 转换, 文本型
.参数 值, 通用型
返回 (到文本 (值)))ecc");
    const Str converted = "AB AB AB AB\n真 真 真 真\n0 真 -1 真\n中 中 5 真\n真 真\n";
    test(run(strings) == converted && run(decodeLegacy(encodeLegacy(strings, {}), {})) == converted,
         "到文本按第一个零截断字节集、字节数组和通用型，不修改输入或丢失未配对的字节");
    auto p = console(R"ecc(.局部变量 游标, 读入状态
.局部变量 数据, 字节集
.局部变量 编码, 整数型
.局部变量 次数, 整数型
.局部变量 位置, 整数型, , "2"
.局部变量 小, 短整数型
数据 ＝ 到字节集 (“中文”) ＋ {0, 1, 2, 3, 4, 5, 6, 7}
游标.位置 ＝ 1
编码 ＝ #文本型
调试输出 (取字节集数据 (数据, 编码, 游标.位置), 游标.位置)
调试输出 (取字节集数据 (数据, #整数型, 游标.位置), 游标.位置)
编码 ＝ #整数型
调试输出 (取字节集数据 (数据, 编码, 游标.位置), 游标.位置)
位置[1] ＝ 6
位置[2] ＝ 10
调试输出 (取字节集数据 (数据, 编码, 位置[第一个 (次数)]), 位置[1], 位置[2], 次数)
调试输出 (取字节集数据 (数据, #短整数型, 位置[2]), 位置[2])
小 ＝ 1
调试输出 (取字节集数据 (数据, #字节型, 小), 小, 取字节集数据 (数据, #字节型, 位置[1] ＋ 1), 位置[1])
编码 ＝ #字节型
调试输出 (到字节集 (取字节集数据 ({255}, 编码)) ＝ {255})
编码 ＝ #短整数型
调试输出 (到字节集 (取字节集数据 ({255, 255}, 编码)) ＝ {255, 255}, 取字节集数据 ({255, 255}, 编码) ＝ -1)
编码 ＝ #长整数型
调试输出 (到字节集 (取字节集数据 (到字节集 (130305048577611542), 编码)) ＝ 到字节集 (130305048577611542))
编码 ＝ #小数型
调试输出 (到字节集 (取字节集数据 (到字节集 (到小数 (-1.25)), 编码)) ＝ 到字节集 (到小数 (-1.25)))
编码 ＝ #双精度小数型
调试输出 (取字节集数据 (到字节集 (-2.75), 编码) ＝ -2.75)
编码 ＝ #逻辑型
调试输出 (取字节集数据 ({0, 0, 0, 128}, 编码) ＝ 真, 取字节集数据 ({0}, 编码) ＝ 假)
编码 ＝ #日期时间型
调试输出 (取字节集数据 (到字节集 ([2024年2月29日]), 编码) ＝ [2024年2月29日])
编码 ＝ #文本型
调试输出 (到字节集 (取字节集数据 ({214, 0}, 编码)) ＝ {214})
返回 (0)

.子程序 第一个, 整数型
.参数 次数, 整数型, 参考
次数 ＝ 次数 ＋ 1
返回 (1)

.数据类型 读入状态
.成员 位置, 整数型)ecc");
    const Str expected = "中文 6\n67305985 10\n460293 -1\n67305985 10 10 1\n1541 12\n214 1 6 10\n"
                         "真\n真 真\n真\n真\n真\n真 真\n真\n真\n";
    auto output = run(p);
    test(output == expected, "按运行时类型读字节集，更新结构和数组的索引且下标只求值一次 " + output);
    auto raw = encodeLegacy(p, {});
    auto restored = decodeLegacy(raw, {});
    test(encodeLegacy(restored, {}) == raw && run(restored) == expected,
         "读字节集的动态类型和可写索引经过 .e 往返");
    reject([&] { compile(console("取字节集数据 ({1}, 99)"), Output::Check); },
           "不支持读取的字节集数据类型");
    reject([&] { compile(console("压缩图片 ({}, 50)"), Output::Check); }, "原版核心库已停止支持压缩图片");
}
void testNativeLibraries() {
    QTemporaryDir empty;
    test(empty.isValid(), "空库目录");
    auto previous = qgetenv("ECC_LIB");
    qputenv("ECC_LIB", empty.path().toUtf8());
    testTextSearch();
    testSplitCommands();
    testBinaryCursors();
    testRegularExpressions();
    testSpecial();
    testCalc();
    testMatrixAndFourier();
    testCalculus();
    testCurveFitting();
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
    if (previous.isNull())
        qunsetenv("ECC_LIB");
    else
        qputenv("ECC_LIB", previous);
}
void testModuleInterfaces() {
    using namespace wire;
    // Reproduce an E 5 client with a mixture of local and imported
    // declarations, including the same DLL alias in both tables.
    auto original = console(R"ecc(返回 (0)
.类 公开类
.子程序 取长度, 整数型, 公开
.参数 内容, 文本型

.程序集 __HIDDEN_TEMP_MOD__
.子程序 模块命令, 整数型
.参数 数, 整数型

.程序集 末尾
.子程序 本地命令
返回 ()
)ecc");
    original.add("源码", "源码/声明.ecc", R"ecc(.版本 2
.全局变量 本地甲, 整数型
.全局变量 模块值, 整数型
.全局变量 本地乙, 整数型
.数据类型 模块类型
.成员 标题, 文本型
.DLL命令 同名, 整数型, “local.dll”, “local”
.参数 本地参数, 整数型
.DLL命令 同名, 整数型, “example.dll”, “other”
.参数 外部参数, 文本型
.常量 常量甲, 1
.常量 模块常量, 2
.常量 常量乙, 3
)ecc");
    auto old = decodeLegacy(encodeLegacy(original, {}), {});
    auto layout = old.index.value("原格式").toObject();
    auto units = layout["程序集"].toArray();
    auto number = [&](Str kind, int i) {
        return id(layout[kind].toArray().at(i).toObject()["编号"]);
    };
    auto method = [&](int i) {
        return id(units.at(i).toObject()["子程序"].toArray().at(0).toObject()["编号"]);
    };
    Id cls = number("程序集", 1), plain = number("程序集", 2);
    test((cls >> 24) == 0x49 && (plain >> 24) == 9 && (plain | 0x40000000) == cls + 1,
         "类与普通转发程序集连续编号");
    QVector<Id> first{number("全局变量", 1),
                      number("数据类型", 0),
                      number("DLL命令", 1),
                      number("常量资源", 1),
                      cls,
                      method(1),
                      method(2)};
    auto record = dword(1) + dword(2) + Bytes(16, 0) + wire::string("测试接口") +
                  wire::string("示例依赖.ec") + blob(pack(first)) + blob(pack({1, 1, 1, 1, 2, 1, 1}));
    auto order = layout["段序"].toArray();
    auto section = [&](int kind, const Bytes &data) {
        Json v{{"段", kind}, {"内容", bin(data)}};
        for (int i = 0; i < order.size(); ++i)
            if (order.at(i).toObject()["段"] == kind) {
                order[i] = v;
                return;
            }
        order.insert(order.size() - 1, v);
    };
    section(12, record);
    section(11, dword(cls) + dword(2) + dword(plain) + dword(2));
    layout["段序"] = order;
    old.index["原格式"] = layout;
    auto bytes = encodeLegacy(old, {});
    Stats stats;
    auto p = decodeLegacy(bytes, {}, &stats);
    test(stats.interfaceUnits == 2 && stats.interfaceMethods == 2 && stats.methods == 4 && stats.units == 4,
         "模块类和普通转发命令都要从本地统计中分离 " + stats.summary());
    auto source = Source::parse(p);
    test(source.units.size() == 2 && source.units[0].name() == "主程序" && source.units[1].name() == "末尾",
         "保留模块前后的本地程序集");
    auto ref = p.index.value("模块").toArray().at(0).toObject();
    const auto api = moduleInterface(ref);
    auto declarations = Source::parse(api);
    test(declarations.units.size() == 2 && declarations.units[0].name() == "公开类" &&
             declarations.units[1].methods.first().name() == "模块命令" &&
             declarations.units[1].methods.first().params.first().name() == "数",
         "保存模块类与普通命令的签名");
    auto contents = [](const Project &proj) {
        Str data;
        for (auto &file : proj.paths("源码"))
            data += utf8(proj.files.value(file));
        return data;
    };
    auto local = contents(p), cached = contents(api);
    for (auto text :
         {"模块值", "模块类型", "标题", "外部参数", "模块常量", "__HIDDEN_TEMP_MOD__", "模块命令"})
        test(!local.contains(text) && cached.contains(text), Str("模块接口归属 ") + text);
    test(local.contains("本地甲") && local.contains("本地乙") && local.contains("本地参数") &&
             local.contains("常量乙") && local.count(".DLL命令") == 1 && !local.contains("example.dll") &&
             p.paths("源码") == p.editableSources() && p.paths("源码").size() == 5,
         "剥离接口后保留本地声明");
    auto deps = Dependencies::inspect(p);
    test(deps.problems().size() == 1 && deps.problems().first().contains("示例依赖.ec"),
         "重名模块导入不影响依赖诊断");
    test(encodeLegacy(p, {}) == bytes, "各类接口按原顺序恢复");
    auto conflict = p;
    conflict.add("源码", "源码/冲突.ecc", ".版本 2\n.DLL命令 同名, 整数型, “second.dll”, “item”\n");
    auto incomplete = Dependencies::inspect(conflict);
    auto problems = incomplete.problems("Windows").join(" ");
    test(problems.contains("重复声明外部命令") && problems.contains("示例依赖.ec"),
         "本地声明冲突和未定位模块应分别报告");
    reject([&] { incomplete.check("Windows"); }, "重复声明外部命令");
    QTemporaryDir folder;
    auto file = folder.filePath("工程/分离.eproj");
    p.write(file);
    test(encodeLegacy(Project::read(file), {}) == bytes &&
             !QFileInfo::exists(folder.filePath("工程/源码/公开类.ecc")),
         "工程落盘只写本地源码并可还原接口");
    auto oldFile = folder.filePath("旧工程/原有.eproj");
    ref.remove("接口");
    ref["路径"] = "目录/示例依赖.ec";
    ref["接口源码"] = List{units.at(1).toObject()["文件"]};
    ref["接口类型"] = List{"模块类型"};
    old.index["模块"] = List{ref};
    old.write(oldFile);
    auto upgraded = Project::read(oldFile);
    test(contents(upgraded) == local &&
             upgraded.index.value("模块").toArray().first().toObject()["路径"] == "目录/示例依赖.ec" &&
             encodeLegacy(upgraded, {}) == bytes,
         "旧工程在内存中分离接口并保留定位信息");
    for (auto &name : p.editableSources())
        p.files[name].replace("本地乙", "本地丙").replace("同名", "本地新名称");
    auto edited = decodeLegacy(encodeLegacy(p, {}), {});
    test(contents(edited).contains("本地丙") && contents(edited).contains("本地新名称") &&
             cached == contents(moduleInterface(edited.index.value("模块").toArray().first().toObject())),
         "编辑本地声明不改变模块接口");
}
void testModuleEntry() {
    QTemporaryDir dir;
    auto mod = Project::createModule("独立运行");
    const auto file = mod.editableSources().first();
    mod.files[file] = R"ecc(.版本 2
.程序集 入口
.子程序 _启动子程序, 整数型
调试输出 (“开始”)
_临时子程序 ()
调试输出 (“结束”)
返回 (0)
.子程序 _临时子程序
.局部变量 次数, 整数型, 静态
次数 ＝ 次数 ＋ 1
调试输出 (“ModuleTestOnly”, 次数)
.子程序 公开命令, 整数型, 公开
返回 (42)
)ecc";
    const auto original = mod.files;
    const Str output = "开始\nModuleTestOnly 1\n结束\n";
    test(run(mod) == output && run(mod, {}, 0, {}, true) == output,
         "直接运行和调试均在调用位置执行一次模块测试");
    const auto ir = compile(mod, Output::IR, true);
    test(!ir.contains("@main(") && !ir.contains("ModuleTestOnly"),
         "即使带调试信息，发布的原生模块也不带入口和测试内容");
    auto source = decodeLegacy(encodeLegacy(mod, {}, LegacyFormat::Program), {});
    test(source.index["类型"] == "易模块" && run(source) == output, ".e 模块源码保留测试语句和局部变量");
    const auto ec = encodeLegacy(source, {}, LegacyFormat::Module);
    auto published = decodeLegacy(ec, {});
    const auto methods = Source::parse(published).units.first().methods;
    test(methods.size() == 3 && methods[1].name() == "_临时子程序" && methods[1].locals.isEmpty() &&
             methods[0].body.value(1).text == "_临时子程序 ()" && !ec.contains("ModuleTestOnly") &&
             methods[1].body.size() == 1 && methods[1].body.first().text.isEmpty() &&
             encodeLegacy(published, {}, LegacyFormat::Module) == ec && run(published) == "开始\n结束\n",
         "编译 .ec 保留调用及空声明，清空临时子程序的内容和变量");
    const auto path = dir.filePath("模块/独立运行.eproj"), binary = dir.filePath("发布.ec");
    mod.write(path);
    saveFile(binary, ec);
    for (const auto &ref : {path, binary}) {
        auto app = console(
            "_临时子程序 ()\n调试输出 (公开命令 ())\n返回 (0)\n.子程序 _临时子程序\n调试输出 (“主程序”)");
        Dependencies::addModule(app, ref);
        test(run(app, {}, 0, {}, true) == "开始\n结束\n主程序\n42\n",
             "调试调用方只运行模块初始化，保留主程序同名子程序 " + ref);
        if (ref == path) {
            auto embedded = decodeLegacy(encodeLegacy(app, {}, LegacyFormat::Program), {});
            test(run(embedded) == "开始\n结束\n主程序\n42\n", "源码模块嵌入 .e 不带入测试代码");
        }
    }
    auto parent = console(
        "调试输出 (“父模块”)\n_临时子程序 ()\n返回 (0)\n.子程序 _临时子程序\n调试输出 (公开命令 ())");
    parent.index["类型"] = "易模块";
    Dependencies::addModule(parent, path);
    test(run(parent) == "开始\n结束\n父模块\n42\n", "直接运行父模块时仅父模块保留测试逻辑");
    test(mod.files == original && Project::read(path).files == original, "试跑、发布和引用不修改源文件");
    mod.files[file].replace("\n_临时子程序 ()\n", "\n");
    test(run(mod) == "开始\n结束\n", "没有显式调用时不自动追加测试");
    mod.files[file].replace("_启动子程序", "自定入口");
    reject([&] { run(mod); }, "易模块缺少 _启动子程序");
    mod.index["初始化子程序"] = "自定入口";
    test(run(mod) == "开始\n结束\n", "按工程记录的初始化子程序运行");
}
void testNewModuleExports() {
    testModuleEntry();
    QTemporaryDir dir;
    {
        auto numbers = Project::createModule("计数器");
        numbers.files[numbers.paths("源码").first()] = R"ecc(.版本 2
.程序集 计数
.子程序 计甲, 整数型, 公开
.局部变量 位置, 整数型, 静态
.局部变量 表, 整数型, , "2"
表[1] ＝ 10
表[2] ＝ 20
位置 ＝ 位置 ＋ 1
返回 (表[位置])
.子程序 计乙, 整数型, 公开
.局部变量 位置, 整数型, 静态
位置 ＝ 位置 ＋ 1
返回 (位置)
)ecc";
        const auto ec = encodeLegacy(numbers, {}, LegacyFormat::Module);
        auto compiled = decodeLegacy(ec, {});
        auto globals = compiled.index["原格式"].toObject()["全局变量"].toArray();
        test(globals.size() == 2 && globals[0].toObject()["标志"] == 1 &&
                 globals[1].toObject()["标志"] == 1 && encodeLegacy(compiled, {}) == ec,
             "同名静态局部变量各有独立模块存储");
        const auto filename = dir.filePath("计数器.ec");
        saveFile(filename, ec);
        auto client = console("调试输出 (计甲 (), 计乙 (), 计甲 (), 计乙 ())\n返回 (0)");
        Dependencies::addModule(client, filename);
        test(run(client) == "10 1 20 2\n", "变量编号转换包括数组下标，连续调用保留各自的值");
    }
    {
        auto source = Project::createModule("模块接口");
        source.files[source.paths("源码").first()] = R"ecc(.版本 2
.数据类型 坐标, 公开
.成员 横坐标, 整数型
.数据类型 内部数据
.成员 隐藏字段, 整数型
.全局变量 共享坐标, 坐标, 公开
.全局变量 隐藏变量, 内部数据
.常量 隐藏常量, 2
.常量 共享常量, 3, 公开
.DLL命令 abs, 整数型, “msvcrt.dll”
.参数 隐藏参数, 整数型
.程序集 内部程序集
.程序集变量 隐藏状态, 整数型
.子程序 名称校验, 整数型, 公开, _-@S<普通备注>
' 这条注释不属于模块接口
返回 (7)  ' 删除此注释并保留原来的指令偏移
.子程序 _私有方法, 整数型
返回 (#隐藏常量)
.类 测量, , 公开
.程序集变量 读数, 整数型
.子程序 校准, 整数型
.参数 隐藏偏移, 整数型
返回 (读数 ＋ 隐藏偏移)
.子程序 取值, 整数型, 公开
.参数 增量, 整数型
返回 (校准 (增量))
)ecc";
        const auto raw = encodeLegacy(source, {}, LegacyFormat::Module);
        auto loaded = decodeLegacy(raw, {});
        const auto layout = loaded.index.value("原格式").toObject();
        test(layout["全局变量"].toArray().first().toObject()["标志"] == 256 &&
                 layout["数据类型"].toArray().first().toObject()["标志"] == 1,
             "原版公开全局变量标志为 0x100，公开类型为 0x01");
        Str text;
        for (const auto &path : loaded.paths("源码"))
            text += utf8(loaded.files.value(path));
        test(text.contains(".全局变量 共享坐标, 坐标, 公开") && text.contains(".数据类型 坐标, 公开") &&
                 text.contains(".成员 横坐标") && text.contains(".类 测量, , 公开") &&
                 text.contains(".程序集变量 读数") && text.contains(".子程序 校准") &&
                 text.contains(".参数 增量") && text.contains("共享常量") && text.contains("“abs”") &&
                 !text.contains("隐藏") && !text.contains("内部数据") &&
                 text.contains(".程序集 内部程序集") && text.contains(".子程序 _私有方法") &&
                 text.contains(".子程序 名称校验, 整数型, 公开, _-@S<普通备注>") &&
                 text.count("_-@") == 1 && !text.contains("这条注释") && !text.contains("删除此注释") &&
                 raw.contains("_-@S<") && raw.contains("_-@M<"),
             "编译时保留类方法、公开接口和默认 DLL 入口，识别私有名称标记\n" + text);
        test(encodeLegacy(loaded, {}) == raw, "匿名的声明和类方法可逐字节回写");
        auto recovered = decodeLegacy(encodeLegacy(loaded, {}, LegacyFormat::Program), {});
        Str restored;
        for (const auto &path : recovered.paths("源码"))
            restored += utf8(recovered.files.value(path));
        test(restored.contains(".程序集 内部程序集") && restored.contains(".子程序 _私有方法") &&
                 restored.contains("_-@S<普通备注>"),
             "恢复 .e 时将名称标记还原到名称栏，保留正常的同形备注");
    }
    {
        auto app = console(R"ecc(调试输出 (累计 (5))
返回 (0)
.子程序 累计, 整数型, 公开, 对外说明
.参数 上限, 整数型
.局部变量 小计, 整数型
.局部变量 索引, 整数型
.计次循环首 (上限, 索引)
    .如果真 (索引 ＞ 1)
        小计 ＝ 小计 ＋ 索引
    .如果真结束
.计次循环尾 ()
返回 (校正 (小计))
.子程序 校正, 整数型
.参数 值, 整数型
返回 (值 ＋ 1))ecc");
        const auto program = encodeLegacy(app, {});
        const auto module = encodeLegacy(decodeLegacy(program, {}), {}, LegacyFormat::Module);
        auto imported = decodeLegacy(module, {});
        test(imported.index["类型"] == "易模块" && imported.index["初始化子程序"] == "_启动子程序" &&
                 encodeLegacy(imported, {}) == module,
             ".e 转 .ec 按编号和名称标记识别初始化子程序");
        const auto source = utf8(imported.files[imported.editableSources().first()]);
        test(source.contains("累计") && source.contains("上限") && !source.contains("小计") &&
                 source.contains("校正") && !source.contains("_-@"),
             "编译模块省去局部变量名，私有子程序用备注标记保留名称");
        auto entry = dir.filePath("编辑/计算.eproj");
        imported.write(entry);
        const auto restored = encodeLegacy(Project::read(entry), {}, LegacyFormat::Program);
        auto rebuilt = decodeLegacy(restored, {});
        test(rebuilt.index["类型"] == "易模块" && originalFormat(rebuilt) == LegacyFormat::Program &&
                 encodeLegacy(rebuilt, {}) == restored,
             "恢复的 .e 是可引用的易模块源码，原格式仍为 .e");
        auto fromSource = console("调试输出 (累计 (3))\n返回 (0)");
        const auto sourceEntry = dir.filePath("恢复/恢复.eproj");
        rebuilt.write(sourceEntry);
        Dependencies::addModule(fromSource, sourceEntry);
        test(run(fromSource) == "15\n6\n", ".ec 转工程再恢复 .e 能调用私有方法并执行循环");
        const auto procs =
            rebuilt.index["原格式"].toObject()["程序集"].toArray().first().toObject()["子程序"].toArray();
        for (auto proc : procs) {
            const auto metadata = proc.toObject();
            test(!metadata.contains("索引") && !metadata.contains("块"),
                 "恢复的原版编辑行索引和条件块起止应匹配源码");
        }
        auto consumer = console("调试输出 (累计 (3))\n返回 (0)");
        auto path = dir.filePath("计算模块.ec");
        saveFile(path, module);
        Dependencies::addModule(consumer, path);
        test(run(consumer) == "15\n6\n", "从 .e 编译的模块应按序初始化并能被另一工程调用");

        auto sourceClient = console("调试输出 (累计 (3))\n返回 (0)");
        Dependencies::addModule(sourceClient, entry);
        const auto file = dir.filePath("调用方.e"), sibling = dir.filePath("计算.ec");
        auto exportApp = [&] {
            return saveLegacy(sourceClient, file, {}, LegacyFormat::Program);
        };
        saveFile(sibling, "已有文件");
        reject(exportApp, "未覆盖");
        test(readFile(sibling) == "已有文件" && !QFileInfo::exists(file), "禁止覆盖调用方已有的同名模块");
        test(QFile::remove(sibling), "清理冲突测试数据");
        const auto src = sourceClient.editableSources().first();
        const auto saved = sourceClient.files.value(src);
        sourceClient.files[src] += "\n#error 主程序导出失败\n";
        reject(exportApp, "主程序导出失败");
        test(!QFileInfo::exists(sibling) && !QFileInfo::exists(file), "导出失败只撤销本次创建的配套模块");
        sourceClient.files[src] = saved;
        test(exportApp() == QStringList{sibling} && readFile(sibling) == module &&
                 run(e::open(file)) == "15\n6\n",
             "带原格式记录的源码依赖自动导出同目录 .ec 并可重新载入");
        test(QFile::remove(file) && exportApp() == QStringList{sibling} && readFile(sibling) == module,
             "重复导出复用相同内容的配套易模块");
        reject(exportApp, "输出文件已存在");
        auto migrated = e::open(file);
        const auto snapshot = migrated.index.value("模块").toArray().first().toObject().value("接口");
        Dependencies::addModule(migrated, entry);
        auto refs = migrated.index.value("模块").toArray();
        test(refs.size() == 1 && refs.first().toObject()["路径"] == "编辑/计算.eproj" &&
                 !snapshot.toObject().isEmpty() && refs.first().toObject()["接口"] == snapshot &&
                 run(migrated) == "15\n6\n",
             "同名源码替代旧模块时保留接口，不重复链接");
        auto unchanged = dir.filePath("转回.e");
        test(saveLegacy(migrated, unchanged, {}, LegacyFormat::Program) == QStringList{sibling} &&
                 readFile(unchanged) == readFile(file),
             "模块未改名时保留旧调用方的全部编号和字节");
        auto other = Project::createModule("新计算");
        other.files[other.editableSources().first()] =
            ".版本 2\n.程序集 计算\n.子程序 累计, 整数型, 公开\n.参数 上限, 整数型\n返回 (上限 ＋ 9)\n";
        const auto renamed = dir.filePath("新版/新计算.eproj");
        other.write(renamed);
        auto graph = Dependencies::inspect(migrated);
        for (int i = 0; i < graph.items.size(); ++i)
            if (graph.items[i].kind == DependencyKind::Module)
                graph.locate(migrated, i, renamed);
        const auto relocated = dir.filePath("使用新版.e");
        test(saveLegacy(migrated, relocated, {}, LegacyFormat::Program) ==
                     QStringList{dir.filePath("新计算.ec")} &&
                 run(e::open(relocated)) == "12\n" && readFile(sibling) == module,
             "从旧工程定位到改名的纯源码模块，导出时同步原格式模块记录");
    }
    auto add = [&](Project &project, Str name, const Bytes &source, bool asset = false) {
        auto module = Project::create(name, false);
        module.index["类型"] = "易模块";
        module.files[module.paths("源码").first()] = source;
        if (asset)
            module.add("资源", "资源/点.bin", Bytes("\x02\x04\x06", 3));
        auto file = dir.filePath(name + ".ec");
        saveFile(file, encodeLegacy(module, {}));
        Dependencies::addModule(project, file);
    };
    auto client = console(R"ecc(.局部变量 数, 项目值
数.值 ＝ #起始数
调整值 ＝ 数.值 ＋ #增量
调试输出 (取结果 ())
返回 (0))ecc");
    client.root = dir.path();
    client.add("源码", "源码/常量.ecc", ".版本 2\n.常量 本地值, 5\n.图片 点, “资源/点.bin”\n");
    client.add("资源", "资源/点.bin", Bytes("\x01\x03", 2));
    add(client, "计算", R"ecc(.版本 2
.数据类型 项目值, 公开
.成员 值, 整数型
.全局变量 调整值, 整数型, 公开
.全局变量 私有值, 整数型
.常量 起始数, 30, 公开
.图片 小点, “资源/点.bin”, 公开
.程序集 计算
.子程序 取结果, 整数型, 公开
返回 (调整值 ＋ 2)
)ecc",
        true);
    add(client, "增量", R"ecc(.版本 2
.常量 私有常量, 1
.常量 增量, 10, 公开
.程序集 设置
)ecc");
    auto encoded = encodeLegacy(client, {});
    auto back = decodeLegacy(encoded, {});
    back.root = dir.path();
    auto refs = back.index.value("模块").toArray();
    test(refs.size() == 2 && refs[0].toObject()["接口"].toObject()["常量资源"].toArray().size() == 2 &&
             refs[1].toObject()["接口"].toObject()["常量资源"].toArray().size() == 1,
         "两个模块分别保存常量和资源");
    auto api = moduleInterface(refs[0].toObject());
    auto text = utf8(api.files.first());
    test(text.contains("项目值") && text.contains(".成员 值") && text.contains("调整值") &&
             text.contains("起始数") && text.contains("小点") && !text.contains("私有值") &&
             !text.contains("增量"),
         "模块只导出公开声明及其成员");
    test(back.localResources().size() == 1 && back.paths("资源").size() == 2 &&
             back.files[back.localResources().first()] == Bytes("\x01\x03", 2),
         "模块资源单独保留，避免覆盖本地同名资源");
    test(encodeLegacy(back, {}) == encoded, "含多模块声明及资源的原格式往返");
    auto linked = Dependencies::inspect(back).link(back);
    test(linked.paths("资源").size() == 2 && run(back) == "42\n", "重新定位两个模块后使用真实实现和资源");
    auto other = console("返回 (0)");
    other.root = dir.path();
    add(other, "外部声明", R"ecc(.版本 2
.DLL命令 取绝对值, 整数型, “msvcrt.dll”, “abs”, 公开
.参数 数值, 整数型
.DLL命令 隐藏声明, 整数型, “msvcrt.dll”, “abs”
.程序集 数学
)ecc");
    auto raw = encodeLegacy(other, {});
    auto copy = decodeLegacy(raw, {});
    copy.root = dir.path();
    auto decl =
        Source::parse(moduleInterface(copy.index.value("模块").toArray()[0].toObject())).declarations;
    test(decl.size() == 2 && decl.first().name() == "取绝对值" && decl.last().name() == "数值" &&
             Source::parse(copy).declarations.isEmpty() &&
             Dependencies::inspect(copy).targets == QStringList{"Windows"} && encodeLegacy(copy, {}) == raw,
         "外部命令的参数和平台归属于模块");
}
void testAdjacentLibrary() {
    // Read the original interface as metadata only. Give it an isolated
    // name so no SDK installation can accidentally satisfy the reference.
    const Str sdk = "installed/e/lib/BmpOperate.fne";
    if (!QFileInfo::exists(sdk))
        return;
    QTemporaryDir temp;
    auto path = temp.filePath("支持库/独立位图.fne");
    test(temp.isValid() && QDir().mkpath(temp.filePath("支持库")) && QFile::copy(sdk, path),
         "准备相邻支持库");
    auto p = console(".局部变量 图片, 位图\n图片.取错误信息 ()\n返回 (0)");
    p.root = temp.path();
    Dependencies::addLibrary(p, path);
    for (auto ext : QStringList{"e", "ec"}) {
        if (ext == "ec")
            p.index["类型"] = "易模块";
        auto file = temp.filePath("辨认." + ext);
        auto raw = encodeLegacy(p, {});
        saveFile(file, raw);
        auto isolated = decodeLegacy(raw, {});
        test(!isolated.files.value(isolated.editableSources().first()).contains("取错误信息"),
             "测试支持库不应在内置目录");
        auto loaded = e::open(file);
        auto source = loaded.files.value(loaded.editableSources().first());
        test(source.contains("位图") && source.contains("图片.取错误信息") &&
                 Dependencies::inspect(loaded).problems().isEmpty(),
             "解码阶段从相邻目录恢复类型和命令名 " + ext);
        test(encodeLegacy(loaded, {}) == raw, "本地支持库重新导出保留编号 " + ext);
        loaded.root.clear();
        test(encodeLegacy(loaded, {}) == raw, "无支持库目录时仍可从记录还原使用的接口 " + ext);
    }
}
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
void testModuleDiagnostics() {
    const auto win32 = MacroTarget::parse("win32");
    auto broken = console(R"ecc(返回 (0)
.子程序 甲
未提供甲 ()
第二个错误 ()
.子程序 乙
.局部变量 次数, 整数型
.计次循环首 (2, 次数)
    未提供乙 ()
.计次循环尾 ()
.子程序 丙
取文本长度 ()
.子程序 正常, 整数型
返回 (42))ecc");
    auto failure = [&](const Project &p, Output kind) {
        try {
            compile(p, kind, false, win32);
        } catch (const Error &e) {
            return e.message;
        }
        fail("编译错误不应生成代码");
    };
    auto errors = failure(broken, Output::CheckMethods);
    test(errors.contains("未提供甲") && errors.contains("未提供乙") &&
             errors.contains("取文本长度 参数数量") && errors.contains("3 个子程序检查失败") &&
             !errors.contains("第二个错误"),
         "每个子程序只报告首个错误，未闭合的循环不影响其他子程序");
    for (auto mode : {Output::Check, Output::IR, Output::Object}) {
        auto first = failure(broken, mode);
        test(!first.contains("个子程序检查失败") && first.count("程序集1.ecc:") == 1,
             "构建仍在首个错误处停止");
    }
    QTemporaryDir temp;
    auto lib = Project::createModule("依赖");
    lib.files[lib.editableSources().first()] = R"ecc(.版本 2
.程序集 计算
.子程序 调用甲, , 公开
.如果真 (假)
    未用 ()
.如果真结束
缺少甲 ()
.子程序 调用乙, , 公开
内部乙 ()
.子程序 内部乙
缺少乙 ()
.子程序 未用, , 公开
缺少丙 ()
)ecc";
    const auto path = temp.filePath("模块/依赖.eproj");
    lib.write(path);
    auto app = console("调用甲 ()\n调用乙 ()\n返回 (0)");
    app.root = temp.path();
    Dependencies::addModule(app, path);
    errors = failure(app, Output::CheckMethods);
    test(errors.contains("缺少甲") && errors.contains("缺少乙") && !errors.contains("缺少丙") &&
             errors.contains("模块调用  _启动子程序 → 调用甲") &&
             errors.contains("模块调用  _启动子程序 → 调用乙 → 内部乙") &&
             errors.contains("所在子程序  计算.内部乙") && !errors.contains("_易模块1_") &&
             errors.contains("2 个子程序检查失败"),
         "汇总可达模块的错误并分别显示调用路径");
    test(compile(console("返回 (0)"), Output::CheckMethods, false, win32).isEmpty(),
         "批量检查不输出目标文件");
}
void testNativeStartup() {
    const Str root = "examples/精易初始化/";
    const auto win32 = MacroTarget::parse("win32");
    auto app = Project::read(root + "自检.eproj");
    auto lib = Project::read(root + "模块/精易初始化.eproj");
    auto program = decodeLegacy(encodeLegacy(app, {}), {});
    auto bytes = encodeLegacy(lib, {}, LegacyFormat::Module);
    auto restored = decodeLegacy(bytes, {});
    test(encodeLegacy(restored, {}) == bytes && legacyX86Blocks(restored) == 0 &&
             legacyX86Blocks(program) == 0,
         "初始化模块可无机器码地回写原格式");
    QTemporaryDir dir;
    auto entry = dir.filePath("初始化.ec");
    saveFile(entry, bytes);
    auto imported = app;
    imported.index.remove("模块");
    imported.root = dir.path();
    Dependencies::addModule(imported, entry);
    for (auto p : {app, program, imported}) {
        auto ir = compile(p, Output::IR, false, win32);
        test(ir.contains("RtlGetVersion") && ir.contains("1048576") &&
                 compile(p, Output::Object, false, win32).startsWith(QByteArray::fromHex("4c01")),
             "引用、嵌入和回读的初始化子程序均生成 x86 目标代码");
    }
    compile(app, Output::CheckMethods, false, MacroTarget::parse("win64"));
}
void testSourceModules() {
    QTemporaryDir temp;
    const auto base = temp.filePath("项目/共享/底层.eproj");
    const auto left = temp.filePath("项目/甲/甲.eproj"), right = temp.filePath("项目/乙/乙.eproj");
    const auto entry = temp.filePath("项目/应用/示例.eproj");
    auto save = [&](const Str &path, const Str &source, const List &refs = List{}) {
        auto p = Project::createModule(QFileInfo(path).baseName());
        p.files[p.editableSources().first()] = source.toUtf8();
        if (!refs.isEmpty())
            p.index["模块"] = refs;
        p.write(path);
    };
    save(base, R"ecc(.版本 2
.程序集 共享
.子程序 _启动子程序, 整数型
调试输出 (“底”)
返回 (0)
.子程序 基数, 整数型, 公开
返回 (本地值 ())
.子程序 本地值, 整数型
#ifdef __ECC_LEGACY__
返回 (11)
#else
返回 (10)
#endif
)ecc");
    save(left, R"ecc(.版本 2
.程序集 计算
.子程序 _启动子程序, 整数型
调试输出 (“甲”)
返回 (0)
.子程序 取甲, 整数型, 公开
返回 (基数 () ＋ 本地值 ())
.子程序 本地值, 整数型
返回 (20)
)ecc",
         List{"../共享/底层.eproj"});
    save(right, R"ecc(.版本 2
.程序集 计算
.子程序 _启动子程序, 整数型
调试输出 (“乙”)
返回 (0)
.子程序 取乙, 整数型, 公开
返回 (基数 () ＋ 本地值 ())
.子程序 本地值, 整数型
返回 (2)
)ecc",
         List{Json{{"路径", "../共享/./底层.eproj"}}});
    auto app = console("调试输出 (取甲 () ＋ 取乙 ())\n返回 (0)");
    app.root = QFileInfo(entry).absolutePath();
    Dependencies::addModule(app, left);
    Dependencies::addModule(app, right);
    app.write(entry);
    app = Project::read(entry);
    const auto graph = Dependencies::inspect(app);
    const auto inputs = graph.inputs(app, entry);
    test(graph.problems().isEmpty() && graph.modules.size() == 3 &&
             QFileInfo(graph.modules.first().path) == QFileInfo(base) &&
             inputs.contains(QFileInfo(base).canonicalFilePath()),
         "按真实路径去重、先编译间接引用 " + graph.summary());
    test(run(app) == "底\n甲\n乙\n42\n", "菱形源码引用按序初始化一次，私有子程序同名隔离");
    const auto raw = encodeLegacy(app, {}, LegacyFormat::Program);
    auto restored = decodeLegacy(raw, {});
    test(restored.index.value("模块").toArray().isEmpty() && run(restored) == "底\n甲\n乙\n44\n" &&
             encodeLegacy(restored, {}) == raw,
         "传统 .e 内嵌源码依赖，按原格式条件展开并保留初始化顺序");
    auto library = Project::read(base);
    const auto unchanged = library.index;
    reject([&] { Dependencies::addModule(library, right); }, "循环引用");
    reject([&] { Dependencies::addModule(library, base); }, "不能引用自身");
    test(library.index == unchanged, "拒绝循环引用不改动原工程");
    const auto moved = temp.filePath("迁移/主程序.eproj");
    Dependencies::rebase(app, QFileInfo(moved).absolutePath());
    app.write(moved);
    test(run(Project::read(moved)) == "底\n甲\n乙\n42\n", "另存为后源码模块按新目录定位");
    const auto source = library.editableSources().first();
    library.files[source] += R"ecc(.子程序 另一个功能, 整数型, 公开
返回 (尚未支持的功能 ())
.类 仅供其他用途, , 公开
.子程序 测试, 整数型, 公开
返回 (另一个功能 ())
.类 计算器, , 公开
.子程序 _初始化
调试输出 (“构造”)
.子程序 增加, 整数型, 公开
返回 (基数 () ＋ 3)
.子程序 无关方法, 整数型, 公开
返回 (另一个功能 ())
.子程序 _销毁
调试输出 (“销毁”)
.类 算式, , 公开
.子程序 计算, 整数型, 公开
返回 (取数 () ＋ 1)
.子程序 取数, 整数型, 公开
返回 (另一个功能 ())
.类 常数, 算式, 公开
.子程序 取数, 整数型, 公开 重写
返回 (内部取数 ())
.子程序 内部取数, 整数型
返回 (41)
)ecc";
    library.write(base, true);
    auto client = console(".局部变量 数, 计算器\n调试输出 (数.增加 ())\n返回 (0)");
    Dependencies::addModule(client, base);
    test(run(client) == "底\n构造\n13\n销毁\n", "模块只编入真实使用的类，包括虚方法、初始化和析构");
    auto derived = console(R"ecc(.局部变量 值, 常数
调试输出 (值.计算 ())
返回 (0))ecc");
    Dependencies::addModule(derived, base);
    test(run(derived) == "底\n42\n", "基类调用应链接派生类覆盖及其私有方法，不实例化没有用到的基类");
    auto dead = console(R"ecc(.局部变量 值, 计算器
.如果真 (假)
    调试输出 (值.无关方法 ())
.如果真结束
调试输出 (值.增加 ())
返回 (0))ecc");
    Dependencies::addModule(dead, base);
    test(run(dead) == "底\n构造\n13\n销毁\n", "常量假分支不保留模块的虚方法");
    auto useMethod = console(".局部变量 值, 计算器\n返回 (值.无关方法 ())");
    Dependencies::addModule(useMethod, base);
    reject([&] { compile(useMethod, Output::Check); }, "_启动子程序 → 无关方法 → 另一个功能");
    auto bad = console("返回 (另一个功能 ())");
    Dependencies::addModule(bad, base);
    reject([&] { compile(bad, Output::Check); }, "尚未支持的功能");
    reject([&] { compile(bad, Output::Check); }, "_启动子程序 → 另一个功能");
    reject([&] { compile(library, Output::Check); }, "尚未支持的功能");
}
void testDependencies() {
    auto cross = Project::read("examples/跨平台外部命令/跨平台外部命令.eproj");
    auto allowed = Dependencies::inspect(cross);
    test(allowed.targets == allPlatforms() && !allowed.legacyErrors.isEmpty(), "多平台外部入口");
    test(run(cross) == "系统函数返回 42\n", "本机动态库调用");
    reject([&] { encodeLegacy(cross, {}); }, "不能导出");
    auto windows = console("调试输出 (取正数 (-7))\n返回 (0)");
    windows.add("源码", "系统.ecc", ".DLL命令 取正数, 整数型, “msvcrt.dll”, “abs”\n.参数 数, 整数型\n");
    auto round = decodeLegacy(encodeLegacy(windows, {}), {});
    auto unused = console("调试输出 (“不调用 取正数 (7)”)  ' 取正数 (1)\n返回 (0)");
    unused.add("源码", "系统.ecc", ".DLL命令 取正数, 整数型, “”, “abs”\n.参数 数, 整数型\n");
    auto unusedBytes = encodeLegacy(unused, {});
    auto unusedImport = decodeLegacy(unusedBytes, {});
    test(Dependencies::inspect(unusedImport).nativeTargets() == allPlatforms() &&
             encodeLegacy(unusedImport, {}) == unusedBytes,
         "未用私有 DLL 声明应保留原格式且不要求链接 Windows");
    compile(unusedImport, Output::Check);
    auto restrictions = Dependencies::inspect(round);
    test(restrictions.targets == QStringList{"Windows"} &&
             restrictions.problems("Linux").join(" ").contains("msvcrt.dll"),
         "DLL 平台限制");
#ifdef Q_OS_WIN
    test(run(round) == "7\n", "Windows DLL 调用");
#else
    reject([&] { compile(round, Output::Check); }, "仅支持 Windows");
#endif
    auto illegal = cross;
    illegal.files["源码/系统函数.ecc"].replace("libc.so.6", "错误.dll");
    reject([&] { compile(illegal, Output::Check); }, "DLL 文件只适用于 Windows");
    illegal = cross;
    illegal.files["源码/系统函数.ecc"].replace("“abs”, Linux\n.参数 数, 整数型",
                                               "“abs”, Linux\n.参数 数, 字节型");
    reject([&] { compile(illegal, Output::Check); }, "必须一致");
    auto restricted = console("返回 (0)");
    restricted.add("支持库", "支持库/示例.elib", dump({{"名称", "没有这个库"}, {"平台", "Linux"}}));
    auto linux = Dependencies::inspect(restricted);
    test(linux.targets == QStringList{"Linux"} && linux.problems().join(" ").contains("没有这个库.fne"),
         "支持库目标与缺失诊断");
    reject([&] { encodeLegacy(restricted, {}); }, "缺少 Windows");
    auto module = Project::create("计算", false);
    module.index["类型"] = "易模块";
    module.files[module.paths("源码").first()] =
        ".版本 2\n.程序集 计算\n.子程序 求平方, 整数型, 公开\n.参数 n, 整数型\n返回 (n × n)\n";
    QTemporaryDir folder;
    auto path = folder.filePath("计算.ec");
    saveFile(path, encodeLegacy(module, {}));
    auto p = console("调试输出 (求平方 (12))\n返回 (0)");
    p.root = folder.path();
    Dependencies::addModule(p, path);
    test(p.index.value("模块").toArray().first().toObject()["路径"] == "计算.ec", "模块相对路径");
    test(run(p) == "144\n", "引入 .ec 并实际调用");
    auto emitted = encodeLegacy(p, {});
    auto client = decodeLegacy(emitted, {});
    client.root = folder.path();
    test(client.index.value("模块").toArray().size() == 1 && client.editableSources().size() == 1 &&
             encodeLegacy(client, {}) == emitted && run(client) == "144\n",
         "导出新模块引用并通过旧格式调用");
    reject([&] { Dependencies::addModule(p, path); }, "已存在");
    auto other = folder.filePath("迁移/例子.eproj");
    Dependencies::rebase(p, QFileInfo(other).absolutePath());
    p.write(other);
    test(run(Project::read(other)) == "144\n", "迁移工程后模块定位");
    auto missing = p;
    missing.index["模块"] = List{"缺失的模块.ec"};
    auto deps = Dependencies::inspect(missing);
    test(deps.problems().join("").contains("缺失的模块.ec"), "缺失的模块");
    reject([&] { compile(missing, Output::Check); }, "未找到");
    deps.locate(missing, deps.items.size() - 1, path);
    test(Dependencies::inspect(missing).problems().isEmpty(), "重新定位模块");
    auto libDir = libraryPath();
    if (QFileInfo::exists(libDir + "/iext.fne")) {
        auto example = console("返回 (0)");
        Dependencies::addLibrary(example, libDir + "/iext.fne");
        auto report = Dependencies::inspect(example);
        test(report.problems().isEmpty() && report.nativeTargets() == allPlatforms(),
             "未用的组件不限制目标平台");
        auto sample = Project::read("examples/窗口问候/窗口问候.eproj");
        Dependencies::addLibrary(sample, libDir + "/iext2.fne");
        auto form = sample.paths("窗口").first();
        sample.files[form].replace("\"按钮\"", "\"超级按钮\"");
        test(Dependencies::inspect(sample).nativeTargets() == allPlatforms(),
             "按用到的组件检查部分移植的支持库");
        sample.files[form].replace("\"超级按钮\"", "\"高级影像框\"");
        test(Dependencies::inspect(sample).nativeTargets() == allPlatforms(), "高级影像框使用原生播放后端");
        // A newer SDK may add controls beyond our last known ordinal.
        // Keep this a negative test as more of the real SDK is ported.
        auto futureControl = [&](Project &project) {
            for (const auto &path : project.paths("支持库")) {
                auto ref = json(project.files[path]);
                if (ref["名称"].toString() != "iext2")
                    continue;
                auto snapshot = ref["引用"].toObject();
                snapshot["类型"] = Json{{"9", "新版测试控件"}};
                ref["引用"] = snapshot;
                project.files[path] = dump(ref);
            }
        };
        futureControl(sample);
        sample.files[form].replace("\"高级影像框\"", "\"新版测试控件\"");
        auto unsupported = Dependencies::inspect(sample);
        test(unsupported.nativeTargets().isEmpty() && unsupported.problems().isEmpty() &&
                 unsupported.summary().contains("类型 新版测试控件"),
             "区分接口可用和原生组件未移植");
        reject([&] { unsupported.check("Windows"); }, "64 位原生实现");
        auto onlyType = console(".局部变量 影像, 新版测试控件\n返回 (0)");
        Dependencies::addLibrary(onlyType, libDir + "/iext2.fne");
        futureControl(onlyType);
        test(Dependencies::inspect(onlyType).nativeTargets().isEmpty(), "识别变量类型引用的未移植组件");
        reject([&] { report.locate(example, report.items.size() - 1, libDir + "/krnln.fne"); },
               "标识不匹配");
    }
}
void testLegacyLocations() {
    // Start away from zero so an offset relative to a temporary buffer
    // cannot pass this check. The second record starts at 700+8+16+4+3.
    const auto raw = wire::table(wire::Table{{0x25000001, "abc"}, {0x25000002, "d"}});
    auto error = [&](const Bytes &contents) {
        wire::Reader reader(contents, 700);
        try {
            wire::readTable(reader, "参数", [](Id id, wire::Reader &r) {
                if (id == 0x25000001)
                    r.skip(3);
                else
                    r.u32();
            });
        } catch (const Error &e) {
            return e.message;
        }
        return Str();
    };
    auto missing = error(raw);
    test(missing.contains("参数 第 2 条") && missing.contains("0x25000002") &&
             missing.contains("记录起点 731") && missing.contains("位置 735") &&
             missing.contains("剩余 1 字节"),
         "原文件记录位置 " + missing);
    auto broken = raw;
    broken.replace(20, 4, wire::dword(99));
    auto invalid = error(broken);
    test(invalid.contains("参数 第 1 条") && invalid.contains("对象表偏移越界"),
         "损坏的索引需要指明记录 " + invalid);
    auto encoded = encodeLegacy(Project::create("长度", true), {});
    wire::Reader r(encoded);
    r.skip(8);
    while (r.left()) {
        auto h = r.sub(100);
        h.skip(8);
        auto tag = h.u32() >> 24;
        h.skip(44);
        auto length = h.u32();
        if (tag == 3) {
            reject([&] { decodeLegacy(encoded.left(r.pos + 1), {}); },
                   Str("程序段越界，文件位置 %1").arg(r.pos));
            return;
        }
        r.skip(length);
    }
    fail("测试程序缺少程序段");
}
void testVariableExtensions() {
    auto p = decodeLegacy(
        encodeLegacy(console("返回 (0)\n.子程序 处理\n.参数 值, 整数型\n.参数 备注, 文本型"), {}), {});
    auto args = [](const Project &p) {
        return p.index["原格式"]
            .toObject()["程序集"]
            .toArray()
            .first()
            .toObject()["子程序"]
            .toArray()
            .last()
            .toObject()["参数"]
            .toArray();
    };
    // A small synthetic record with the four trailing zeroes observed on
    // module parameters, plus a nonzero extension to catch normalization.
    auto layout = p.index["原格式"].toObject();
    auto units = layout["程序集"].toArray();
    auto unit = units.first().toObject();
    auto procs = unit["子程序"].toArray();
    auto proc = procs.last().toObject();
    auto params = args(p);
    auto first = params.at(0).toObject(), second = params.at(1).toObject();
    first["长度含头"] = true;
    first["附加数据"] = "00000000";
    second["附加数据"] = "0a00bcff00";
    proc["参数"] = List{first, second};
    procs.replace(procs.size() - 1, proc);
    unit["子程序"] = procs;
    units.replace(0, unit);
    layout["程序集"] = units;
    p.index["原格式"] = layout;
    auto raw = encodeLegacy(p, {});
    auto decoded = decodeLegacy(raw, {});
    test(args(decoded) == args(p) && encodeLegacy(decoded, {}) == raw,
         "允许同表内记录长度混用含头和不含头两种写法");
    auto entry = wire::dword(0x80000301) + Bytes(3, 0) + wire::zstr("值") + Bytes(5, 0);
    test(raw.contains(wire::dword(entry.size() + 4) + entry), "参数长度应包含长度字段自身");
    auto file = decoded.paths("源码").first();
    decoded.files[file].replace(".参数 值, 整数型\n.参数 备注, 文本型",
                                ".参数 新增, 整数型\n.参数 备注, 文本型\n.参数 值, 整数型");
    auto moved = args(decodeLegacy(encodeLegacy(decoded, {}), {}));
    test(moved.size() == 3 && !moved.at(0).toObject().contains("附加数据") &&
             moved.at(1).toObject() == second && moved.at(2).toObject() == first,
         "调换参数位置时扩展随原声明移动");
}
void testResourceExtensions() {
    auto project = console("返回 (0)");
    project.add("源码", "源码/常量资源.ecc",
                ".版本 2\n.常量 原值, 123\n.图片 色块, “资源/色块.bin”\n.常量 后续, 9\n");
    project.add("资源", "资源/色块.bin", Bytes("a\0bc", 4));
    auto initial = decodeLegacy(encodeLegacy(project, {}), {});
    auto layout = initial.index["原格式"].toObject();
    auto records = layout["常量资源"].toArray();
    auto number = records[0].toObject(), picture = records[1].toObject();
    number["附加数据"] = "11223344";
    picture["附加数据"] = "28000000";
    layout["常量资源"] = List{number, picture, records.at(2)};
    initial.index["原格式"] = layout;
    auto raw = encodeLegacy(initial, {});
    test(raw.contains(wire::blob(Bytes("a\0bc", 4)) + wire::dword(40)), "附加字不属于图片数据");
    auto loaded = decodeLegacy(raw, {});
    auto image = loaded.paths("资源").first();
    test(loaded.files[image] == Bytes("a\0bc", 4) && encodeLegacy(loaded, {}) == raw,
         "还原常量和资源尾部附加字");
    loaded.files["源码/常量资源.ecc"] =
        ".版本 2\n.常量 后续, 9\n.常量 原值, 456\n.图片 色块, “资源/色块.bin”\n";
    loaded.files[image] = "new image";
    auto edited = decodeLegacy(encodeLegacy(loaded, {}), {});
    auto moved = edited.index["原格式"].toObject()["常量资源"].toArray();
    test(moved.size() == 3 && !moved.at(0).toObject().contains("附加数据") &&
             moved.at(1).toObject()["附加数据"] == "11223344" &&
             moved.at(2).toObject()["附加数据"] == "28000000" && edited.files.value(image) == "new image" &&
             edited.files.value("源码/常量资源.ecc").contains("原值, 456"),
         "修改和重排后常量及图片的附加字仍随原记录移动");
}
void testEditIds() {
    auto source = Project::read("examples/窗口问候/窗口问候.eproj");
    auto roundtrip = [](const Project &project) {
        return decodeLegacy(encodeLegacy(project, {}), {});
    };
    auto p = roundtrip(source);
    auto file = p.paths("源码").first();
    auto ids = [](const Project &p) {
        QMap<Str, Id> result;
        for (auto v : p.index["原格式"].toObject()["程序集"].toArray())
            for (auto m : v.toObject()["子程序"].toArray()) {
                auto entry = m.toObject();
                result[entry["名称"].toString()] = wire::id(entry["编号"]);
            }
        return result;
    };
    auto old = ids(p);
    Bytes button = "_按钮1_被单击";
    auto code = p.files[file];
    code.replace(".子程序 _按钮1_被单击", ".子程序 前置\n调试输出 (0)\n.子程序 _按钮1_被单击");
    p.files[file] = code;
    p.add("源码", "源码/新增.ecc", ".版本 2\n.程序集 其它\n.子程序 新增\n调试输出 (1)\n");
    auto inserted = roundtrip(p);
    test(inserted.files[file].indexOf(".子程序 前置") < inserted.files[file].indexOf(button),
         "按界面顺序还原源码");
    auto updated = ids(inserted);
    test(updated.size() == old.size() + 2 && updated["_按钮1_被单击"] == old["_按钮1_被单击"] &&
             updated["前置"] != old["_按钮1_被单击"],
         "插入子程序保留事件编号");
    inserted.files[file].replace(".子程序 前置\n输出调试文本 (0)\n", "");
    auto removed = roundtrip(inserted);
    test(!ids(removed).contains("前置") && ids(removed)["_按钮1_被单击"] == old["_按钮1_被单击"],
         "删除子程序保留事件编号");
    test(run(removed, {"--ecc-test", "--click=按钮1", "--read=标签1.标题"}) == "你好，易语言！\n",
         "删除后事件正常运行");
    removed.files[file].replace(button, "普通子程序");
    auto renamed = roundtrip(removed);
    for (auto v : renamed.index["原格式"].toObject()["段序"].toArray()) {
        auto data = v.toObject();
        if (data["段"] == 10)
            test(wire::bytes(data["内容"]).isEmpty(), "重命名后移除旧的事件绑定");
    }
}
void testEnglishNames() {
    const auto native = Library::load({}, "krnln");
    auto check = [](const Library &lib) {
        test(lib.commands.size() == 688 && lib.signatures.value(9).english == "for" &&
                 lib.signatures.value(7).english == "counter" && lib.signatures.value(3).english == "while",
             "核心库英文循环名");
        int count = 0;
        for (auto &sig : lib.signatures)
            if (!sig.english.isEmpty())
                ++count;
        test(count == 681 && lib.typeEnglish.value(10) == "Button" &&
                 lib.constantEnglish.value(6) == "black" &&
                 lib.memberEnglish.value(10).value("标题") == "caption",
             "系统核心库英文接口");
    };
    check(native);
    Library saved;
    QSet<Str> used;
    for (auto &s : native.commands)
        used.insert(s);
    used << "按钮" << "标签" << "标题" << "黑色";
    saved.applyReferences(native.references(used));
    check(saved);
    auto path = Str("installed/e/lib/krnln.fne");
    if (!QFileInfo::exists(path))
        return;
    const auto sdk = Library::fromFile(path);
    check(sdk);
    for (int i = 0; i < sdk.commands.size(); ++i)
        test(native.signatures.value(i).english == sdk.signatures.value(i).english,
             Str("系统核心库英文命令 %1").arg(i));
    test(sdk.constantEnglish == native.constantEnglish && sdk.typeEnglish == native.typeEnglish &&
             native.memberEnglish == sdk.memberEnglish,
         "无 FNE 时保持属性、类型和常量英文名");
}
void testWizardSdk() {
    const Str file = "installed/e/lib/ewizard.fne";
    if (!QFileInfo::exists(file))
        return;
    const auto sdk = Library::fromFile(file);
    test(sdk.commands.size() == 16 &&
             sdk.signatures.value(1).args ==
                 QStringList{"子程序名称 文本型", "标记名 文本型", "复制到标记名 文本型"} &&
             sdk.signatures.value(5).args.value(3) == "修改值 通用型" &&
             sdk.signatures.value(13).args ==
                 QStringList{"模板程序数据 字节集", "[是否关闭源程序 逻辑型]"} &&
             sdk.signatures.value(15).args == QStringList{"模块文件名 文本型"},
         "参数表部分初始化的易向导保留全部参数");
}
void testCalcSdk() {
    auto port = nativeLibrary("eCalc");
    test(!port.sourceProject.isEmpty() && port.nativeTypes.size() == 11 &&
             port.nativeSymbols.size() == 103 && port.group.count(-1) == 97 && port.group.count(0) == 15 &&
             port.unavailableCommands.size() == 9,
         "数值计算源码库的公开方法、构造析构与隐藏保留项");
    auto path = Str("installed/e/lib/eCalc.fne");
    if (!QFileInfo::exists(path))
        return;
    auto lib = Library::fromFile(path);
    test(port.types == lib.types && port.typeEnglish == lib.typeEnglish && port.commands == lib.commands &&
             port.group == lib.group && port.members == lib.members && port.guid == lib.guid &&
             port.major == lib.major && port.minor == lib.minor,
         "原版数值计算支持库的类型、命令编号和可见性");
    for (int i = 0; i < lib.commands.size(); ++i) {
        auto sdk = lib.signatures.value(i);
        auto method = port.signatures.value(i);
        auto msg = Str("原版方法签名 %1 %2").arg(i).arg(lib.commands[i]);
        if (port.unavailableCommands.contains(i)) {
            test(!lib.group[i] && !port.nativeSymbols.contains(i) && !port.implementations.contains(i),
                 msg + " 仅保留原型");
        } else {
            test(port.nativeSymbols.contains(i) && port.implementations.value(i).line > 0 && method.abi &&
                     sdk.abi && method.abi->result == sdk.abi->result &&
                     !((method.abi->flags ^ sdk.abi->flags) & 68),
                 msg + " 源码实现");
        }
        test(method.english == sdk.english && method.result == sdk.result && method.args == sdk.args &&
                 method.defaults == sdk.defaults,
             msg + "  " + method.args.join(", ") + " / " + sdk.args.join(", "));
        for (auto owner = lib.members.cbegin(); owner != lib.members.cend(); ++owner)
            if (owner.value().contains(i))
                test(port.members.value(owner.key()).contains(i), msg + " 所属类型");
    }
}
void testRetiredControls() {
    Symbols symbols;
    symbols.unit = 0x19010001;
    symbols.method = 0x04010007;
    symbols.formOfUnit[symbols.unit] = 0x06010002;
    Id retired = 0x1601005c;
    symbols.retiredNames[retired] = "编辑框1";
    auto resolves = [&] {
        return symbols.retired(retired, 0x10005).name == "编辑框1";
    };
    symbols.define(0x16010003, "编辑框1", 0x19010009, 0x10005);
    test(!resolves(), "不借用其他窗口的同名组件");
    symbols.define(0x16010004, "编辑框1", symbols.unit, 0x10005);
    test(resolves() && symbols.retired(retired, 0x1000a).name.isEmpty(), "校验旧组件的窗口和类型");
    symbols.define(0x25010005, "编辑框1", symbols.method, 0x80000301);
    test(!resolves(), "有同名局部变量时保留旧编号");
    symbols.method = 0x04010008;
    symbols.define(0x16010006, "编辑框1", symbols.unit, 0x10005);
    test(!resolves(), "当前窗口有重名组件时拒绝猜测");
    auto file = Str("installed/e/samples/易模块/模块_文本折行.e");
    if (!QFileInfo::exists(file))
        return;
    auto raw = readFile(file);
    auto p = decodeLegacy(raw, libraryPath());
    Str path = "源码/窗口程序集1.ecc";
    auto &source = p.files[path];
    test(!source.contains("_符号_16") &&
             source.count("编辑框_已处理文本.内容 ＝ “” 且 编辑框_待处理文本.内容 ≠ “”") == 2 &&
             encodeLegacy(p, {}) == raw,
         "旧组件编号指向当前窗口且原字节可恢复");
    compile(p, Output::Check);
    source.replace("编辑框_待处理文本.内容 ≠ “”", "编辑框_待处理文本.内容 ≠ “测试”");
    auto changed = decodeLegacy(encodeLegacy(p, {}), libraryPath());
    test(changed.files[path] == source, "修改旧引用后按当前有效组件重新编码");
}
void testLegacy() {
    testRetiredControls();
    auto folder = Str("installed/e/lib/krnln/samples/");
    if (!QFileInfo::exists(folder + "第一个程序.e"))
        return;
    if (QFileInfo::exists(folder + "记事本.e")) {
        QTemporaryDir temp;
        test(temp.isValid(), "创建记事本打印目录");
        auto pdf = temp.filePath("记事本.pdf");
        auto sample = e::open(folder + "记事本.e");
        auto output = run(sample, {"--ecc-test", "--print-pdf=" + pdf, "--set=编辑框.内容=易语言文字 123",
                                   "--menu=全选", "--read=编辑框.被选择文本", "--menu=剪切",
                                   "--read=编辑框.内容", "--menu=撤消", "--read=编辑框.内容", "--menu=打印",
                                   "--menu=查找", "--exists=搜寻窗口"});
        test(output == "易语言文字 123\n\n易语言文字 123\n真\n" && readFile(pdf).startsWith("%PDF-"),
             "原版记事本菜单、选区、撤销、打印及查找窗口 " + output);
    }
    Str conversion = "installed/e/samples/易模块/进制转换_模块.e";
    if (QFileInfo::exists(conversion)) {
        auto raw = readFile(conversion);
        auto module = decodeLegacy(raw, libraryPath());
        test(module.index["类型"] == "易模块" && originalFormat(module) == LegacyFormat::Program,
             "根据系统信息段识别原版 .e 中的模块源码");
        auto file = module.paths("源码").first();
        auto &code = module.files[file];
        test(code.contains("被转换进制 ＜ 2 或 转换的进制 ＜ 2") && code.contains("到半角 (被转换文本)") &&
                 !code.contains("_符号_25") && encodeLegacy(module, {}) == raw,
             "可丢失程序段内的旧参数名及原编号");
        code.replace("被转换进制 ＜ 2", "被转换进制 ＜ 3");
        auto changed = decodeLegacy(encodeLegacy(module, {}), libraryPath());
        test(changed.files[file] == code, "修改后引用当前子程序声明的参数");
    }
    auto p = e::open(folder + "第一个程序.e");
    auto src = p.paths("源码").first(), form = p.paths("窗口").first();
    p.files[src].replace("祖国，您好！", "来自 UTF-8 的更长消息！");
    auto jsonForm = json(p.files[form]);
    jsonForm["宽度"] = 520;
    auto controls = jsonForm["组件"].toArray();
    auto first = controls.first().toObject();
    first["标题"] = "问候";
    controls[0] = first;
    jsonForm["组件"] = controls;
    p.files[form] = dump(jsonForm);
    auto raw = encodeLegacy(p, {});
    auto changed = decodeLegacy(raw, {});
    test(changed.files[src] == p.files[src] && json(changed.files[form])["宽度"] == 520,
         "源码及窗口属性回写");
    test(json(changed.files[form])["组件"].toArray()[0].toObject()["标题"] == "问候", "组件标题回写");
    test(run(changed, {"--ecc-test", "--click=按钮1", "--read=标签1.标题"}) == "来自 UTF-8 的更长消息！\n",
         "修改后的程序编译");
    auto flow = e::open(folder + "流程类命令.e");
    auto result = run(flow, {"--ecc-test", "--click=按钮1", "--read=画板1.内容"});
    test(result.contains("逆向变量循环演示: 1") && result.endsWith("子程序及返回命令演示: 4\n"),
         "原版流程示例");
    auto tools = e::open("installed/e/lib/iext/samples/工具及状态条.e");
    test(tools.paths("资源").filter(".eimg").size() == 3, "单独提取工具条、状态条的图片组");
    test(run(tools, {"--ecc-test", "--read=弹出菜单.可视", "--tool=工具条1,0", "--exists=窗口1",
                     "--tool=工具条1,10", "--exists=窗口1", "--read=窗口1.树型框1.现行选中项",
                     "--read=窗口1.可视"}) == "假\n假\n真\n0\n真\n",
         "工具条下拉创建树型框窗口");
    auto report = e::open("installed/e/lib/iext/samples/超级列表框演示.e");
    report.files[report.paths("源码").first()] += R"ecc(
.子程序 _测试行
调试输出 (超级列表框2.取表项数 (), 超级列表框2.取标题 (0, 1))
)ecc";
    report.files[report.paths("源码").first()].replace("信息框 (信息文本", "_测试行 ()\n信息框 (信息文本");
    auto out = run(report, {"--ecc-test", "--set=超级列表框1.现行选中项=2", "--click=查看按钮"});
    test(out.contains("发行易语言 2.5 版") && out.contains("当前未选择任何项目"),
         "原版超级列表框切换、报表及选择事件 " + out);
    auto shapes = e::open("installed/e/samples/基本例程/面向对象编程.e");
    test(run(shapes, {"--ecc-test", "--click=绘画按钮", "--set=填充颜色选择器.颜色=255",
                      "--pixel=画板1,90,60", "--pixel=画板1,11,11", "--pixel=画板1,211,11"}) ==
             "255\n16777215\n255\n",
         "原版基类数组、多态绘图及颜色事件");
    auto py = e::open("installed/e/lib/krnln/samples/拼音类命令.e");
    test(run(py, {"--ecc-test", "--set=输入编辑框.内容=重", "--click=查询按钮", "--read=列表框1.列表项目",
                  "--read=标签4.标题", "--read=标签5.标题", "--read=标签6.标题", "--read=标签7.标题"}) ==
             "zhong\nchong\n发音数目: 2\n拼音: zhong\n声母: zh\n韵母: ong\n",
         "原版拼音类例程");
    test(run(console(
             R"ecc(调试输出 (输入字比较 (“jsj”, “计算机”, 假, ), 输入字比较 (“jisuanji”, “计算机”, 假, ))
调试输出 (输入字比较 (“:jisrji”, “计算机”, 假, ), 输入字比较 (“jisrji”, “计算机”, 假, #双拼))
调试输出 (取拼音 (“行”, 3), 取声母 (“张”, 1), 取韵母 (“张”, 1), 取发音数目 (“a”))
调试输出 (发音比较 (“崇庆”, “重庆”, 假, ), 发音比较 (“是”, “四”, 真, ), 发音比较 (“你”, “你好”, 假, 真))
返回 (0))ecc")) == "真 真\n真 真\nheng zh ang 0\n真 真 真\n",
         "原生首拼、全拼、双拼和发音比较");
    auto primes = e::open("installed/e/samples/经典数学算法集/001.求素数.e");
    test(run(primes, {"--ecc-test", "--set=输入编辑框.内容=100", "--click=计算图形按钮",
                      "--read=素数个数编辑框.内容", "--read=最大素数编辑框.内容"}) == "25\n97\n",
         "求素数例程");
    auto strokes = e::open("installed/e/samples/易模块/取汉字笔划_例程.e");
    test(Dependencies::inspect(strokes).modules.size() == 1, "旧式模块引用");
    test(run(strokes, {"--ecc-test", "--set=汉字编辑框.内容=易", "--read=笔画编辑框.内容",
                       "--set=汉字编辑框.内容=语", "--read=笔画编辑框.内容", "--set=汉字编辑框.内容=言",
                       "--read=笔画编辑框.内容"}) == "8划\n9划\n7划\n",
         "易模块初始化、资源、事件调用");
    auto modern = e::open("installed/e/samples/易包/使用易包输出类/test.e");
    auto refs = Dependencies::inspect(modern);
    test(refs.modules.size() == 1 && refs.modules.first().path.endsWith("my_ec20.ec"),
         "新版易模块记录段与相邻目录");
    auto reports = e::open("installed/e/samples/行业控件/Grid++report报表控件/例程/ManualFillRecord.e");
    auto com = Dependencies::inspect(reports);
    test(com.problems().isEmpty() && com.items.last().name == "gregn45.npk" &&
             !com.items.last().library.completions.isEmpty() && com.targets == QStringList{"Windows"} &&
             com.nativeTargets().isEmpty() && com.problems("Windows").join("").contains("COM 包接口") &&
             !Dependencies::availableLibraries(reports).contains("gregn45.npk", Qt::CaseInsensitive),
         "原版相邻 NPK 的接口及平台");
    test(Library::fromFile("installed/e/lib/vclbase.fne").commands.contains("置单元格文本") &&
             Library::fromFile("installed/e/lib/jedi.fne").commands.size() == 9,
         "动态登记的库命令表");
    auto module = e::open("installed/e/ecom/模块_数制转换.ec");
    auto file = module.paths("源码").first();
    module.files[file].replace("模块_进制转换", "模块_新转换");
    auto back = decodeLegacy(encodeLegacy(module, {}), libraryPath());
    test(back.files[file].contains("模块_新转换"), "原版易模块命令改名");
    auto lib = Library::load(libraryPath(), "krnln");
    test(lib.commands.size() == 688 && lib.commands[52] == "赋值" && lib.eventIndex(11, "被单击") == 0,
         "核心库命令和事件");
    auto resources = Project::create("资源", false);
    resources.files[resources.paths("源码").first()] =
        ".版本 2\n.程序集 测试\n.子程序 _启动子程序, 整数型\n返回 (取字节集长度 (#数据))\n";
    resources.add("资源", "资源/数据.bin", Bytes("\0\1\2", 3));
    resources.add("源码", "源码/常量资源.ecc", ".版本 2\n.图片 数据, “资源/数据.bin”\n");
    auto withResources = decodeLegacy(encodeLegacy(resources, libraryPath()), libraryPath());
    auto asset = withResources.paths("资源").first();
    withResources.files[asset].append("xyz");
    auto restored = decodeLegacy(encodeLegacy(withResources, {}), libraryPath());
    test(restored.files[asset] == Bytes("\0\1\2xyz", 6), "资源独立替换");
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    logOut.setCodec("UTF-8");
    try {
        testEnglishNames();
        testWizardSdk();
        testCalcSdk();
        testLexer();
        logOut << Str("词法与解析通过") << Qt::endl;
        testProject();
        testModuleInterfaces();
        testNewModuleExports();
        testSourceModules();
        testModuleDiagnostics();
        testNativeStartup();
        logOut << Str("工程读写与校验通过") << Qt::endl;
        testMacros();
        testReferenceValues();
        testPointerValues();
        testForeignLayout();
        testArchitectureGuards();
        testInheritedNames();
        testLongIntegers();
        testArrayOperations();
        testCorePrimitives();
        testCompileTimeValues();
        testCode();
        testTypes();
        testBuildTypes();
        testPackageConstants();
        logOut << Str("原生编译与运行通过") << Qt::endl;
        testEditBoxes();
        testPreferences();
        testExamples();
        testFiles();
        testEventTransfer();
        testPictures();
        testAnimation();
        testExtendedControls();
        testNativeLibraries();
        testAdjacentLibrary();
        testDependencies();
        testLegacyLocations();
        testVariableExtensions();
        testResourceExtensions();
        testEditIds();
        logOut << Str("示例及模块通过") << Qt::endl;
        testLegacy();
        logOut << Str("原版编辑与转换通过") << Qt::endl;
        return 0;
    } catch (const std::exception &ex) {
        logOut << Str::fromUtf8(ex.what()) << Qt::endl;
        return 1;
    }
}
