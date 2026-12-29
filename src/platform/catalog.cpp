#include "../libs/catalog.hpp"

namespace e::catalog {
void addDesktopPlatform(Catalog &c);
void addXmlrpcPlatform(Catalog &c);
void addGraphicsPlatform(Catalog &c);
void addSurfacesPlatform(Catalog &c);
void addDropPlatform(Catalog &c);
void addUiPlatform(Catalog &c);
Library platformLibrary() {
    Catalog c("ePlatform","A2476A081CB741D89575F86A0FB77B7B","跨平台系统接口",1,0,640);
    c.command(0,"系统转换字形","e_os_script",string,{{"文本",string},{"转为繁体",boolean}},
              "按当前系统的中文转换规则简繁互转。");
    c.command(1,"系统编码文本","e_os_encode",binary,{{"文本",string},{"编码",string}},
              "按给定字符编码返回字节，不添加结束符。例如 UTF-8、Big5、Shift-JIS。");
    c.command(2,"系统解码文本","e_os_decode",string,{{"数据",binary},{"编码",string}},
              "按给定字符编码将字节集转换为文本。");
    addDesktopPlatform(c);
    addXmlrpcPlatform(c);
    addGraphicsPlatform(c);
    addSurfacesPlatform(c);
    addDropPlatform(c);
    addUiPlatform(c);
    return c;
}
} // namespace e::catalog
