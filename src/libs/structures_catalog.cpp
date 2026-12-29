#include "catalog.hpp"

namespace e::catalog {
Library structuresLibrary() {
    Catalog c("EDataStructure","0AFF5F28B2CB42ce906AA27D6E485457","数据结构支持库",2,0,97);
    constexpr Id node=1,list=2,stack=3,queue=4,bst=5,tree=6,map=7,any=0x80000000;
    c.types=Str("节点 链表 栈 队列 二叉树 树 表").split(' ');
    c.typeEnglish={{0,"ENode"},{1,"EList"},{2,"EStack"},{3,"EQueue"},{4,"EBiTree"},{5,"ETree"},{6,"Map"}};
    c.nativeTypes={{node,"e_ds_node_new"},{list,"e_ds_list_new"},{stack,"e_ds_stack_new"},
                   {queue,"e_ds_queue_new"},{bst,"e_ds_bst_new"},{tree,"e_ds_tree_new"},{map,"e_ds_map_new"}};
    // Keep the original ordinals. Each type's three hidden lifecycle methods
    // are handled by the native constructor, destructor and clone().
    auto method=[&](int owner,int id,const char *name,const char *english,const char *symbol,Id result=boolean,
                    std::initializer_list<Parameter> args={},const char *help="",bool array=false) {
        c.method(owner,id,name,symbol,result,args,array,help);
        c.signatures[id].english=english;
    };
    Parameter attr{"属性名称",string},value{"节点值",node},output{"节点值",node,ref};
    Parameter key{"键值",integer},outKey{"键值",integer,ref},autoKey{"键值",integer,optional|presence};
    Parameter subtree{"删除标记",boolean,optional},mapKey{"键",binary};
    method(node,3,"加入属性","AddAttr","e_ds_node_add",boolean,{attr,{"属性值",any,tagged}},
           "加入数值、逻辑、日期时间、文本或字节集属性。属性名已存在时返回假。");
    method(node,4,"删除属性","DelAttr","e_ds_node_remove",boolean,{attr});
    method(node,5,"修改属性","ModifyAttr","e_ds_node_change",boolean,{attr,{"新属性值",any,tagged}});
    method(node,6,"取全部属性名","GetAllAttrName","e_ds_node_names",boolean,{{"属性名称数组",string,ref|32}},
           "用所有属性的名称重新填充文本数组。");
    method(node,7,"取属性类型","GetAttrKind","e_ds_node_kind",boolean,{attr,{"类型值",integer,ref}},
           "类型值 0 为数值，1 为逻辑，2 为日期时间，3 为文本，4 为字节集。");
    method(node,8,"取数值","GetDoubleValue","e_ds_node_number",boolean,{attr,{"属性值",any,ref|tagged}},
           "将数值写入指定的数值型变量。属性或输出变量类型不符时返回假。");
    method(node,9,"取逻辑值","GetBoolValue","e_ds_node_bool",boolean,{attr,{"属性值",boolean,ref}});
    method(node,10,"取日期值","GetDateValue","e_ds_node_date",boolean,{attr,{"属性值",date,ref}});
    method(node,11,"取文本值","GetTextValue","e_ds_node_text",boolean,{attr,{"属性值",string,ref}});
    method(node,12,"取字节集值","GetBinValue","e_ds_node_bytes",boolean,{attr,{"属性值",binary,ref}});

    method(list,16,"是否为空","ListIsEmpty","e_ds_list_empty");
    method(list,17,"取大小","ListGetCount","e_ds_list_size",integer);
    method(list,18,"加入节点","ListAddNode","e_ds_list_add",boolean,{value,autoKey},
           "按非负键值升序插入。键值不可重复，省略时取最大键值加一。");
    method(list,19,"删除首节点","ListRemoveHead","e_ds_list_remove_head");
    method(list,20,"删除尾节点","ListRemoveTail","e_ds_list_remove_tail");
    method(list,21,"全部删除","ListRemoveAll","e_ds_list_clear");
    method(list,22,"删除当前节点","ListRemoveCurNode","e_ds_list_remove_current");
    method(list,23,"删除节点","ListRemoveNodeFromKey","e_ds_list_remove",boolean,{key});
    method(list,24,"修改节点","ListUpdateNodeFromKey","e_ds_list_update",boolean,{value,key});
    method(list,25,"修改当前节点","ListUpdateCurNode","e_ds_list_update_current",boolean,{value});
    method(list,26,"向下移动","ListGoNext","e_ds_list_next");
    method(list,27,"向上移动","ListGoPrev","e_ds_list_previous");
    method(list,28,"到首节点","ListGoHead","e_ds_list_head",0);
    method(list,29,"到尾节点","ListGoTail","e_ds_list_tail",0);
    method(list,30,"搜索节点","ListSearch","e_ds_list_find",boolean,{key},"将当前位置移到指定键值的节点。");
    method(list,31,"取当前节点键值","ListGetCurNodeKey","e_ds_list_key",boolean,{outKey});
    method(list,32,"取当前节点","CListGetCurNode","e_ds_list_current",boolean,{output});
    method(list,33,"取节点","CListGetNode","e_ds_list_get",boolean,{output,key});

    method(stack,37,"是否为空","StackIsEmpty","e_ds_sequence_empty");
    method(stack,38,"取大小","StackGetCount","e_ds_sequence_size",integer);
    method(stack,39,"清空","StackClear","e_ds_sequence_clear",0);
    method(stack,40,"取栈顶节点","StackPeek","e_ds_sequence_peek",boolean,{output},"读取栈顶的节点，保留该节点。");
    method(stack,41,"压入","StackPush","e_ds_sequence_push",boolean,{value});
    method(stack,42,"弹出","StackPop","e_ds_sequence_pop",boolean,{output},"取出并移除栈顶的节点。");
    method(queue,46,"是否为空","QueueIsEmpty","e_ds_sequence_empty");
    method(queue,47,"取大小","QueueGetCount","e_ds_sequence_size",integer);
    method(queue,48,"清空","QueueClear","e_ds_sequence_clear",0);
    method(queue,49,"取队列首节点","QueuePeek","e_ds_sequence_peek",boolean,{output},"读取队列首部的节点，保留该节点。");
    method(queue,50,"压入","QueuePush","e_ds_sequence_push",boolean,{value},"在队尾追加节点。");
    method(queue,51,"弹出","QueuePop","e_ds_sequence_pop",boolean,{output},"取出并移除队列首部的节点。");

    method(bst,55,"是否为空","BiTreeIsEmpty","e_ds_bst_empty");
    method(bst,56,"取大小","BiTreeGetCount","e_ds_bst_size",integer);
    method(bst,57,"取二叉树深度","BiTreeGetDeep","e_ds_bst_depth",integer);
    method(bst,58,"清空","BiTreeEmpty","e_ds_bst_clear",0);
    method(bst,59,"到左子树","BiTreeGoLeft","e_ds_bst_left");
    method(bst,60,"到右子树","BiTreeGoRight","e_ds_bst_right");
    method(bst,61,"搜索节点","BiTreeFind","e_ds_bst_find",boolean,{{"节点键值",integer}});
    method(bst,62,"到根节点","BiTreeGoRoot","e_ds_bst_root");
    method(bst,63,"到父节点","BiTreeGoParent","e_ds_bst_parent");
    method(bst,64,"取当前节点","BiTreeGetCurNode","e_ds_bst_current",boolean,{output});
    method(bst,65,"取当前节点键值","BiTreeGetCurNodeKey","e_ds_bst_key",boolean,{outKey});
    method(bst,66,"插入节点","BiTreeInsert","e_ds_bst_insert",boolean,{value,autoKey},
           "按非负键值插入二叉排序树，省略时取最大键值加一。");
    method(bst,67,"修改节点","BiTreeUpdate","e_ds_bst_update",boolean,{value,key});
    method(bst,68,"修改当前节点","BiTreeUpdateCurNode","e_ds_bst_update_current",boolean,{value});
    const char *remove="删除标记为真时移除整棵子树。默认只删除一个节点，有两个子节点时由左子树最大键的节点接替。成功后回到根节点。";
    method(bst,69,"删除节点","BiTreeDelete","e_ds_bst_remove",boolean,{key,subtree},remove);
    method(bst,70,"删除当前节点","BiTreeDeleteCurNode","e_ds_bst_remove_current",boolean,{subtree},remove);

    method(tree,74,"是否为空","TreeIsEmpty","e_ds_tree_empty");
    method(tree,75,"取大小","TreeGetCount","e_ds_tree_size",integer);
    method(tree,76,"清空","TreeEmpty","e_ds_tree_clear",0);
    method(tree,77,"到子节点","TreeGoChild","e_ds_tree_child",boolean,{},"移动到第一个子节点。");
    method(tree,78,"到兄弟节点","TreeGoSibling","e_ds_tree_sibling",boolean,{},"移动到下一个同级节点。");
    method(tree,79,"到根节点","TreeGoRoot","e_ds_tree_root");
    method(tree,80,"到父节点","TreeGoParent","e_ds_tree_parent");
    method(tree,81,"取当前节点","TreeGetCurNode","e_ds_tree_current",boolean,{output});
    method(tree,82,"取子节点数","TreeGetChildCount","e_ds_tree_child_count",integer);
    method(tree,83,"插入节点","TreeInsert","e_ds_tree_insert",boolean,{value},
           "在当前节点的子节点末尾追加节点。空树的第一个节点成为根节点。");
    method(tree,84,"修改当前节点","TreeUpdateCurNode","e_ds_tree_update",boolean,{value});
    method(tree,85,"删除当前节点","TreeDeleteCurNode","e_ds_tree_remove",boolean,{subtree},
           "删除标记为真时移除整棵子树。默认仅允许删除叶节点。成功后回到根节点。");
    method(tree,86,"取节点索引","TreeGetCurNodeIndex","e_ds_tree_index",integer,{},
           "取当前节点在同级节点中的索引，失败返回 -1。");
    c.command(87,"取失败原因","e_ds_last_error",string,{},"在数据结构支持库方法失败后立即调用，取得失败的原因。");
    c.signatures[87].english="DSGetErrMsg";

    method(map,91,"加入键值对","AddKeyValue","e_ds_map_put",boolean,{mapKey,{"值",node}},
           "以字节集为键保存节点，已有同名键时覆盖原来的值。");
    method(map,92,"取键值","GetKeyValue","e_ds_map_get",boolean,{mapKey,{"值",node,ref}});
    method(map,93,"取键值数","GetSize","e_ds_map_size",integer);
    method(map,94,"取所有键","GetAllKeys","e_ds_map_keys",binary,{},"返回全部键组成的字节集数组。",true);
    method(map,95,"删除键值对","DelKeyValue","e_ds_map_remove",boolean,{mapKey});
    method(map,96,"删除所有键值对","DelAllKeyValues","e_ds_map_clear");
    return c;
}
} // namespace e::catalog
