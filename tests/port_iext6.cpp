#include "port_test.hpp"

namespace e::test {
void iext6Tests() {
    auto api = nativeLibrary("iext6");
    require(api.widgetTypes.contains(1) && api.types.value(0) == "多功能条", "多功能条组件类型");
    const Str file = "installed/e/lib/iext6.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.props == sdk.props && api.memberEnglish == sdk.memberEnglish &&
                    api.typeEnglish == sdk.typeEnglish && api.events == sdk.events,
                "多功能条原版属性和事件编号");
        for (int i = 0; i < sdk.props[1].size(); ++i) {
            const auto key = sdk.props[1][i];
            require(api.propTypes[1].value(i) ==
                        (key.endsWith("图片组") ? "字节集" : sdk.propTypes[1].value(i)),
                    "多功能条属性类型 " + key);
        }
    }
    auto p = Project::create("iext6");
    const auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{{"名称", "多功能条1"},
                             {"类型", "多功能条"},
                             {"左边", 10},
                             {"顶边", 20},
                             {"宽度", 210},
                             {"高度", 22}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 iext6
.程序集 窗口程序集1
.程序集变量 改变次数, 整数型
.子程序 __启动窗口_创建完毕
多功能条1.类型 ＝ 2
调试输出 (多功能条1.类型, 多功能条1.显示百分比, 多功能条1.显示两端按钮, 多功能条1.允许用户调节)
多功能条1.最小位置 ＝ -10
多功能条1.最大位置 ＝ 40
多功能条1.位置 ＝ 9
多功能条1.位置 ＝ 9
调试输出 (多功能条1.最小位置, 多功能条1.最大位置, 多功能条1.位置, 改变次数)
多功能条1.位置 ＝ 50
多功能条1.最大位置 ＝ 30
调试输出 (多功能条1.位置, 改变次数)
多功能条1.类型 ＝ 1
多功能条1.风格 ＝ 3
多功能条1.方向 ＝ 1
多功能条1.行改变值 ＝ 3
多功能条1.页改变值 ＝ 20
调试输出 (多功能条1.显示两端按钮, 多功能条1.允许用户调节, 多功能条1.方向, 多功能条1.风格, 多功能条1.行改变值, 多功能条1.页改变值)
多功能条1.显示两端按钮 ＝ 假
多功能条1.后台图片组 ＝ {1,2,3}
多功能条1.前台图片组 ＝ {4,5}
多功能条1.中台图片组 ＝ 多功能条1.后台图片组
多功能条1.两端按钮图片组 ＝ {}
调试输出 (多功能条1.类型, 多功能条1.风格, 取字节集长度 (多功能条1.中台图片组), 取字节集长度 (多功能条1.前台图片组), 取字节集长度 (多功能条1.两端按钮图片组))
结束 ()
.子程序 _多功能条1_位置被改变
改变次数 ＝ 改变次数 ＋ 1
.子程序 _多功能条1_左按钮被单击, 逻辑型
返回 (假)
.子程序 _多功能条1_右按钮被单击, 逻辑型
返回 (真)
)ecc";
    expectProject(p, "2 真 假 假\n-10 40 9 1\n30 3\n真 真 1 3 3 20\n0 0 3 2 0\n");
}
} // namespace e::test
