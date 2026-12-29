#include "catalog.hpp"

namespace e::catalog {
void addImageConvertPlatform(Catalog &c) {
    c.command(1460,"平台图像文件转码","e_image_convert",integer,
              {{"源文件名",string},{"目标文件名",string},{"格式",string},{"灰度",boolean},
               {"品质",integer},{"优化",boolean},{"柔化",integer}},
              "按内容识别源图，按指定格式原子写入 JPG、TIFF、BMP、PNG、PCX、PIC、SGI 或 PNM 图像。"
              "格式用 JPEG、TIFF、BMP、PNG、PCX、PIC、SGI 或 P1、P2、P3、P5、P6。"
              "灰度仅适用于 JPEG 和 TIFF。品质、优化和柔化仅适用于 JPEG，其他格式传 0、假、0。");
}
} // namespace e::catalog
