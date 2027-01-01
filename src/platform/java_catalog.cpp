#include "../libs/catalog.hpp"

namespace e::catalog {
void addJavaPlatform(Catalog &c) {
    c.types << "平台Java虚拟机";
    c.nativeTypes[c.types.size()] = "e_java_owner";
    c.types << "平台Java接口";
    c.nativeTypes[c.types.size()] = "e_java_owner";
    constexpr Id any = 0x80000000;
    Parameter id{"引用", integer}, klass{"类", integer}, index{"索引", integer}, global{"全局", boolean};
    Parameter ok{"成功", boolean, ref}, utf{"UTF", boolean}, value{"文本", string};
    c.command(800, "平台Java启动", "e_java_start", boolean, {{"自定义路径", boolean}});
    c.command(801, "平台Java终止", "e_java_stop", 0);
    c.command(802, "平台Java绑定线程", "e_java_attach", boolean, {{"连接", boolean}});
    c.command(803, "平台Java版本", "e_java_version", integer);
    c.command(804, "平台Java类", "e_java_class", integer, {{"类名", string}});
    c.command(805, "平台Java类型", "e_java_type", integer, {id, {"取父类", boolean}});
    c.command(806, "平台Java比较", "e_java_compare", boolean, {{"方式", integer}, id, {"目标", integer}});
    c.command(807, "平台Java全局引用", "e_java_global", integer, {id});
    c.command(808, "平台Java删除引用", "e_java_delete", boolean, {id, global});
    c.command(809, "平台Java签名", "e_java_symbol", integer,
              {klass, {"名称", string}, {"签名", string}, {"方式", integer}});
    c.command(810, "平台Java静态字段", "e_java_field", any,
              {klass, {"字段", integer}, {"对象型", boolean}, ok});
    c.command(811, "平台Java构造", "e_java_new", integer,
              {klass, {"构造函数", integer}, {"参数", integer, 32}});
    c.command(812, "平台Java调用", "e_java_invoke", any,
              {id, klass, {"方法", integer}, {"方式", integer}, {"参数", any, 32}, ok});
    c.command(813, "平台Java字符串", "e_java_string", integer, {value, utf});
    c.command(814, "平台Java字符长度", "e_java_length", integer, {id, utf});
    c.command(815, "平台Java取文本", "e_java_text", string, {id, utf, ok});
    c.command(816, "平台Java还文本", "e_java_release", boolean, {id, value, utf});
    c.command(817, "平台Java数组长度", "e_java_count", integer, {id});
    c.command(818, "平台Java标量数组", "e_java_array", integer, {{"长度", integer}, {"元素类型", integer}});
    c.command(819, "平台Java取元素", "e_java_get", any, {id, index, ok});
    c.command(820, "平台Java写元素", "e_java_set", boolean, {id, index, {"值", any, tagged}});
    c.command(821, "平台Java对象数组", "e_java_objects", integer,
              {{"长度", integer}, klass, {"初始值", integer}});
    c.command(822, "平台Java取引用", "e_java_object_get", integer, {id, index});
    c.command(823, "平台Java写引用", "e_java_object_set", boolean, {id, index, {"值", integer}});
    c.command(824, "平台Java抛出", "e_java_throw", boolean, {id, {"描述", string}, {"新建", boolean}});
    c.command(825, "平台Java异常", "e_java_exception", integer, {{"方式", integer}});
    c.command(826, "平台Java异常描述", "e_java_describe", string);
    c.command(827, "平台Java诊断", "e_java_error", string);
}
} // namespace e::catalog
