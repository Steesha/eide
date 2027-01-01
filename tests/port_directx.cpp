#include "port_test.hpp"

namespace e::test {
void directxTests() {
    const auto api = nativeLibrary("EdirectX");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size() == 184 &&
                api.nativeTypes.size() == 7 && api.nativeRecords.size() == 2 && api.enums.size() == 3,
            "EdirectX 原生对象与成员");
    require(api.signatures.value(39).english == "StartFeedback" &&
                api.signatures.value(40).english == "EndFeedback",
            "保留手柄振动命令的英文补全词");
    const Str file = "installed/e/lib/EdirectX.fne";
    if (QFileInfo::exists(file)) {
        const auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.enumOrder == sdk.enumOrder && api.enums == sdk.enums,
                "EdirectX 枚举及原始编号");
        for (int n : {1, 2, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}) {
            require(api.types.value(n - 1) == sdk.types.value(n - 1) &&
                        api.typeEnglish.value(n - 1) == sdk.typeEnglish.value(n - 1) &&
                        api.memberEnglish.value(n) == sdk.memberEnglish.value(n),
                    "EdirectX 原版类型 " + sdk.types.value(n - 1));
        }
        for (int n : {12, 13})
            require(api.props.value(n) == sdk.props.value(n) &&
                        api.propTypes.value(n) == sdk.propTypes.value(n),
                    "EdirectX 记录 " + sdk.types.value(n - 1));
        for (auto i : api.nativeSymbols.keys()) {
            auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(sdk.members.value(api.sourceOwners.value(i)).contains(i) &&
                        api.commands.value(i) == sdk.commands.value(i) && a.result == b.result &&
                        a.args == b.args && a.english == b.english && a.defaults == b.defaults,
                    "EdirectX 原版命令 " + sdk.commands.value(i));
        }
    }
    struct NoGamepad {
        QByteArray previous = qgetenv("ECC_DISABLE_GAMEPAD");
        NoGamepad() { require(qputenv("ECC_DISABLE_GAMEPAD", "1"), "无法禁用系统手柄"); }
        ~NoGamepad() {
            if (previous.isNull())
                qunsetenv("ECC_DISABLE_GAMEPAD");
            else
                qputenv("ECC_DISABLE_GAMEPAD", previous);
        }
    } disabled;
    auto p = Project::create("EdirectX");
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 EdirectX
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 窗, 整数型
.局部变量 显示, 屏幕
.局部变量 甲, 页面
.局部变量 乙, 页面
.局部变量 前端, 页面
.局部变量 区域, 矩形
.局部变量 色表, 调色板单元, , "0"
.局部变量 掩体, 字节型, , "8"
.局部变量 副本, 字节型, , "0"
.局部变量 图层, 滚动页面
.局部变量 图元, 精灵
.局部变量 其他, 精灵
.局部变量 邻居, 精灵
.局部变量 输入, 输入设备
.局部变量 另一输入, 输入设备
.局部变量 键名, 文本型
.局部变量 横, 整数型
.局部变量 纵, 整数型
.局部变量 声场, 声音
.局部变量 波形, WAVE声音
窗 ＝ _启动窗口.取窗口句柄 ()
调试输出 (显示.创建窗口模式 (-1, 16, 16), 显示.创建窗口模式 (窗, 16, 16))
调试输出 (显示.取宽度 (), 显示.取高度 (), 显示.取色深 (), 显示.是否全屏 ())
甲 ＝ 显示.取后台页面 ()
前端 ＝ 显示.取前端页面 ()
调试输出 (显示.填充 (255), 显示.交换页面 (真, 假, 假))
调试输出 (前端.取像素颜色 (1, 1), 甲.取像素颜色 (1, 1), 甲.取像素颜色 (-1, 0))
调试输出 (甲.置像素颜色 (1, 1, 65280), 乙.建空页面 (显示, 4, 2, #内存类别.系统主存))
调试输出 (前端.取像素颜色 (1, 1), 甲.取像素颜色 (1, 1), 乙.取宽度 (), 乙.取高度 ())
乙.填充页面 (0)
乙.置像素颜色 (1, 0, 1)
乙.置像素颜色 (2, 0, 2)
乙.置像素颜色 (3, 0, 3)
乙.置顶点关键色 ()
甲.填充页面 (42)
调试输出 (乙.透空块复制 (甲, 0, 0, ), 乙.水平块复制 (甲, 0, 2, ))
调试输出 (甲.取像素颜色 (0, 0), 甲.取像素颜色 (1, 0), 甲.取像素颜色 (0, 2), 甲.取像素颜色 (2, 2))
区域.左边 ＝ 1
区域.右边 ＝ 3
区域.底边 ＝ 1
调试输出 (乙.块复制 (甲, 4, 4, 区域), 乙.缩放块复制 (甲, 8, 8, , 2))
调试输出 (甲.取像素颜色 (4, 4), 甲.取像素颜色 (5, 4), 甲.取像素颜色 (15, 8))
掩体 [2] ＝ 255
调试输出 (乙.置透明掩体 (掩体))
复制数组 (副本, 乙.取透明掩体 ())
调试输出 (取数组成员数 (副本), 副本 [2])
调试输出 (图层.页面创建 (乙), 图层.向左滚动 (1), 图层.绘制页面 (甲))
调试输出 (甲.取像素颜色 (0, 0), 甲.取像素颜色 (1, 0), 甲.取像素颜色 (6, 0))
调试输出 (显示.置调色板颜色 (1, 5, 6, 7), 显示.取调色板 (1, 1, 色表))
调试输出 (取数组成员数 (色表), 色表 [1].红色值, 色表 [1].绿色值, 色表 [1].兰色值)
调试输出 (乙.保存 (“色块.bmp”))
调试输出 (图元.创建精灵对象 (显示, “色块.bmp”, 4, 2, 1, ), 其他.创建精灵对象 (显示, “色块.bmp”, 4, 2, 1, ))
图元.置精灵位置 (1, 2)
其他.置精灵位置 (2, 2)
图元.置下一个精灵 (其他)
邻居 ＝ 图元.取下一个精灵 ()
调试输出 (图元.取祯数 (), 邻居.取精灵横坐标 (), 图元.是否碰撞 (其他), 图元.SpriteHitPixel (其他))
调试输出 (图元.绘画 (甲, 0, 0, 0))
调试输出 (甲.取像素颜色 (3, 2))
调试输出 (输入.初始化 (窗), 输入.选择输入设备 (真, 真, 假), 输入.置鼠标边界 (0, 0, 14, 9))
调试输出 (输入.鼠标控制面板 (-1), 输入.控制器控制面板 (-1))
调试输出 (另一输入.初始化 (窗), 另一输入.选择输入设备 (假, 假, 真), 输入.置控制器独占 (真))
调试输出 (输入.选择输入设备 (真, 真, 真), 输入.置控制器独占 (真), 另一输入.置控制器独占 (真))
调试输出 (输入.控制器开始振动 (-10001), 输入.控制器开始振动 (10001), 输入.控制器开始振动 (-10000), 输入.控制器停止振动 ())
调试输出 (输入.是否有控制器 (), 输入.取控制器键数 (), 输入.控制器开始振动 (10000), 输入.控制器停止振动 ())
调试输出 (输入.选择输入设备 (真, 真, 假), 另一输入.置控制器独占 (真), 另一输入.置控制器独占 (假))
输入.置鼠标有界位置 (20, -2)
输入.取鼠标有界位置 (横, 纵)
调试输出 (横, 纵, 输入.取键名 (#键值常量.键A, 键名))
调试输出 (键名, #键值常量.键A, #键值常量.键a, #键值常量.鼠标左击)
调试输出 (声场.初始化 (窗, ), 声场.置数字输出音量 (40, 50))
调试输出 (声场.取数字输出音量 (#声音常量.左声道), 声场.取数字输出音量 (#声音常量.右声道))
写到文件 (“静音.wav”, {82,73,70,70,40,0,0,0,87,65,86,69,102,109,116,32,16,0,0,0,1,0,1,0,64,31,0,0,128,62,0,0,2,0,16,0,100,97,116,97,4,0,0,0,0,0,0,0})
调试输出 (波形.载入Wave文件 (声场, “静音.wav”, ), 波形.取频率 (), 波形.是否正在播放 ())
波形.置音量 (-300)
波形.置声道平衡 (80)
调试输出 (波形.取音量 (), 波形.取声道平衡 (), 波形.停止 ())
结束 ()
)ecc";
    expectProject(
        p,
        "假 真\n16 16 32 假\n真 真\n255 255 -1\n真 真\n255 65280 4 2\n真 真\n42 1 3 1\n真 真\n1 2 3\n"
        "真\n8 255\n真 真 真\n1 2 3\n真 真\n1 5 6 7\n真\n真 真\n1 2 真 真\n真\n2\n"
        "真 真 真\n假 假\n真 真 假\n真 真 假\n假 假 假 假\n假 0 假 假\n真 真 真\n14 0 真\nA 65 97 256\n真 真\n50 40\n真 8000 假\n-300 80 真\n");
}
} // namespace e::test
