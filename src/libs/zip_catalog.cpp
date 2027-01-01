#include "catalog.hpp"

namespace e::catalog {
void addZipPlatform(Catalog &c) {
    c.types << "平台ZIP归档";
    c.nativeTypes[c.types.size()] = "e_zip_new";
    Parameter instance{"实例", Id(c.types.size())}, file{"ZIP文件名", string};
    c.command(1450, "平台ZIP准备操作", "e_zip_prepare", boolean, {instance},
              "空闲时清除上次进度提示，正在处理进度回调则返回假。");
    c.command(1451, "平台ZIP规范路径", "e_zip_path", string, {{"名称", string}, {"包内记录", boolean}},
              "按字符统一分隔符。仅接受本地路径和有效的包内相对路径。");
    c.command(1452, "平台ZIP输入类别", "e_zip_kind", integer, {{"路径", string}},
              "不存在返回 0，普通文件返回 1，目录返回 2，其他文件系统对象返回 3。");
    c.command(1453, "平台ZIP写入文件", "e_zip_compress", integer, {instance, {"源", string}, file});
    c.command(1454, "平台ZIP写入字节集", "e_zip_binary", integer,
              {instance, {"数据", binary}, file, {"记录名", string}});
    c.command(1455, "平台ZIP解包文件", "e_zip_extract", integer, {instance, file, {"目录", string}});
    c.command(1456, "平台ZIP进度提示", "e_zip_message", string, {instance});
    c.command(1457, "平台ZIP设置文件名编码", "e_zip_encoding", 0, {{"使用UTF8", boolean}});
}
} // namespace e::catalog
