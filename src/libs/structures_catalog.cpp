#include "catalog.hpp"

namespace e::catalog {
void addStructuresPlatform(Catalog &c) {
    auto type = [&](const char *name, const char *constructor) {
        c.types << name;
        c.nativeTypes[c.types.size()] = constructor;
        return Id(c.types.size());
    };
    const auto node = type("平台数据节点", "e_ds_node_new");
    const auto list = type("平台有序链表", "e_ds_list_new");
    const auto stack = type("平台栈", "e_ds_stack_new");
    const auto queue = type("平台队列", "e_ds_queue_new");
    const auto bst = type("平台二叉树", "e_ds_bst_new");
    const auto tree = type("平台树", "e_ds_tree_new");
    const auto map = type("平台键值表", "e_ds_map_new");
    Parameter n{"实例", node}, l{"实例", list}, b{"实例", bst}, t{"实例", tree}, m{"实例", map};
    Parameter attr{"属性名称", string}, value{"节点", node}, output{"节点", node, ref};
    Parameter key{"键值", integer}, outKey{"键值", integer, ref}, initial{"指定键值", boolean};
    Parameter subtree{"删除子树", boolean}, mapKey{"键", binary};
    constexpr Id any = 0x80000000;
    c.command(1600, "平台重置数据节点", "e_ds_node_reset", 0, {n, {"源", node, optional}});
    c.command(1603, "平台设置节点属性", "e_ds_node_set", boolean,
              {n, attr, {"属性值", any, boxed}, {"修改已有属性", boolean}});
    c.command(1604, "平台删除节点属性", "e_ds_node_remove", boolean, {n, attr});
    c.command(1606, "平台列节点属性", "e_ds_node_names", boolean, {n, {"名称", string, ref | 32}});
    c.command(1607, "平台节点属性类型", "e_ds_node_kind", boolean, {n, attr, {"类型值", integer, ref}});
    c.command(1608, "平台节点取数值", "e_ds_node_number", boolean, {n, attr, {"数值", any, ref | boxed}});
    c.command(1609, "平台节点取逻辑值", "e_ds_node_bool", boolean, {n, attr, {"值", boolean, ref}});
    c.command(1610, "平台节点取日期值", "e_ds_node_date", boolean, {n, attr, {"日期", date, ref}});
    c.command(1611, "平台节点取文本值", "e_ds_node_text", boolean, {n, attr, {"文本", string, ref}});
    c.command(1612, "平台节点取字节集值", "e_ds_node_bytes", boolean, {n, attr, {"数据", binary, ref}});

    c.command(1613, "平台重置链表", "e_ds_list_reset", 0, {l, {"源", list, optional}});
    c.command(1617, "平台链表长度", "e_ds_list_size", integer, {l});
    c.command(1618, "平台链表插入", "e_ds_list_add", boolean, {l, value, key, initial});
    c.command(1619, "平台链表删除首项", "e_ds_list_remove_head", boolean, {l});
    c.command(1620, "平台链表删除末项", "e_ds_list_remove_tail", boolean, {l});
    c.command(1622, "平台链表删除当前项", "e_ds_list_remove_current", boolean, {l});
    c.command(1623, "平台链表按键删除", "e_ds_list_remove", boolean, {l, key});
    c.command(1624, "平台链表按键修改", "e_ds_list_update", boolean, {l, value, key});
    c.command(1625, "平台链表修改当前项", "e_ds_list_update_current", boolean, {l, value});
    c.command(1626, "平台链表后移", "e_ds_list_next", boolean, {l});
    c.command(1627, "平台链表前移", "e_ds_list_previous", boolean, {l});
    c.command(1628, "平台链表移至首项", "e_ds_list_head", 0, {l});
    c.command(1629, "平台链表移至末项", "e_ds_list_tail", 0, {l});
    c.command(1630, "平台链表按键查找", "e_ds_list_find", boolean, {l, key});
    c.command(1631, "平台链表当前键", "e_ds_list_key", boolean, {l, outKey});
    c.command(1632, "平台链表当前项", "e_ds_list_current", boolean, {l, output});
    c.command(1633, "平台链表按键取值", "e_ds_list_get", boolean, {l, output, key});

    const Parameter s{"实例", stack}, q{"实例", queue}, last{"从末尾取", boolean},
        pop{"取出后删除", boolean};
    c.command(1634, "平台重置栈", "e_ds_sequence_reset", 0, {s, {"源", stack, optional}});
    c.command(1638, "平台栈长度", "e_ds_sequence_size", integer, {s});
    c.command(1640, "平台读取栈节点", "e_ds_sequence_read", boolean, {s, output, last, pop});
    c.command(1641, "平台栈追加", "e_ds_sequence_push", boolean, {s, value});
    c.command(1643, "平台重置队列", "e_ds_sequence_reset", 0, {q, {"源", queue, optional}});
    c.command(1647, "平台队列长度", "e_ds_sequence_size", integer, {q});
    c.command(1649, "平台读取队列节点", "e_ds_sequence_read", boolean, {q, output, last, pop});
    c.command(1650, "平台队列追加", "e_ds_sequence_push", boolean, {q, value});

    c.command(1652, "平台重置二叉树", "e_ds_bst_reset", 0, {b, {"源", bst, optional}});
    c.command(1656, "平台二叉树大小", "e_ds_bst_size", integer, {b});
    c.command(1657, "平台二叉树深度", "e_ds_bst_depth", integer, {b});
    c.command(1659, "平台移至左子树", "e_ds_bst_left", boolean, {b});
    c.command(1660, "平台移至右子树", "e_ds_bst_right", boolean, {b});
    c.command(1661, "平台二叉树按键查找", "e_ds_bst_find", boolean, {b, key});
    c.command(1662, "平台二叉树移至根", "e_ds_bst_root", boolean, {b});
    c.command(1663, "平台二叉树移至父节点", "e_ds_bst_parent", boolean, {b});
    c.command(1664, "平台二叉树当前项", "e_ds_bst_current", boolean, {b, output});
    c.command(1665, "平台二叉树当前键", "e_ds_bst_key", boolean, {b, outKey});
    c.command(1666, "平台二叉树插入", "e_ds_bst_insert", boolean, {b, value, key, initial});
    c.command(1667, "平台二叉树按键修改", "e_ds_bst_update", boolean, {b, value, key});
    c.command(1668, "平台二叉树修改当前项", "e_ds_bst_update_current", boolean, {b, value});
    c.command(1669, "平台二叉树按键删除", "e_ds_bst_remove", boolean, {b, key, subtree});
    c.command(1670, "平台二叉树删除当前项", "e_ds_bst_remove_current", boolean, {b, subtree});

    c.command(1671, "平台重置树", "e_ds_tree_reset", 0, {t, {"源", tree, optional}});
    c.command(1675, "平台树大小", "e_ds_tree_size", integer, {t});
    c.command(1677, "平台树移至子节点", "e_ds_tree_child", boolean, {t});
    c.command(1678, "平台树移至兄弟节点", "e_ds_tree_sibling", boolean, {t});
    c.command(1679, "平台树移至根", "e_ds_tree_root", boolean, {t});
    c.command(1680, "平台树移至父节点", "e_ds_tree_parent", boolean, {t});
    c.command(1681, "平台树当前项", "e_ds_tree_current", boolean, {t, output});
    c.command(1682, "平台树子节点数", "e_ds_tree_child_count", integer, {t});
    c.command(1683, "平台树追加子节点", "e_ds_tree_insert", boolean, {t, value});
    c.command(1684, "平台树修改当前项", "e_ds_tree_update", boolean, {t, value});
    c.command(1685, "平台树删除当前项", "e_ds_tree_remove", boolean, {t, subtree});
    c.command(1686, "平台树同级索引", "e_ds_tree_index", integer, {t});
    c.command(1687, "平台数据结构错误", "e_ds_last_error", string);

    c.command(1688, "平台重置键值表", "e_ds_map_reset", 0, {m, {"源", map, optional}});
    c.command(1691, "平台键值表写入", "e_ds_map_put", boolean, {m, mapKey, value});
    c.command(1692, "平台键值表读取", "e_ds_map_get", boolean, {m, mapKey, output});
    c.command(1693, "平台键值表大小", "e_ds_map_size", integer, {m});
    c.command(1694, "平台键值表列键", "e_ds_map_keys", binary, {m});
    c.signatures[1694].abi->flags |= 64;
    c.signatures[1694].result += "[]";
    c.command(1695, "平台键值表删除", "e_ds_map_remove", boolean, {m, mapKey});
}
} // namespace e::catalog
