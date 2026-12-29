#include "catalog.hpp"

namespace e::catalog {
Library bitmapLibrary() {
    Catalog c("BmpOperate","42305932-06E6-47a5-AC79-8BDCDC58DF61","位图操作支持库",2,0,35);
    constexpr Id bitmap=1,shortType=0x80000201,floatType=0x80000501,byteType=0x80000101;
    c.types<<"位图";
    c.typeEnglish[0]="DIB";
    c.nativeTypes[bitmap]="e_bmp_new";
    Parameter file{"位图文件名",string},x{"横坐标",integer},y{"纵坐标",integer},value{"欲置入的值",integer};
    Parameter resolution{"分辨率",integer},dc{"DC句柄",integer};
    auto method=[&](int id,const char *name,const char *alias,const char *symbol,Id result,
                    std::initializer_list<Parameter> params={},const char *help="") {
        c.method(bitmap,id,name,symbol,result,params,id==11,help);
        c.signatures[id].english=alias;
    };
    method(3,"取错误信息","GetErrorText","e_bmp_error",string);
    method(4,"载入文件","LoadBmpFile","e_bmp_file",boolean,{file});
    method(5,"载入数据","LoadBin","e_bmp_load",boolean,{{"位图文件数据",binary}});
    method(6,"取位图数据","GetBmFileBin","e_bmp_data",binary,{},"返回包含文件头、颜色表和像素点阵的 BMP 字节集。");
    method(7,"取宽度","GetWidth","e_bmp_width",integer);
    // These names are the aliases published by the SDK, including duplicates.
    method(8,"取高度","GetWidth","e_bmp_height",integer,{},"自顶向下存储的位图返回负高度。");
    method(9,"取位深度","GetBitCount","e_bmp_depth",shortType);
    method(10,"创建","Create","e_bmp_create",boolean,{{"宽度",integer},{"高度",integer},{"位深度",shortType},
           {"初始颜色",integer,optional|presence}},"支持 1、4、8、16、24 和 32 位。坐标原点在左上角。");
    method(11,"取颜色表","GetColorTable","e_bmp_palette",integer);
    method(12,"取像素点阵","GetBits","e_bmp_bits",binary,{},"返回按原存储顺序排列、每行补齐至 4 字节的点阵。");
    method(13,"取某点颜色","GetPixelColor","e_bmp_pixel",integer,{x,y});
    method(14,"取某点颜色索引","GetPixelColorIndex","e_bmp_index",integer,{x,y});
    method(15,"是否使用颜色表","IsHasColorTable","e_bmp_indexed",boolean);
    method(16,"是否为空","IsEmpty","e_bmp_empty",boolean);
    method(17,"置某点颜色","SetPixelColor","e_bmp_set_pixel",boolean,{x,y,value});
    method(18,"置某点颜色索引","SetPixelColorIndex","e_bmp_set_index",boolean,{x,y,value});
    method(19,"置颜色表","SetColorTable","e_bmp_set_palette",boolean,{{"欲置入的颜色表数据",integer,32}});
    method(20,"置像素点阵","SetBits","e_bmp_set_bits",boolean,{{"欲置入的点阵数据",binary}});
    method(21,"转换位深度","SetBitCount","e_bmp_convert",bitmap,{{"欲转换为的位深度",shortType}});
    method(22,"复制到","CopyTo","e_bmp_copy",boolean,{{"欲复制区域的左边",integer,1,0},{"欲复制区域的顶边",integer,1,0},
           {"欲复制区域的宽度",integer,optional|presence},{"欲复制区域的高度",integer,optional|presence},
           {"复制到的目的位图",bitmap,optional},{"欲复制到位置左边",integer,1,0},{"欲复制到位置顶边",integer,1,0},
           {"透明色",integer,optional|presence}},"默认复制整幅图至自身。指定透明色时跳过匹配的像素。");
    method(23,"取指针","GetPointers",nullptr,boolean,
           {{"位图信息头指针",integer,ref},{"像素点阵数据指针",integer,ref}},
           "原版以 32 位整数返回地址。64 位运行库请使用取位图数据或取像素点阵。");
    method(24,"旋转90度","Rotate90","e_bmp_rotate90",bitmap,{{"是否顺时针旋转",boolean,1,1}});
    method(25,"镜像","Mirror","e_bmp_mirror",bitmap,{{"是否水平镜像",boolean},{"是否垂直镜像",boolean}});
    method(26,"创建兼容位图","CreateCompitableBitmap",nullptr,integer,{{"窗口句柄",integer,optional}},
           "原版使用 Windows GDI 句柄，64 位原生库暂不支持。");
    method(27,"从句柄创建","FromHandle",nullptr,boolean,{{"位图句柄",integer}},
           "原版使用 Windows GDI 句柄，64 位原生库请使用载入数据。");
    method(28,"旋转","Rotate","e_bmp_rotate",bitmap,{{"旋转角度",floatType},{"背景填充颜色",integer}},
           "正角度顺时针旋转，负角度逆时针旋转。");
    method(29,"取横向分辨率","GetHorzResolution","e_bmp_xppm",integer);
    method(30,"取纵向分辨率","GetVertResolution","e_bmp_yppm",integer);
    method(31,"置横向分辨率","GetHorzResolution","e_bmp_set_xppm",boolean,{resolution});
    method(32,"置纵向分辨率","GetVertResolution","e_bmp_set_yppm",boolean,{resolution});
    method(33,"映射文件","MapFile","e_bmp_map",boolean,{file,dc},
           "使用只读文件映射载入 BMP。原生实现无需设备环境，DC 句柄填 0。");
    c.command(34,"位图_转换位深度","e_bmp_convert_data",binary,{dc,{"原始位图数据",binary},{"目的位深度",byteType}},
              "按指定的位深度重新编码 BMP。原生实现无需设备环境，DC 句柄填 0。");
    c.signatures[34].english="Bitmap_ConvertBitCount";
    return c;
}
} // namespace e::catalog
