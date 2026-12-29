#include "../libs/catalog.hpp"

namespace e::catalog {
void addTransportPlatform(Catalog &c) {
    auto endpoint=[&](const char *name,const char *factory) {
        c.types.append(name);
        auto id=Id(c.types.size());
        c.nativeTypes[id]=factory;
        // Preserve the hidden SDK field. Socket ownership stays in C++.
        c.props[id]<<Str{};
        c.propTypes[id]<<Str{};
        return Parameter{"实例",id};
    };
    auto server=endpoint("平台网络服务器","e_transport_server");
    auto client=endpoint("平台网络客户端","e_transport_client");
    auto udp=endpoint("平台网络数据报","e_transport_udp");
    c.objectFamilies["平台网络客户端"]="网络端口";
    c.objectFamilies["平台网络数据报"]="网络端口";
    Parameter port{"端口",integer},id{"客户",integer},wait{"等待毫秒",integer};
    Parameter data{"数据",binary},limit{"接收上限",integer},success{"成功",boolean,ref},address{"地址",string};
    c.command(410,"平台启动回环服务","e_transport_listen",boolean,{server,port});
    c.command(411,"平台停止回环服务","e_transport_stop",boolean,{server});
    c.command(412,"平台等待网络客户","e_transport_accept",integer,{server,wait});
    c.command(413,"平台读取客户数据","e_transport_server_read",binary,{server,id,wait,limit,success});
    c.command(414,"平台发送客户数据","e_transport_server_write",boolean,{server,id,data,wait});
    c.command(415,"平台断开网络客户","e_transport_drop",boolean,{server,id});
    c.command(416,"平台网络客户地址","e_transport_peer_name",string,{server,id});
    c.command(417,"平台网络客户端口","e_transport_peer_port",integer,{server,id});
    c.command(418,"平台连接网络服务","e_transport_connect",boolean,{client,address,port});
    c.command(419,"平台断开网络服务","e_transport_disconnect",boolean,{client});
    c.command(420,"平台读取服务数据","e_transport_client_read",binary,{client,wait,limit,success});
    c.command(421,"平台发送服务数据","e_transport_client_write",boolean,{client,data,wait});
    c.command(422,"平台绑定回环数据报","e_transport_bind",boolean,{udp,port});
    c.command(423,"平台关闭回环数据报","e_transport_unbind",boolean,{udp});
    c.command(424,"平台读取回环数据报","e_transport_udp_read",binary,
              {udp,wait,limit,{"地址",string,ref},{"端口",integer,ref},success});
    c.command(425,"平台发送回环数据报","e_transport_udp_write",boolean,{udp,address,port,data,wait});
    c.command(426,"平台连接本地端口","e_transport_local_port",integer,{client});
    c.command(427,"平台服务监听端口","e_transport_local_port",integer,{server});
    c.command(428,"平台通讯数据编码","e_transport_bytes",binary,{{"内容",0x80000000,tagged},success});
}
} // namespace e::catalog
