#include "port_test.hpp"

namespace e::test {
void extmenuTests() {
    const auto api = nativeLibrary("ExtMenu");
    require(api.widgetTypes.contains(1) && api.events.value(1).size() == 2, "超级菜单组件");
    const Str original = "installed/e/lib/ExtMenu.fne";
    if (QFileInfo::exists(original)) {
        auto sdk = Library::fromFile(original);
        require(api.types == sdk.types && api.props == sdk.props && api.propTypes == sdk.propTypes &&
                    api.memberEnglish == sdk.memberEnglish && api.commands == sdk.commands &&
                    api.members == sdk.members,
                "超级菜单原版属性和命令");
        for (const auto &op : api.members.value(1))
            require(api.signatures[op].args == sdk.signatures[op].args &&
                        api.signatures[op].result == sdk.signatures[op].result,
                    "超级菜单参数 " + api.commands[op]);
    }
    auto p = Project::create("菜单样式");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    List items{Json{{"名称", "样式"},
                    {"类型", "超级菜单"},
                    {"宽度", 32},
                    {"高度", 32},
                    {"可视", false},
                    {"配色方案", 4},
                    {"菜单项图片索引", List{Json{{"菜单名", "打开菜单"}, {"图片索引", 3}}}}}};
    auto item = [&](Str name, Str text, int depth) {
        items << Json{{"名称", name}, {"类型", "菜单"}, {"标题", text}, {"层次", depth}};
    };
    item("文件菜单", "文件", 0);
    item("打开菜单", "打开", 1);
    item("导出菜单", "导出", 1);
    item("文本菜单", "文本", 2);
    item("帮助菜单", "帮助", 0);
    form["组件"] = items;
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 ExtMenu
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 表, 菜单, , "0"
.局部变量 索引, 字节集
置托盘图标 (, )
调试输出 (样式.配色方案, 样式.渐变条颜色1, 样式.底色, 取字节集长度 (样式.菜单项图片索引))
表 ＝ 样式.取子菜单 ()
调试输出 (取数组成员数 (表), 表 [1].标题, 表 [2].标题)
表 ＝ 样式.取子菜单 (文件菜单)
调试输出 (取数组成员数 (表), 表 [1].标题, 表 [2].标题)
表 [1].标题 ＝ “打开文件”
样式.置菜单项图片 (表 [1], 1)
索引 ＝ 样式.菜单项图片索引
样式.菜单项图片索引 ＝ 索引
样式.置菜单项图片 (打开菜单, 2)
样式.置侧条图片 (文件菜单, {}, 真)
调试输出 (打开菜单.标题, 取字节集长度 (样式.菜单项图片索引))
表 ＝ 样式.取子菜单 (导出菜单)
调试输出 (表 [1].标题)
表 ＝ 样式.取子菜单 (帮助菜单)
调试输出 (取数组成员数 (表))
样式.配色方案 ＝ 3
调试输出 (样式.点燃颜色, 样式.菜单条点燃颜色2)
样式.文本颜色 ＝ 123
调试输出 (样式.配色方案, 样式.文本颜色)
样式.菜单项字体.字体大小 ＝ 14
调试输出 (样式.菜单项字体.字体大小)
结束 ()
.子程序 __启动窗口_托盘事件
.参数 操作类型, 整数型
.如果真 (操作类型 ＝ #单击右键)
    弹出托盘菜单 (文件菜单)
.如果真结束
.子程序 _样式_被点燃
.参数 被点燃的菜单项, 菜单
调试输出 (被点燃的菜单项.标题)
.子程序 _样式_被关闭
调试输出 (“关闭”)
)ecc";
    expectProject(p, "4 16777215 16116991 10\n2 文件 帮助\n2 打开 导出\n打开文件 10\n文本\n0\n"
                     "11659735 10006936\n0 123\n14\n");
}
} // namespace e::test
