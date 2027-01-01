#include "../libs/catalog.hpp"

namespace e::catalog {
void addDropPlatform(Catalog &c) {
    c.types << "系统拖放接收器";
    const auto receiver = c.types.size();
    c.nativeTypes[receiver] = "e_os_drop_new";
    c.props[receiver] =
        Str("左边 顶边 宽度 高度 标记 可视 禁止 鼠标指针 接收文本 接收超文本 接收URL 接收文件").split(' ');
    c.propTypes[receiver] =
        Str("整数型 整数型 整数型 整数型 文本型 逻辑型 逻辑型 字节集 逻辑型 逻辑型 逻辑型 逻辑型")
            .split(' ');
    for (auto &name : c.props[receiver])
        c.writableProperties[receiver].insert(name);
    c.command(108, "平台登记拖放", "e_os_drop_register", boolean,
              {{"接收器", Id(receiver)}, {"本地组件句柄", integer}, {"注册", boolean}},
              "按接收器属性分派文本、超文本、URL 和文件列表。只向应用内组件登记。");
}
} // namespace e::catalog
