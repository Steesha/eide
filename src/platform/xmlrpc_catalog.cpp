#include "../libs/catalog.hpp"

namespace e::catalog {
void addXmlrpcPlatform(Catalog &c) {
    c.types << "系统远程服务" << "系统请求客户端";
    c.nativeTypes[1] = "e_os_rpc_server_new";
    c.nativeTypes[2] = "e_os_rpc_client_new";
    constexpr Id callback = 0x80000006;
    Parameter server{"实例", 1}, client{"实例", 2}, port{"端口号", integer}, id{"消息编号", integer};
    Parameter handle{"客户句柄", integer}, code{"请求代码", string, ref},
        data{"信息", 0x80000000, textOrBinary};
    Parameter output{"文本", string, ref}, buffer{"字节集", binary, ref}, timeout{"超时", integer};
    c.command(500, "平台远程监听", "e_os_rpc_listen", boolean,
              {server, port, {"处理函数", callback, integerCallback}, {"串行", boolean}});
    c.command(501, "平台远程关闭", "e_os_rpc_stop", 0, {server});
    c.command(502, "平台远程线程池", "e_os_rpc_pool", boolean,
              {server, {"最小线程数", integer}, {"最大线程数", integer}});
    c.command(503, "平台远程收文本", "e_os_rpc_request_text", boolean, {server, id, code, output});
    c.command(504, "平台远程收字节", "e_os_rpc_request_binary", boolean, {server, id, code, buffer});
    c.command(505, "平台远程回复", "e_os_rpc_reply", boolean, {server, {"目的端", string}, data});
    c.command(506, "平台远程消息客户", "e_os_rpc_peer", boolean, {server, id, {"客户句柄", integer, ref}});
    c.command(507, "平台远程客户地址", "e_os_rpc_peer_ip", boolean, {server, handle, output});
    c.command(508, "平台远程客户数", "e_os_rpc_count", integer, {server});
    c.command(509, "平台远程客户列表", "e_os_rpc_peers", boolean, {server, {"句柄", integer, ref | 32}});
    c.command(510, "平台远程断开客户", "e_os_rpc_drop", 0, {server, handle});
    c.command(511, "平台远程服务消息", "e_os_rpc_server_kind", integer, {server, id});
    c.command(512, "平台远程监听端口", "e_os_rpc_port", integer, {server});
    c.command(513, "平台远程方法名", "e_os_rpc_method", string, {server, id});
    c.command(514, "平台远程连接", "e_os_rpc_connect", boolean,
              {client,
               port,
               {"地址", string},
               {"同步", boolean},
               {"处理函数", callback, integerCallback | optional}});
    c.command(515, "平台远程断开", "e_os_rpc_disconnect", 0, {client});
    c.command(516, "平台远程同步文本", "e_os_rpc_sync_text", integer,
              {client, {"请求", string}, output, timeout});
    c.command(517, "平台远程同步字节", "e_os_rpc_sync_binary", integer,
              {client, {"请求", binary}, buffer, timeout});
    c.command(518, "平台远程异步请求", "e_os_rpc_async", boolean, {client, data});
    c.command(519, "平台远程返回文本", "e_os_rpc_result_text", boolean, {client, id, output});
    c.command(520, "平台远程返回字节", "e_os_rpc_result_binary", boolean, {client, id, buffer});
    c.command(521, "平台远程客户消息", "e_os_rpc_client_kind", integer, {client, id});
    c.command(522, "平台远程指定方法", "e_os_rpc_set_method", boolean, {client, {"方法名", string}});
}
} // namespace e::catalog
