#include "../libs/catalog.hpp"

namespace e::catalog {
void addGeometry(Catalog &c) {
    constexpr Id any = 0x80000000;
    c.command(170, "平台窗口显示参数", "e_geometry_mode", boolean,
              {{"宽度", integer, ref},
               {"高度", integer, ref},
               {"颜色位数", integer, ref},
               {"刷新频率", integer, ref}});
    c.command(171, "平台工程窗口句柄列表", "e_geometry_windows", string);
    c.signatures[171].result += "[]";
    c.signatures[171].abi->flags |= 64;
    c.command(172, "平台窗口指针颜色", "e_geometry_color", integer);
    c.command(173, "平台窗口区域位图", "e_geometry_region", binary,
              {{"整个窗口", boolean},
               {"左边", integer},
               {"顶边", integer},
               {"宽度", integer},
               {"高度", integer}});
    c.command(174, "平台保存窗口位图", "e_geometry_save", boolean,
              {{"数据", binary}, {"文件", string}, {"到剪贴板", boolean}});
    c.command(175, "平台文件版本资源", "e_geometry_version", boolean,
              {{"文件", string}, {"版本信息", any, recordArgument}});
    c.command(176, "平台导出本地图标", "e_geometry_icon", integer,
              {{"源文件", string}, {"到剪贴板", boolean}, {"目标文件", string}, {"序号", integer}});
    c.command(177, "平台读取快捷元数据", "e_geometry_shortcut", boolean,
              {{"文件", string},
               {"目标", string, ref},
               {"参数", string, ref},
               {"起始位置", string, ref},
               {"图标", string, ref},
               {"运行方式", integer, ref},
               {"键值", integer, ref},
               {"备注", string, ref}});
    c.command(178, "平台打印作业设置", "e_geometry_print", integer,
              {{"类型", integer}, {"打印信息", any, recordArgument}});
    c.command(179, "平台为文本值", "e_geometry_is_string", boolean, {{"值", any, tagged}});
    c.command(180, "平台按键名称", "e_geometry_key", string, {{"键值", integer}});
    c.command(182, "平台格式化参数", "e_geometry_format", string, {{"格式", string}, {"参数", any, 32}});
    c.command(2810, "平台格式化宽参数", "e_geometry_format_wide", binary,
              {{"格式", binary}, {"参数", any, 32}},
              "按 UTF-16LE 格式和通用型数组生成带结束零的宽文本。格式错误返回空字节集。");
}
} // namespace e::catalog
