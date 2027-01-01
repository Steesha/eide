#include "port_test.hpp"
#include "dependencies.hpp"
#include "libs/catalog.hpp"
#include "support.hpp"
#include "preprocessor.hpp"

namespace e::test {
namespace {
void commandHelpTests() {
    // Use a compiled core member for ABI matching. Source libraries such as
    // eDB attach their own declaration notes through dependency resolution.
    static constexpr int openDatabase = 539;
    const auto port = catalog::wedbLibrary();
    auto sdk = port;
    sdk.help[openDatabase] = "SDK 原始说明";
    sdk.signatures[openDatabase].notes = QStringList{"SDK 参数说明"};
    const auto snapshot = sdk.references({"打开", "外部数据库"});
    Str extra;
    auto description = libraryCommandHelp(sdk, openDatabase, "外部数据库", &extra);
    require(description == "SDK 原始说明\n" + extra && extra.startsWith("当前实现") &&
                extra.contains("QSQLITE") && extra.contains("QODBC") &&
                sdk.help[openDatabase] == "SDK 原始说明" &&
                sdk.signatures[openDatabase].notes.first() == "SDK 参数说明" &&
                sdk.references({"打开", "外部数据库"}) == snapshot,
            "命令文档应保留 SDK 说明与原始接口");
    require(matchesNativeCommand(sdk, port, openDatabase) &&
                matchesNativeCommand(sdk, port, openDatabase, "外部数据库") &&
                !matchesNativeCommand(sdk, port, openDatabase, Str("")) &&
                !matchesNativeCommand(sdk, port, openDatabase, "记录集") &&
                !matchesNativeCommand(sdk, port, -1) &&
                !matchesNativeCommand(sdk, port, port.commands.size()),
            "成员命令需按所属类型及编号匹配");
    auto merged = sdk;
    merged.help[openDatabase] = description;
    require(libraryCommandHelp(merged, openDatabase, "外部数据库", &extra) == description &&
                extra.isEmpty(),
            "避免重复附加原生说明");
    require(libraryCommandHelp(sdk, openDatabase, "记录集") == sdk.help[openDatabase],
            "同名成员所属类型必须匹配");
    auto different = [&](auto change) {
        auto copy = sdk;
        change(copy);
        require(!matchesNativeCommand(copy, port, openDatabase) &&
                    libraryCommandHelp(copy, openDatabase, "外部数据库", &extra) ==
                        sdk.help[openDatabase] &&
                    extra.isEmpty(),
                "不匹配的接口不能借用原生说明");
    };
    auto dashed = sdk;
    dashed.guid = "{D09F2340-8185-11D3-96F6-AAF844C7E325}";
    require(libraryCommandHelp(dashed, openDatabase, "外部数据库") == description,
            "SDK 标识允许大写或带连字符");
    different([](Library &x) { x.guid.clear(); });
    different([](Library &x) { x.guid.insert(1, '-'); });
    different([](Library &x) { x.guid = "00000000000000000000000000000000"; });
    different([](Library &x) { x.name = "其它库"; });
    different([](Library &x) { ++x.major; });
    different([](Library &x) { x.signatures[openDatabase].variadic = true; });
    different([](Library &x) { x.commands[openDatabase] = "其它命令"; });
    different([](Library &x) { x.types[45] = "其它连接"; });
    different([](Library &x) { x.members[46].removeAll(openDatabase); });
    different([](Library &x) { x.signatures[openDatabase].abi->result = 0; });
    different([](Library &x) { x.signatures[openDatabase].abi->parameters[0].type = 0; });
    different([](Library &x) { x.signatures[openDatabase].abi->parameters[0].flags |= 4; });
    different([](Library &x) { x.signatures[openDatabase].args[0] = "ODBC数据源连接文本 整数型"; });
    auto textOnly = sdk;
    textOnly.signatures[openDatabase].abi.reset();
    require(matchesNativeCommand(textOnly, port, openDatabase),
            "核心库缺少二进制原型时可核对完整的文本声明");
    auto external = port;
    external.name = textOnly.name = "外部支持库";
    require(!matchesNativeCommand(textOnly, external, openDatabase), "其他库不能用文本声明替代二进制原型");
    different([](Library &x) { x.sourceProject = "自己的支持库.eproj"; });
    auto controls = nativeLibrary("iext3");
    auto menu = QFileInfo::exists("installed/e/lib/iext3.fne")
                    ? Library::fromFile("installed/e/lib/iext3.fne")
                    : controls;
    require(controls.commands.value(1) == "加入菜单" && !controls.signatures.value(1).abi &&
                matchesNativeCommand(menu, controls, 1, "卷帘式菜单") &&
                !matchesNativeCommand(menu, controls, 1, "高级选择夹"),
            "控件文本原型和所属类型");
    menu.signatures[1].args[0] = "  菜单名称\t 文本型  ";
    require(matchesNativeCommand(menu, controls, 1), "控件文本原型可规范化空白");
    for (auto wrong :
         {"[其它名称 整数型]", "菜单索引 整数型", "[菜单索引 文本型]", "[菜单索引 整数型 参考]"}) {
        menu.signatures[1].args[1] = wrong;
        require(!matchesNativeCommand(menu, controls, 1), "控件文本原型必须逐项匹配");
    }
    auto otherId = sdk;
    otherId.commands[540] = sdk.commands[openDatabase];
    otherId.signatures[540] = sdk.signatures[openDatabase];
    otherId.help[540] = "同名不同编号";
    require(libraryCommandHelp(otherId, 540, "外部数据库") == otherId.help[540],
            "不同编号不可按名称推断命令说明");
    auto core = Library::load({}, "krnln");
    require(libraryCommandHelp(core, 539, "外部数据库").contains("SQLite"),
            "内置核心声明缺少本地外部数据库说明");
    const auto db = catalog::wedbLibrary();
    auto corePrototypes = [&](const Library &lib) {
        for (int id : {339, 370, 371, 372, 373, 374, 375, 376, 378, 379, 380, 381, 382, 385, 387, 389, 399,
                       521, 522})
            require(matchesNativeCommand(lib, db, id),
                    "核心类型与延迟求值声明不匹配 " + lib.commands.value(id));
        require(libraryCommandHelp(lib, 374).contains("计算表达式应返回日期时间型") &&
                    libraryCommandHelp(lib, 379).contains("排序表达式应返回数值") &&
                    libraryCommandHelp(lib, 387).contains("省略范围时只处理当前记录"),
                "语句表达式的求值类型及范围");
    };
    corePrototypes(core);
    if (QFileInfo::exists("installed/e/lib/krnln.fne"))
        corePrototypes(Library::fromFile("installed/e/lib/krnln.fne"));
    auto altered = db;
    altered.signatures[339].abi->parameters[1].type = 0x10028;
    altered.signatures[374].abi->parameters[0].type = catalog::date;
    require(!matchesNativeCommand(altered, db, 339) && !matchesNativeCommand(altered, db, 374),
            "核心字段类型编号与语句类型不得混用");
    auto original = [&](const Str &name, int id, const Str &owner, const Str &fragment) {
        auto file = "installed/e/lib/" + name + ".fne";
        if (!QFileInfo::exists(file))
            return;
        auto lib = Library::fromFile(file);
        auto sdkHelp = lib.help.value(id);
        if (!nativeLibrary(name).sourceProject.isEmpty()) {
            // Resolve the real SDK and its source implementation as in the IDE.
            auto app = Project::create("原版命令帮助", false);
            Dependencies::addLibrary(app, QFileInfo(file).absoluteFilePath());
            auto deps = Dependencies::inspect(app);
            for (const auto &item : deps.items)
                if (item.library.name == name)
                    lib = item.library;
            require(!lib.sourceProject.isEmpty(), "未关联新版源码 " + name);
        }
        auto text = libraryCommandHelp(lib, id, owner, &extra);
        require(!sdkHelp.isEmpty() && lib.help.value(id) == sdkHelp && text == sdkHelp + "\n" + extra &&
                    extra.startsWith("当前实现") && extra.contains(fragment) && text.count(extra) == 1,
                name + " 原版 SDK 和原生说明应同时可见 " + Str::number(id));
    };
    original("eDB", 0, "数据库连接", "QODBC");
    original("eDB", 33, "记录集", "平面");
    original("sqlite3", 187, "Sqlite记录集", "从 1 开始");
    original("SqliteDB", 30, "Sqlite数据库", "已有文件");
    original("krnln", 539, "外部数据库", "SQLite");
    original("shell", 4, "", "多个路径");
    original("twain", 16, "视频设备", "帧事件");
}
void shellPathTests() {
    const auto shell = nativeLibrary("shell");
    require(!shell.sourceProject.isEmpty() && shell.implementations.size() == 8 &&
                shell.nativeSymbols.size() == 8 && shell.unavailableCommands.contains(8),
            "shell 的易语言源码和保留的系统命令");
    const auto categories = shell.commandGroups();
    require(categories.size() == 3 && categories[0].name == "快捷方式操作" &&
                categories[1].name == "文件操作" && categories[2].name == "杂类" &&
                categories[0].ordinals == QVector<int>{0, 1} &&
                categories[1].ordinals == QVector<int>{2, 3, 4, 5} &&
                categories[2].ordinals == QVector<int>{6, 7, 8},
            "shell 离线分类、命令顺序及不可用项");
    const Str file = "installed/e/lib/shell.fne";
    if (QFileInfo::exists(file)) {
        const auto sdk = Library::fromFile(file);
        require(shell.guid == sdk.guid && shell.major == sdk.major && shell.minor == sdk.minor &&
                    shell.commands == sdk.commands && shell.constants == sdk.constants,
                "shell 命令、常量和版本");
        for (int id = 0; id < shell.commands.size(); ++id) {
            auto a = shell.signatures.value(id), b = sdk.signatures.value(id);
            require(a.result == b.result && a.args == b.args && a.english == b.english &&
                        a.variadic == b.variadic && a.defaults == b.defaults,
                    "shell 原版声明 " + shell.commands.value(id));
        }
    }
    for (int id : {3, 4, 5}) {
        auto signature = shell.signatures.value(id);
        require(signature.variadic && signature.abi && (signature.abi->flags & 32) &&
                    signature.abi->parameters.size() == 2 &&
                    signature.abi->parameters.last().flags == (32 | 64) && shell.group.at(id) > 0 &&
                    shell.sourceCommands.value(shell.commands.at(id)) == id,
                "shell 可重复路径参数和全局命令类型");
    }
    // The recycle-bin API is checked at compile time only.
    auto check = Project::create("仅检查回收站声明", false);
    check.files[check.paths("源码").first()] = R"ecc(.版本 2
.支持库 shell
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 名单, 文本型, , "2"
删除到回收站 (, “仅作类型检查甲.bin”, 名单, “仅作类型检查乙.bin”)
返回 (0)
)ecc";
    compile(check, Output::Check);

