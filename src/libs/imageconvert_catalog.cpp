#include "catalog.hpp"

namespace e::catalog {
void addImageConvertPlatform(Catalog &c) {
    c.command(1460, "平台图像文件转码", "e_image_convert", integer,
              {{"源文件名", string},
               {"目标文件名", string},
               {"格式", string},
               {"灰度", boolean},
               {"品质", integer},
               {"优化", boolean},
               {"柔化", integer}},
              "按内容识别源图，按指定格式原子写入 JPG、TIFF、BMP、PNG、PCX、PIC、SGI 或 PNM 图像。"
              "格式用 JPEG、TIFF、BMP、PNG、PCX、PIC、SGI 或 P1、P2、P3、P5、P6。"
              "灰度仅适用于 JPEG 和 TIFF。品质、优化和柔化仅适用于 JPEG，其他格式传 0、假、0。");
    const Id frame = c.object("平台内存图像", "e_frame_new");
    const Parameter image{"图像", frame};
    c.command(1461, "平台解码图像", "e_frame_load", boolean, {image, {"图像数据", binary}},
              "从字节集读取第一帧。失败清空图像。支持 BMP、JPEG、PNG、GIF、TIFF 和 ICO 等格式。");
    c.command(1462, "平台取图像宽度", "e_frame_width", integer, {image});
    c.command(1463, "平台取图像高度", "e_frame_height", integer, {image});
    c.command(1464, "平台取图像区域", "e_frame_region", frame,
              {image,
               {"左", integer},
               {"顶", integer},
               {"宽", integer},
               {"高", integer},
               {"目标宽", integer},
               {"目标高", integer},
               {"平滑", boolean}},
              "以左上角为原点裁剪并缩放，保留透明度。区域越界或尺寸无效时返回空图像。");
    c.command(1465, "平台合成图像背景", "e_frame_flatten", boolean, {image, {"背景颜色", integer}},
              "按易语言颜色值合成不透明背景。只修改传入的图像。");
    c.command(
        1466, "平台编码图像", "e_frame_encode", binary, {image, {"格式", string}, {"品质", integer}},
        "返回 BMP、JPEG、PNG、GIF 或 TIFF 字节集。JPEG 品质为 1 到 100。BMP 使用 24 位真彩色。失败返回空字节集。");
}
} // namespace e::catalog
