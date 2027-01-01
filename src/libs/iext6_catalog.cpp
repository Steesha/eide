#include "catalog.hpp"

namespace e::catalog {
Library iext6Library() {
    Catalog c("iext6", "{E60056EA-07A8-4bf5-B6F0-DF05DE6FAE1F}", "扩展界面支持库六", 2, 0, 0);
    c.types << "多功能条";
    c.typeEnglish = {{0, "SuperBar"}};
    // Preserve the original SDK ordinals, including its reserved slots.
    auto property = [&](int owner, int slot, const char *name, const char *alias, const char *type) {
        while (c.props[owner].size() < slot) {
            c.props[owner] << QString{};
            c.propTypes[owner] << QString{};
        }
        c.props[owner] << name;
        c.propTypes[owner] << type;
        if (*alias)
            c.memberEnglish[owner][name] = alias;
    };
    c.widgetTypes.insert(1);
    property(1, 0, "左边", "left", "整数型");
    property(1, 1, "顶边", "top", "整数型");
    property(1, 2, "宽度", "width", "整数型");
    property(1, 3, "高度", "height", "整数型");
    property(1, 4, "标记", "tag", "文本型");
    property(1, 5, "可视", "visible", "逻辑型");
    property(1, 6, "禁止", "disable", "逻辑型");
    property(1, 7, "鼠标指针", "MousePointer", "字节集");
    property(1, 8, "类型", "Kind", "整数型");
    property(1, 9, "方向", "Direction", "整数型");
    property(1, 10, "风格", "Style", "整数型");
    property(1, 13, "页改变值", "PageChange", "整数型");
    property(1, 14, "行改变值", "LineChange", "整数型");
    property(1, 15, "最小位置", "MinValue", "整数型");
    property(1, 16, "最大位置", "MaxValue", "整数型");
    property(1, 17, "位置", "Value", "整数型");
    property(1, 18, "显示百分比", "ShowPercentText", "逻辑型");
    property(1, 19, "文本颜色", "TextColor", "整数型");
    property(1, 20, "字体", "Font", "字体");
    property(1, 21, "允许用户调节", "AllowUserAdjust", "逻辑型");
    property(1, 22, "允许拖动跟踪", "AllowTracking", "逻辑型");
    property(1, 23, "自动背景高度", "AutoBackHeight", "逻辑型");
    property(1, 33, "两端_", "Ends_", "文本型");
    property(1, 34, "显示两端按钮", "ShowEnds", "逻辑型");
    property(1, 35, "两端按钮图片组", "EndsImageList", "字节集");
    property(1, 38, "后台_", "BackGround_", "文本型");
    property(1, 39, "显示后台", "ShowBackGround", "逻辑型");
    property(1, 40, "后台图片组", "BgImageList", "字节集");
    property(1, 41, "后台图片显示方式", "BgImageDrawingStyle", "整数型");
    property(1, 42, "显示后台两端", "ShowBgEnds", "逻辑型");
    property(1, 44, "显示后台中间", "ShowBgCenter", "逻辑型");
    property(1, 45, "缩进后台两端", "IndentBgEnds", "逻辑型");
    property(1, 48, "前台_", "ForeGround_", "文本型");
    property(1, 49, "显示前台", "ShowForeGround", "逻辑型");
    property(1, 50, "前台图片组", "FgImageList", "字节集");
    property(1, 51, "前台图片显示方式", "FgImageDrawingStyle", "整数型");
    property(1, 52, "显示前台两端", "ShowFgEnds", "逻辑型");
    property(1, 54, "显示前台中间", "ShowFgCenter", "逻辑型");
    property(1, 58, "中台_", "CenterGround_", "文本型");
    property(1, 59, "显示中台", "ShowCenterGround", "逻辑型");
    property(1, 60, "中台图片组", "CgImageList", "字节集");
    property(1, 61, "中台图片显示方式", "CgImageDrawingStyle", "整数型");
    property(1, 62, "显示中台两端", "ShowCgEnds", "逻辑型");
    property(1, 64, "显示中台中间", "ShowCgCenter", "逻辑型");
    property(1, 65, "自动伸缩中台", "AutoStretchCg", "逻辑型");
    property(1, 67, "", "", "");
    c.events[1] = QStringList{"位置被改变", "左按钮被单击", "右按钮被单击"};
    c.eventSignatures[1]["右按钮被单击"] = {"逻辑型", {}};
    c.eventSignatures[1]["左按钮被单击"] = {"逻辑型", {}};

    return c;
}
} // namespace e::catalog
