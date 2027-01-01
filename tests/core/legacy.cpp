#include "fixtures.hpp"
#include "suite.hpp"
#include "bytecode.hpp"
#include "wire.hpp"
#include <QFile>

namespace e::tests {
namespace {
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

void legacyTests() {
    testLegacyLocations();
    testVariableExtensions();
    testResourceExtensions();
    testEditIds();
    testLegacy();
}
} // namespace e::tests
