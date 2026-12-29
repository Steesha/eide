#include "port_test.hpp"
#include "port_frames.hpp"

namespace e::test {
void mmediaTests() {
    const auto api=nativeLibrary("eMMedia");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size()==24 &&
            api.nativeTypes.size()==2,"多媒体支持库原生接口数量");
    const Str file="installed/e/lib/eMMedia.fne";
    if(QFileInfo::exists(file)) {
        auto sdk=Library::fromFile(file);
        require(api.guid==sdk.guid && api.major==sdk.major && api.minor==sdk.minor &&
                api.enumOrder==sdk.enumOrder && api.enums==sdk.enums,"多媒体支持库枚举与版本");
        for(int n:{6,7,8}) require(api.types.value(n-1)==sdk.types.value(n-1) &&
                api.typeEnglish.value(n-1)==sdk.typeEnglish.value(n-1),"多媒体原版对象 "+sdk.types.value(n-1));
        for(int i:api.nativeSymbols.keys()) {
            auto a=api.signatures.value(i),b=sdk.signatures.value(i);
            require(sdk.members.value(api.sourceOwners.value(i)).contains(i) &&
                    api.commands.value(i)==sdk.commands.value(i) && a.args==b.args &&
                    a.result==b.result && a.defaults==b.defaults && a.english==b.english,
                    "多媒体原版接口 "+sdk.commands.value(i));
        }
    }
    auto p=Project::create("eMMedia");
    p.files[p.paths("源码").first()]=Str(R"ecc(.版本 2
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
)ecc").arg(solidFrames()).toUtf8();
    expectProject(p,"0 假 真 真\n真 真\n真 2 1000 1 2 0\n真 真 3 真\n真 2 0 真 真\n0 假 假\n真 假 2 1\n"
                    "真 真 真\n35 91\n35 30 真\n0 真 1 PCM 24\n假 真 PCM\n真\n假 16 512\n真 60\n假 假 60\n真 48\n");
}
} // namespace e::test
