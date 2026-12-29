#include "../libs/catalog.hpp"

namespace e::catalog {
void addDesktopPlatform(Catalog &c) {
    constexpr Id real=0x80000601;
    auto strings=[&](int ordinal,const char *name,const char *symbol) {
        c.command(ordinal,name,symbol,string);
        auto &sig=c.signatures[ordinal];
        sig.result+="[]";
        sig.abi->flags|=64;
    };
    strings(160,"平台可用字体","e_platform_font_families");
    c.command(161,"平台图像尺寸","e_platform_image_extent",integer,{{"本地路径",string},{"纵向",boolean}});
    c.command(162,"平台窗口不透明度","e_platform_opacity",0,{{"窗口",integer},{"不透明度",real}});
    c.command(163,"平台屏幕像素密度","e_platform_screen_dpi",real);
    c.command(164,"平台指针目标","e_platform_pointer_target",integer,{{"组件",integer}});
    c.command(165,"平台控件标识","e_platform_widget_identity",string,{{"组件",integer},{"读取类名",boolean}});
    c.command(166,"平台指针下控件","e_platform_under_pointer",integer);
    strings(167,"平台打印队列","e_platform_print_queues");
    c.command(168,"平台首选打印机","e_platform_default_printer",string);
}
} // namespace e::catalog
