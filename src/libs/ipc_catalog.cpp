#include "catalog.hpp"

namespace e::catalog {
void addIpcPlatform(Catalog &c) {
    auto object=[&](const char *name,const char *factory) {
        c.types<<name;
        const Id id=c.types.size();
        c.nativeTypes[id]=factory;
        return id;
    };
    constexpr Id longInt=0x80000401;
    Parameter server{"实例",object("平台邮槽服务器","e_ipc_mail_server")};
    Parameter client{"实例",object("平台邮槽客户机","e_ipc_mail_client")};
    Parameter map{"实例",object("平台内存映射文件","e_ipc_map_new")};
    Parameter pipe{"命名管道句柄",integer},data{"数据",binary},output{"数据",binary,ref};
    Parameter name{"名称",string},mail{"邮槽名称",string},start{"起始位置",longInt};
    c.command(2050,"平台创建命名管道","e_ipc_create",integer,{name});
    c.command(2051,"平台监听命名管道","e_ipc_listen",boolean,{pipe});
    c.command(2052,"平台连接命名管道","e_ipc_connect",integer,{{"命名管道名称",string},{"超时时间",integer}});
    c.command(2053,"平台读命名管道","e_ipc_read",boolean,{pipe,output});
    c.command(2054,"平台写命名管道","e_ipc_write",integer,{pipe,data});
    c.command(2055,"平台断开管道连接","e_ipc_disconnect",0,{pipe});
    c.command(2056,"平台关闭命名管道","e_ipc_close",0,{pipe});
    c.command(2057,"平台创建邮槽","e_ipc_mail_listen",boolean,{server,mail});
    c.command(2058,"平台接收邮槽消息","e_ipc_mail_read",boolean,{server,output});
    c.command(2059,"平台关闭接收邮槽","e_ipc_mail_close",0,{server});
    c.command(2060,"平台连接邮槽","e_ipc_mail_connect",boolean,{client,{"服务器名称",string},mail});
    c.command(2061,"平台发送邮槽消息","e_ipc_mail_write",boolean,{client,data});
    c.command(2062,"平台关闭发送邮槽","e_ipc_mail_close",0,{client});
    c.command(2063,"平台创建映射文件","e_ipc_map_create",boolean,
              {map,{"文件名称",string},{"是否创建",boolean},{"文件大小",longInt},name});
    c.command(2064,"平台打开映射文件","e_ipc_map_open",boolean,{map,name});
    c.command(2065,"平台映射文件区域","e_ipc_map_view",boolean,{map,start,{"大小",integer}});
    c.command(2066,"平台读取映射区域","e_ipc_map_read",boolean,{map,start,{"长度",integer},output});
    c.command(2067,"平台写入映射区域","e_ipc_map_write",boolean,{map,start,data});
    c.command(2068,"平台解除映射","e_ipc_map_unmap",boolean,{map});
    c.command(2069,"平台关闭映射文件","e_ipc_map_close",0,{map});
}
} // namespace e::catalog
