#include "../libs/catalog.hpp"

namespace e::catalog {
void addTaskbarPlatform(Catalog &c) {
    constexpr Id wide = 0x80000401;
    const auto bar = c.object("平台任务栏", "e_taskbar_new");
    c.typePlatforms[bar] = QStringList{"Windows"};
    c.types << "平台缩略图按钮";
    const Id button = c.types.size();
    c.nativeRecords.insert(button);
    c.props[button] = QStringList{"掩码", "编号", "图片索引", "图标", "提示文本", "标志"};
    c.propTypes[button] = QStringList{"整数型", "整数型", "整数型", "长整数型", "文本型", "整数型"};
    const Parameter window{"窗口", wide};
    const Parameter buttons{"按钮组", button, 32};
    c.method(bar, 2817, "创建", "e_taskbar_create", integer,
             {{"类标识", binary, optional}, {"接口标识", binary, optional}}, false,
             "在当前线程创建并初始化 Windows 任务栏。成功返回零，失败返回 HRESULT。");
    c.method(bar, 2818, "清除", "e_taskbar_clear", 0);
    c.method(bar, 2819, "取接口地址", "e_taskbar_address", wide, {}, false,
             "仅在当前线程和此对象生存期内有效。");
    c.method(bar, 2820, "查询接口", "e_taskbar_query", integer, {{"接口标识", binary}, {"结果", bar, ref}});
    c.method(bar, 2821, "增加引用", "e_taskbar_add_ref", integer);
    c.method(bar, 2822, "释放引用", "e_taskbar_release", integer);
    c.method(bar, 2823, "初始化", "e_taskbar_initialize", integer);
    c.method(bar, 2824, "添加标签", "e_taskbar_add_tab", integer, {window});
    c.method(bar, 2825, "删除标签", "e_taskbar_delete_tab", integer, {window});
    c.method(bar, 2826, "激活标签", "e_taskbar_activate_tab", integer, {window});
    c.method(bar, 2827, "标记激活", "e_taskbar_active_alt", integer, {window});
    c.method(bar, 2828, "标记全屏", "e_taskbar_fullscreen", integer, {window, {"全屏", boolean}});
    c.method(bar, 2829, "置进度", "e_taskbar_progress", integer,
             {window, {"完成量", wide}, {"总量", wide}});
    c.method(bar, 2830, "置进度状态", "e_taskbar_progress_state", integer, {window, {"状态", integer}});
    c.method(bar, 2831, "注册标签", "e_taskbar_register_tab", integer, {window, {"主窗口", wide}});
    c.method(bar, 2832, "注销标签", "e_taskbar_unregister_tab", integer, {window});
    c.method(bar, 2833, "置标签顺序", "e_taskbar_order", integer, {window, {"插入位置", wide}});
    c.method(bar, 2834, "置活动标签", "e_taskbar_active", integer,
             {window, {"主窗口", wide}, {"保留", integer, optional}});
    c.method(bar, 2835, "添加按钮", "e_taskbar_add_buttons", integer, {window, buttons});
    c.method(bar, 2836, "更新按钮", "e_taskbar_update_buttons", integer, {window, buttons});
    c.method(bar, 2837, "置图片组", "e_taskbar_images", integer, {window, {"图片组数据", binary}});
    c.method(bar, 2838, "置覆盖图标", "e_taskbar_overlay", integer,
             {window, {"图标", wide}, {"描述", string}});
    c.method(bar, 2839, "置缩略图提示", "e_taskbar_tip", integer, {window, {"提示", string}});
    c.method(bar, 2840, "置缩略图区域", "e_taskbar_clip", integer,
             {window, {"左", integer}, {"顶", integer}, {"右", integer}, {"底", integer}});
    constexpr Id callback = 0x80000006;
    c.method(bar, 2851, "登记按钮创建事件", "e_taskbar_on_created", boolean,
             {window, {"处理函数", callback, windowEvent}}, false,
             "处理函数接收本程序窗口句柄，无返回值。");
    c.method(bar, 2852, "登记按钮单击事件", "e_taskbar_on_click", boolean,
             {window, {"处理函数", callback, windowEvent | integerCallback}}, false,
             "处理函数接收本程序窗口句柄和按钮编号，无返回值。");
    c.method(bar, 2853, "登记窗口销毁事件", "e_taskbar_on_destroy", boolean,
             {window, {"处理函数", callback, windowEvent}}, false, "窗口销毁后自动移除它的事件登记。");
    for (auto id : c.members.value(bar))
        c.commandPlatforms[id] = QStringList{"Windows"};
}
} // namespace e::catalog
