#include "fixtures.hpp"
#include "suite.hpp"
#include "syntax.hpp"
#include <QFile>

namespace e::tests {
namespace {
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
} // namespace

void moduleTests() {
    testNewModuleExports();
    testSourceModules();
    testModuleDiagnostics();
    testNativeStartup();
}
} // namespace e::tests
