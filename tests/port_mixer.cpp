#include "port_test.hpp"
#include "../src/platform/mixer.hpp"

namespace e::test {
namespace {
using namespace e::rt::mixer;
struct MemoryOutput final : Device {
    Levels current{1000, 2000};
    bool silent = false, volumeAvailable = true, muteAvailable = true;
    int writes = 0;
    MemoryOutput() { name = "模拟输出"; }
    bool read(Levels &levels) override {
        levels = current;
        return volumeAvailable;
    }
    bool muted(bool &value) override {
        value = silent;
        return muteAvailable;
    }
    bool write(Levels levels) override {
        if (!volumeAvailable)
            return false;
        ++writes;
        current = levels;
        return true;
    }
    bool mute(bool value) override {
        if (!muteAvailable)
            return false;
        ++writes;
        silent = value;
        return true;
    }
};
void memoryMixer() {
    for (int n = 0; n <= maximum; ++n)
        require(fromScalar(toScalar(n)) == n, "主音量在系统标量与原版整数间转换");
    require(fromScalar(-.1) < 0 && fromScalar(1.1) < 0, "输出标量范围");
    int values[]{123, 456};
    auto read = [&](int n, int &v) {
        v = values[n];
        return true;
    };
    auto write = [&](int n, int v) {
        if (n == 1)
            return false;
        values[n] = v;
        return true;
    };
    require(!setPair(true, 12, 34, read, write) && values[0] == 123 && values[1] == 456,
            "第二声道失败时恢复第一声道");
    require(!setPair(false, 1, 2, read, write) && values[0] == 123 && setPair(false, 3, 3, read, write) &&
                values[0] == 3,
            "单声道只接受相同的左右设置");

    auto output = std::make_shared<MemoryOutput>();
    Controller c;
    static int volumeChanges, muteChanges;
    volumeChanges = muteChanges = 0;
    c.handlers["音量改变"] = [](const QVariantList *args) {
        if (args->isEmpty())
            ++volumeChanges;
        return 0;
    };
    c.handlers["静音改变"] = [](const QVariantList *args) {
        if (args->isEmpty())
            ++muteChanges;
        return 0;
    };
    require(c.open(output) == 3 && c.name() == "模拟输出", "独立打开主声道和静音控制");
    int left = 0, right = 0;
    require(c.levels(&left, &right) && left == 1000 && right == 2000 && !c.muted() && !output->writes,
            "获取双声道时不改变音量");
    require(!c.setLevels({-1, 1}) && !c.setLevels({1, 65536}) && !output->writes, "越界音量不写入");
    require(c.setLevels({0, 65535}) && c.mute(true) && c.muted() && c.levels(&left, &right) && left == 0 &&
                right == 65535,
            "模拟设备调整主音量并静音");
    c.poll();
    require(volumeChanges == 1 && muteChanges == 1, "事件只在值改变后触发一次");
    output->current.right = 42;
    output->silent = false;
    c.poll();
    require(volumeChanges == 2 && muteChanges == 2, "观察已打开输出控制的外部变化");
    std::unique_ptr<Controller> copy(c.clone());
    require(c.close(true, false) && c.state() == 2 && !c.setLevels({4, 5}) && copy->state() == 3,
            "单独关闭音量并保留静音");
    require(!c.levels(&left, &right) && left == 0 && right == 65535 && !c.close(true, false),
            "未打开音量时保留参考参数");
    require(c.close(true, true) && !c.state() && !c.mute(true) && c.name().isEmpty() && output->writes == 2,
            "关闭不写设备");
    output->muteAvailable = false;
    require(c.open(output) == 1 && !c.mute(true), "只提供音量");
    output->muteAvailable = true;
    output->volumeAvailable = false;
    require(c.open(output) == 2 && !c.levels(&left, &right), "只提供静音");
    output->muteAvailable = false;
    require(!c.muted() && !c.state() && !c.open(output) && !c.open({}), "设备不可用时清除打开状态");
}
struct NoDevice {
    const Bytes old = qgetenv("ECC_DISABLE_MIXER");
    NoDevice() { require(qputenv("ECC_DISABLE_MIXER", "1"), "无法禁用系统音量后端"); }
    ~NoDevice() {
        if (old.isNull())
            qunsetenv("ECC_DISABLE_MIXER");
        else
            qputenv("ECC_DISABLE_MIXER", old);
    }
};
} // namespace
void mixerTests() {
    NoDevice disable;
    memoryMixer();
    const auto api = nativeLibrary("eMMedia");
    require(api.nativeComponents.contains(1) && api.events.value(1) == QStringList{"音量改变", "静音改变"},
            "系统音量组件及原版事件");
    expectRun("eMMedia", R"ecc(.局部变量 控制, 系统音量
.局部变量 左, 整数型
.局部变量 右, 整数型
左 ＝ 17
右 ＝ 52
调试输出 (控制.是否打开 (), 控制.是否打开 (0), 控制.是否打开 (1), 控制.关闭 ())
调试输出 (控制.打开 (#音量类型.主音量), 控制.打开 (#音量类型.波形), 控制.打开 (#音量类型.麦克), 控制.打开 (0))
调试输出 (控制.取最大音量 (), 控制.取最小音量 (), 控制.取静音 (), 控制.置静音 (真))
调试输出 (控制.取音量 (左, 右), 控制.置音量 (0, 0), 控制.置音量 (-1, 65536))
调试输出 (左, 右, 控制.取设备号 (), 控制.取设备号 (1), 控制.取设备名 () ＝ “”, 控制.取设备名 (1) ＝ “”)
返回 (0))ecc",
              "假 假 假 假\n0 0 0 0\n0 0 假 假\n假 假 假\n17 52 0 0 真 真\n");
}
} // namespace e::test
