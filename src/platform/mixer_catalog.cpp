#include "../libs/catalog.hpp"

namespace e::catalog {
void addMixerPlatform(Catalog &c) {
    c.types << "平台输出音量";
    c.nativeTypes[c.types.size()] = "e_mixer_new";
    Parameter output{"实例", Id(c.types.size())};
    c.command(1440, "平台打开主输出", "e_mixer_open", integer, {output},
              "打开当前默认输出。返回 1 表示支持音量，2 表示支持静音，3 表示两者都支持，0 表示不可用。");
    c.command(1441, "平台主输出状态", "e_mixer_state", integer, {output});
    c.command(1442, "平台关闭主输出", "e_mixer_close", boolean,
              {output, {"音量", boolean}, {"静音", boolean}});
    c.command(1443, "平台读取主输出静音", "e_mixer_muted", boolean, {output});
    c.command(1444, "平台设置主输出静音", "e_mixer_mute", boolean, {output, {"静音", boolean}});
    c.command(1445, "平台读取主输出声道", "e_mixer_levels", boolean,
              {output, {"左", integer, ref}, {"右", integer, ref}});
    c.command(1446, "平台设置主输出声道", "e_mixer_set_levels", boolean,
              {output, {"左", integer}, {"右", integer}});
    c.command(1447, "平台主输出名称", "e_mixer_name", string, {output});
}
} // namespace e::catalog
