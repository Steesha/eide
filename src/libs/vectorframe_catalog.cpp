#include "catalog.hpp"

namespace e::catalog {
Library vectorframeWidgets() {
    Catalog c("EVectorAFrame", "730FA7B73AAB409a8554F9553CF2DD87", "矢量动画框", 2, 0, 125);
    c.types << "矢量动画框" << "精灵" << "帧" << "层" << "矢量图形" << "矢量编辑框" << "矢量按钮"
            << "矢量声音" << "矢量组件类型";
    c.typeEnglish = {{0, "VectorAnimationFrame"},
                     {1, "Sprite"},
                     {2, "Frame"},
                     {3, "Layer"},
                     {4, "Shape"},
                     {5, "EditText"},
                     {6, "Button"},
                     {7, "Sound"},
                     {8, "VectorElementType"}};
    c.widgetTypes.insert(1);
    auto property = [&](const char *name, const char *alias, const char *type = "整数型") {
        c.props[1] << name;
        c.propTypes[1] << type;
        c.memberEnglish[1][name] = alias;
    };
    property("左边", "left");
    property("顶边", "top");
    property("宽度", "width");
    property("高度", "height");
    property("标记", "tag", "文本型");
    property("可视", "visible", "逻辑型");
    property("禁止", "disable", "逻辑型");
    property("鼠标指针", "MousePointer", "字节集");
    property("动画文件名", "AnimationData", "文本型");
    property("时钟周期", "TimerCycle");

    auto event = [&](const char *name, const QStringList &args) {
        c.events[1] << name;
        c.eventSignatures[1].insert(name, {"逻辑型", args});
    };
    QStringList mouse{"横向位置, 整数型",           "纵向位置, 整数型",     "功能键状态, 整数型",
                      "矢量组件类型, 矢量组件类型", "矢量组件索引, 整数型", "矢量组件名称, 文本型"};
    event("组件鼠标左键被按下", mouse);
    event("组件鼠标左键被放开", mouse);
    event("组件鼠标左键被双击", mouse);
    event("组件鼠标右键被按下", mouse);
    event("组件鼠标右键被放开", mouse);
    event("组件鼠标滚轮被滚动", {"滚动距离, 整数型", "功能键状态, 整数型"});
    event("组件鼠标被移动", mouse);
    event("组件鼠标进入", mouse.mid(2));
    event("组件鼠标离开", mouse.mid(2));
    event("组件获得焦点", mouse.mid(3));
    event("组件失去焦点", mouse.mid(3));
    event("组件按下某键",
          {"键代码, 整数型", "功能键状态, 整数型", "矢量组件索引, 整数型", "矢量组件名称, 文本型"});
    event("组件放开某键",
          {"键代码, 整数型", "功能键状态, 整数型", "矢量组件索引, 整数型", "矢量组件名称, 文本型"});
    event("组件字符输入", {"字符代码, 整数型", "矢量组件索引, 整数型", "矢量组件名称, 文本型"});
    event("一帧被加载后", {"精灵索引, 整数型", "帧索引, 整数型"});
    constexpr Id any = 0x80000000;
    auto method = [&](int owner, int op, const char *name, const char *alias, const char *symbol,
                      Id result = 0, std::initializer_list<Parameter> args = {}, const char *help = "") {
        c.method(owner, op, name, symbol, result, args, false, help);
        c.signatures[op].english = alias;
    };
    method(1, 34, "取根精灵", "GetRootSprite", nullptr, 2);
    method(1, 35, "取精灵", "GetSprite", nullptr, 2, {{"标识", any}}, "可按实例名称或索引查找。");
    method(1, 36, "取图形", "GetShape", nullptr, 5, {{"标识", any}});
    method(1, 37, "取编辑框", "GetEditText", nullptr, 6, {{"标识", any}});
    method(1, 38, "取按钮", "GetButton", nullptr, 7, {{"标识", any}});
    method(1, 39, "取声音", "GetSound", nullptr, 8, {{"索引", integer}});
    method(1, 40, "置动画数据", "SetAnimationData", nullptr, boolean, {{"动画数据", binary}},
           "从 EVA 或无脚本 SWF 载入动画。");
    method(1, 41, "复制组件", "CopyElement", nullptr, integer,
           {{"矢量组件", any, objectArgument},
            {"精灵索引", integer, optional},
            {"帧索引", integer, optional},
            {"层索引", integer, optional}},
           "目标精灵默认为根精灵，帧和层默认为 0。返回复制后的组件索引。");
    method(1, 42, "删除组件", "DeleteElement", nullptr, boolean,
           {{"标识", any},
            {"精灵索引", integer, optional},
            {"帧索引", integer, optional},
            {"层索引", integer, optional}},
           "省略精灵、帧或层索引时，查找范围为其全部成员。");
    method(1, 43, "改变层次", "ZOrder", nullptr, boolean,
           {{"标识", any},
            {"精灵索引", integer, optional},
            {"帧索引", integer, optional},
            {"欲调整到的层次", integer, optional}},
           "1 移到顶层，2 上移一层，3 下移一层，4 移到底层。");
    c.group[39] = 0;
    for (int i = 1; i < c.types.size(); ++i)
        c.types[i].clear();
    return c;
}

void addVectorFramePlatform(Catalog &c) {
    constexpr Id single = 0x80000501;
    const Id sprite = c.object("平台矢量精灵", "e_vec_sprite", 1);
    const Id frame = c.object("平台矢量帧", "e_vec_frame");
    const Id layer = c.object("平台矢量层", "e_vec_layer");
    const Id shape = c.object("平台矢量图形", "e_vec_shape", 1);
    const Id edit = c.object("平台矢量编辑框", "e_vec_edit", 1);
    const Id button = c.object("平台矢量按钮", "e_vec_button", 1);
    const Id sound = c.object("平台矢量声音", "e_vec_sound", 1);
    // The shared methods borrow the same Handle for any of these receivers.
    for (Id id : {sprite, shape, edit, button, sound})
        c.objectFamilies[c.types.at(id - 1)] = "矢量元件";
    c.command(2300, "平台转换为易动画", "e_vec_convert", string,
              {{"源数据", binary}, {"目的数据", binary, ref}});
    c.command(2301, "平台矢量元件取索引", "e_vec_get_id", integer, {{"实例", sprite}});
    c.command(2302, "平台矢量元件取名称", "e_vec_get_name", string, {{"实例", sprite}});
    c.command(2303, "平台矢量元件置名称", "e_vec_set_name", boolean, {{"实例", sprite}, {"名称", string}});
    c.command(2304, "平台矢量元件取横向位置", "e_vec_get_x", integer, {{"实例", sprite}});
    c.command(2305, "平台矢量元件置横向位置", "e_vec_set_x", boolean,
              {{"实例", sprite}, {"横向位置", integer}, {"是否重画", boolean}});
    c.command(2306, "平台矢量元件取纵向位置", "e_vec_get_y", integer, {{"实例", sprite}});
    c.command(2307, "平台矢量元件置纵向位置", "e_vec_set_y", boolean,
              {{"实例", sprite}, {"纵向位置", integer}, {"是否重画", boolean}});
    c.command(2308, "平台矢量元件取宽度", "e_vec_get_width", integer, {{"实例", sprite}});
    c.command(2309, "平台矢量元件置宽度", "e_vec_set_width", boolean,
              {{"实例", sprite}, {"宽度", integer}, {"是否重画", boolean}});
    c.command(2310, "平台矢量元件取高度", "e_vec_get_height", integer, {{"实例", sprite}});
    c.command(2311, "平台矢量元件置高度", "e_vec_set_height", boolean,
              {{"实例", sprite}, {"高度", integer}, {"是否重画", boolean}});
    c.command(2312, "平台矢量元件取是否可视", "e_vec_get_visible", boolean, {{"实例", sprite}});
    c.command(2313, "平台矢量元件置可视", "e_vec_set_visible", boolean,
              {{"实例", sprite}, {"是否可视", boolean}, {"是否重画", boolean}});
    c.command(2314, "平台矢量元件取横向缩放比例", "e_vec_get_x_scale", integer, {{"实例", sprite}});
    c.command(2315, "平台矢量元件置横向缩放比例", "e_vec_set_x_scale", boolean,
              {{"实例", sprite}, {"横向缩放比例", integer}, {"是否重画", boolean}});
    c.command(2316, "平台矢量元件取纵向缩放比例", "e_vec_get_y_scale", integer, {{"实例", sprite}});
    c.command(2317, "平台矢量元件置纵向缩放比例", "e_vec_set_y_scale", boolean,
              {{"实例", sprite}, {"纵向缩放比例", integer}, {"是否重画", boolean}});
    c.command(2318, "平台矢量元件取旋转角度", "e_vec_get_rotate", single, {{"实例", sprite}});
    c.command(2319, "平台矢量元件置旋转角度", "e_vec_set_rotate", boolean,
              {{"实例", sprite}, {"旋转角度", single}, {"是否重画", boolean}});
    c.command(2320, "平台矢量元件取透明度", "e_vec_get_alpha", integer, {{"实例", sprite}});
    c.command(2321, "平台矢量元件置透明度", "e_vec_set_alpha", boolean,
              {{"实例", sprite}, {"透明度", integer}, {"是否重画", boolean}});
    c.command(2328, "平台矢量元件是否有效", "e_vec_is_valid", boolean, {{"实例", sprite}});
    c.command(2346, "平台矢量精灵取帧数", "e_vec_get_frame_count", integer, {{"实例", sprite}});
    c.command(2347, "平台矢量精灵是否根精灵", "e_vec_is_root_sprite", boolean, {{"实例", sprite}});
    c.command(2348, "平台矢量精灵播放", "e_vec_play", 0, {{"实例", sprite}});
    c.command(2349, "平台矢量精灵停止", "e_vec_stop", 0, {{"实例", sprite}});
    c.command(2350, "平台矢量精灵跳到帧", "e_vec_goto_one_frame", boolean,
              {{"实例", sprite}, {"索引", integer}});
    c.command(2351, "平台矢量精灵取当前帧索引", "e_vec_get_current_frame", integer, {{"实例", sprite}});
    c.command(2352, "平台矢量精灵取帧", "e_vec_get_frame", frame, {{"实例", sprite}, {"索引", integer}});
    c.command(2353, "平台矢量精灵取重复次数", "e_vec_get_repeat_count", integer, {{"实例", sprite}});
    c.command(2354, "平台矢量精灵置重复次数", "e_vec_set_repeat_count", 0,
              {{"实例", sprite}, {"次数", integer}});
    c.command(2355, "平台矢量精灵取播放速率", "e_vec_get_play_rate", integer, {{"实例", sprite}});
    c.command(2356, "平台矢量精灵置播放速率", "e_vec_set_play_rate", 0,
              {{"实例", sprite}, {"速率", integer}});
    c.command(2357, "平台矢量精灵是否正在播放", "e_vec_is_playing", boolean, {{"实例", sprite}});
    c.command(2362, "平台矢量帧取层数", "e_vec_get_layer_count", integer, {{"实例", frame}});
    c.command(2363, "平台矢量帧取层", "e_vec_get_layer", layer, {{"实例", frame}, {"索引", integer}});
    c.command(2369, "平台矢量层取元素数", "e_vec_get_vector_element_count", integer, {{"实例", layer}});
    c.command(2370, "平台矢量层取深度", "e_vec_get_depth", integer, {{"实例", layer}});
    c.command(2371, "平台矢量层置深度", "e_vec_set_depth", 0, {{"实例", layer}, {"深度", integer}});
    c.command(2380, "平台矢量编辑框取文本", "e_vec_get_text", string, {{"实例", edit}});
    c.command(2381, "平台矢量编辑框置文本", "e_vec_set_text", 0, {{"实例", edit}, {"文本", string}});
    c.command(2382, "平台矢量编辑框取文本颜色", "e_vec_get_text_color", integer, {{"实例", edit}});
    c.command(2383, "平台矢量编辑框置文本颜色", "e_vec_set_text_color", 0,
              {{"实例", edit}, {"文本颜色", integer}});
    c.command(2384, "平台矢量编辑框取背景颜色", "e_vec_get_back_color", integer, {{"实例", edit}});
    c.command(2385, "平台矢量编辑框置背景颜色", "e_vec_set_back_color", 0,
              {{"实例", edit}, {"背景颜色", integer}});
    c.command(2386, "平台矢量编辑框置字体", "e_vec_set_font", 0,
              {{"实例", edit}, {"字体名称", string}, {"字体大小", integer}, {"字体属性", integer}});
    c.command(2387, "平台矢量编辑框取字体名称", "e_vec_get_font_name", string, {{"实例", edit}});
    c.command(2388, "平台矢量编辑框取字体尺寸", "e_vec_get_font_size", integer, {{"实例", edit}});
    c.command(2389, "平台矢量编辑框取字体属性", "e_vec_get_font_attr", integer, {{"实例", edit}});
    c.command(2390, "平台矢量编辑框是否只读", "e_vec_get_read_only", boolean, {{"实例", edit}});
    c.command(2391, "平台矢量编辑框置只读", "e_vec_set_read_only", 0,
              {{"实例", edit}, {"只读属性", boolean}});
    c.command(2392, "平台矢量编辑框是否可选择文本", "e_vec_get_can_select", boolean, {{"实例", edit}});
    c.command(2393, "平台矢量编辑框置可选择", "e_vec_set_can_select", 0,
              {{"实例", edit}, {"可选择文本属性", boolean}});
    c.command(2394, "平台矢量编辑框是否自动换行", "e_vec_get_word_wrap", boolean, {{"实例", edit}});
    c.command(2395, "平台矢量编辑框置自动换行", "e_vec_set_word_wrap", 0,
              {{"实例", edit}, {"自动换行属性", boolean}});
    c.command(2396, "平台矢量编辑框是否允许多行", "e_vec_get_multiline", boolean, {{"实例", edit}});
    c.command(2397, "平台矢量编辑框置允许多行", "e_vec_set_multiline", 0,
              {{"实例", edit}, {"是否允许多行", boolean}});
    c.command(2398, "平台矢量编辑框取对齐方式", "e_vec_get_text_align", integer, {{"实例", edit}});
    c.command(2399, "平台矢量编辑框置对齐方式", "e_vec_set_text_align", 0,
              {{"实例", edit}, {"对齐方式", integer}});
    c.command(2400, "平台矢量编辑框取光标位置", "e_vec_get_cur_pos", integer, {{"实例", edit}});
    c.command(2401, "平台矢量编辑框置光标位置", "e_vec_set_cur_pos", 0,
              {{"实例", edit}, {"光标位置", integer}});
    c.command(2402, "平台矢量编辑框取起始选择位置", "e_vec_get_start_select_pos", integer,
              {{"实例", edit}});
    c.command(2403, "平台矢量编辑框置起始选择位置", "e_vec_set_start_select_pos", 0,
              {{"实例", edit}, {"起始选择位置", integer}});
    c.command(2404, "平台矢量编辑框取被选择文本", "e_vec_get_sel_text", string, {{"实例", edit}});
    c.command(2405, "平台矢量编辑框获取焦点", "e_vec_set_focus", 0, {{"实例", edit}});
    c.command(2413, "平台矢量按钮取图形", "e_vec_get_shape", shape,
              {{"实例", button}, {"状态序号", integer}, {"元素序号", integer}});
    c.command(2414, "平台矢量按钮置图形", "e_vec_set_shape", boolean,
              {{"实例", button}, {"状态序号", integer}, {"元素序号", integer}, {"图形", shape}});
    c.command(2415, "平台矢量按钮取编辑框", "e_vec_get_edit_text", edit,
              {{"实例", button}, {"状态序号", integer}, {"元素序号", integer}});
    c.command(2416, "平台矢量按钮置编辑框", "e_vec_set_edit_text", boolean,
              {{"实例", button}, {"状态序号", integer}, {"编辑框序号", integer}, {"编辑框", edit}});
    c.command(2422, "平台矢量声音取声音", "e_vec_get_sound", binary, {{"实例", sound}});
    c.command(2423, "平台矢量声音置声音", "e_vec_set_sound", 0,
              {{"实例", sound},
               {"声音数据", binary},
               {"采样率", integer},
               {"采样位数", integer},
               {"声道", integer}});
    c.command(2424, "平台矢量声音播放声音", "e_vec_play_sound", 0,
              {{"实例", sound}, {"播放次数", integer}});
}
} // namespace e::catalog
