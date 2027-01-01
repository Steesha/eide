#include "../libs/catalog.hpp"

namespace e::catalog {
void addInternetPlatform(Catalog &c) {
    c.command(530, "平台添加文件附件", "e_draft_file", boolean, {{"路径", string}});
    c.command(531, "平台添加数据附件", "e_draft_append", boolean, {{"数据", binary}, {"文件名", string}});
    c.command(532, "平台清空附件", "e_draft_clear", 0);
    c.command(533, "平台邮件草稿", "e_draft_message", binary, {{"主题", string}, {"正文", string}});
    c.command(534, "平台HTTP读取", "e_http_read", binary, {{"地址", string}});
    c.command(535, "平台HTTP状态", "e_http_status", integer);
    c.command(536, "平台HTTP错误", "e_http_error", string);
    c.command(537, "平台网络在线", "e_http_online", boolean);
}
} // namespace e::catalog
