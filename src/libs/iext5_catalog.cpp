#include "catalog.hpp"

namespace e::catalog {
Library iext5Library() {
    Catalog c("iext5", "{E5000198-4471-40e2-92BC-D0BA075BDBB2}", "扩展界面支持库五", 2, 0, 60);
    c.types << "气球提示框" << "简单超文本框";
    c.typeEnglish = {{0, "Q_tip"}, {1, "SimpleHtml"}};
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
    property(1, 8, "基本属性", "Properties", "字节集");
    property(1, 9, "字体", "Font", "字体");
    property(1, 11, "背景_", "BackGround_", "字节集");
    property(1, 12, "背景颜色(无用)", "BackColor", "整数型");
    property(1, 13, "背景颜色一", "BackColor1", "整数型");
    property(1, 14, "背景颜色二", "BackColor2", "整数型");
    property(1, 15, "背景颜色三", "BackColor3", "整数型");
    property(1, 16, "背景效果", "BgEffect", "整数型");
    property(1, 17, "粒度值", "Granularity", "整数型");
    property(1, 18, "手柄方位", "Direction", "整数型");
    property(1, 19, "透明度", "Transparency", "整数型");
    property(1, 22, "图标图片组", "IconImageList", "字节集");
    property(1, 23, "图片图片组", "PicImageList", "字节集");
    property(1, 26, "层叠样式表", "CSS", "字节集");
    property(1, 29, "风格_", "Style_", "字节集");
    property(1, 30, "带手柄", "Anchor", "逻辑型");
    property(1, 31, "阴影", "Shadow", "逻辑型");
    property(1, 32, "圆角", "Round", "逻辑型");
    property(1, 33, "文本垂直居中", "TextVCenter", "逻辑型");
    property(1, 34, "文本底对齐", "TextBottom", "逻辑型");
    property(1, 35, "图标垂直居中", "IconVCenter", "逻辑型");
    property(1, 36, "图标底对齐", "IconBottom", "逻辑型");
    property(1, 37, "窗口未激活时显示", "ShowInactive", "逻辑型");
    property(1, 38, "组件被禁止时显示", "ShowDisable", "逻辑型");
    property(1, 41, "行为_", "Behaviour_", "字节集");
    property(1, 42, "可多次显示", "AllowMutipleShow", "逻辑型");
    property(1, 43, "跟随鼠标", "MouseTracking", "逻辑型");
    property(1, 44, "鼠标离开时隐藏", "HideWhenMouseLeave", "逻辑型");
    property(1, 45, "鼠标悬停时隐藏", "HideWhenMouseHover", "逻辑型");
    property(1, 46, "禁止自动隐藏", "DisableAutoShow", "逻辑型");
    property(1, 49, "尺寸_", "Sizes_", "字节集");
    property(1, 50, "圆角横向尺寸", "RoundCX", "整数型");
    property(1, 51, "圆角纵向尺寸", "RoundCY", "整数型");
    property(1, 52, "水平边距", "MarginCX", "整数型");
    property(1, 53, "垂直边距", "MarginCY", "整数型");
    property(1, 54, "手柄宽度", "AnchorCX", "整数型");
    property(1, 55, "手柄高度", "AnchorCX", "整数型");
    property(1, 56, "手柄边距", "AnchorMargin", "整数型");
    property(1, 57, "手柄水平偏移量", "AnchorOffsetX", "整数型");
    property(1, 58, "手柄垂直偏移量", "AnchorOffsetY", "整数型");
    property(1, 59, "延时_", "TimeDelay_", "字节集");
    property(1, 60, "显示前延时", "BeforeShowDelay", "整数型");
    property(1, 61, "自动停留时间", "AutoStayDelay", "整数型");
    property(1, 62, "淡入时间", "FadeInDelay", "整数型");
    property(1, 63, "淡出时间", "FadeOutDelay", "整数型");
    property(1, 65, "边线_", "BorderLine_", "字节集");
    property(1, 66, "边线颜色", "BorderLineColor", "整数型");
    property(1, 67, "水平边线宽度", "HBorderLineWidth", "整数型");
    property(1, 68, "垂直边线宽度", "VBorderLineWidth", "整数型");
    property(1, 69, "阴影_", "Shadow_", "字节集");
    property(1, 70, "阴影是否渐变", "ShadowIsGradient", "逻辑型");
    property(1, 71, "阴影灰度", "ShadowDarkenPercent", "整数型");
    property(1, 72, "阴影水平偏移量", "ShadowOffsetX", "整数型");
    property(1, 73, "阴影垂直偏移量", "ShadowOffsetY", "整数型");
    property(1, 74, "阴影水平深度", "ShadowDepthX", "整数型");
    property(1, 75, "阴影垂直深度", "ShadowDepthY", "整数型");
    property(1, 78, "", "", "");
    c.events[1] = QStringList{"自定义超链接被单击", "提示框即将弹出", "提示框即将隐藏"};
    c.eventSignatures[1]["提示框即将弹出"] = {"逻辑型",
                                              {"窗口组件句柄, 整数型", "手柄横向坐标, 整数型, 参考",
                                               "手柄纵向坐标, 整数型, 参考", "提示文本, 文本型, 参考"}};
    c.eventSignatures[1]["自定义超链接被单击"] = {"", {"标识文本, 文本型"}};

    c.widgetTypes.insert(2);
    property(2, 0, "左边", "left", "整数型");
    property(2, 1, "顶边", "top", "整数型");
    property(2, 2, "宽度", "width", "整数型");
    property(2, 3, "高度", "height", "整数型");
    property(2, 4, "标记", "tag", "文本型");
    property(2, 5, "可视", "visible", "逻辑型");
    property(2, 6, "禁止", "disable", "逻辑型");
    property(2, 7, "鼠标指针", "MousePointer", "字节集");
    property(2, 10, "边框", "", "整数型");
    property(2, 14, "超文本", "HTML", "字节集");
    property(2, 15, "层叠样式表", "CSS", "字节集");
    property(2, 16, "根路径", "RootPath", "文本型");
    property(2, 19, "背景颜色", "BackColor", "整数型");
    property(2, 20, "背景颜色二", "BackColor2", "整数型");
    property(2, 21, "背景颜色三", "BackColor3", "整数型");
    property(2, 22, "背景效果", "BgEffect", "整数型");
    property(2, 23, "透明度", "Transparency", "整数型");
    property(2, 24, "", "", "整数型");
    property(2, 25, "", "", "整数型");
    property(2, 26, "图标图片组", "IconImageList", "字节集");
    property(2, 27, "图片图片组", "PicImageList", "字节集");
    property(2, 28, "", "", "整数型");
    property(2, 29, "", "", "整数型");
    property(2, 30, "", "", "整数型");
    property(2, 31, "", "", "整数型");
    property(2, 32, "", "", "字节集");
    c.events[2] = QStringList{"自定义超链接被单击"};
    c.eventSignatures[2]["自定义超链接被单击"] = {"", {"标识文本, 文本型"}};

    constexpr Id widget = 0x80000000;
    Parameter tip{"提示文本", string}, icon{"图标索引", integer, 1, -1};
    c.method(1, 20, "关联组件", nullptr, boolean,
             {{"窗口组件", widget},
              tip,
              icon,
              {"热点区域横坐标", integer, optional},
              {"热点区域纵坐标", integer, optional},
              {"热点区域宽度", integer, optional},
              {"热点区域高度", integer, optional}},
             false, "关联组件的全部或局部区域。图标索引从 0 开始，-1 表示无图标。");
    c.method(1, 21, "关联工具条", nullptr, boolean, {{"工具条", widget}}, false,
             "使用工具条各按钮的动态提示。");
    c.method(1, 24, "批量关联组件", nullptr, boolean, {{"窗口组件", widget, 64}}, false,
             "在提示框即将弹出事件中为各组件提供提示文本。");
    c.method(1, 26, "弹出提示框", nullptr, boolean,
             {{"横向坐标", integer}, {"纵向坐标", integer}, tip, icon, {"自动关闭", boolean, optional}},
             false, "在指定屏幕坐标显示提示。默认单击鼠标或按键关闭。");
    c.signatures[20].english = "AssociateWindow";
    c.signatures[21].english = "AssociateToolBar";
    c.signatures[24].english = "AssociateWindows";
    c.signatures[24].variadic = true;
    c.signatures[24].abi->flags |= 32;
    c.signatures[26].english = "ShowTooltip";
    return c;
}
} // namespace e::catalog
