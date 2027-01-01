#include "../libs/catalog.hpp"

namespace e::catalog {
void addWnetPlatform(Catalog &c) {
    c.types << "平台路径查询";
    int id = c.types.size();
    c.nativeTypes[id] = "e_wnet_new";
    c.props[id] << Str{};
    c.propTypes[id] << Str{};
    Parameter instance{"实例", Id(id)};
    c.command(1400, "平台已映射盘符", "e_wnet_drive", string, {instance, {"盘符", string}});
    c.command(1401, "平台路径文本", "e_wnet_path", string, {instance, {"原文", string}});
    c.command(1402, "平台路径错误", "e_wnet_error", string, {instance});
    c.command(1403, "平台记录路径错误", "e_wnet_fail", boolean, {instance, {"原因", string}});
}
} // namespace e::catalog
