#include "port_test.hpp"

namespace e::test {
void phoneTests() {
    auto lib = nativeLibrary("PhoneCortrol");
    require(!lib.sourceProject.isEmpty() && lib.nativeComponents.contains(1) &&
                lib.nativeSymbols.size() == 7 && lib.unavailableCommands.size() == 16 &&
                lib.unavailableTypes.contains(6) && lib.extensionCommands.size() == 1,
            "本地语音支持库接口");
    auto sdkFile = Str("installed/e/lib/PhoneCortrol.fne");
    if (QFileInfo::exists(sdkFile)) {
        auto sdk = Library::fromFile(sdkFile);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.memberEnglish == sdk.memberEnglish && lib.enums == sdk.enums &&
                    lib.enumOrder == sdk.enumOrder && lib.events[1] == sdk.events[1] &&
                    lib.props[1] == sdk.props[1] && lib.propTypes[1] == sdk.propTypes[1],
                "语音 SDK 类型、线路属性与枚举");
        for (const auto &name : sdk.events[1]) {
            auto a = lib.eventSignature(1, name), b = sdk.eventSignature(1, name);
            require(a.args == b.args && a.result == b.result, "语音 SDK 事件原型 " + name);
        }
        for (int owner : {1, 6})
            for (int i : sdk.members[owner]) {
                auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
                require(lib.members[owner].contains(i) && lib.commands.value(i) == sdk.commands.value(i) &&
                            a.args == b.args && a.result == b.result && a.english == b.english &&
                            a.defaults == b.defaults,
                        "语音 SDK 方法 " + sdk.commands.value(i));
            }
    }
    auto p = Project::create("本地语音");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{
        {"名称", "电话1"}, {"类型", "电话控制"}, {"左边", 8}, {"顶边", 8}, {"宽度", 32}, {"高度", 32}}};
    p.files[path] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    // A one-sample silent clip, a deliberately truncated file, and failed
    // playback requests only. No audio device or telephone line is opened.
    source = R"ecc(.版本 2
