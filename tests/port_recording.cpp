#include "port_test.hpp"
#include "platform/recording.hpp"

namespace e::test {
namespace {
using rt::recording::Session;

QByteArray waveData(const Session &s) {
    QBuffer out;
    require(out.open(QIODevice::WriteOnly) && s.writeWave(out), "内存 WAV 写入");
    auto b = out.data();
    require(b.startsWith("RIFF") && b.mid(8, 8) == "WAVEfmt " && b.mid(36, 4) == "data" &&
                qFromLittleEndian<quint32>(b.constData() + 4) == quint32(b.size() - 8) &&
                qFromLittleEndian<quint32>(b.constData() + 40) == quint32(s.position()),
            "WAV 块尺寸");
    return b;
}

void memorySamples() {
    Session take(Session::Kind::Recorder);
    QBuffer empty;
    require(!take.writeWave(empty) && !take.stop() && !take.pause() && !take.begin(7999) &&
                !take.begin(8000, true),
            "空录音不能写出或继续");
    require(take.configure({2, 11025, 16}) && !take.configure({3, 11025, 16}) &&
                !take.configure({2, 44100, 24}) && !take.configure({1, 48000, 16}),
            "录音格式边界");
    require(take.begin(48000) && !take.begin(48000) && !take.configure({}), "录制期间保持格式");
    for (int n = 0; n < 48000; ++n)
        require(take.push(0, 0), "非整数比重采样");
    require(take.position() == 11025 * 4 && take.pause() && !take.active() && !take.push(1, 1) &&
                !take.configure({}) && take.begin(11025, true) && take.push(-32768, 32767) && take.stop() &&
                take.configure({1, 8000, 8}),
            "暂停和继续保留数据，下一次可更改格式");
    auto stereo = waveData(take);
    require(stereo.size() == 44 + 11026 * 4 && stereo.endsWith(QByteArray::fromHex("0080ff7f")) &&
                qFromLittleEndian<quint16>(stereo.constData() + 22) == 2 &&
                qFromLittleEndian<quint32>(stereo.constData() + 24) == 11025 &&
                qFromLittleEndian<quint16>(stereo.constData() + 34) == 16,
            "已完成录音使用原来的声道和位深");
    require(take.begin(8000) && !take.position() && take.push(-32768, -32768) && take.push(-2, 2) &&
                take.push(32767, 32767) && take.stop(),
            "单声道 8 位");
    auto mono = waveData(take);
    require(mono.size() == 48 && mono.mid(44) == QByteArray::fromHex("0080ff00") &&
                qFromLittleEndian<quint32>(mono.constData() + 40) == 3,
            "单声道下混、8 位偏移和奇数块补齐");
    Session tiny(Session::Kind::Recorder, 3);
    require(tiny.begin(8000) && tiny.push(0, 0) && !tiny.push(0, 0) && !tiny.active() &&
                tiny.position() == 2 && waveData(tiny).size() == 46,
            "达到容量上限时仅保留完整的帧");
    Session wave(Session::Kind::Waveform);
    require(!wave.setInterval(0) && !wave.setInterval(1001) && wave.setInterval(1) && wave.bound() == 8 &&
                wave.begin(16000) && !wave.pause(),
            "声波采样窗口");
    for (int i = 0; i < 15; ++i)
        require(wave.push(100, 200), "采样");
    require(wave.sample(0) == Session::missing && wave.push(300, 400) && wave.sample(0) == 150 &&
                wave.sample(7) == 250 && wave.sample(8) == Session::missing &&
                wave.sample(-1) == Session::missing && !wave.position(),
            "窗口采满再发布，索引从零开始");
    require(wave.setInterval(2) && wave.sample(0) == Session::missing && wave.stop() && !wave.push(0, 0),
            "改变窗口和关闭时清除旧声波");
}
} // namespace

void recordingTests() {
    memorySamples();
    // Also disable device access for standalone "e_port_tests recording".
    require(qputenv("ECC_DISABLE_RECORDING", "1"), "无法禁用音频输入");
    auto p = Project::create("录音组件");
    auto file = p.paths("窗口").first();
    auto form = json(p.files[file]);
    form["组件"] =
        List{Json{{"类型", "录音"}, {"名称", "录音1"}}, Json{{"类型", "录音音波"}, {"名称", "音波1"}}};
    p.files[file] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 eMMedia
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 声道, 整数型
.局部变量 频率, 整数型
.局部变量 位深, 整数型
.局部变量 样本, 短整数型
.局部变量 独立, 录音
调试输出 (录音1.置格式 (), 录音1.取格式 (声道, 频率, 位深))
调试输出 (声道, 频率, 位深, 录音1.取位置 ())
调试输出 (录音1.置格式 (2, 44100, 8), 录音1.置格式 (3, 0, 9), 录音1.取格式 (声道, 频率, 位深))
调试输出 (声道, 频率, 位深)
调试输出 (独立.取格式 (声道, 频率, 位深))
调试输出 (声道, 频率, 位深)
调试输出 (录音1.录制 (), 录音1.是否在录制 (), 录音1.暂停 (), 录音1.继续 (), 录音1.停止 ())
调试输出 (录音1.保存文件 (“空.wav”), 文件是否存在 (“空.wav”))
样本 ＝ 1234
调试输出 (音波1.打开 (), 音波1.是否打开 (), 音波1.关闭 (), 音波1.取声波值 (样本, 0))
调试输出 (样本, 音波1.取上限 ())
结束 ()
)ecc";
    expectProject(p, "真 真\n1 8000 16 0\n真 假 真\n2 44100 8\n真\n1 8000 16\n"
                     "假 假 假 假 假\n假 假\n假 假 假 假\n1234 160\n");
}
} // namespace e::test
