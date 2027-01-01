#include "catalog.hpp"

namespace e::catalog {
Library extmenuLibrary() {
    Catalog lib("ExtMenu", "9909FBB013704cfa8FE7E739DB7172DE", "超级菜单支持库", 2, 0, 3);
    lib.types << "超级菜单";
    lib.widgetTypes = {1};
    lib.typeEnglish[0] = "SupperMenu";
    lib.events[1] << "被点燃" << "被关闭";
    lib.eventSignatures[1]["被点燃"] = {"", {"被点燃的菜单项, 菜单"}};
    lib.props[1] =
        Str("左边 顶边 宽度 高度 标记 可视 禁止 鼠标指针 配色方案 底色 文本颜色 禁止文本颜色 点燃颜色 "
            "渐变条颜色1 渐变条颜色2 菜单条点燃颜色1 菜单条点燃颜色2 点燃区边框颜色 分割条颜色 "
            "菜单项图片组 菜单项图片索引 菜单条背景色 菜单条底图 菜单项字体")
            .split(' ');
    const auto english =
        Str("left top width height tag visible disable MousePointer ColorScheme MenuBkColor TextColor "
            "DisableTextColor FocusColor GradBarColor1 GradBarColor2 BarFocusColor1 BarFocusColor2 "
            "FocusBorderColor SeparatorColor ImageList ImgIndex MenuBarBkColor MenuBarBkPic MenuItemFont")
            .split(' ');
    for (int i = 0; i < lib.props[1].size(); ++i) {
        lib.memberEnglish[1][lib.props[1].at(i)] = english.at(i);
        lib.propTypes[1] << (i == 4                         ? "文本型"
                             : i == 5 || i == 6             ? "逻辑型"
                             : i == 7 || i == 19 || i == 20 ? "字节集"
                             : i == 23                      ? "字体"
                                                            : "整数型");
    }
    lib.commands = QStringList{"置菜单项图片", "置侧条图片", "取子菜单"};
    lib.members[1] = {0, 1, 2};
    lib.group.fill(-1);
    lib.signatures[0] = {"", {"欲置图标的菜单项 菜单", "图片索引 整数型"}};
    lib.signatures[1] = {"", {"父菜单项 菜单", "图片数据 字节集", "[图片高度自适应 逻辑型]"}};
    lib.signatures[2] = {"菜单[]", {"[父菜单 菜单]"}};
    lib.signatures[0].english = "SetPic";
    lib.signatures[1].english = "SetBandPic";
    lib.signatures[2].english = "GetChildrenMenu";
    return lib;
}
} // namespace e::catalog
