#include "../libs/catalog.hpp"

namespace e::catalog {
void addDesktopPlatform(Catalog &c) {
    constexpr Id real = 0x80000601;
    auto strings = [&](int ordinal, const char *name, const char *symbol) {
        c.command(ordinal, name, symbol, string);
        auto &sig = c.signatures[ordinal];
        sig.result += "[]";
        sig.abi->flags |= 64;
    };
    strings(160, "平台可用字体", "e_platform_font_families");
    c.command(161, "平台图像尺寸", "e_platform_image_extent", integer,
              {{"本地路径", string}, {"纵向", boolean}});
    c.command(162, "平台窗口不透明度", "e_platform_opacity", 0, {{"窗口", integer}, {"不透明度", real}});
    c.command(163, "平台屏幕像素密度", "e_platform_screen_dpi", real);
    c.command(164, "平台指针目标", "e_platform_pointer_target", integer, {{"组件", integer}});
    c.command(165, "平台控件标识", "e_platform_widget_identity", string,
              {{"组件", integer}, {"读取类名", boolean}});
    c.command(166, "平台指针下控件", "e_platform_under_pointer", integer);
    strings(167, "平台打印队列", "e_platform_print_queues");
    c.command(168, "平台首选打印机", "e_platform_default_printer", string);
    Parameter link{"快捷方式文件名", string};
    c.command(2038, "平台创建快捷方式", "e_shortcut_create", boolean,
              {link,
               {"指向文件路径", string},
               {"备注信息", string},
               {"命令行文本", string},
               {"工作目录", string}});
    c.command(2039, "平台查询快捷方式", "e_shortcut_target", string, {link});
    c.command(2854, "平台读取快捷方式", "e_shortcut_details", string,
              {link,
               {"命令行", string, ref},
               {"图标路径", string, ref},
               {"启动目录", string, ref},
               {"快捷键", integer, ref},
               {"显示方式", integer, ref},
               {"备注", string, ref},
               {"文件信息", binary, ref}},
              "只读取快捷方式，返回目标路径。文件信息为 WIN32_FIND_DATAW 字节集。");
    for (int i : {2038, 2039, 2854})
        c.commandPlatforms[i] = QStringList{"Windows"};
    c.command(2040, "平台浏览文件夹", "e_browse_folder", string,
              {{"标题", string}, {"是否包含文件", boolean}});
    c.command(2041, "平台移到回收站", "e_recycle", boolean,
              {{"删除选项", integer}, {"欲删除文件", string, 32}});
    c.command(2042, "平台传送文件", "e_desktop_transfer", boolean,
              {{"目的目录", string}, {"源文件", string, 32}, {"移动", boolean}});
    c.command(2043, "平台打开文档", "e_desktop_open", 0,
              {{"命令类型", integer},
               {"欲操作文件名", string},
               {"命令行", string},
               {"默认当前目录", string},
               {"窗口显示方式", integer}});
    c.command(2044, "平台取特定目录", "e_desktop_path", string, {{"欲获取目录类型", integer}});
}
} // namespace e::catalog
