#include "fixtures.hpp"
#include "suite.hpp"
#include "syntax.hpp"
#include "wire.hpp"
#include <QFile>
#ifdef Q_OS_WIN
#include <chrono>
#include <future>
#endif

namespace e::tests {
namespace {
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
} // namespace

void projectTests() {
    testProject();
    testModuleInterfaces();
}
} // namespace e::tests
