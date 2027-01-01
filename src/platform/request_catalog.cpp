#include "../libs/catalog.hpp"

namespace e::catalog {
void addRequestPlatform(Catalog &c) {
    const Parameter item{"实例", c.object("平台HTTP请求", "e_request_new", 1)};
    c.command(554, "平台HTTP打开", "e_request_open", boolean,
              {item, {"方式", string}, {"地址", string}, {"异步", boolean}},
              "打开独立的 HTTP 或 HTTPS 请求。仅自动跟随同源重定向。");
    c.command(555, "平台HTTP写请求头", "e_request_header", boolean,
              {item, {"名称", string}, {"值", string}});
    c.command(556, "平台HTTP发送", "e_request_send", boolean, {item, {"正文", binary}});
    c.command(557, "平台HTTP取消", "e_request_abort", 0, {item});
    c.command(558, "平台HTTP置通知", "e_request_callback", 0, {item, {"状态变化", 0x80000006, optional}},
              "在请求线程调用无参、无返回值的普通子程序。省略子程序时取消通知。");
    c.command(559, "平台HTTP取阶段", "e_request_stage", integer, {item},
              "0 未打开，1 已打开，2 已收到响应头，3 正在接收，4 已完成。");
    c.command(560, "平台HTTP取状态码", "e_request_status", integer, {item});
    c.command(561, "平台HTTP取状态文本", "e_request_reason", string, {item});
    c.command(562, "平台HTTP取响应头", "e_request_headers", string, {item, {"名称", string}},
              "名称为空时返回全部响应头。");
    c.command(563, "平台HTTP取正文", "e_request_body", binary, {item});
    c.command(564, "平台HTTP取错误", "e_request_error", string, {item});
    c.command(565, "平台HTTP等待", "e_request_wait", boolean, {item, {"毫秒数", integer}},
              "等待异步请求完成，超时后仍可继续等待或取消请求。");
}
} // namespace e::catalog
