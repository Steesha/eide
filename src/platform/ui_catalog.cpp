#include "../libs/catalog.hpp"

namespace e::catalog {
void addUiPlatform(Catalog &c) {
    Parameter widget{"控件", integer}, label{"反馈标签", integer}, window{"窗口", integer};
    c.command(100, "平台应用配色", "e_platform_palette", boolean,
              {{"恢复", boolean},
               {"窗口底色", integer},
               {"按钮底色", integer},
               {"选中色", integer},
               {"边线色", integer},
               {"点燃色", integer}});
    c.command(101, "平台控件浮文", "e_platform_annotation", boolean,
              {widget, {"操作", integer}, {"内容", string}, {"圆角", boolean}, {"停靠", boolean}});
    c.command(102, "平台浮文外观", "e_platform_annotation_option", 0,
              {{"属性", integer}, {"数值", integer}, {"标题", string}});
    c.command(103, "平台浮文字体", "e_platform_annotation_font", integer, {window, {"字体", 0x10004}});
    c.command(104, "平台接收文件", "e_platform_drop_target", boolean, {widget, label, {"仅检查", boolean}});
    c.command(105, "平台窗口快捷键", "e_platform_shortcut", integer,
              {window, label, {"修饰键", integer}, {"键码", integer}});
    c.command(106, "平台移除快捷键", "e_platform_unbind_shortcut", boolean, {window, {"标识", integer}});
    c.command(107, "平台投递路径", "e_platform_drop_path", string, {{"编号", integer}});
}
} // namespace e::catalog
