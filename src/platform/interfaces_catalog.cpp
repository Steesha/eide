#include "../libs/catalog.hpp"

namespace e::catalog {
void addInterfacePlatform(Catalog &c) {
    constexpr Id wide = 0x80000401;
    Parameter source{"接口", wide}, out{"结果", wide, ref};
    c.command(2841, "系统创建进程内接口", "e_interface_create", integer,
              {{"类标识", binary}, {"接口标识", binary}, out},
              "只创建本进程的 COM 接口。每个成功取得的引用均需要在当前线程调用系统释放接口。");
    c.command(2842, "系统查询接口", "e_interface_query", integer, {source, {"接口标识", binary}, out});
    c.command(2843, "系统增加接口引用", "e_interface_add_ref", integer, {source});
    c.command(2844, "系统释放接口", "e_interface_release", integer, {source});
    c.command(2845, "系统持有对象接口", "e_interface_hold", wide, {{"来源", coreObject}},
              "取得当前线程的 COM 接口引用，使用完需调用系统释放接口。");
    c.command(2846, "系统枚举变体", "e_interface_next", integer,
              {source, {"数量", integer}, {"结果", coreVariant, 32}, {"实际数量", integer, ref}});
    c.command(2847, "系统打开本机管理服务", "e_local_wmi_connect", integer,
              {source, {"命名空间", string}, out}, "仅接受本机命名空间，使用当前用户身份。");
    c.command(2848, "系统读取本机管理数据", "e_local_wmi_select", integer,
              {source, {"查询语句", string}, {"标志", integer}, out},
              "只读的本机 WQL 数据查询，返回枚举接口。");
    c.command(2849, "系统读取下一管理项", "e_local_wmi_next", integer,
              {source, {"超时毫秒", integer}, out, {"实际数量", integer, ref}});
    c.command(2850, "系统读管理项属性", "e_local_wmi_get", integer,
              {source, {"属性", string}, {"结果", coreVariant, ref}});
    for (int i = 2841; i <= 2850; ++i)
        c.commandPlatforms[i] = QStringList{"Windows"};
    c.command(2856, "系统取辅助元素位置", "e_accessible_location", boolean,
              {{"辅助对象", coreObject},
               {"子项编号", integer},
               {"左边", integer, ref},
               {"顶边", integer, ref},
               {"宽度", integer, ref},
               {"高度", integer, ref}},
              "取得辅助对象或子项的屏幕矩形。编号 0 表示对象本身。失败时返回假并清零输出。");
    c.commandPlatforms[2856] = QStringList{"Windows"};
}
} // namespace e::catalog
