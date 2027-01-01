#include "../libs/catalog.hpp"

namespace e::catalog {
void addPlaybackPlatform(Catalog &c) {
    Parameter media{"实例", c.object("平台本地媒体", "e_media_new")};
    Parameter encoder{"实例", c.object("平台波形编码", "e_media_encoder_new")};
    c.command(384, "平台读入本地媒体", "e_media_open", boolean, {media, {"文件名", string}});
    c.command(385, "平台释放本地媒体", "e_media_close", boolean, {media});
    c.command(386, "平台本地媒体参数", "e_media_info", integer, {media, {"项目", integer}});
    c.command(387, "平台本地媒体画面", "e_media_display", boolean, {media, {"组件", integer}});
    c.command(388, "平台播放本地媒体", "e_media_play", boolean, {media, {"毫秒", integer}});
    c.command(389, "平台中断本地媒体", "e_media_interrupt", boolean, {media, {"暂停", boolean}});
    c.command(390, "平台本地媒体名称", "e_media_alias", string, {media});
    c.command(391, "平台调整媒体声道", "e_media_set_volume", boolean,
              {media, {"左声道", integer}, {"右声道", integer}});
    c.command(392, "平台读取媒体声道", "e_media_volume", integer, {media, {"右声道", boolean}});
    c.command(393, "平台波形编码状态", "e_media_encoder", boolean, {encoder, {"初始化", boolean}});
    c.command(394, "平台本地波形转换", "e_media_convert", boolean,
              {encoder,
               {"源文件", string},
               {"目标文件", string},
               {"采样率", integer},
               {"声道数", integer},
               {"位深度", integer}});
}
} // namespace e::catalog
