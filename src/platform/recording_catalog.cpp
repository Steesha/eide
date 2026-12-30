#include "../libs/catalog.hpp"

namespace e::catalog {
void addRecordingPlatform(Catalog &c) {
    auto object=[&](const char *type,const char *symbol) {
        c.types<<type;
        c.nativeTypes[c.types.size()]=symbol;
        return Parameter{"实例",Id(c.types.size())};
    };
    auto recorder=object("平台本地录音","e_record_new");
    auto wave=object("平台录音音波","e_waveform_new");
    c.command(1476,"平台开始本地录音","e_record_start",boolean,{recorder});
    c.command(1477,"平台正在本地录音","e_record_active",boolean,{recorder});
    c.command(1478,"平台暂停本地录音","e_record_pause",boolean,{recorder});
    c.command(1479,"平台继续本地录音","e_record_resume",boolean,{recorder});
    c.command(1480,"平台停止本地录音","e_record_stop",boolean,{recorder});
    c.command(1481,"平台设置录音格式","e_record_format",boolean,
              {recorder,{"线路数",integer},{"采样率",integer},{"采样大小",integer}});
    c.command(1482,"平台取录音参数","e_record_info",integer,{recorder,{"项目",integer}});
    c.command(1483,"平台保存本地录音","e_record_save",boolean,
              {recorder,{"保存文件名",string},{"覆盖已有文件",boolean}});
    c.command(1484,"平台打开录音音波","e_waveform_open",boolean,{wave});
    c.command(1485,"平台录音音波已打开","e_waveform_active",boolean,{wave});
    c.command(1486,"平台关闭录音音波","e_waveform_close",boolean,{wave});
    c.command(1487,"平台设置音波间隔","e_waveform_interval",boolean,{wave,{"间隔",integer}});
    c.command(1488,"平台取音波间隔","e_waveform_get_interval",integer,{wave});
    c.command(1489,"平台取音波上限","e_waveform_bound",integer,{wave});
    c.command(1490,"平台取音波样本","e_waveform_sample",integer,{wave,{"复制序号",integer}});
}
} // namespace e::catalog