    // Each run has its own fresh, temporary working directory.
    expectRun("shell", R"ecc(.局部变量 路径, 文本型, , "2"
.局部变量 其余, 文本型, , "1"
创建目录 (“复制”)
创建目录 (“移动”)
写到文件 (“甲.bin”, {0,1})
写到文件 (“乙.bin”, {2,0})
写到文件 (“丙.bin”, {3,0,255})
写到文件 (“丁.bin”, {4})
路径 [1] ＝ “乙.bin”
路径 [2] ＝ “丙.bin”
其余 [1] ＝ “丁.bin”
调试输出 (进度复制文件 (“复制”, “甲.bin”, 路径, 其余), 路径 [1], 其余 [1])
调试输出 (读入文件 (“复制/甲.bin”) ＝ {0,1}, 读入文件 (“复制/乙.bin”) ＝ {2,0}, 读入文件 (“复制/丙.bin”) ＝ {3,0,255}, 读入文件 (“复制/丁.bin”) ＝ {4})
路径 [1] ＝ “复制/乙.bin”
路径 [2] ＝ “复制/丙.bin”
调试输出 (进度移动文件 (“移动”, 路径, “复制/甲.bin”, “复制/丁.bin”), 文件是否存在 (“复制/乙.bin”), 文件是否存在 (“甲.bin”))
调试输出 (读入文件 (“移动/甲.bin”) ＝ {0,1}, 读入文件 (“移动/乙.bin”) ＝ {2,0}, 读入文件 (“移动/丙.bin”) ＝ {3,0,255}, 读入文件 (“移动/丁.bin”) ＝ {4})
返回 (0)
)ecc",
              "真 乙.bin 丁.bin\n真 真 真 真\n真 假 真\n真 真 真 真\n");
}
} // namespace
void supportTests() {
    commandHelpTests();
    shellPathTests();
    const auto spec = nativeLibrary("spec");
    auto special = Project::read(spec.sourceProject);
    auto external = sourceInterface(special, "其他目录/spec.eproj");
    require(external.compilerCommands.isEmpty() && external.nativeSymbols.size() == 3 &&
                !external.nativeSymbols.contains(4),
            "第三方工程不能通过同名注册内建命令");
    auto specOrdinals = special.index.value("命令编号").toObject();
    specOrdinals["延迟"] = 4;
    special.index["命令编号"] = specOrdinals;
    bool intrinsicsProtected = false;
    try {
        sourceInterface(special, spec.sourceProject);
    } catch (const Error &err) {
        intrinsicsProtected = err.message.contains("编号无效或重复");
    }
    require(intrinsicsProtected, "不能占用调试输出的内建编号");
    auto calendar = nativeLibrary("CnCalendar");
    auto direct = loadSupport(calendar.sourceProject, MacroTarget::host());
    require(direct.nativeWidgetCommands == calendar.nativeWidgetCommands &&
                direct.nativeWidgetCommands.contains(50) && direct.members == calendar.members &&
                direct.events == calendar.events,
            "检查源码库和通过 SDK 引用时的日期控件应相同");
    auto standalone = Project::read(calendar.sourceProject);
    require(sourceInterface(standalone, "其他目录/CnCalendar.eproj").nativeWidgetCommands.isEmpty(),
            "同名外部工程不能借用内置控件接口");
    auto collisions = standalone.index.value("命令编号").toObject();
    collisions["取农历年总天数"] = 30;
    standalone.index["命令编号"] = collisions;
    bool conflict = false;
    try {
        sourceInterface(standalone, calendar.sourceProject);
    } catch (const Error &e) {
        conflict = e.message.contains("编号无效或重复");
    }
    require(conflict, "易语言子程序不能占用日期控件的原版命令编号");
    BuildDirectory dir;
    require(dir.isValid(), "创建源码支持库测试目录失败");
    auto lib = Project::createSupport("文本处理");
    lib.index["枚举"] =
        List{Json{{"编号", 1}, {"名称", "保留类型"}, {"成员", List{}}, {"保留空枚举", true}},
             Json{{"编号", 4},
                  {"名称", "按键类"},
                  {"成员", List{List{"键a", 97}, List{"", QJsonValue::Null}, List{"键A", 65}}}}};
    lib.index["类型编号"] = Json{{"定长参数", 3}};
    lib.index["不可用类型"] =
        Json{{"离线设备", Json{{"编号", 6}, {"说明", "需要外部设备"}, {"隐藏成员数", 1}}}};
    lib.index["命令编号"] = Json{{"向量累加", 19}, {"更新首项", 20}};
    lib.index["隐式参考"] = Json{{"累计参数", List{0}}};
    lib.index["不可用命令"] = List{Json{{"编号", 2},
                                        {"名称", "外部对象"},
                                        {"说明", "当前目标没有相应的 COM 接口"},
                                        {"返回", "整数型"},
                                        {"参数", List{"名字 文本型", "[次数 整数型]"}},
                                        {"默认值", Json{{"1", 10}}}}};
    auto pending = lib.index["不可用命令"].toArray();
    pending.append(Json{
        {"编号", 21}, {"所属类型", 6}, {"名称", "打开"}, {"说明", "未连接设备"}, {"共享类型", List{3}}});
    pending.append(
        Json{{"编号", 22}, {"所属类型", 3}, {"名称", "构造函数"}, {"说明", "由原生运行时自动构造"}});
    lib.index["不可用命令"] = pending;
    lib.index["参数名"] = Json{{"向量累加", Json{{"0", "3D数据"}}}};
    lib.index["可变参数"] = List{"取参数项", "计项", "混合项", "混合项数", "合并文字"};
    lib.index["名称或索引"] = Json{{"按名称查找", List{0}}};
    lib.index["英文名"] = Json{{"向量累加", "sum"}};
    lib.index["值或数组"] = Json{{"向量累加", List{0}},
                                 {"更新首项", List{0}},
                                 {"混合项", List{1}},
                                 {"混合项数", List{0}},
                                 {"合并文字", List{0}}};
    lib.files[lib.paths("源码").first()] = R"ecc(.版本 2
.常量 库文本, “甲乙”, 公开
.常量 计数基数, 10, 公开
.常量 比例值, 1.5, 公开
.常量 已就绪, 真, 公开
.数据类型 组合参数, 公开
.成员 资料, 定长参数
.成员 按键, 按键类
.成员 子项, 文本型, , "0"
.成员 长度, 长整数型, , "0"
.数据类型 定长参数, 公开
.成员 名称, 文本型
.成员 数量, 整数型
.程序集 文本与数组
.程序集变量 累计, 整数型
.程序集变量 名册, 文本型, , "2"
.子程序 累计参数, 整数型, 公开
.参数 值, 组合参数, 参考
值.资料.数量 ＝ 值.资料.数量 ＋ 2
返回 (值.按键)
.子程序 组装, 组合参数, 公开
.局部变量 项, 组合参数
重定义数组 (项.子项, 假, 2)
重定义数组 (项.长度, 假, 2)
项.子项 [2] ＝ “数组”
项.长度 [1] ＝ 4294967296
返回 (项)
.子程序 生成名单, 文本型[], 公开
.参数 内容, 定长参数
.参数 后缀, 文本型, 可空
累计 ＝ 累计 ＋ 内容.数量
名册 [1] ＝ 内容.名称
.如果真 (是否为空 (后缀))
    名册 [2] ＝ 到文本 (累计)
    返回 (名册)
.如果真结束
名册 [2] ＝ 后缀
返回 (名册)
.子程序 空名单, 文本型[], 公开
返回 ({})
.子程序 向量累加, 整数型, 公开
.参数 数据, 整数型, 数组
.局部变量 项, 整数型
.局部变量 结果, 整数型
.计次循环首 (取数组成员数 (数据), 项)
    结果 ＝ 结果 ＋ 数据 [项]
.计次循环尾 ()
返回 (结果)
.子程序 更新首项, , 公开
.参数 数据, 整数型, 参考 数组
数据 [1] ＝ 数据 [1] ＋ 3
.子程序 键值, 整数型, 公开
.参数 编号, 按键类
返回 (编号)
.子程序 接收通知, 逻辑型, 公开
.参数 通知, 子程序指针
返回 (指针是否有效 (通知))
.子程序 取参数项, 通用型, 公开
.参数 位置, 整数型
.参数 参数, 通用型, 数组
返回 (参数 [位置])
.子程序 计项, 整数型, 公开
.参数 初值, 整数型
.参数 参数, 通用型, 可空 数组
.如果真 (是否为空 (参数))
    返回 (初值)
.如果真结束
返回 (初值 ＋ 取数组成员数 (参数))
.子程序 回填参数, 通用型, 公开
.参数 值, 通用型
.参数 输出, 通用型, 参考 可空
.如果真 (是否为空 (输出))
    返回 (值)
.如果真结束
输出 ＝ 值
返回 (输出)
.子程序 混合项, 通用型, 公开
.参数 序号, 整数型
.参数 参数, 通用型, 数组
返回 (参数 [序号])
.子程序 混合项数, 整数型, 公开
.参数 参数, 通用型, 可空 数组
返回 (取数组成员数 (参数))
.子程序 合并文字, 文本型, 公开
.参数 文字, 文本型, 数组
.局部变量 结果, 文本型
.局部变量 项, 整数型
.计次循环首 (取数组成员数 (文字), 项)
    结果 ＝ 结果 ＋ 文字 [项]
.计次循环尾 ()
返回 (结果)
.子程序 按名称查找, 文本型, 公开
.参数 索引, 文本型
返回 (索引 ＋ “号”)
)ecc";
    auto file = dir.filePath("源码 库/文本处理.eproj");
    lib.write(file);
    auto api = loadSupport(file, MacroTarget::host());
    require(api.signatures.value(19).english == "sum" && api.nativeRecords.contains(3) &&
                api.signatures.value(19).args == QStringList{"3D数据 整数型"} &&
                api.implementations.value(19).line > 10 &&
                QFileInfo(api.implementations.value(19).file).exists(),
            "源码支持库的命令、数据类型编号和定义位置");
    require(api.commands.value(2) == "外部对象" &&
                api.signatures.value(2).args == QStringList{"名字 文本型", "[次数 整数型]"} &&
                api.signatures.value(2).defaults.value(1) == 10 && api.enums.contains(1) &&
                api.enums.value(1).isEmpty() && !api.nativeSymbols.contains(2) &&
                !api.implementations.contains(2),
            "为暂不可用的原版命令保留编号和参数提示");
    require(api.enumOrder.value(4) == QStringList{"键a", "", "键A"} && !api.enums.value(4).contains("") &&
                api.signatures.value(api.commands.indexOf("累计参数")).args == QStringList{"值 组合参数"},
            "保留 SDK 枚举槽位及隐式参考参数");
    auto bundle = api.types.indexOf("组合参数") + 1;
    require(api.propTypes.value(bundle).mid(2) == QStringList{"文本型[]", "长整数型[]"} &&
                api.unavailableTypes.value(6) == "需要外部设备" && !api.nativeTypes.contains(6) &&
                api.props.value(6) == QStringList{""} && api.members.value(6).contains(21) &&
                api.members.value(3).contains(21) && api.members.value(3).contains(22) &&
                api.signatures.value(api.commands.indexOf("计项")).args.last() == "[参数 通用型]",
            "接口保留旧类型槽位和动态数组字段");
    auto scalar = lib;
    scalar.files[scalar.paths("源码").first()].replace(".成员 子项, 文本型, , \"0\"", ".成员 子项, 文本型");
    auto item = api.commands.indexOf("组装");
    require(api.nativeSymbols.value(item) != sourceInterface(scalar, file).nativeSymbols.value(item),
            "支持库数组和值成员不得共用 ABI");
    auto app = Project::create("源码库调用", false);
    app.root = dir.path();
    auto &source = app.files[app.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 文本处理
.程序集 测试
.子程序 接收
.子程序 参数不符
.参数 一, 整数型
.子程序 _启动子程序, 整数型
.局部变量 测试参数, 组合参数
.局部变量 设置, 定长参数
.局部变量 文本数组, 文本型, , "0"
.局部变量 数, 整数型
.局部变量 组合, 整数型, , "2"
.局部变量 内容, 文本型
.局部变量 数据, 字节集
.局部变量 任意, 通用型
调试输出 (计项 (1), 计项 (2, ), 计项 (3, 4, “甲”, 假))
测试参数 ＝ 组装 ()
调试输出 (取数组成员数 (测试参数.子项), 测试参数.子项 [2], 测试参数.长度 [1])
设置.名称 ＝ #库文本
设置.数量 ＝ #计数基数
调试输出 (#已就绪, #比例值, 键值 (#按键类.键A), 键值 (#按键类.键a))
文本数组 ＝ 生成名单 (设置, )
调试输出 (文本数组 [1], 文本数组 [2], 生成名单 (设置, ) [2], 生成名单 (设置, “后缀”) [2])
文本数组 ＝ 空名单 ()
调试输出 (取数组成员数 (文本数组), 接收通知 (＆接收))
测试参数.资料 ＝ 设置
测试参数.按键 ＝ #按键类.键A
调试输出 (累计参数 (测试参数), 测试参数.资料.数量, 设置.数量)
数 ＝ 7
组合 [1] ＝ 20
组合 [2] ＝ 30
更新首项 (数)
更新首项 (组合)
调试输出 (数, 组合 [1], 向量累加 (3), 向量累加 (组合), 向量累加 ({1, 2, 3}))
内容 ＝ 取参数项 (2, 2, “甲”, 真)
数 ＝ 取参数项 (1, 42, “甲”, 真)
数据 ＝ 取参数项 (3, 真, 4.5, {65,0,66})
调试输出 (内容, 数, 数据 ＝ {65,0,66}, 取参数项 (3, “文”, 1.5, 假))
任意 ＝ 回填参数 (35, 数)
数据 ＝ 回填参数 ({66,0,67,255}, )
调试输出 (数据 ＝ {66,0,67,255})
调试输出 (任意, 数, 回填参数 (“字符串”, 内容), 内容, 回填参数 (4.5, ), 按名称查找 (22))
调试输出 (混合项数 (), 混合项数 (组合, “初”, {65,0,66}, 数据), 混合项 (3, “初”, 组合, 真))
数据 ＝ 混合项 (6, 组合, {7,0,8}, 数据)
内容 ＝ 混合项 (2, 任意, 取文本左边 (“中”, 1))
调试输出 (数据 ＝ {66,0,67,255}, 到字节集 (内容) ＝ 到字节集 (取文本左边 (“中”, 1)))
调试输出 (混合项 (1, 组合, 改写后返回 (组合)), 组合 [1])
文本数组 ＝ 生成名单 (设置, “乙”)
调试输出 (合并文字 (“首”, 文本数组, 清空后返回 (文本数组), 文本数组, “尾”), 取数组成员数 (文本数组))
返回 (0)
.子程序 清空后返回, 文本型
.参数 原组, 文本型, 数组
重定义数组 (原组, 假, 0)
返回 (“丙”)
.子程序 改写后返回, 整数型
.参数 原组, 整数型, 数组
重定义数组 (原组, 假, 1)
原组 [1] ＝ 99
返回 (5)
)ecc";
    addSupport(app, file);
    addSupport(app, file);
    require(app.index["源码支持库"].toArray().size() == 1 &&
                QDir::isRelativePath(app.index["源码支持库"].toArray().at(0).toString()),
            "支持库路径应该相对且去重");
    expectNative(
        app,
        "1 2 6\n2 数组 4294967296\n真 1.5 65 97\n甲乙 10 20 后缀\n0 真\n65 12 10\n10 23 3 53 6\n甲 42 真 假\n真\n35 35 字符串 字符串 4.5 22号\n0 7 30\n真 真\n23 99\n首甲乙乙丙尾 0\n");
    auto invalid = [&](auto op, const Str &reason) {
        try {
            op();
        } catch (const Error &error) {
            require(error.message.contains(reason), reason + " 的诊断不明确 " + error.message);
            return;
        }
        fail("应拒绝 " + reason);
    };
    auto blocked = app;
    blocked.files[blocked.paths("源码").first()].replace("返回 (0)", "返回 (外部对象 (“测试”))");
    invalid([&] { compile(blocked, Output::Check); }, "COM 接口");
    auto partial = app;
    partial.files[partial.paths("源码").first()].replace("计项 (1)", "计项 (1, , 2)");
    invalid([&] { compile(partial, Output::Check); }, "可变参数中不能包含空项");
    auto mixed = app;
    mixed.files[mixed.paths("源码").first()].replace("合并文字 (“首”, 文本数组", "合并文字 (“首”, 组合");
    invalid([&] { compile(mixed, Output::Check); }, "需要文本或文本数组");
    auto unavailable = app;
    unavailable.files[unavailable.paths("源码").first()].replace(
        ".局部变量 设置, 定长参数", ".局部变量 连接, 离线设备\n.局部变量 设置, 定长参数");
    invalid([&] { compile(unavailable, Output::Check); }, "需要外部设备");
    auto fixed = lib;
    fixed.files[fixed.paths("源码").first()].replace(".成员 子项, 文本型, , \"0\"",
                                                     ".成员 子项, 文本型, , \"5\"");
    invalid([&] { sourceInterface(fixed, file); }, "一维动态数组");
    auto duplicate = lib;
    duplicate.index["不可用命令"] = List{Json{{"编号", 19}, {"名称", "冲突"}, {"说明", "重复"}}};
    invalid([&] { sourceInterface(duplicate, file); }, "编号无效或重复");
    auto sparse = lib;
    sparse.index["保留命令区间"] =
        List{Json{{"起始编号", 0}, {"数量", 2}}, Json{{"起始编号", 40}, {"数量", 3}, {"所属类型", 3}}};
    auto table = sourceInterface(sparse, file);
    require(table.commands[0] == "???" && table.commands[1] == "???" && !table.signatures.contains(0) &&
                table.commands[3] != "???" && table.commands.size() == 43 &&
                table.commands.last() == "???" &&
                table.members.value(3) == QVector<int>{21, 22, 40, 41, 42},
            "预留全局、成员空槽并跳过自动编号");
    sparse.index["保留命令区间"] = List{Json{{"起始编号", 40},
                                             {"数量", 3},
                                             {"所属类型", 3},
                                             {"共享类型", List{6}},
                                             {"名称", "暂空"},
                                             {"返回", "逻辑型"},
                                             {"英文名", "IsValid"}}};
    table = sourceInterface(sparse, file);
    require(table.members.value(6) == QVector<int>{21, 40, 41, 42} &&
                table.members.value(3) == QVector<int>{21, 22, 40, 41, 42} &&
                table.commands[41] == "暂空" && table.signatures.value(42).english == "IsValid" &&
                table.signatures.value(40).result == "逻辑型" && !table.nativeSymbols.contains(41) &&
                table.unavailableCommands.contains(41) && !table.group.at(41),
            "共享的同名预留方法只保留原型");
    for (auto range :
         {Json{{"起始编号", 40}, {"数量", 1}, {"所属类型", 3}, {"名称", "打开"}},
          Json{{"起始编号", 40}, {"数量", 1}, {"所属类型", 3}, {"共享类型", List{3}}},
          Json{{"起始编号", 40}, {"数量", 1}, {"共享类型", List{3}}}, Json{{"起始编号", 19}, {"数量", 1}},
          Json{{"起始编号", 2}, {"数量", 1}}, Json{{"起始编号", 65535}, {"数量", 2}},
          Json{{"起始编号", 44}, {"数量", 0}}, Json{{"起始编号", 43}, {"数量", 2}, {"所属类型", 33}}}) {
        sparse.index["保留命令区间"] = List{range};
        invalid([&] { sourceInterface(sparse, file); }, "保留命令区间");
    }
    sparse.index["保留命令区间"] =
        List{Json{{"起始编号", 45}, {"数量", 2}}, Json{{"起始编号", 46}, {"数量", 4}}};
    invalid([&] { sourceInterface(sparse, file); }, "保留命令区间与已有编号重叠");
    auto cycle = lib;
    cycle.files[cycle.paths("源码").first()].replace(".成员 资料, 定长参数", ".成员 资料, 组合参数");
    invalid([&] { sourceInterface(cycle, file); }, "公开数据类型循环引用");
    auto hidden = lib;
    hidden.index["隐藏成员命令"] = List{"生成名单"};
    invalid([&] { sourceInterface(hidden, file); }, "隐藏成员命令必须对应一个成员方法");
    hidden.index["隐藏成员命令"] = List{"缺失命令"};
    invalid([&] { sourceInterface(hidden, file); }, "找不到隐藏成员命令");
    auto ordered = lib;
    ordered.index["成员命令顺序"] = Json{{"定长参数", List{22, 21}}};
    require(sourceInterface(ordered, file).members.value(3) == QVector<int>{22, 21},
            "按类型保留非连续的 SDK 成员顺序");
    for (auto order : {List{21, 21}, List{22, 19}, List{22}}) {
        ordered.index["成员命令顺序"] = Json{{"定长参数", order}};
        invalid([&] { sourceInterface(ordered, file); }, "成员命令顺序");
    }
    ordered.index["成员命令顺序"] = Json{{"不存在的类型", List{21, 22}}};
    invalid([&] { sourceInterface(ordered, file); }, "成员命令顺序");
    auto grouped = lib;
    grouped.index["命令分类"] = List{Json{{"名称", "常规"}}, Json{{"名称", "空组"}},
                                     Json{{"名称", "向量"}, {"命令", List{"更新首项", "向量累加"}}}};
    auto groups = sourceInterface(grouped, file).commandGroups();
    require(groups.size() == 2 && groups[0].name == "常规" && groups[0].ordinals.contains(2) &&
                !groups[0].ordinals.contains(21) && groups[1].name == "向量" &&
                groups[1].ordinals == QVector<int>{19, 20},
            "省略空目录并按 SDK 编号展示全局命令");
    grouped.index["命令分类"] = List{Json{{"名称", "同名"}}, Json{{"名称", "同名"}}};
    invalid([&] { sourceInterface(grouped, file); }, "命令分类名称无效或重复");
    for (auto names : {List{"向量累加", "向量累加"}, List{"未知全局命令"}, List{"打开"}}) {
        grouped.index["命令分类"] = List{Json{{"名称", "测试"}, {"命令", names}}};
        invalid([&] { sourceInterface(grouped, file); }, "重复或未知的全局命令");
    }
    auto wrongList = lib;
    wrongList.index["可变参数"] = List{"向量累加"};
    invalid([&] { sourceInterface(wrongList, file); }, "值或数组只适用于通用型和文本型可变参数");
    auto image = lib;
    image.index["文本或字节集"] = Json{{"不存在", List{0}}};
    invalid([&] { sourceInterface(image, file); }, "文本或字节集找不到公开命令");
    image.index["文本或字节集"] = Json{{"接收通知", List{0}}};
    invalid([&] { sourceInterface(image, file); }, "文本或字节集需要通用型值参数");
    auto thread = lib;
    thread.index["线程入口"] = Json{{"未知入口", List{0}}};
    invalid([&] { sourceInterface(thread, file); }, "线程入口找不到公开命令");
    thread.index["线程入口"] = Json{{"接收通知", List{0, 0}}};
    invalid([&] { sourceInterface(thread, file); }, "只能指定一个线程入口");
    thread.index["线程入口"] = Json{{"生成名单", List{0}}};
    invalid([&] { sourceInterface(thread, file); }, "必选子程序指针");
    thread.index["线程入口"] = Json{{"接收通知", List{0}}};
    invalid([&] { sourceInterface(thread, file); }, "可空整数型值参数");
    auto &entry = thread.files[thread.paths("源码").first()];
    entry.replace(".参数 通知, 子程序指针", ".参数 通知, 子程序指针\n.参数 值, 整数型, 可空");
    auto threadApi = sourceInterface(thread, file);
    thread.index["整数回调"] = thread.index.value("线程入口");
    invalid([&] { sourceInterface(thread, file); }, "必选子程序指针");
    thread.index.remove("线程入口");
    auto callbackApi = sourceInterface(thread, file);
    auto callback = threadApi.commands.indexOf("接收通知");
    require(callback >= 0 &&
                threadApi.nativeSymbols.value(callback) != callbackApi.nativeSymbols.value(callback),
            "切换线程入口与整数回调后必须重新构建支持库");
    auto wrongRef = lib;
    wrongRef.index["隐式参考"] = Json{{"生成名单", List{0}}};
    invalid([&] { sourceInterface(wrongRef, file); }, "隐式参考需要声明参考参数");
    invalid([&] { encodeLegacy(app, {}); }, "源码支持库");
    source.replace("＆接收", "＆参数不符");
    invalid([&] { compile(app, Output::Check); }, "无参");
    auto wrong = lib;
    wrong.files[wrong.paths("源码").first()].replace("返回 (名册)", "返回 (1)");
    invalid([&] { compile(wrong, Output::Check); }, "成员类型");
    auto nested = Project::createSupport("目标相关");
    nested.files[nested.paths("源码").first()].prepend(
        "#ifdef ARM64\n#error 平台模拟不支持 ARM64\n#endif\n");
    auto nestedFile = dir.filePath("间接库/目标相关.eproj");
    nested.write(nestedFile);
    auto middle = lib;
    middle.index["源码支持库"] = List{"../间接库/目标相关.eproj"};
    middle.write(file, true);
    auto platform = Dependencies::inspect(app);
    require(platform.problems("Windows-x64").isEmpty() &&
                platform.problems("Windows-arm64").join(" ").contains("平台模拟不支持 ARM64"),
            "支持库间接依赖按该库宏判断架构 " + platform.summary());
    auto loop = lib;
    loop.index["源码支持库"] = List{"文本处理.eproj"};
    loop.write(file, true);
    invalid([&] { sourceProjects(app, true); }, "循环引用");
    invalid([&] { compile(app, Output::Check); }, "循环引用");
}
} // namespace e::test
