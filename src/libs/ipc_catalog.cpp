#include "catalog.hpp"

namespace e::catalog {
Library ipcLibrary() {
    Catalog c("EInterProcess","FC8D8B0C3B5A44e78572B3FED401E9CA","进程通讯支持库",2,0,26);
    constexpr Id longInt=0x80000401;
    c.types=Str("邮槽服务器 邮槽客户机 内存映射文件").split(' ');
    c.typeEnglish={{0,"MailslotServer"},{1,"MailslotClient"},{2,"MapFile"}};
    c.nativeTypes={{1,"e_ipc_mail_server"},{2,"e_ipc_mail_client"},{3,"e_ipc_map_new"}};
    Parameter pipe{"命名管道句柄",integer},data{"数据",binary},output{"数据",binary,ref};
    Parameter name{"名称",string},mail{"邮槽名称",string},start{"起始位置",longInt};
    c.command(0,"创建命名管道","e_ipc_create",integer,{name},
              "为本机当前用户创建双向管道，成功时返回本进程内的句柄，失败返回 0。");
    c.command(1,"监听命名管道","e_ipc_listen",boolean,{pipe},"等待客户端连接。");
    c.command(2,"连接命名管道","e_ipc_connect",integer,{{"命名管道名称",string},{"超时时间",integer}},
              "连接同一用户创建的本机管道。超时时间以毫秒为单位，-1 表示无限等待。失败返回 0。");
    c.command(3,"读命名管道","e_ipc_read",boolean,{pipe,output},"接收对端一次写入的数据。");
    c.command(4,"写命名管道","e_ipc_write",integer,{pipe,data},"返回写入的字节数。");
    c.command(5,"断开管道连接","e_ipc_disconnect",0,{pipe});
    c.command(6,"关闭命名管道","e_ipc_close",0,{pipe});
    c.method(1,9,"创建","e_ipc_mail_listen",boolean,{mail});
    c.method(1,10,"读数据","e_ipc_mail_read",boolean,{output});
    c.method(1,11,"关闭","e_ipc_mail_close",0);
    c.method(2,14,"创建","e_ipc_mail_connect",boolean,{{"服务器名称",string},mail},false,
             "服务器名称用 . 表示本机。仅支持同一用户的本机邮槽，不提供网络广播。");
    c.method(2,15,"写数据","e_ipc_mail_write",boolean,{data},false,"每条消息必须小于 424 字节。");
    c.method(2,16,"关闭","e_ipc_mail_close",0);
    c.method(3,19,"创建映射文件","e_ipc_map_create",boolean,
             {{"文件名称",string},{"是否创建",boolean},{"文件大小",longInt},{"名称",string,optional}},false,
             "指定本地文件和可选共享名称。打开已有文件时，文件大小为 0 表示沿用原文件大小。");
    c.method(3,20,"打开映射文件","e_ipc_map_open",boolean,{name});
    c.method(3,21,"映射到内存","e_ipc_map_view",boolean,{start,{"大小",integer}},false,
             "起始位置从 0 开始，须按 64 KiB 对齐。大小为 0 时映射到文件末尾。");
    c.method(3,22,"读数据","e_ipc_map_read",boolean,{start,{"长度",integer},output},false,
             "从当前映射区的指定偏移读取。越界返回假。");
    c.method(3,23,"写数据","e_ipc_map_write",boolean,{start,data},false,"向当前映射区写入。越界返回假。");
    c.method(3,24,"解除映射","e_ipc_map_unmap",boolean);
    c.method(3,25,"关闭映射文件","e_ipc_map_close",0);
    constexpr const char *aliases[]{"CreateNamedPipe","ListenNamedPipe","ConnectNamedPipe","ReadNamedPipe",
        "WriteNamedPipe","DisConnectNamedPipe","ReleaseNamedPipe",nullptr,nullptr,
        "CreateMailslotServer","rDataFromServer","CloseMailslotServer",nullptr,nullptr,
        "CreateMailslotClient","wDataToClient","CloseMailslotClient",nullptr,nullptr,
        "CreateMapFile","OpenMapFile","MapToMemory","ReadMapFile","WriteMapFile","UnMapToMemory","CloseMapFile"};
    for(auto it=c.signatures.begin();it!=c.signatures.end();++it) it->english=aliases[it.key()];
    return c;
}
} // namespace e::catalog
