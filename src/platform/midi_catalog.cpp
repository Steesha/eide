#include "../libs/catalog.hpp"

namespace e::catalog {
void addMidiPlatform(Catalog &c) {
    c.types << "平台本地MIDI输出";
    c.nativeTypes[c.types.size()] = "e_midi_new";
    Parameter device{"实例", Id(c.types.size())}, index{"设备序号", integer}, channel{"通道", integer};
    c.command(1420, "平台MIDI设备数量", "e_midi_count", integer, {device});
    c.command(1421, "平台MIDI设备名称", "e_midi_name", string, {device, index});
    c.command(1422, "平台MIDI打开设备", "e_midi_open", boolean, {device, index});
    c.command(1423, "平台MIDI是否打开", "e_midi_connected", boolean, {device});
    c.command(1424, "平台MIDI关闭设备", "e_midi_close", boolean, {device});
    c.command(1425, "平台MIDI选择音色", "e_midi_set_program", boolean,
              {device, channel, {"音色", integer}});
    c.command(1426, "平台MIDI当前音色", "e_midi_program", integer, {device, channel});
    c.command(1427, "平台MIDI音符事件", "e_midi_note", boolean,
              {device, channel, {"音符", integer}, {"按下", boolean}});
}
} // namespace e::catalog
