#include "catalog.hpp"

namespace e::catalog {
Library imageconvertLibrary() {
    Catalog c("eImgConverter","8FA3AA46276847db8F28E57E7FB97B7F","图像格式转换支持库",2,0,10);
    Parameter from{"源文件名",string},to{"目标文件名",string};
    Parameter gray{"灰度还是真彩",boolean,1,0},raw{"保存模式",boolean,1,1};
    auto command=[&](int id,const char *format,const char *symbol,std::initializer_list<Parameter> args,
                     const char *help) {
        auto name=Str("转换到")+format;
        c.command(id,name.toUtf8().constData(),symbol,integer,args,help);
        c.signatures[id].english=Str("ConvertTo")+format;
        c.help[id]+=" 成功返回 1。源文件不存在返回 -1，读取资源不足 -2，格式不支持 -3，"
                    "编码或写入失败 -4，编码资源不足 -6，参数错误 -7。";
    };
    command(0,"JPG","e_image_jpg",{from,to,gray,{"图像品质",integer,1,75},
            {"是否使用优化编码",boolean,1,1},{"是否柔化",integer,1,0}},
            "写入灰度或彩色 JPEG。品质范围为 1 到 100，柔化程度为 0 到 100。");
    command(1,"BMP","e_image_bmp",{from,to},"写入 24 位 Windows BMP。");
    command(2,"TIF","e_image_tif",{from,to,gray},"写入单页 TIFF，可选择 8 位灰度或 24 位真彩色。");
    command(3,"PNG","e_image_png",{from,to,{"目标文件的颜色位数",integer,1,24}},"目标颜色位数仅支持 24。");
    command(4,"PPM","e_image_ppm",{from,to,raw},"保存模式为真时写入二进制 PPM，为假时写入文本 PPM。");
    command(5,"PGM","e_image_pgm",{from,to,raw},"保存模式为真时写入二进制 PGM，为假时写入文本 PGM。");
    command(6,"PBM","e_image_pbm",{from,to},"写入文本格式的黑白 PBM。");
    command(7,"PCX","e_image_pcx",{from,to},"写入采用游程编码的 24 位 PCX。");
    command(8,"PIC","e_image_pic",{from,to},"写入 24 位 Softimage PIC。");
    command(9,"SGI","e_image_sgi",{from,to},"写入 24 位 SGI RGB。");
    return c;
}
} // namespace e::catalog
