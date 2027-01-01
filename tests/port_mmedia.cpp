#include "port_test.hpp"
#include "port_frames.hpp"
#include "platform/midi.hpp"

namespace e::test {
namespace {
void midiTests() {
    using namespace rt::midi;
    struct State {
        QVector<Device> devices{{"本地甲", "a", 1, 0}, {"本地乙", "b", 2, 0}};
        QVector<Event> sent;
        int closed = 0;
        bool busy = false;
    } state;
    struct MemoryPort final : Port {
        State &state;
        Device device;
        MemoryPort(State &s, Device d) : state(s), device(std::move(d)) {}
        bool connected() const override { return state.devices.contains(device); }
        bool send(Event event) override {
            if (state.busy)
                return false;
            state.sent.append(event);
            return true;
        }
        bool close() override {
            ++state.closed;
            return true;
        }
    };
    {
        Session session({[&] { return state.devices; },
                         [&](const Device &d) -> std::unique_ptr<Port> {
                             return state.devices.contains(d) ? std::make_unique<MemoryPort>(state, d)
                                                              : nullptr;
                         }});
        require(session.count() == 2 && session.name(0) == "本地甲" && session.name(2).isEmpty() &&
                    !session.select(-1) && !session.select(2) && session.select(0),
                "MIDI 内存输出设备选择");
        require(session.connected() && session.send({Event::Program, 15, 126}) &&
                    session.program(15) == 126 && session.program(0) == 0 &&
                    state.sent.last().status() == 0xcf,
                "MIDI 独立通道与音色");
        state.busy = true;
        require(!session.send({Event::Program, 15, 2}) && session.program(15) == 126,
                "MIDI 写失败不得提交音色");
        state.busy = false;
        require(!session.send({Event::On, 0, 128}) && !session.send({Event::Off, 16, 0}) &&
                    !session.send({Event::Program, -1, 0}) && state.sent.size() == 1,
                "MIDI 通道和数据范围校验");
        state.devices[1].key = "c";
        require(!session.select(1) && session.connected() && session.count() == 2 && session.select(1) &&
                    session.program(15) == 0 && state.closed == 1,
                "MIDI 设备变化后须刷新快照");
        require(session.send({Event::On, 15, 127}) && state.sent.last().status() == 0x9f,
                "MIDI 单个内存事件");
    }
    require(state.closed == 2 && state.sent.size() == 3 && state.sent.last().status() == 0x8f &&
                state.sent.last().value == 127,
            "MIDI 析构仅清理本实例的未结束事件");
    struct NoMidi {
        QByteArray previous = qgetenv("ECC_DISABLE_MIDI");
        NoMidi() { require(qputenv("ECC_DISABLE_MIDI", "1"), "无法禁用系统 MIDI 输出"); }
        ~NoMidi() {
            if (previous.isNull())
                qunsetenv("ECC_DISABLE_MIDI");
            else
                qputenv("ECC_DISABLE_MIDI", previous);
        }
    } disable;
    auto p = Project::create("本地MIDI");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{{"名称", "输出1"}, {"类型", "MIDI演奏"}, {"宽度", 32}, {"高度", 32}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 eMMedia
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 i, 整数型
.局部变量 数量, 整数型
调试输出 (输出1.取设备数量 (), 输出1.取设备名 (0) ＝ “”, 输出1.打开 (0), 输出1.是否打开 (), 输出1.关闭 ())
调试输出 (输出1.取乐器数量 (), 输出1.取乐器序号 (), 输出1.取乐器序号 (15), 输出1.取乐器序号 (16))
调试输出 (输出1.取乐器名 (0) ＝ “”, 输出1.取乐器名 (128) ＝ “”, 输出1.取乐器名 (26), 输出1.取乐器名 (127))
.计次循环首 (输出1.取乐器数量 (), i)
    .如果真 (输出1.取乐器名 (i) ≠ “”)
        数量 ＝ 数量 ＋ 1
    .如果真结束
.计次循环尾 ()
调试输出 (数量, 输出1.取乐器名 (1), 输出1.取乐器名 (40), 输出1.取乐器名 (117))
调试输出 (输出1.置乐器 (0), 输出1.置乐器 (128), 输出1.置乐器 (1, 15), 输出1.奏 (255), 输出1.停奏 (128, 16))
结束 ()
)ecc";
    expectProject(p,
                  "0 真 假 假 真\n127 1 1 0\n真 真 Acoustic Guitar (steel)Electric Guitar (jazz) Gunshot\n"
                  "127 Acoustic Grand Piano Violin Melodic Tom\n假 假 假 假 假\n");
}
void playbackComponents() {
    auto p = Project::create("非可视媒体组件");
    const auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{{"名称", "媒体播放1"}, {"类型", "媒体播放"}, {"宽度", 32}, {"高度", 32}},
                        Json{{"名称", "媒体播放2"}, {"类型", "媒体播放"}, {"宽度", 32}, {"高度", 32}},
                        Json{{"名称", "转换1"}, {"类型", "音频转换"}, {"宽度", 32}, {"高度", 32}},
                        Json{{"名称", "转换2"}, {"类型", "音频转换"}, {"宽度", 32}, {"高度", 32}},
                        Json{{"名称", "画面"}, {"类型", "分组框"}, {"宽度", 120}, {"高度", 80}}};
    p.files[path] = dump(form);
    // The generated AVI has no audio stream. The tiny silent PCM fixture
    // is only converted, never played or sent to an output device.
    p.files[p.paths("源码").first()] = Str(R"ecc(.版本 2
.支持库 eMMedia
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 窗, 整数型
.局部变量 时间点, 整数型
.局部变量 另一媒体, 媒体播放
.局部变量 另一编码器, 音频转换
窗 ＝ 画面.取窗口句柄 ()
调试输出 (媒体播放1.取状态 (), 媒体播放1.置句柄 (窗), 媒体播放1.取句柄 () ＝ 窗)
调试输出 (写到文件 (“画面.avi”, %1), 媒体播放1.打开 (“画面.avi”), 媒体播放1.是否视频 ())
调试输出 (媒体播放1.播放 (650), 媒体播放1.暂停 (), 媒体播放2.取状态 (), 另一媒体.取状态 ())
时间点 ＝ 媒体播放1.取位置 ()
调试输出 (媒体播放1.置句柄 (0), 媒体播放1.取句柄 (), 媒体播放1.取状态 (), 媒体播放1.取位置 () ＝ 时间点)
调试输出 (媒体播放1.置句柄 (窗), 媒体播放1.取位置 () ＝ 时间点, 媒体播放1.置句柄 (-1), 媒体播放1.取句柄 () ＝ 窗)
调试输出 (媒体播放1.停止 (), 媒体播放1.关闭 (), 媒体播放2.取句柄 (), 媒体播放1.取状态 ())
调试输出 (转换1.初始化 (), 转换1.取当前编码器 (), 转换1.取编码数 (), 转换2.取编码数 (), 另一编码器.取编码数 ())
写到文件 (“静音.wav”, {82,73,70,70,40,0,0,0,87,65,86,69,102,109,116,32,16,0,0,0,1,0,1,0,64,31,0,0,128,62,0,0,2,0,16,0,100,97,116,97,4,0,0,0,0,0,0,0})
调试输出 (转换2.转换 (“静音.wav”, “结果.wav”, 7), 转换1.转换 (“静音.wav”, “结果.wav”, 7), 取字节集长度 (读入文件 (“结果.wav”)))
结束 ()
)ecc")
                                           .arg(solidFrames())
                                           .toUtf8();
    expectProject(
        p, "0 真 真\n真 真 真\n真 真 0 0\n真 0 3 真\n真 真 假 真\n真 真 0 0\n真 PCM 24 0 0\n假 真 60\n");
}
} // namespace
void mmediaTests() {
    const auto api = nativeLibrary("eMMedia");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size() == 62 && api.nativeTypes.size() == 6 &&
                api.nativeComponents == QSet<int>{1, 2, 3, 4, 6, 8},
            "多媒体支持库原生接口数量");
    const Str file = "installed/e/lib/eMMedia.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.enumOrder == sdk.enumOrder && api.enums == sdk.enums,
                "多媒体支持库枚举与版本");
        for (int n : {1, 2, 3, 4, 6, 7, 8})
            require(api.types.value(n - 1) == sdk.types.value(n - 1) &&
                        api.typeEnglish.value(n - 1) == sdk.typeEnglish.value(n - 1),
                    "多媒体原版对象 " + sdk.types.value(n - 1));
        for (int n : api.nativeComponents)
            require(api.props.value(n) == sdk.props.value(n) && api.events.value(n) == sdk.events.value(n),
                    "多媒体非可视组件属性和事件 " + sdk.types.value(n - 1));
        for (int i : api.nativeSymbols.keys()) {
            auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(sdk.members.value(api.sourceOwners.value(i)).contains(i) &&
                        api.commands.value(i) == sdk.commands.value(i) &&
                        api.group.value(i) == sdk.group.value(i) && a.args == b.args &&
                        a.result == b.result && a.defaults == b.defaults && a.english == b.english,
                    "多媒体原版接口 " + sdk.commands.value(i));
        }
    }
    midiTests();
    playbackComponents();
    auto p = Project::create("eMMedia");
    p.files[p.paths("源码").first()] = Str(R"ecc(.版本 2
.支持库 eMMedia
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 媒体, 媒体播放
.局部变量 编码, 音频转换
.局部变量 左, 整数型
.局部变量 右, 整数型
.局部变量 窗, 整数型
.局部变量 单声道, 逻辑型
.局部变量 频率, 整数型
.局部变量 大小, 整数型
窗 ＝ _启动窗口.取窗口句柄 ()
调试输出 (媒体.取状态 (), 媒体.置句柄 (-1), 媒体.置句柄 (窗), 媒体.取句柄 () ＝ 窗)
调试输出 (写到文件 (“双色.avi”, %1), 媒体.打开 (“双色.avi”))
调试输出 (媒体.是否视频 (), 媒体.取状态 (), 媒体.取长度 (), 媒体.取总时间 (), 媒体.取比率 (), 媒体.取位置 ())
调试输出 (媒体.播放 (510, -1), 媒体.暂停 (), 媒体.取状态 (), 媒体.取位置 () ≥ 500)
调试输出 (媒体.停止 (), 媒体.取状态 (), 媒体.取位置 (), 媒体.取别名 () ≠ “”, 媒体.关闭 ())
调试输出 (媒体.取状态 (), 媒体.打开 (“https://example.invalid/audio.wav”), 媒体.打开 (“不存在.wav”))
写到文件 (“静音.wav”, {82,73,70,70,40,0,0,0,87,65,86,69,102,109,116,32,16,0,0,0,1,0,1,0,64,31,0,0,128,62,0,0,2,0,16,0,100,97,116,97,4,0,0,0,0,0,0,0})
调试输出 (媒体.打开 (“静音.wav”), 媒体.是否视频 (), 媒体.取状态 (), 媒体.取长度 ())
调试输出 (媒体.置音量 (35, 46), 媒体.置音量 (, 91), 媒体.取音量 (左, 右))
调试输出 (左, 右)
媒体.置音量 (101, 30)
媒体.取音量 (, 右)
调试输出 (左, 右, 媒体.关闭 ())
调试输出 (编码.取编码数 (), 编码.初始化 (), 编码.取编码器数 (), 编码.取编码器名 (0), 编码.取编码数 ())
调试输出 (编码.置当前编码器 (“无效”), 编码.置当前编码器 (“pcm”), 编码.取当前编码器 ())
调试输出 (编码.取编码信息 (7, 单声道, 频率, 大小))
调试输出 (单声道, 频率, 大小)
调试输出 (编码.转换 (“静音.wav”, “双声道.wav”, 7), 取字节集长度 (读入文件 (“双声道.wav”)))
调试输出 (编码.转换 (“双色.avi”, “双声道.wav”, 7), 编码.转换 (“静音.wav”, “双声道.wav”, -1), 取字节集长度 (读入文件 (“双声道.wav”)))
调试输出 (编码.转换 (“双声道.wav”, “双声道.wav”, 0), 取字节集长度 (读入文件 (“双声道.wav”)))
结束 ()
)ecc")
                                           .arg(solidFrames())
                                           .toUtf8();
    expectProject(
        p, "0 假 真 真\n真 真\n真 2 1000 1 2 0\n真 真 3 真\n真 2 0 真 真\n0 假 假\n真 假 2 1\n"
           "真 真 真\n35 91\n35 30 真\n0 真 1 PCM 24\n假 真 PCM\n真\n假 16 512\n真 60\n假 假 60\n真 48\n");
}
} // namespace e::test
