#include "catalog.hpp"

namespace e::catalog {
Library chartLibrary() {
    Catalog c("EChartBar", "9A3F84D7FDEB4a0486F2711D5104B7F7", "数据图表支持库", 2, 0, 3);
    c.types << "柱状图控件" << "饼形图控件" << "曲线图控件";
    c.typeEnglish = {{0, "BarChart"}, {1, "PieChart"}, {2, "LineChart"}};
    c.widgetTypes = {1, 2, 3};
    for (int owner = 1; owner <= 3; ++owner) {
        const bool pie = owner == 2;
        auto property = [&](const char *name, const char *alias, const char *type = "整数型") {
            c.props[owner] << name;
            c.propTypes[owner] << type;
            c.memberEnglish[owner][name] = alias;
        };
        // Keep the original property order and aliases (including duplicates).
        property("左边", "left");
        property("顶边", "top");
        property("宽度", "width");
        property("高度", "height");
        property("标记", "tag", "文本型");
        property("可视", "visible", "逻辑型");
        property("禁止", "disable", "逻辑型");
        property("鼠标指针", "MousePointer", "字节集");
        property("有无边框", "HaveBorder", "逻辑型");
        property("边框颜色", "BorderColor");
        property("背景颜色", "BackColor");
        property("背景图片", "BackPic", "字节集");
        property("拉伸底图", pie ? "StretchPic" : "IsStretch", "逻辑型");
        if (owner != 3)
            property("三维图形", "If3d", "逻辑型");
        if (pie)
            property("显示饼图边界线", "ShowBorderLine", "逻辑型");
        property("显示标题", "CaptionShow", "逻辑型");
        property("标题文字", "Caption", "文本型");
        property("标题字体", "Caption", "字体");
        property("标题颜色", "CaptionColor");
        if (pie) {
            property("单位", "Unit", "文本型");
            property("饼图立体厚度", "PieThick");
            property("表面长短轴比", "Piels");
        } else {
            property("X轴单位", "XUnit", "文本型");
            property("Y轴单位", "YUnit", "文本型");
            property("标注字体", "UnitFont", "字体");
            property("标注颜色", "UnitFontColor");
            property("Y轴最大值", "YMax");
            property("Y轴刻度数", "YUnitCount");
        }
        property("显示图例", pie ? "LegendShow" : "ShowLegend", "逻辑型");
        property("图例字体", "LegendFont", "字体");
        property(owner == 1 ? "图例文字颜色" : "图例字体颜色", pie ? "LegendStrColor" : "LegendFontColor");
        property("图例数量", "LegendCount");
        property("当前图例索引", "CurLegendIndex");
        property("当前图例文字", "LegendText", "文本型");
        property("当前图例颜色", "LegendColor");
        if (!pie) {
            property("X轴标注数量", "XMarkCount");
            property("当前X轴标注索引", "XMarkIndex");
            property("当前X轴标注文字", "LegendColor", "文本型");
        }
        property("当前数据值", "CurData", "双精度小数型");
        property("显示小数位", "ShowDot");
        if (!pie) {
            property("显示标注", "ShowValues", "逻辑型");
            property("提示文本", "TipText", "文本型");
        }
        c.method(owner, owner - 1, "打印", nullptr, 0,
                 {{"打印对象", 0x10021},
                  {"起始点横坐标", integer, optional},
                  {"起始点纵坐标", integer, optional},
                  {"图表宽度", integer, optional},
                  {"图表高度", integer, optional}},
                 false, "在已开始打印的打印机上按逻辑坐标输出图表，默认使用组件大小。");
        c.signatures[owner - 1].args[0] = "打印对象 打印机";
        c.signatures[owner - 1].english = owner == 1 ? "BarPrint" : pie ? "PiePrint" : "LinePrint";
    }
    return c;
}
} // namespace e::catalog
