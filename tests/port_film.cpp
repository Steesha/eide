#include "port_test.hpp"
#include "port_frames.hpp"

namespace e::test {
void filmTests() {
    auto lib = nativeLibrary("iext2");
    require(lib.widgetTypes.contains(2) && lib.props.value(2).size() == 17 &&
                lib.props.value(2).value(15) == "当前帧",
            "高级影像框控件及帧属性");
    auto p = Project::create("高级影像框");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{
        {"名称", "影像1"}, {"类型", "高级影像框"}, {"左边", 10}, {"顶边", 10}, {"宽度", 36}, {"高度", 36}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = Str(R"ecc(.版本 2
.支持库 iext2
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
写到文件 (“双色.avi”, %1)
影像1.播放 ＝ 1
影像1.播放位置 ＝ 1
影像1.播放速度 ＝ 2
影像1.仅播放一次 ＝ 真
影像1.背景颜色 ＝ 255
影像1.透明颜色 ＝ 65280
影像1.影像文件名 ＝ “双色.avi”
调试输出 (影像1.影像文件名, 影像1.全部帧数, 影像1.当前帧, 影像1.播放, 影像1.播放位置, 影像1.播放速度)
调试输出 (影像1.背景颜色, 影像1.透明颜色, 影像1.仅播放一次)
影像1.当前帧 ＝ 2
调试输出 (影像1.当前帧)
影像1.当前帧 ＝ 0
调试输出 (影像1.当前帧)
影像1.播放 ＝ 0
调试输出 (影像1.播放)
影像1.播放 ＝ 2
调试输出 (影像1.播放)
影像1.播放 ＝ 3
调试输出 (影像1.播放)
影像1.播放 ＝ 1
调试输出 (影像1.播放, 影像1.当前帧)
影像1.播放位置 ＝ 2
调试输出 (影像1.宽度, 影像1.高度)
影像1.影像文件名 ＝ “”
调试输出 (影像1.全部帧数)
结束 ()
)ecc")
                                           .arg(solidFrames())
                                           .toUtf8();
    expectProject(p, "双色.avi 2 1 1 1 2\n255 65280 真\n2\n2\n0\n1\n0\n1 1\n2 2\n0\n");
}
} // namespace e::test
