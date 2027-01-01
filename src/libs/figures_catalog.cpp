#include "catalog.hpp"

namespace e::catalog {
Library figureWidgets() {
    Catalog c("Figures", "{A00037C3-C1F8-4ae7-A724-475B2314045E}", "自定义图形支持库", 2, 0, 120);
    constexpr Id iface = 6, figureType = 7;
    c.types << "图形窗口" << "图形" << Str{} << Str{} << Str{} << "图形操作接口" << "图形类型";
    c.typeEnglish = {{0, "FigureWindow"}, {1, "Figure"}, {5, "FigureInterface"}, {6, "FigureType"}};
    c.widgetTypes = {1, 2};
    auto property = [&](int owner, const char *name, const char *alias, const char *type = "整数型") {
        c.props[owner] << name;
        c.propTypes[owner] << type;
        c.memberEnglish[owner][name] = alias;
    };
    for (int i : {1, 2}) {
        property(i, "左边", "left");
        property(i, "顶边", "top");
        property(i, "宽度", "width");
        property(i, "高度", "height");
        property(i, "标记", "tag", "文本型");
        property(i, "可视", "visible", "逻辑型");
        property(i, "禁止", "disable", "逻辑型");
        property(i, "鼠标指针", "MousePointer", "字节集");
    }
    property(1, "文档属性", "DocProperties", "字节集");
    property(1, "文档索引", "DocIndex");
    property(1, "文档个数", "DocCount");
    property(1, "图形个数", "DocCount");
    property(1, "背景颜色", "BackColor");
    property(1, "边框", "Border");
    property(1, "允许滚动", "AllowScroll", "逻辑型");
    property(1, "显示比例", "Rate");
    property(1, "允许编辑", "AllowEdit", "逻辑型");
    property(1, "允许编辑文本", "AllowEditText", "逻辑型");
    property(1, "允许右键菜单", "AllowContextMenu", "逻辑型");
    property(2, "类型", "Kind");
    property(2, "基本属性", "Properties", "字节集");
    property(2, "底色", "BackColor");
    c.events[1] = QStringList{"图形鼠标位置被移动", "图形鼠标进入", "图形鼠标离开", "图形鼠标左键被单击",
                              "图形鼠标左键被放开"};
    for (const auto &event : c.events[1])
        c.eventSignatures[1][event] = {"", {"图形索引, 整数型"}};
    c.events[2] << Str{}; // The hidden slot occupies ordinal zero in the SDK.
    c.eventSignatures[2][Str{}] = {"", {"参数1, 文本型"}};

    auto method = [&](int op, const char *name, const char *alias, const char *symbol, Id result = 0,
                      std::initializer_list<Parameter> args = {}, const char *help = "") {
        c.method(op < 40 ? 1 : 2, op, name, symbol, result, args, op == 29 || op == 30, help);
        c.signatures[op].english = alias;
    };
    method(20, "加入文档", "AddDocument", nullptr, integer,
           {{"文档名称", string, optional}, {"文档索引", integer, optional}},
           "返回新增文档的索引，失败返回 -1。文档和图形的索引从 0 开始。");
    method(22, "删除文档", "DeleteDocument", nullptr, boolean, {{"欲删除的文档索引", integer}});
    method(25, "取操作接口", "GetFigureInterface", nullptr, iface, {{"图形索引", integer, 64}},
           "指定当前文档中的图形索引或索引数组。写入会更新所有指定图形，读取取第一个图形的属性。");
    method(26, "加入图形", "AddFigure", nullptr, integer, {{"图形类型", figureType, optional}},
           "默认为矩形。添加失败返回 -1。");
    method(27, "取实际宽度", "GetRealWidth", nullptr, integer, {}, "以 0.1 毫米为单位。");
    method(28, "取实际高度", "GetRealHeight", nullptr, integer, {}, "以 0.1 毫米为单位。");
    method(29, "取所有图形索引", "GetAllComIndex", nullptr, integer);
    method(30, "取选中图形索引", "GetPickedComIndex", nullptr, integer);
    method(39, "刷新显示", "UpdateWindow", nullptr);
    method(40, "取图形接口", "GetFigureInterface", nullptr, iface);
    method(41, "刷新显示", "UpdateWindow", nullptr);
    // The widgets return the source library's interface and use its enum.
    // Those names were needed to format the prototypes, but their actual
    // type definitions and member slots come from the bundled project.
    c.types[iface - 1].clear();
    c.types[figureType - 1].clear();
    // Each widget owns a block of twenty ordinals, including unused slots.
    for (int owner : {1, 2}) {
        c.members[owner].clear();
        for (int id = owner * 20; id < owner * 20 + 20; ++id) {
            if (c.commands[id].isEmpty())
                c.commands[id] = "???";
            c.members[owner].append(id);
        }
    }
    return c;
}

void addFigurePlatform(Catalog &c) {
    const Parameter figure{"实例", c.object("平台图形操作接口", "e_figure_graphics", 10)};
    constexpr Id in = optional | presence, out = optional | ref, any = 0x80000000, font = 0x10004;
    const Parameter x{"左边", integer, in}, y{"底边", integer, in}, w{"宽度", integer, in},
        h{"高度", integer, in};
    const Parameter left{"左边", integer, out}, top{"顶边", integer, out}, width{"宽度", integer, out},
        height{"高度", integer, out};
    c.command(2200, "平台图形刷新显示", "e_figure_refresh", 0, {figure});
    c.command(2201, "平台图形置位置和大小", "e_figure_set_mm", boolean, {figure, x, y, w, h});
    c.command(2202, "平台图形取位置和大小", "e_figure_get_mm", boolean, {figure, left, top, width, height});
    c.command(2203, "平台图形移动", "e_figure_set_px", boolean, {figure, x, y, w, h});
    c.command(2204, "平台图形取图形区域", "e_figure_get_px", boolean, {figure, left, top, width, height});
    c.command(2205, "平台图形置边线", "e_figure_set_line", boolean,
              {figure, {"线的类型", integer, in}, {"线的颜色", integer, in}, {"线的宽度", integer, in}});
    c.command(2206, "平台图形取边线", "e_figure_get_line", boolean,
              {figure, {"线的类型", integer, out}, {"线的颜色", integer, out}, {"线的宽度", integer, out}});
    c.command(2207, "平台图形置文本对齐方式", "e_figure_set_align", boolean,
              {figure, {"水平对齐方式", integer, in}, {"垂直对齐方式", integer, in}});
    c.command(2208, "平台图形取文本对齐方式", "e_figure_get_align", boolean,
              {figure, {"水平对齐方式", integer, out}, {"垂直对齐方式", integer, out}});
    c.command(2209, "平台图形置文本", "e_figure_set_text", boolean, {figure, {"文本", string}});
    c.command(2210, "平台图形取文本", "e_figure_get_text", string, {figure});
    c.command(2211, "平台图形置文本字体", "e_figure_font", boolean,
              {figure, {"文字字体", font, optional}, {"文本颜色", integer, in}});
    c.command(2212, "平台图形置文本字体属性", "e_figure_set_font", boolean,
              {figure,
               {"字体名称", string, optional},
               {"字体大小", integer, in},
               {"文本颜色", integer, in},
               {"加粗", boolean, in},
               {"倾斜", boolean, in},
               {"下划线", boolean, in},
               {"删除线", boolean, in}});
    c.command(2213, "平台图形取文本字体属性", "e_figure_get_font", boolean,
              {figure,
               {"字体名称", string, out},
               {"字体大小", integer, out},
               {"文本颜色", integer, out},
               {"加粗", boolean, out},
               {"倾斜", boolean, out},
               {"下划线", boolean, out},
               {"删除线", boolean, out}});
    c.command(2214, "平台图形置旋转角度", "e_figure_set_angle", boolean, {figure, {"角度", integer, in}});
    c.command(2215, "平台图形取旋转角度", "e_figure_get_angle", boolean, {figure, {"角度", integer, out}});
    c.command(2216, "平台图形置阴影", "e_figure_set_shadow", boolean,
              {figure, {"阴影方向", integer, in}, {"阴影颜色", integer, in}, {"阴影宽度", integer, in}});
    c.command(2217, "平台图形取阴影", "e_figure_get_shadow", boolean,
              {figure, {"阴影方向", integer, out}, {"阴影颜色", integer, out}, {"阴影宽度", integer, out}});
    c.command(2218, "平台图形置填充风格", "e_figure_style", boolean, {figure, {"填充风格", integer, in}});
    c.command(2219, "平台图形置填充底纹类型", "e_figure_pattern", boolean,
              {figure, {"底纹类型", integer, in}});
    c.command(2220, "平台图形置填充色", "e_figure_color", boolean,
              {figure, {"填充色", integer, in}, {"底纹背景色", integer, in}});
    c.command(2221, "平台图形置填充图片", "e_figure_image", boolean,
              {figure, {"图片填充类型", integer, in}, {"图片文件名或图片数据", any, boxed | in}});
    c.command(2222, "平台图形取填充属性", "e_figure_get_fill", boolean,
              {figure,
               {"填充风格", integer, out},
               {"填充颜色", integer, out},
               {"底纹类型", integer, out},
               {"底纹背景颜色", integer, out},
               {"底图填充类型", integer, out}});
    c.command(2232, "平台图形置图形类型", "e_figure_set_type", boolean, {figure, {"类型", integer}});
    c.command(2233, "平台图形取图形类型", "e_figure_get_type", integer, {figure});
    c.command(2234, "平台图形置自定义图形", "e_figure_set_path", boolean, {figure, {"绘图数据", binary}});
    c.command(2235, "平台图形取绘图数据", "e_figure_get_path", binary, {figure});
    c.command(2239, "平台图形选中", "e_figure_select", 0, {figure});
    c.command(2240, "平台图形是否已选中", "e_figure_selected", boolean, {figure});
    c.command(2241, "平台图形复制", "e_figure_copy", 0, {figure});
    c.command(2242, "平台图形粘贴", "e_figure_paste", 0, {figure});
    c.command(2243, "平台图形删除", "e_figure_delete", 0, {figure});
    c.command(2244, "平台图形剪切", "e_figure_cut", 0, {figure});
    c.command(2245, "平台图形锁定", "e_figure_lock", 0, {figure});
    c.command(2246, "平台图形取消锁定", "e_figure_unlock", 0, {figure});
    c.command(2247, "平台图形调整层次", "e_figure_order", 0, {figure, {"欲调整到的层次", integer}});
    c.command(2248, "平台图形排列", "e_figure_align", 0, {figure, {"排列方式", integer}});
    c.command(2249, "平台图形微调", "e_figure_nudge", 0, {figure, {"调整方式", integer}});
    c.command(2250, "平台图形翻转", "e_figure_flip", 0, {figure, {"翻转方式", integer}});
    c.command(2251, "平台图形跳转", "e_figure_jump", 0, {figure});
    c.command(2252, "平台图形组合", "e_figure_group", 0, {figure});
    c.command(2253, "平台图形分解", "e_figure_ungroup", 0, {figure});
}
} // namespace e::catalog
