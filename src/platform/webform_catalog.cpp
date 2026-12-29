#include "../libs/catalog.hpp"

namespace e::catalog {
void addWebformPlatform(Catalog &c) {
    auto object=[&](const char *name,const char *factory,int slots) {
        c.types<<name;
        auto id=Id(c.types.size());
        c.nativeTypes[id]=factory;
        for(int i=0;i<slots;++i) {c.props[id]<<Str{};c.propTypes[id]<<Str{};}
        return id;
    };
    auto type=object("平台内存表单","e_webform_new",3);
    object("平台保留筛选器","e_webform_reserved",1);
    Parameter item{"实例",type},value{"文本",string},separator{"分隔符",integer};
    c.command(540,"平台准备本地表单","e_webform_prepare",boolean,
        {item,{"方法",string},{"路径",string},{"查询串",string},{"类型",string},{"正文",binary}});
    c.command(541,"平台表单字段","e_webform_field",string,{item,{"字段",integer}});
    c.command(542,"平台表单正文","e_webform_body",string,{item});
    c.command(543,"平台表单数据","e_webform_data",binary,{item,{"取回复",boolean},{"长度",integer}});
    c.command(544,"平台追加表单回复","e_webform_write",boolean,{item,{"数据",binary}});
    c.command(545,"平台设置本地回复头","e_webform_headers",boolean,
        {item,{"状态",string},{"头",string},{"保持连接",boolean}});
    c.command(546,"平台读取本地回复头","e_webform_response",boolean,
        {item,{"状态",string,ref},{"头",string,ref},{"保持连接",boolean,ref}});
    c.command(547,"平台表单转码","e_webform_codec",string,{item,value,separator,{"编码",boolean}});
    c.command(548,"平台表单取值","e_webform_value",string,{item,value,{"关键字",string},separator});
    c.command(549,"平台设置文本标记","e_webform_set_tags",boolean,{item,{"前标记",string},{"后标记",string}});
    c.command(550,"平台读取文本标记","e_webform_tags",boolean,{item,{"前标记",string,ref},{"后标记",string,ref}});
    c.command(551,"平台替换标记文本","e_webform_template",boolean,
        {item,{"模板",string,ref},{"名称及数据",string,32}});
    c.command(552,"平台表单提示","e_webform_diagnostic",boolean,{item,value});
    c.command(553,"平台读取表单提示","e_webform_error",string,{item});
}
} // namespace e::catalog