.支持库 PhoneCortrol
.程序集 窗口程序集1
.程序集变量 已播放, 整数型
.子程序 __启动窗口_创建完毕
.局部变量 数据, 字节集
数据 ＝ {82,73,70,70,38,0,0,0,87,65,86,69,102,109,116,32,16,0,0,0,1,0,1,0,64,31,0,0,128,62,0,0,2,0,16,0,100,97,116,97,2,0,0,0,0,0}
写到文件 (“静音.wav”, 数据)
写到文件 (“截断.wav”, 取字节集左边 (数据, 45))
写到文件 (“其他频率.wav”, 取字节集左边 (数据, 24) ＋ {128,62,0,0,0,125,0,0} ＋ 取字节集右边 (数据, 14))
电话1.标记 ＝ “测试”
调试输出 (电话1.标记, 电话1.线路总数, 电话1.线路名称 ＝ “”, 电话1.设置声音文件 (#声音文件.零, “静音.wav”))
调试输出 (电话1.初始化 (), 电话1.设置声音文件 (#声音文件.零, “静音.wav”), 电话1.错误信息 ＝ “”)
调试输出 (电话1.设置声音文件 (#声音文件.一, “截断.wav”), 电话1.错误信息 ≠ “”, 电话1.设置声音文件 (20, “静音.wav”))
调试输出 (电话1.设置声音文件 (#声音文件.一, “其他频率.wav”), 寻找文本 (电话1.错误信息, “8 kHz”, , ) ＞ 0)
调试输出 (电话1.播放 (“静音.wav”, #按键中断.任意键中断), 电话1.播放 (“截断.wav”, #按键中断.不可中断))
调试输出 (电话1.播放数字 (1, #播放数字类型.数字, 1, 0), 寻找文本 (电话1.错误信息, “缺少”, , ) ＞ 0)
调试输出 (电话1.播放数字 (2, #播放数字类型.金额, 2, 0), 电话1.停止 (), 电话1.清除 (), 已播放)
结束 ()

.子程序 _电话1_播放完毕
.参数 文件名, 文本型
已播放 ＝ 已播放 ＋ 1
)ecc";
    expectProject(p, "测试 0 真 假\n真 真 真\n假 真 假\n假 真\n假 假\n假 真\n假 真 真 0\n");
    // Each token is one signed 16-bit sample with value ordinal + 1.
    // Checking the payload directly makes tests independent of sound hardware.
    source = R"ecc(.版本 2
.支持库 PhoneCortrol
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 首部, 字节集
.局部变量 片段, 字节集
.局部变量 数据, 字节集
.局部变量 i, 整数型
.局部变量 成功数, 整数型
首部 ＝ {82,73,70,70,38,0,0,0,87,65,86,69,102,109,116,32,16,0,0,0,1,0,1,0,64,31,0,0,128,62,0,0,2,0,16,0,100,97,116,97,2,0,0,0}
电话1.初始化 ()
.计次循环首 (20, i)
    片段 ＝ 首部 ＋ 到字节集 (到短整数 (i))
    写到文件 (“音片.wav”, 片段)
    .如果真 (电话1.设置声音文件 (i － 1, “音片.wav”))
        成功数 ＝ 成功数 ＋ 1
    .如果真结束
.计次循环尾 ()
调试输出 (成功数)
写到文件 (“音片.wav”, {0})
调试输出 (电话1.设置声音文件 (#声音文件.一, “音片.wav”))
数据 ＝ 电话1.合成数字语音 (-12.03, #播放数字类型.数字, 0)
调试输出 (取字节集长度 (数据), 取字节集左边 (数据, 8) ＝ {82,73,70,70,48,0,0,0}, 取字节集右边 (数据, 12) ＝ {20,0,11,0,3,0,19,0,1,0,4,0})
数据 ＝ 电话1.合成数字语音 (101.05, #播放数字类型.金额, 0)
调试输出 (取字节集长度 (数据), 取字节集右边 (数据, 16) ＝ {2,0,12,0,1,0,2,0,16,0,1,0,6,0,18,0})
数据 ＝ 电话1.合成数字语音 (12, #播放数字类型.数字, 1)
调试输出 (取字节集长度 (数据), 取字节集中间 (数据, 45, 4) ＝ {11,0,0,0}, 取字节集右边 (数据, 4) ＝ {0,0,3,0})
数据 ＝ 电话1.合成数字语音 (0, #播放数字类型.金额, 0)
调试输出 (取字节集右边 (数据, 4) ＝ {1,0,16,0}, 电话1.错误信息 ＝ “”)
调试输出 (取字节集长度 (电话1.合成数字语音 (1, 3, 0)), 取字节集长度 (电话1.合成数字语音 (1, 1, -1)), 取字节集长度 (电话1.合成数字语音 (1, 1, 61)))
电话1.清除 ()
电话1.初始化 ()
调试输出 (取字节集长度 (电话1.合成数字语音 (1, 1, 0)), 电话1.错误信息 ≠ “”)
结束 ()
)ecc";
    expectNative(p, "20\n假\n56 真 真\n60 真\n16048 真 真\n真 真\n0 0 0\n0 真\n");
    bool rejected = false;
    try {
        encodeLegacy(p, {});
    } catch (const Error &err) {
        rejected = err.message.contains("扩展命令");
    }
    require(rejected, "离线合成扩展不可写回原版");
#ifndef ECC_HAS_AUDIO
    expectRun("PhoneCortrol", R"ecc(
.局部变量 语音, 电话控制
写到文件 (“静音.wav”, {82,73,70,70,38,0,0,0,87,65,86,69,102,109,116,32,16,0,0,0,1,0,1,0,64,31,0,0,128,62,0,0,2,0,16,0,100,97,116,97,2,0,0,0,0,0})
语音.初始化 ()
调试输出 (语音.播放 (“静音.wav”, #按键中断.不可中断), 寻找文本 (语音.错误信息, “Multimedia”, , ) ＞ 0)
返回 (0)
)ecc",
              "假 真\n");
#endif
}
} // namespace e::test
