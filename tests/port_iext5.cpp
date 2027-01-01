#include "port_test.hpp"

namespace e::test {
void iext5Tests() {
    auto api = nativeLibrary("iext5");
    require(api.widgetTypes.contains(1) && api.widgetTypes.contains(2) && api.signatures.size() == 4,
            "扩展界面支持库五组件和方法数量");
    const Str file = "installed/e/lib/iext5.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.props == sdk.props && api.memberEnglish == sdk.memberEnglish &&
                    api.typeEnglish == sdk.typeEnglish && api.events == sdk.events,
                "扩展界面支持库五原版属性和事件编号");
        for (int owner : {1, 2}) {
            for (int i = 0; i < sdk.props[owner].size(); ++i) {
                const auto key = sdk.props[owner][i];
                require(api.propTypes[owner].value(i) ==
                            (key.endsWith("图片组") ? "字节集" : sdk.propTypes[owner].value(i)),
                        "扩展界面支持库五属性类型 " + key);
            }
            for (auto event : sdk.events[owner]) {
                auto a = api.eventSignatures[owner].value(event),
                     b = sdk.eventSignatures[owner].value(event);
                require(a.result == b.result && a.args == b.args, "扩展界面支持库五事件原型 " + event);
            }
        }
        for (int id : {20, 21, 24, 26}) {
            auto a = api.signatures.value(id), b = sdk.signatures.value(id);
            require(api.commands.value(id) == sdk.commands.value(id) && a.result == b.result &&
                        a.args == b.args && a.english == b.english && a.defaults == b.defaults &&
                        a.variadic == b.variadic,
                    "气球提示框原版命令 " + sdk.commands.value(id));
        }
    }
    auto p = Project::create("iext5");
    const auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{
        Json{{"名称", "提示1"},
             {"类型", "气球提示框"},
             {"左边", 0},
             {"顶边", 0},
             {"宽度", 24},
             {"高度", 24},
             {"可视", false}},
        Json{{"名称", "网页1"},
             {"类型", "简单超文本框"},
             {"左边", 10},
             {"顶边", 60},
             {"宽度", 240},
             {"高度", 100}},
        Json{{"名称", "按钮1"}, {"类型", "按钮"}, {"左边", 8}, {"顶边", 12}, {"宽度", 60}, {"高度", 24}},
        Json{{"名称", "按钮2"}, {"类型", "按钮"}, {"左边", 80}, {"顶边", 12}, {"宽度", 60}, {"高度", 24}},
        Json{{"名称", "工具条1"},
             {"类型", "工具条"},
             {"左边", 160},
             {"顶边", 12},
             {"宽度", 80},
             {"高度", 24}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 iext
.支持库 iext5
.程序集 窗口程序集1
.程序集变量 提示次数, 整数型
.程序集变量 隐藏次数, 整数型
.子程序 __启动窗口_创建完毕
网页1.超文本 ＝ 到字节集 (“<b>易语言</b>”)
网页1.层叠样式表 ＝ 到字节集 (“b{color:red}”)
网页1.根路径 ＝ “.”
网页1.边框 ＝ 5
网页1.透明度 ＝ 120
调试输出 (到文本 (网页1.超文本), 到文本 (网页1.层叠样式表), 网页1.根路径, 网页1.边框, 网页1.透明度)
提示1.图标图片组 ＝ {1,2}
提示1.图片图片组 ＝ {3,4,5}
提示1.层叠样式表 ＝ 网页1.层叠样式表
提示1.手柄方位 ＝ 6
提示1.跟随鼠标 ＝ 真
提示1.背景颜色一 ＝ 123
调试输出 (取字节集长度 (提示1.图标图片组), 取字节集长度 (提示1.图片图片组), 到文本 (提示1.层叠样式表), 提示1.手柄方位, 提示1.跟随鼠标, 提示1.背景颜色一)
调试输出 (提示1.关联组件 (按钮1, “热点”, , 0, 0, 20, 20), 提示1.关联工具条 (工具条1), 提示1.关联工具条 (按钮2))
调试输出 (提示1.批量关联组件 (按钮1, 按钮2, 网页1), 提示1.关联组件 (按钮2, “提示”))
调试输出 (提示1.弹出提示框 (10, 15, “允许”, -1, 假), 提示次数, 到文本 (网页1.超文本))
调试输出 (提示1.弹出提示框 (12, 15, “取消”), 提示次数, 隐藏次数)
调试输出 (提示1.弹出提示框 (13, 15, “清空”), 提示次数, 隐藏次数)
结束 ()
.子程序 _提示1_提示框即将弹出, 逻辑型
.参数 组件句柄, 整数型
.参数 横坐标, 整数型, 参考
.参数 纵坐标, 整数型, 参考
.参数 内容, 文本型, 参考
提示次数 ＝ 提示次数 ＋ 1
.如果真 (内容 ＝ “取消”)
    返回 (假)
.如果真结束
.如果真 (内容 ＝ “清空”)
    内容 ＝ “”
    返回 (真)
.如果真结束
横坐标 ＝ 横坐标 ＋ 1
纵坐标 ＝ 纵坐标 ＋ 2
内容 ＝ 内容 ＋ 到文本 (横坐标) ＋ “,” ＋ 到文本 (纵坐标)
网页1.超文本 ＝ 到字节集 (内容)
返回 (真)
.子程序 _提示1_提示框即将隐藏
隐藏次数 ＝ 隐藏次数 ＋ 1
.子程序 _网页1_自定义超链接被单击
.参数 标识文本, 文本型
网页1.根路径 ＝ 标识文本
)ecc";
    expectProject(p, "<b>易语言</b> b{color:red} . 5 100\n2 3 b{color:red} 6 真 123\n真 真 假\n真 真\n"
                     "真 1 允许11,17\n假 2 1\n假 3 1\n");
}
} // namespace e::test
