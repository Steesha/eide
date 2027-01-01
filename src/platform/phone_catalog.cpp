#include "../libs/catalog.hpp"

namespace e::catalog {
void addPhonePlatform(Catalog &c) {
    c.types << "平台电话语音";
    int id = c.types.size();
    c.nativeTypes[id] = "e_phone_owner";
    c.props[id] = QStringList{"左边",     "顶边",     "宽度",     "高度",   "标记",     "可视",    "禁止",
                              "鼠标指针", "线路总数", "线路名称", "线路号", "线路类型", "错误信息"};
    c.propTypes[id] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型", "逻辑型",
                                  "字节集", "整数型", "文本型", "整数型", "整数型", "文本型"};
    for (int i : {0, 1, 2, 3, 4, 5, 6, 7, 10, 11})
        c.writableProperties[id].insert(c.props[id].at(i));
    Parameter instance{"实例", Id(id)}, file{"本地文件", string};
    c.command(840, "平台语音状态", "e_phone_state", boolean, {instance, {"操作", integer}});
    c.command(841, "平台设置音片", "e_phone_clip", boolean, {instance, {"声音编号", integer}, file});
    c.command(842, "平台播放语音文件", "e_phone_play", boolean, {instance, file});
    c.command(843, "平台拼接音片", "e_phone_render", binary,
              {instance, {"发音顺序", string}, {"间隔秒数", integer}});
    c.command(844, "平台播放语音数据", "e_phone_play_wave", boolean, {instance, {"波形数据", binary}});
    c.command(845, "平台语音失败", "e_phone_message", boolean, {instance, {"原因", string}});
}
} // namespace e::catalog
