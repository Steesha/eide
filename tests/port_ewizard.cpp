#include "port_test.hpp"
#include "wire.hpp"
#include <QFileInfo>

namespace e::test {
namespace {
Bytes tinyIcon(char red) {
    using wire::dword;
    using wire::word;
    auto dib = dword(40) + dword(1) + dword(2) + word(1) + word(32) + dword(0) + dword(4) + Bytes(16, 0);
    dib += Bytes(2, 0) + red + char(255) + Bytes(4, 0);
    return word(0) + word(1) + word(1) + Bytes::fromHex("01010000") + word(1) + word(32) +
           dword(dib.size()) + dword(22) + dib;
}
void verifyIcon(const Project &app, const Bytes &expected) {
    wire::Reader config(wire::bytes(app.index["原格式"].toObject()["程序配置"]));
    config.skip(8);
    require(config.blob() == expected && config.blob() == "demo", "更改图标时不应影响调试参数");
    config.done();
}
int methodFlags(const Project &app, const Str &owner, const Str &name) {
    for (auto entry : app.index["原格式"].toObject()["程序集"].toArray()) {
        auto unit = entry.toObject();
        if (unit["名称"] != owner)
            continue;
        for (auto sub : unit["子程序"].toArray()) {
            auto method = sub.toObject();
            if (method["名称"] == name)
                return method["标志"].toInt();
        }
    }
    fail("找不到向导输出的子程序 " + owner + "." + name);
}
Project labelTemplate() {
    auto app = Project::create("模板");
    app.index["原格式"] =
        Json{{"程序配置", wire::bin(Bytes(8, 0) + wire::blob(tinyIcon(0)) + wire::blob("demo"))}};
    auto path = app.paths("窗口").first();
    auto form = json(app.files.value(path));
    form["组件"] = List{Json{{"名称", "标签1"},
                             {"类型", "标签"},
                             {"标题", "原始"},
                             {"左边", 12},
                             {"顶边", 10},
                             {"宽度", 85},
                             {"高度", 17}},
                        Json{{"名称", "按钮1"},
                             {"类型", "按钮"},
                             {"标题", "点我"},
                             {"宽度", 88},
                             {"高度", 29},
                             {"备注", "$如果(启用)"}},
                        Json{{"名称", "标签2"},
                             {"类型", "标签"},
                             {"标题", "删除"},
                             {"宽度", 85},
                             {"高度", 17},
                             {"备注", "$(移除)"}}};
    app.files[path] = dump(form);
    app.files[app.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 计数, 整数型

' $如果(启用)
标签1.标题 ＝ “$(输出)”  ' $(甲)
' $否则
标签1.标题 ＝ “禁用”
' $结束
计数 ＝ 1  ' $(乙/)
计数 ＝ 计数 ＋ 1  ' $(/乙)
标签1.宽度 ＝ 计数  ' $(丙)
标签1.高度 ＝ 10  ' $(去掉)
' $if(宽度 = 42)$if(未定义)
标签1.宽度 ＝ “$(宽度)”
' $else(宽度 <> 42)
标签1.宽度 ＝ 7
' $end

.子程序 辅助, 整数型, , $(不用)
返回 (0)
)ecc";
    return app;
}
void verifyProgram(const Project &app) {
    require(app.paths("窗口").size() == 1, "模板窗口数量");
    auto win = json(app.files.value(app.paths("窗口").first()));
    auto widgets = win["组件"].toArray();
    require(win["标题"] == "完成" && widgets.size() == 2 && widgets.at(0).toObject()["标题"] == "新标题" &&
                widgets.at(1).toObject()["名称"] == "按钮3",
            "向导更新窗口和组件");
    auto lines = app.files.value(app.paths("源码").first());
    require(lines.contains("_按钮3_被单击") && !lines.contains("辅助") && lines.count("次数") >= 6 &&
                !lines.contains("计数") && lines.contains("测试文本") && !lines.contains("禁用") &&
                lines.contains("注释") && !lines.contains("标签1.高度") && !lines.contains('$') &&
                lines.contains("42"),
            "向导标记、条件、变量或复制程序段错误\n" + utf8(lines));
    for (auto entry : app.index["原格式"].toObject()["段序"].toArray()) {
        auto record = entry.toObject();
        if (record["段"] != 1)
            continue;
        wire::Reader info(wire::bytes(record["内容"]));
        require(info.text() == "示例甲" && info.text().endsWith("程序备注") && info.text() == "测试作者",
                "向导写入程序信息");
        for (int i = 3; i < 10; ++i)
            info.blob();
        require(info.u32() == 3 && info.u32() == 7, "向导设置主次版本");
        return;
    }
    fail("向导输出缺少程序信息");
}
} // namespace

void ewizardTests() {
    auto api = nativeLibrary("ewizard");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size() == 18, "易向导源码支持库缺少入口");
    const Str sdkFile = "installed/e/lib/ewizard.fne";
    if (QFileInfo::exists(sdkFile)) {
        auto sdk = Library::fromFile(sdkFile);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.types == sdk.types && api.enums == sdk.enums && api.enumOrder == sdk.enumOrder,
                "易向导原版枚举和成员编号");
        for (int id = 0; id < 16; ++id) {
            auto a = api.signatures.value(id), b = sdk.signatures.value(id);
            require(api.commands.value(id) == sdk.commands.value(id) && a.english == b.english &&
                        a.args == b.args && a.result == b.result && a.defaults == b.defaults,
                    "易向导原版命令 " + sdk.commands.value(id));
        }
    }
    // The original commands must remain exportable, including an omitted
    // generic argument. A standalone runner cannot merge into an IDE project.
    expectRun("ewizard", R"ecc(
定义模板变量 (“标志”)
修改程序 (#程序项类型.全局变量, “示例”, #程序项属性.数据类型, #程序项数据类型.文本型)
删除模板变量 (“标志”)
清除修改记录 ()
调试输出 (写出程序 ({1,2}) ≠ “”, 写出程序 ({1}, 假) ≠ “”)
返回 (0)
)ecc",
              "真 真\n");

    BuildDirectory temp;
    require(temp.isValid(), "无法创建应用程序向导测试目录");
    auto app = labelTemplate();
    auto source = temp.filePath("源 模板/输入.eproj");
    app.write(source);
    auto bytes = encodeLegacy(app, {});
    saveFile(temp.filePath("原模板.e"), bytes);
    saveFile(temp.filePath("红点.ico"), tinyIcon(127));
    auto bad = app;
    bad.files[bad.paths("源码").first()] += "\n' $如果(未结束)\n";
    bad.write(temp.filePath("不完整/模板.eproj"));
    auto missing = app;
    missing.files[missing.paths("源码").first()].replace(".版本 2", ".版本 2\n.支持库 未声明的本地扩展");
    missing.write(temp.filePath("未声明/模板.eproj"));
    auto extension = app;
    extension.files[extension.paths("源码").first()].replace(".版本 2", ".版本 2\n.支持库 iext");
    auto formFile = extension.paths("窗口").first();
    auto form = json(extension.files.value(formFile));
    auto widgets = form["组件"].toArray();
    widgets.append(Json{{"类型", "工具条"}, {"名称", "工具条1"}, {"宽度", 210}, {"高度", 28}});
    widgets.append(Json{{"类型", "状态条"}, {"名称", "状态条1"}, {"宽度", 350}, {"高度", 23}});
    form["组件"] = widgets;
    extension.files[formFile] = dump(form);
    saveFile(temp.filePath("扩展控件.e"), encodeLegacy(extension, {}));
    saveFile(temp.filePath("按钮数据.bin"), wire::dword(1) + wire::dword(~Id(0)) + char(4) + char(0) +
                                                wire::zstr("选项") + wire::zstr("提示"));
    saveFile(temp.filePath("栏目数据.bin"), wire::dword(1) + wire::dword(130) + wire::dword(0) +
                                                wire::dword(~Id(0)) + wire::zstr("已就绪") +
                                                wire::zstr("提示"));
    auto classes = Project::create("类模板", false);
    classes.files[classes.paths("源码").first()] = R"ecc(.版本 2
