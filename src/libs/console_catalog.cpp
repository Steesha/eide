#include "catalog.hpp"

namespace e::catalog {
Library consoleLibrary() {
    Catalog c("console","1E86AA0150514527BB567CD22F3733C8","控制台操作支持库",2,0,12);
    c.types<<"控制台对象"<<"控制台颜色";
    c.typeEnglish={{0,"Console"},{1,"ConsoleColor"}};
    c.nativeTypes={{1,"e_terminal_new"}};
    // The original integer handle is an internal LES_HIDED member.
    c.enumOrder[2]=Str("黑色 红褐 墨绿 褐绿 藏青 紫红 深青 银白 灰色 红色 绿色 黄色 蓝色 品红 艳青 白色").split(' ');
    for(int i=0;i<c.enumOrder[2].size();++i) c.enums[2][c.enumOrder[2][i]]=i+1;
    auto method=[&](int id,const char *name,const char *alias,const char *symbol,Id result,
                    std::initializer_list<Parameter> args={},const char *help="") {
        c.method(1,id,name,symbol,result,args,false,help);
        c.signatures[id].english=alias;
    };
    Parameter x{"横坐标",integer},y{"纵坐标",integer},length{"填充长度",integer};
    Parameter column{"横坐标",integer,optional|presence},row{"纵坐标",integer,optional|presence};
    Parameter save{"保存当前光标",boolean,1,0};
    method(2,"清屏","Clear","e_terminal_clear",0);
    method(3,"输入","InPut","e_terminal_input",string,
           {column,row,save,{"是否回显",boolean,1,1},{"回显数据",string,optional|presence},
            {"回车结束",boolean,1,1},{"最大接收长度",integer,1,1024}},
           "默认接收一行。回车结束为假时读取单个字符。交互终端可禁用回显或指定替代文本。");
    method(4,"输出","OutPut","e_terminal_output",boolean,
           {column,row,save,{"前景颜色",integer,1,8},{"背景颜色",integer,1,1},{"输出数据",string}},
           "省略任一坐标时从当前位置输出。重定向时只写入 UTF-8 文本。");
    method(5,"置光标位置","SetCursorPosition","e_terminal_move",boolean,{x,y},"左上角的坐标为 (0, 0)。");
    method(6,"取光标位置","GetCursorPosition","e_terminal_cursor",boolean,
           {{"横坐标",integer,ref},{"纵坐标",integer,ref}},"无交互终端或无法确定光标位置时返回假。");
    method(7,"取显示区大小","GetScreenSize","e_terminal_size",0,
           {{"宽度",integer,ref},{"高度",integer,ref}},"按字符列数和行数返回终端大小。重定向时两项均为 0。");
    method(8,"显示光标","ShowCursor","e_terminal_show",boolean);
    method(9,"隐藏光标","HideCursor","e_terminal_hide",boolean);
    method(10,"填充背景颜色","FillBackColor","e_terminal_background",integer,
           {x,y,{"背景颜色",integer},length},"返回实际填充的长度，失败返回 -1。");
    method(11,"填充字符","FillChar","e_terminal_fill",integer,
           {x,y,{"填充字符",string},length},"从指定位置重复填充首个字符，返回实际填充的长度，失败返回 -1。");
    return c;
}
} // namespace e::catalog
