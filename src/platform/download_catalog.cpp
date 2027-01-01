#include "../libs/catalog.hpp"

namespace e::catalog {
void addDownloadPlatform(Catalog &c) {
    auto task = c.object("平台单文件下载", "e_download_new", 1);
    c.object("平台保留上传对象", "e_download_reserved", 1);
    c.object("平台保留FTP对象", "e_download_reserved", 1);
    Parameter item{"实例", task}, rate{"每秒字节数", integer}, field{"字段", integer},
        token{"快照", binary};
    c.command(450, "平台下载选项", "e_download_options", boolean,
              {{"写入字节数", integer}, {"重试间隔", integer}, {"重试次数", integer}});
    c.command(451, "平台取传输增量", "e_download_delta", integer);
    c.command(452, "平台单流传输", "e_download_begin", boolean,
              {item,
               {"来源", string},
               {"目标路径", string},
               {"自动改名", boolean},
               rate,
               {"接收字节数", integer},
               {"连接超时", integer},
               {"接收超时", integer},
               {"继续", boolean},
               token});
    c.command(453, "平台下载快照", "e_download_save", boolean,
              {item, {"暂停", boolean}, {"快照", binary, ref}});
    c.command(454, "平台解读下载快照", "e_download_read", boolean,
              {item, token, {"总长度", integer, ref}, {"完成长度", integer, ref}});
    c.command(455, "平台下载限速", "e_download_limit", boolean, {item, rate});
    c.command(456, "平台下载数值", "e_download_number", integer, {item, field});
    c.command(457, "平台下载文本", "e_download_text", string, {item, field});
    c.command(458, "平台等待下载", "e_download_wait", boolean, {item, {"毫秒数", integer}});
    c.command(459, "平台下载拒绝", "e_download_reject", boolean, {item, {"原因", string}});
}
} // namespace e::catalog