.程序集 主程序
.子程序 _启动子程序, 整数型
返回 (0)
.类 工具甲
.子程序 报表, 文本型, 公开
返回 (“甲”)
.类 工具乙
.子程序 报表, 文本型, 公开
返回 (“乙”)
)ecc";
    classes.write(temp.filePath("类模板/原工程.eproj"));

    auto test = Project::create("应用程序向导", false);
    Str code = R"ecc(.版本 2
.支持库 ewizard
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 根, 文本型
.局部变量 模板, 字节集
根 ＝ @根目录
模板 ＝ 读入文件 (根 ＋ “原模板.e”)
定义模板变量 (“启用”)
定义模板变量 (“输出”, “测试文本”)
定义模板变量 (“宽度”, 42)
删除标记程序 (“移除”)
删除标记程序 (“不用”)
置组件属性 (“_启动窗口.标题”, “完成”)
置组件属性 (“_启动窗口.标签1.标题”, “新标题”)
修改程序 (#程序项类型.子程序, “_按钮1_被单击”, #程序项属性.收缩, 真)
修改程序 (#程序项类型.窗口组件, “_启动窗口.按钮1”, #程序项属性.名称, “按钮3”)
复制程序段 (“_按钮3_被单击”, “乙”, “丙”)
删除程序段 (“_按钮3_被单击”, “去掉”)
置语句备注 (“_按钮3_被单击”, “甲”, “注释”)
修改程序 (#程序项类型.局部变量, “_按钮3_被单击.计数”, #程序项属性.名称, “次数”)
置程序信息 (“示例甲”, 1, “程序备注”, “3.7”, 读入文件 (根 ＋ “红点.ico”))
置作者信息 (“测试作者”)
置向导输出路径 (根 ＋ “生成.e”)
调试输出 (写出程序 (模板) ＝ “”)
置向导输出路径 (根 ＋ “生成.e”)
调试输出 (写出程序 (模板) ≠ “”)
置程序信息 (, , , , {})
置向导输出路径 (根 ＋ “清空图标.e”)
调试输出 (写出程序 (模板) ＝ “”)
复制程序 (#程序项类型.窗口组件, “标签1”, “复制项”)
删除程序 (#程序项类型.窗口组件, “标签2”)
置组件属性 (“_启动窗口.复制项.左边”, 61)
置组件属性 (“_启动窗口.复制项.禁止”, 真)
添加模块引用 (“仅登记.ec”)
添加模块引用 (“移除.ec”)
删除模块引用 (“移除.ec”)
置向导输出路径 (根 ＋ “新工程/新工程.eproj”)
调试输出 (写出工程模板 (根 ＋ “源 模板/输入.eproj”) ＝ “”)
置向导输出路径 (根 ＋ “源 模板/覆盖.eproj”)
调试输出 (写出程序 (模板) ≠ “”)
置向导输出路径 (根 ＋ “不可生成/错误.eproj”)
调试输出 (写出工程模板 (根 ＋ “不完整/模板.eproj”) ≠ “”)
置向导输出路径 (根 ＋ “无效.e”)
调试输出 (写出程序 ({1,2,3}) ≠ “”)
定义模板变量 (“启用”)
复制程序 (#程序项类型.窗口, “_启动窗口”, “副本”)
修改程序 (#程序项类型.窗口组件, “副本.标签1”, #程序项属性.名称, “副本标签”)
置向导输出路径 (根 ＋ “多窗口.e”)
调试输出 (写出程序 (模板) ＝ “”)
置向导输出路径 (根 ＋ “缺少声明.e”)
调试输出 (写出工程模板 (根 ＋ “未声明/模板.eproj”) ≠ “”)
定义模板变量 (“启用”)
置组件属性 (“_启动窗口.工具条1.顶边”, 24)
置组件属性 (“_启动窗口.工具条1.工具条按钮”, 读入文件 (根 ＋ “按钮数据.bin”))
置组件属性 (“_启动窗口.状态条1.项目”, 读入文件 (根 ＋ “栏目数据.bin”))
修改程序 (#程序项类型.窗口组件, “按钮1”, #程序项属性.名称, “新按钮”)
修改程序 (#程序项类型.子程序, “_按钮1_被单击”, #程序项属性.名称, “_新按钮_被单击”)
置向导输出路径 (根 ＋ “扩展结果.e”)
调试输出 (写出程序 (读入文件 (根 ＋ “扩展控件.e”)) ＝ “”)
修改程序 (#程序项类型.子程序, “工具甲.报表”, #程序项属性.收缩, 真)
修改程序 (#程序项类型.子程序, “工具甲.报表”, #程序项属性.名称, “查询”)
修改程序 (#程序项类型.程序集, “工具甲”, #程序项属性.名称, “新工具”)
修改程序 (#程序项类型.子程序, “_启动子程序”, #程序项属性.收缩, 真)
置向导输出路径 (根 ＋ “收缩/结果.eproj”)
调试输出 (写出工程模板 (根 ＋ “类模板/原工程.eproj”) ＝ “”)
修改程序 (#程序项类型.子程序, “新工具.查询”, #程序项属性.收缩, 假)
置向导输出路径 (根 ＋ “展开.e”)
调试输出 (写出工程模板 (根 ＋ “收缩/结果.eproj”) ＝ “”)
返回 (0)
)ecc";
    test.files[test.paths("源码").first()] =
        code.replace("@根目录", quote(QDir::fromNativeSeparators(temp.path()) + "/")).toUtf8();
    expectNative(test, Str("真\n").repeated(12));
    require(readFile(temp.filePath("原模板.e")) == bytes && Project::read(source).files == app.files,
            "输入模板必须保持不变");
    require(!QFileInfo::exists(temp.filePath("无效.e")) && !QFileInfo::exists(temp.filePath("不可生成")) &&
                !QFileInfo::exists(temp.filePath("源 模板/覆盖.eproj")) &&
                !QFileInfo::exists(temp.filePath("缺少声明.e")),
            "向导失败时不应残留输出");
    auto raw = readFile(temp.filePath("生成.e"));
    auto generated = decodeLegacy(raw, {});
    require(encodeLegacy(generated, {}) == raw, "向导输出 .e 无损往返");
    verifyProgram(generated);
    require(methodFlags(generated, "窗口程序集1", "_按钮3_被单击") == 0x30, "窗口事件改名后应保留收缩状态");
    auto folded = decodeLegacy(encodeLegacy(Project::read(temp.filePath("收缩/结果.eproj")), {}), {});
    auto expanded = decodeLegacy(readFile(temp.filePath("展开.e")), {});
    require(methodFlags(folded, "新工具", "查询") == 0x38 && methodFlags(folded, "工具乙", "报表") == 8 &&
                methodFlags(expanded, "新工具", "查询") == 8 &&
                methodFlags(expanded, "主程序", "_启动子程序") == 0x30,
            "收缩和展开只修改指定类的方法，必须保留公开标志和其它方法状态");
    verifyIcon(generated, tinyIcon(127));
    verifyIcon(decodeLegacy(readFile(temp.filePath("清空图标.e")), {}), {});
    auto windows = decodeLegacy(readFile(temp.filePath("多窗口.e")), {});
    auto files = windows.paths("源码");
    require(windows.paths("窗口").size() == 2 && files.size() == 2 &&
                windows.files.value(files.first()).contains("标签1.标题") &&
                windows.files.value(files.last()).contains("副本标签.标题"),
            "副本组件引用应与原窗口相互独立");
    auto copy = Project::read(temp.filePath("新工程/新工程.eproj"));
    auto win = json(copy.files.value(copy.paths("窗口").first()));
    auto controls = win["组件"].toArray();
    auto clone = controls.last().toObject();
    require(controls.size() == 2 && clone["名称"] == "复制项" && clone["左边"] == 61 &&
                clone["禁止"] == true,
            "复制组件、设置属性或清除模板变量失败");
    auto modules = copy.index["模块"].toArray();
    require(modules.size() == 1 && modules.first().toObject()["路径"] == "仅登记.ec",
            "模板模块引用只登记文件名");
    auto extended = decodeLegacy(readFile(temp.filePath("扩展结果.e")), {});
    auto items = json(extended.files.value(extended.paths("窗口").first()))["组件"].toArray();
    require(items.at(3).toObject()["顶边"] == 24 &&
                items.at(3).toObject()["工具条按钮"].toArray().at(0).toObject()["标题"] == "选项" &&
                items.at(4).toObject()["栏目"].toArray().at(0).toObject()["文本"] == "已就绪" &&
                extended.files.value(extended.paths("源码").first()).contains("_新按钮_被单击"),
            "工具条按钮、空状态条栏目与显式事件改名应一起保存");
}
} // namespace e::test
