#include "catalog.hpp"

namespace e::catalog {
void addConsolePlatform(Catalog &c) {
    c.types << "平台终端";
    c.nativeTypes[c.types.size()] = "e_terminal_new";
    Parameter terminal{"实例", Id(c.types.size())};
    Parameter x{"横坐标", integer}, y{"纵坐标", integer}, length{"填充长度", integer};
    Parameter position{"定位", boolean}, save{"保存当前光标", boolean}, bg{"背景颜色", integer};
    c.command(1812, "平台清空终端", "e_terminal_clear", 0, {terminal});
    c.command(1813, "平台终端读取", "e_terminal_input", string,
              {terminal,
               x,
               y,
               position,
               save,
               {"回显", boolean},
               {"回显数据", string},
               {"替换回显", boolean},
               {"回车结束", boolean},
               {"最大接收长度", integer}});
    c.command(1814, "平台终端写出", "e_terminal_output", boolean,
              {terminal, x, y, position, save, {"前景颜色", integer}, bg, {"输出数据", string}});
    c.command(1815, "平台移动终端光标", "e_terminal_move", boolean, {terminal, x, y});
    c.command(1816, "平台查询终端光标", "e_terminal_cursor", boolean,
              {terminal, {"横坐标", integer, ref}, {"纵坐标", integer, ref}});
    c.command(1817, "平台查询终端尺寸", "e_terminal_size", 0,
              {terminal, {"宽度", integer, ref}, {"高度", integer, ref}});
    c.command(1818, "平台设置终端光标可见", "e_terminal_visible", boolean, {terminal, {"可见", boolean}});
    c.command(1820, "平台终端填充背景", "e_terminal_background", integer, {terminal, x, y, bg, length});
    c.command(1821, "平台终端填充字符", "e_terminal_fill", integer,
              {terminal, x, y, {"字符", string}, length});
}
} // namespace e::catalog
