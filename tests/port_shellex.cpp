#include "port_test.hpp"

namespace e::test {
void shellexTests() {
    auto api = nativeLibrary("shellEx");
    require(!api.sourceProject.isEmpty() && api.commands.value(14) == "取拖放文件名" &&
                api.extensionCommands.contains("取拖放文件名") && api.signatures.value(8).variadic,
            "扩展功能支持库的文件投递接口");
    for (int i : {9, 12, 13})
        require(!api.nativeSymbols.contains(i), "扩展功能保留命令编号 " + Str::number(i));
    const Str file = "installed/e/lib/shellEx.fne";
    if (QFileInfo::exists(file)) {
        const auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor,
                "扩展功能支持库版本");
        for (int i : {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11}) {
            auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(api.commands.value(i) == sdk.commands.value(i) && a.result == b.result &&
                        a.args == b.args && a.english == b.english && a.defaults == b.defaults &&
                        a.variadic == b.variadic,
                    "扩展功能原版方法 " + sdk.commands.value(i));
        }
    }
    auto p = Project::create("shellEx");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{
        Json{{"名称", "标签1"}, {"类型", "标签"}, {"左边", 10}, {"顶边", 10}, {"宽度", 120}, {"高度", 20}},
        Json{{"名称", "按钮1"}, {"类型", "按钮"}, {"左边", 10}, {"顶边", 50}, {"宽度", 90}, {"高度", 24}},
        Json{{"名称", "按钮2"}, {"类型", "按钮"}, {"左边", 120}, {"顶边", 50}, {"宽度", 90}, {"高度", 24}}};
    p.files[path] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 shellEx
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 窗, 整数型
.局部变量 标, 整数型
.局部变量 甲, 整数型
.局部变量 乙, 整数型
.局部变量 键, 整数型
.局部变量 字, 字体
窗 ＝ _启动窗口.取窗口句柄 ()
标 ＝ 标签1.取窗口句柄 ()
甲 ＝ 按钮1.取窗口句柄 ()
乙 ＝ 按钮2.取窗口句柄 ()
调试输出 (添加提示 (0, “无效”, , 假), 添加提示 (甲, “第一行” ＋ #换行符 ＋ “第二行”, 真, 假), 添加提示 (乙, “提示”, , 真))
置提示底色 (取颜色值 (230, 248, 255))
置提示文本色 (-1)
置提示时间 (-1)
置提示图标 (1, “标题”)
置提示文本 (乙, “修改”)
字.字体名称 ＝ “宋体”
字.字体大小 ＝ 11
调试输出 (置提示字体 (窗, 字) ＞ 0, 置提示字体 (0, 字))
删除提示 (甲)
调试输出 (设置文件拖放 (标, 甲, 乙), 设置文件拖放 (标, 乙, 0), 设置文件拖放 (甲, 乙))
键 ＝ 注册热键 (窗, 标, , 115)
调试输出 (键 ＞ 0, 注册热键 (窗, 标, 0, 115), 注册热键 (窗, 标, 8, 115), 注册热键 (窗, 标, 1, -1))
调试输出 (撤销热键 (甲, 键), 撤销热键 (窗, 键), 撤销热键 (窗, 键))
键 ＝ 注册热键 (窗, 标, 5, 65)
调试输出 (键 ＞ 0, 撤销热键 (窗, 键))
结束 ()
.子程序 _标签1_反馈事件, 整数型
.参数 一, 整数型
.参数 二, 整数型
返回 (0)
)ecc";
    expectProject(p, "假 真 真\n真 0\n真 假 假\n真 0 0 0\n假 真 假\n真 真\n");
    source.replace("结束 ()", "调试输出 (取拖放文件名 (甲))\n结束 ()");
    compile(p, Output::Check);
    try {
        encodeLegacy(p, {});
    } catch (const Error &e) {
        require(e.message.contains("取拖放文件名"), "拖放扩展命令的旧格式导出诊断 " + e.message);
        return;
    }
    fail("旧格式不应导出只在源码支持库中新增的取拖放文件名");
}
} // namespace e::test
