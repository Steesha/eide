#include "catalog.hpp"

namespace e::catalog {
void addBitmapPlatform(Catalog &c) {
    c.types << "平台位图";
    const Id bitmap = c.types.size();
    c.nativeTypes[bitmap] = "e_bmp_new";
    constexpr Id shortType = 0x80000201, floatType = 0x80000501;
    Parameter b{"实例", bitmap}, x{"横坐标", integer}, y{"纵坐标", integer};
    Parameter depth{"位深度", shortType}, value{"欲置入的值", integer}, axis{"横向", boolean};
    c.command(1830, "平台重置位图", "e_bmp_reset", 0, {b, {"源对象", bitmap, optional}});
    c.command(1833, "平台位图取错误信息", "e_bmp_error", string, {b});
    c.command(1834, "平台读取位图文件", "e_bmp_file", boolean, {b, {"文件名", string}, {"映射", boolean}});
    c.command(1835, "平台位图载入数据", "e_bmp_load", boolean, {b, {"位图文件数据", binary}});
    c.command(1836, "平台位图取位图数据", "e_bmp_data", binary, {b});
    c.command(1837, "平台位图取宽度", "e_bmp_width", integer, {b});
    c.command(1838, "平台位图取高度", "e_bmp_height", integer, {b});
    c.command(1839, "平台位图取位深度", "e_bmp_depth", shortType, {b});
    c.command(1840, "平台位图创建", "e_bmp_create", boolean,
              {b, {"宽度", integer}, {"高度", integer}, depth, {"初始颜色", integer}, {"填充", boolean}});
    c.command(1841, "平台位图取颜色表", "e_bmp_palette", integer, {b});
    c.signatures[1841].abi->flags |= 64;
    c.signatures[1841].result += "[]";
    c.command(1842, "平台位图取像素点阵", "e_bmp_bits", binary, {b});
    c.command(1843, "平台位图取某点颜色", "e_bmp_pixel", integer, {b, x, y});
    c.command(1844, "平台位图取某点颜色索引", "e_bmp_index", integer, {b, x, y});
    c.command(1845, "平台位图是否使用颜色表", "e_bmp_indexed", boolean, {b});
    c.command(1846, "平台位图是否为空", "e_bmp_empty", boolean, {b});
    c.command(1847, "平台位图置某点颜色", "e_bmp_set_pixel", boolean, {b, x, y, value});
    c.command(1848, "平台位图置某点颜色索引", "e_bmp_set_index", boolean, {b, x, y, value});
    c.command(1849, "平台位图置颜色表", "e_bmp_set_palette", boolean, {b, {"颜色表", integer, 32}});
    c.command(1850, "平台位图置像素点阵", "e_bmp_set_bits", boolean, {b, {"点阵数据", binary}});
    c.command(1851, "平台位图转换位深度", "e_bmp_convert", bitmap, {b, depth});
    c.command(1852, "平台复制位图区域", "e_bmp_copy", boolean,
              {b,
               {"左边", integer},
               {"顶边", integer},
               {"宽度", integer},
               {"高度", integer},
               {"目标", bitmap},
               {"目标左", integer},
               {"目标顶", integer},
               {"透明色", integer},
               {"使用透明色", boolean}});
    c.command(1854, "平台位图旋转90度", "e_bmp_rotate90", bitmap, {b, {"顺时针", boolean}});
    c.command(1855, "平台位图镜像", "e_bmp_mirror", bitmap, {b, {"水平", boolean}, {"垂直", boolean}});
    c.command(1858, "平台位图旋转", "e_bmp_rotate", bitmap,
              {b, {"角度", floatType}, {"背景颜色", integer}});
    c.command(1859, "平台读取位图分辨率", "e_bmp_resolution", integer, {b, axis});
    c.command(1861, "平台写入位图分辨率", "e_bmp_set_resolution", boolean, {b, axis, {"分辨率", integer}});
}
} // namespace e::catalog
