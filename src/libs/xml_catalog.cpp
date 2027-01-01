#include "catalog.hpp"

namespace e::catalog {
void addXmlPlatform(Catalog &c) {
    c.types << "平台XML树";
    const Id owner = c.types.size();
    c.nativeTypes[owner] = "e_xml_new";
    Parameter tree{"实例", owner}, path{"节点路径", string}, attr{"属性名", string};
    Parameter name{"新名称", string}, value{"值", string}, cdata{"使用CDATA", boolean};
    Parameter list{"名称列表", string, ref | 32}, ok{"成功", boolean, ref};
    c.command(1540, "平台XML建树", "e_xml_create", boolean, {tree, {"根节点名", string}});
    c.command(1541, "平台XML解析", "e_xml_load", boolean, {tree, {"XML数据", binary}},
              "从原始字节解析，禁止 DTD 和外部实体。失败时清空原树。");
    c.command(1542, "平台XML序列化", "e_xml_data", binary,
              {tree, {"声明字符集", string}, {"换行", string}, {"缩进", string}});
    c.command(1543, "平台XML清空", "e_xml_clear", 0, {tree});
    c.command(1544, "平台XML根节点名", "e_xml_get_root", boolean, {tree, {"名称", string, ref}});
    c.command(1545, "平台XML子节点数", "e_xml_get_count", boolean, {tree, path, {"数量", integer, ref}});
    c.command(1546, "平台XML列名称", "e_xml_names", boolean, {tree, path, list, {"取属性", boolean}});
    c.command(1547, "平台XML读取文本", "e_xml_get_value", boolean, {tree, path, {"内容", string, ref}});
    c.command(1548, "平台XML读取二进制", "e_xml_get_binary", boolean, {tree, path, {"数据", binary, ref}});
    c.command(1549, "平台XML属性数", "e_xml_attr_count", integer, {tree, path, ok});
    c.command(1550, "平台XML读取属性", "e_xml_get_attr", boolean,
              {tree, path, attr, {"内容", string, ref}});
    c.command(1551, "平台XML追加节点", "e_xml_insert", boolean, {tree, path, name, value, cdata});
    c.command(1552, "平台XML追加属性", "e_xml_insert_attr", boolean, {tree, path, name, value});
    c.command(1553, "平台XML删除节点", "e_xml_remove", boolean, {tree, path, {"批量", boolean}});
    c.command(1554, "平台XML删除属性", "e_xml_remove_attr", boolean, {tree, path, attr});
    c.command(1555, "平台XML节点改名", "e_xml_rename", boolean, {tree, path, name});
    c.command(1556, "平台XML写入文本", "e_xml_set", boolean, {tree, path, value, cdata, {"批量", boolean}});
    c.command(1557, "平台XML写入二进制", "e_xml_set_binary", boolean, {tree, path, {"数据", binary}});
    c.command(1558, "平台XML属性改名", "e_xml_rename_attr", boolean, {tree, path, attr, name});
    c.command(1559, "平台XML写入属性", "e_xml_set_attr", boolean, {tree, path, attr, value});
    c.command(1560, "平台XML节点名", "e_xml_name", string, {tree, path, ok});
    c.command(1561, "平台XML批量读取", "e_xml_get_all", boolean, {tree, path, {"内容", string, ref | 32}});
    c.command(1562, "平台匹配字节通配符", "e_xml_wildcard", boolean, {{"模式", string}, {"文本", string}},
              "按 GB18030 字节匹配，问号代表一个字节，星号代表任意多个字节。");
}
} // namespace e::catalog
