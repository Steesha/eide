#include "port_test.hpp"
#include <QtEndian>

namespace e::test {
void imageGroupsTests() {
    const auto lib = nativeLibrary("iext2");
    require(!lib.sourceProject.isEmpty() && lib.nativeSymbols.size() == 10 &&
                lib.implementations.size() == 10 && lib.nativeWidgetCommands.size() == 108 &&
                lib.nativeRecords == QSet<int>{4, 5} && lib.recordDefinitions.size() == 2,
            "扩展界面库二的控件、格式记录和可跳转命令");
    const Str file = "installed/e/lib/iext2.fne";
    if (QFileInfo::exists(file)) {
        const auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.commands == sdk.commands && lib.members == sdk.members && lib.group == sdk.group &&
                    lib.constants == sdk.constants,
                "扩展界面库二的命令分类、编号和常量");
        require(lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.memberEnglish == sdk.memberEnglish && lib.props == sdk.props &&
                    lib.propTypes == sdk.propTypes && lib.events == sdk.events,
                "扩展界面库二的控件、属性、记录及事件");
        for (int id = 0; id < lib.commands.size(); ++id) {
            auto a = lib.signatures.value(id), b = sdk.signatures.value(id);
            require(a.args == b.args && a.english == b.english && a.variadic == b.variadic &&
                        a.defaults == b.defaults && a.result == b.result,
                    "扩展界面库二的原版签名 " + Str::number(id));
        }
    }
    // A 2 x 2, 24-bit bottom-up bitmap with one keyed white corner.
    auto bmp =
        Bytes::fromHex("424d460000000000000036000000280000000200000002000000010018000000"
                       "00001000000000000000000000000000000000000000ff0000ff00000000ffffff00ff000000");
    auto ico = Bytes::fromHex("00000100010002020000010018004000000016000000") + bmp.mid(14) + Bytes(8, 0);
    qToLittleEndian<quint32>(4, ico.data() + 30);
    auto literal = [](const Bytes &value) {
        QStringList numbers;
        for (uchar c : value)
            numbers << Str::number(c);
        return "{" + numbers.join(',') + "}";
    };
    expectRun(
        "iext2",
        Str(R"ecc(.局部变量 图组, 字节集
.局部变量 图片, 字节集
.局部变量 副本, 字节集
.局部变量 小组, 字节集
图片 ＝ %1
调试输出 (加入图片 (图组, 图片), 取图片组图片数 (图组))
图组 ＝ 建空图片组 (2, 2)
调试输出 (取字节集长度 (图组), 取图片组图片数 (图组), 取字节集左边 (图组, 4) ＝ {77, 73, 84, 76})
调试输出 (加入图片 (图组, 图片))
调试输出 (取图片组图片数 (图组), 取图片组图片 (图组, 0) ＝ 图片, 取字节集中间 (取图片组图片 (图组, 0, 255), 63, 3) ＝ {0, 0, 255})
副本 ＝ 图组
调试输出 (删除图片组图片 (图组, 0, 0), 图组 ＝ 副本, 取字节集中间 (取图片组图片 (图组, 0, 0), 63, 3) ＝ {0, 0, 0})
小组 ＝ 建空图片组 (1, 1)
加入图片 (小组, 图片)
副本 ＝ 合并图片组 (小组, 图组)
调试输出 (取图片组图片数 (小组), 取图片组图片数 (副本), 取图片组图片数 (图组))
调试输出 (删除图片组图片 (副本, 1), 删除图片组图片 (副本, 99))
调试输出 (取图片组图片数 (副本), 取字节集长度 (取图片组图片 (副本, -1)))
调试输出 (删除图片组图片 (副本, 0, 9))
调试输出 (取图片组图片数 (副本), 取字节集长度 (建空图片组 (-1, 2)))
写到文件 (“颜色.ico”, %2)
调试输出 (取文件内图标数 (“颜色.ico”), 提取加入图片 (图组, “颜色.ico”), 取文件内图标数 (“没有.ico”))
调试输出 (取图片组图片数 (图组), 取图片组图片 (图组, 1) ＝ 图片)
副本 ＝ 图组
调试输出 (提取加入图片 (图组, “颜色.ico”, 1, 真), 加入图片 (图组, {1, 2, 3}))
调试输出 (图组 ＝ 副本, 取图片组图片数 ({77, 73, 84, 76}))
返回 (0))ecc")
            .arg(literal(bmp), literal(ico)),
        "-1 0\n268 0 真\n0\n1 真 真\n假 真 真\n2 3 1\n真 假\n2 0\n真\n0 0\n1 1 0\n2 真\n-1 -1\n真 0\n");
    auto project = Project::create("系统图片组", false);
    project.files[project.paths("源码").first()] = Str(R"ecc(.版本 2
.支持库 ePlatform
#如果定义 WINDOWS
#如果定义 WIN64
.DLL命令 释放图片组, 逻辑型, “comctl32.dll”, “ImageList_Destroy”
.参数 句柄, 长整数型
#否则
.DLL命令 释放图片组, 逻辑型, “comctl32.dll”, “ImageList_Destroy”
.参数 句柄, 整数型
#如果结束
#如果结束
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 图组, 字节集
.局部变量 原图, 字节集
.局部变量 句柄, 长整数型
图组 ＝ 平台建空图片组 (2, 2)
图组[23] ＝ 1
图组[24] ＝ 2
图组[25] ＝ 3
图组[26] ＝ 0
原图 ＝ %1
调试输出 (平台加入图片 (图组, 原图, 16777215), 取字节集中间 (图组, 23, 4) ＝ {1,2,3,0})
调试输出 (平台保存系统图片组 (0) ＝ {}, 平台还原系统图片组 (取字节集左边 (图组, 62)) ＝ 0)
句柄 ＝ 平台还原系统图片组 (图组)
#如果定义 WINDOWS
图组 ＝ 平台保存系统图片组 (句柄)
调试输出 (句柄 ≠ 0, 释放图片组 (句柄), 平台取图片组图片数 (图组))
调试输出 (平台取图片组图片 (图组, 0, 16777215) ＝ 原图, 取字节集中间 (图组, 23, 4) ＝ {1,2,3,0})
调试输出 (取字节集中间 (平台取图片组图片 (图组, 0, 255), 63, 3) ＝ {0,0,255})
#否则
调试输出 (句柄 ＝ 0)
#如果结束
返回 (0)
)ecc")
                                                       .arg(literal(bmp))
                                                       .toUtf8();
#ifdef Q_OS_WIN
    expectNative(project, "0 真\n真 真\n真 真 1\n真 真\n真\n");
#else
    expectNative(project, "0 真\n真 真\n真\n");
#endif
}
} // namespace e::test
