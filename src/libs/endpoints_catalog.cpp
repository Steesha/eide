#include "catalog.hpp"

namespace e::catalog {
void addEndpoints(Catalog &c) {
    while (c.types.size() < 38)
        c.types << Str{};
    // Both SDK datagram ordinals have the same name and method numbers.
    // Advertise one editor entry while retaining both original layouts.
    for (int id : {35, 36, 37, 38}) {
        if (id != 36)
            c.widgetTypes.insert(id);
        c.types[id - 1] = id == 38 ? "服务器" : id == 37 ? "客户" : "数据报";
        c.typeEnglish[id - 1] = id == 38 ? "Server" : id == 37 ? "Client" : id == 36 ? "UDP" : "UDP2";
        c.props[id] = QStringList{"左边", "顶边", "宽度", "高度", "标记", "可视", "禁止", "鼠标指针"};
        c.propTypes[id] =
            QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型", "逻辑型", "字节集"};
        c.memberEnglish[id] = {
            {"左边", "left"}, {"顶边", "top"},     {"宽度", "width"},   {"高度", "height"},
            {"标记", "tag"},  {"可视", "visible"}, {"禁止", "disable"}, {"鼠标指针", "MousePointer"}};
        c.events[id] << "数据到达";
        if (id != 37) {
            c.props[id] << "端口";
            c.propTypes[id] << "整数型";
            c.memberEnglish[id]["端口"] = "port";
        }
    }
    c.events[37] << "连接断开";
    c.events[38] << "客户进入" << "客户离开";
    auto method = [&](int owner, int op, const char *name, const char *alias, Id result,
                      std::initializer_list<Parameter> parameters = {}, const char *help = "") {
        c.method(owner, op, name, nullptr, result, parameters, false, help);
        c.signatures[op].english = alias;
    };
    const Parameter data{"欲发送数据", 0x80000000};
    method(35, 436, "发送数据", "send", boolean,
           {{"接收主机地址", string, optional}, {"接收主机端口号", integer}, data},
           "向本机回环地址发送一份数据报，省略地址时使用 127.0.0.1。");
    method(35, 437, "取回数据", "recv", binary, {}, "在数据到达事件内取回当前数据报。");
    c.members[36] = c.members[35];
    method(37, 438, "连接", "connect", boolean, {{"服务器地址", string}, {"服务器端口号", integer}},
           "连接明确指定的单播 IP 和端口，localhost 代表本机回环地址。");
    method(37, 439, "断开连接", "CloseConnect", 0);
    method(37, 440, "发送数据", "send", boolean, {data});
    method(38, 441, "取回数据", "recv", binary, {}, "在服务器的数据到达事件内取回数据。");
    method(38, 447, "取回客户", "GetClient", string, {},
           "在客户进入、客户离开或数据到达事件内取回客户的地址和端口。");
    method(38, 448, "发送数据", "send", boolean,
           {{"接收客户", string}, data, {"最长等待时间", integer, optional}},
           "只向当前回环服务器已接入的客户发送数据，客户标识由取回客户返回。");
    method(37, 449, "取回数据", "recv", binary, {}, "在客户的数据到达事件内取回数据。");
    method(38, 452, "断开客户", "CloseClient", 0, {{"欲断开客户", string}});
}
} // namespace e::catalog
