#include "catalog.hpp"

namespace e::catalog {
Library logoLibrary() {
    Catalog c("ELogoPanel", "{23A4E57BA5304de090D70C8962302C3B}", "易LOGO支持库", 2, 0, 38);
    c.types << "Logo对象";
    c.typeEnglish[0] = "logo";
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
    property("画笔颜色", "pencolor");
    property("背景颜色", "backcolor");
    property("填充颜色", "fillcolor");
    property("画笔尺寸", "pensize");
    property("绘图模式", "drawmode");
    property("底图", "pic", "字节集");
    property("底图方式", "BackPicMode");
    property("系统内部对象图片组索引", "sysimagelist");
    property("自定义对象图片组", "userimagelist", "字节集");
    property("播放间隔", "playspace");
    property("指定对象图片索引", "imagelistindex");
    property("置当前对象", "setturtle");

    constexpr Id real = 0x80000601, any = 0x80000000, font = 0x10004;
    Parameter step{"步数", real}, angle{"度数", real}, x{"横坐标", real}, y{"竖坐标", real};
    Parameter rx{"横向半径", real}, ry{"纵向半径", real}, r{"半径", real}, w{"宽度", real}, h{"高度", real};
    auto method = [&](int op, const char *name, const char *alias, Id result = 0,
                      std::initializer_list<Parameter> args = {}, const char *help = "") {
        c.method(1, op, name, nullptr, result, args, op == 25, help);
        c.signatures[op].english = alias;
    };
    method(0, "绘图模式", "drawmode", 0, {{"模式", integer}});
    method(1, "前进", "forward", 0, {step});
    method(2, "后退", "back", 0, {step});
    method(3, "左转", "left", 0, {angle});
    method(4, "右转", "right", 0, {angle});
    method(5, "落笔", "pendown");
    method(6, "抬笔", "penup");
    method(7, "清屏", "clearscreen");
    method(8, "回家", "home");
    method(9, "橡皮", "penerase", 0, {{"是否为橡皮", boolean}});
    method(10, "填充颜色", "fill", 0, {}, "从当前位置开始，用画笔颜色填充连续的同色区域。");
    method(11, "置对象角度", "setheading", 0, {angle});
    method(12, "置横坐标", "setx", 0, {x});
    method(13, "置竖坐标", "sety", 0, {y});
    method(14, "置坐标", "setxy", 0, {x, y});
    method(15, "画椭圆", "ellipse", 0, {rx, ry});
    method(16, "画实心椭圆", "ellipsesolid", 0, {rx, ry}, "在窗口模式中使用填充颜色绘制内部。");
    method(17, "画矩形", "rectangle", 0, {h, w}, "先指定高度，再指定宽度。");
    method(18, "画实心矩形", "rectanglesolid", 0, {h, w}, "在窗口模式中使用填充颜色绘制内部。");
    method(19, "画圆", "circle", 0, {r});
    method(20, "画实心圆", "circlesolid", 0, {r}, "在窗口模式中使用填充颜色绘制内部。");
    method(21, "显示对象", "showturtle");
    method(22, "隐藏对象", "hideturtlel");
    method(23, "取横坐标", "xcor", real);
    method(24, "取竖坐标", "ycor", real);
    method(25, "取坐标", "getxy", real, {}, "返回由横坐标、竖坐标组成的双精度数组。");
    method(26, "取对象角度", "heading", real);
    method(27, "取点角度", "towards", real, {rx, ry});
    method(28, "激活对象", "setturtle", 0, {{"激活数", integer}},
           "激活从 0 到指定编号的对象并切换到该编号。编号范围为 0 到 19。");
    method(29, "以作废", "cancellation");
    method(30, "取当前对象号", "turtle", integer);
    method(31, "取激活对象数", "turtles", integer);
    method(32, "写文字", "settext", 0, {{"文本", string}}, "沿当前方向写出至多 255 个字符。");
    method(33, "设置字体", "setfont", integer, {{"字体", font}});
    method(34, "取字体", "getfont", font);
    method(35, "载入图片", "loadpic", boolean,
           {{"图片", any},
            {"图片画出横坐标", integer, 1},
            {"图片画出竖坐标", integer, 1},
            {"图片画出宽度", integer, optional},
            {"图片画出高度", integer, optional},
            {"方式", integer, 1}},
           "图片可用文件名或字节集。方式 0 拉伸，1 居中，2 平铺。省略宽高时按图片原尺寸绘制。");
    method(36, "取对象显示状态", "getturtleshown", boolean, {{"对象索引", integer, optional}});
    method(37, "取颜色", "GetColor", integer, {x, y});
    c.signatures[33].args[0] = "字体 字体";
    c.signatures[34].result = "字体";
    c.group[0] = c.group[29] = 0;
    return c;
}
} // namespace e::catalog
