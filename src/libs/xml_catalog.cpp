#include "catalog.hpp"

namespace e::catalog {
Library xmlLibrary() {
    Catalog c("EXMLParser","BE2297B7415349c8A55BC9DFEB6DD11A","XML解析支持库",2,2,40);
    c.types<<"XML树";
    c.typeEnglish[0]="EXMLParser";
    c.nativeTypes[1]="e_xml_new";
    auto method=[&](int index,const char *name,const char *alias,const char *symbol,Id result,
                    std::initializer_list<Parameter> args,const char *help="",bool array=false) {
        c.method(1,index,name,symbol,result,args,array,help);
        c.signatures[index].english=alias;
    };
    Parameter path{"节点全路径",string},attribute{"属性名",string},status{"执行结果",boolean,optional|ref};
    Parameter nodeName{"新节点名",string},nodeValue{"新节点值",string},attrName{"新属性名",string};
    Parameter cdata{"使用CDATA",boolean,optional},encoding{"字符集",string,optional};
    Parameter newline{"换行文本",string,optional},indent{"缩进文本",string,optional};
    constexpr auto nodeHelp="从根节点开始，用 / 分隔名称或从 1 开始的索引，例如 根/@2/项。";
    constexpr auto attrHelp="属性名可使用名称或从 1 开始的索引，例如 @1。";
    constexpr auto batchHelp="路径中的节点名可用 * 匹配任意多个字节，用 ? 匹配一个字节。索引须完整指定。";
    constexpr auto formatHelp="默认使用 gb18030 声明、回车换行和制表符。字符集只修改声明，不转换数据编码。";
    method(0,"创建","CreateNewTree","e_xml_create",boolean,{{"根节点名",string}},"清空原有内容并创建指定的根节点。");
    method(1,"导入","LoadFrom","e_xml_load",boolean,{{"XML文件名或字节集",0x80000000,textOrBinary}},
           "清空原有内容，从指定的文件名或 XML 字节集导入。解析失败或含 DTD 时返回假。");
    method(2,"导出到文件","WriteToFile","e_xml_save",boolean,{{"XML文件名",string},encoding,newline,indent},formatHelp);
    method(3,"释放","Release","e_xml_clear",0,{},"释放当前 XML 树。");
    method(4,"取根节点名","GetRootNodeCaption","e_xml_get_root",boolean,{{"根节点名称",string,ref}});
    method(5,"取子节点数","GetChildNodeNumber","e_xml_get_count",boolean,{path,{"子节点个数",integer,ref}},nodeHelp);
    method(6,"取子节点名","GetChildNodeCaption","e_xml_get_children",boolean,{path,{"子节点名称数组",string,ref|32}},nodeHelp);
    method(7,"取节点值","GetChildNodeValue","e_xml_get_value",boolean,{path,{"节点值",string,ref}},nodeHelp);
    method(8,"取二进制值","GetBinaryValue","e_xml_get_binary",boolean,{path,{"二进制节点值",binary,ref}},nodeHelp);
    method(9,"取全部属性名","GetNodeAttrName","e_xml_get_attrs",boolean,{path,{"属性名称数组",string,ref|32}},nodeHelp);
    method(10,"取属性值","GetNodeAttrValue","e_xml_get_attr",boolean,{path,attribute,{"属性值",string,ref}},attrHelp);
    method(11,"插入节点","InsertNode","e_xml_insert",boolean,{{"父节点全路径",string},nodeName,nodeValue,cdata},nodeHelp);
    method(12,"插入属性","InsertAttr","e_xml_insert_attr",boolean,{path,attrName,{"属性值",string}},nodeHelp);
    method(13,"删除节点","DelNode","e_xml_remove",boolean,{path},"删除指定节点和全部子节点，不能删除根节点。");
    method(14,"删除属性","DelAttr","e_xml_remove_attr",boolean,{path,attribute},attrHelp);
    method(15,"修改节点名","ModifyNodeCaption","e_xml_rename",boolean,{path,nodeName},nodeHelp);
    method(16,"修改节点值","ModifyNodeValue","e_xml_set",boolean,{path,nodeValue,cdata},nodeHelp);
    method(17,"修改二进制值","ModifyNodeBinaryValue","e_xml_set_binary",boolean,{path,{"新节点二进制值",binary}},
           "将二进制数据用 Base64 编码后写入节点。");
    method(18,"修改属性名","ModifyNodeAttrCaption","e_xml_rename_attr",boolean,{path,attribute,attrName},attrHelp);
    method(19,"修改属性值","ModifyNodeAttrValue","e_xml_set_attr",boolean,{path,attribute,{"新属性值",string}},attrHelp);
    method(20,"批量删除节点","BatchDeleteNode","e_xml_remove_all",boolean,{path},batchHelp);
    method(21,"批量取节点值","BatchGetNodeValue","e_xml_get_all",boolean,{path,{"批量节点值",string,ref|32}},batchHelp);
    method(22,"批量修改节点值","BatchModifyNodeValue","e_xml_set_all",boolean,{path,nodeValue,cdata},batchHelp);
    c.command(23,"匹配通配符","e_xml_wildcard",boolean,{{"匹配文本",string},{"常量文本",string}},
              "区分大小写。* 匹配零个或多个字节，? 匹配一个字节。");
    c.signatures[23].english="BlurMatch";
    // The original library reserves slots 24–29. Binary callers use absolute ordinals.
    method(30,"取根节点名文本","GetRootNodeCaption","e_xml_root",string,{status});
    method(31,"取子节点个数","GetChildNodeNumber","e_xml_count",integer,{path,status},nodeHelp);
    method(32,"取所有子节点名","GetAllChildNodeCaption","e_xml_children",string,{path,status},nodeHelp,true);
    method(33,"取节点值文本","GetChildNodeValue","e_xml_value",string,{path,status},nodeHelp);
    method(34,"取节点值字节集","GetBinaryValue","e_xml_binary",binary,{path,status},nodeHelp);
    method(35,"取属性个数","GetNodeAttrCount","e_xml_attr_count",integer,{path,status},nodeHelp);
    method(36,"取所有属性名","GetNodeAllAttrName","e_xml_attrs",string,{path,status},nodeHelp,true);
    method(37,"取属性值文本","GetNodeAttrValue","e_xml_attr",string,{path,attribute,status},attrHelp);
    method(38,"取XML数据","GetXMLData","e_xml_data",binary,{encoding,status,newline,indent},formatHelp);
    method(39,"取节点名文本","GetNodeCaption","e_xml_name",string,{path,status},nodeHelp);
    return c;
}
} // namespace e::catalog
