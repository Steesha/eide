#include "../libs/catalog.hpp"

namespace e::catalog {
void addTorrentPlatform(Catalog &c) {
    constexpr Id longInteger = 0x80000401;
    c.command(630, "平台读取发布信息", "e_torrent_read", boolean,
              {{"本地文件", string},
               {"服务器列表", string, ref},
               {"注释", string, ref},
               {"建立者", string, ref},
               {"名称", string, ref},
               {"文件总长度", longInteger, ref},
               {"每块长度", integer, ref},
               {"块数", integer, ref},
               {"文件长度", longInteger, ref | 32},
               {"文件名称", string, ref | 32},
               {"效验码", string, ref},
               {"建立时间", date, ref}});
    c.command(631, "平台生成发布信息", "e_torrent_create", integer,
              {{"本地文件", string},
               {"服务器列表", string},
               {"输出文件", string},
               {"块字节数", integer},
               {"注释", string},
               {"建立者", string}});
    c.command(632, "平台发布文件诊断", "e_torrent_error", string);
}
} // namespace e::catalog
