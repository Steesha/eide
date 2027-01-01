#include "port_test.hpp"
#include <QtEndian>

namespace e::test {
namespace {
// The fixture contains only a resource directory and a fixed version block.
// It has no executable section or entry point.
Bytes versionFile() {
    Bytes bytes(640, 0);
    auto put16 = [&](int i, quint16 n) {
        qToLittleEndian(n, bytes.data() + i);
    };
    auto put32 = [&](int i, quint32 n) {
        qToLittleEndian(n, bytes.data() + i);
    };
    put16(0, 0x5a4d);
    put32(60, 64);
    put32(64, 0x4550);
    put16(70, 1);
    put16(84, 224);
    put16(88, 0x10b);
    put32(180, 16);
    put32(200, 0x1000);
    put32(204, 256);
    put32(324, 0x1000);
    put32(328, 256);
    put32(332, 384);
    put16(398, 1);
    put32(400, 16);
    put32(404, 0x80000018);
    put16(422, 1);
    put32(424, 1);
    put32(428, 0x80000030);
    put16(446, 1);
    put32(448, 0x804);
    put32(452, 72);
    put32(456, 0x1060);
    put32(460, 92);
    put16(480, 92);
    put16(482, 52);
    const Str root = "VS_VERSION_INFO";
    for (int i = 0; i < root.size(); ++i)
        put16(486 + 2 * i, root.at(i).unicode());
    put32(520, 0xfeef04bd);
    put32(524, 0x10000);
    put32(528, 0x10002);
    put32(532, 0x30004);
    put32(536, 0x50006);
    put32(540, 0x70008);
    return bytes;
}
Bytes shortcutFile() {
    Bytes data(76, 0);
    data.replace(0, 20, Bytes::fromHex("4c0000000114020000000000c000000000000046"));
    data[20] = char(0xfc);
    data[56] = 2;
    data[60] = 3;
    data[64] = 65;
    data[65] = 3;
    for (const auto &value : QStringList{"备注", "示例.txt", "子目录", "示例参数", "图标.ico"}) {
        auto start = data.size();
        data.resize(start + 2 + 2 * value.size());
        qToLittleEndian<quint16>(value.size(), data.data() + start);
        for (int i = 0; i < value.size(); ++i)
            qToLittleEndian<quint16>(value.at(i).unicode(), data.data() + start + 2 + 2 * i);
    }
    data.append(Bytes(4, 0));
    return data;
}
Str literal(const Bytes &bytes) {
    QStringList parts;
    for (uchar n : bytes)
        parts << Str::number(n);
    return "{" + parts.join(",") + "}";
}
} // namespace
void eapiTests() {
    auto api = nativeLibrary("eAPI");
    const QList<int> commands{16, 28, 31, 32, 33, 41, 66, 67, 68, 70, 71,
                              72, 73, 74, 75, 76, 77, 78, 84, 85, 86, 88};
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size() == commands.size(),
            "应用接口源码支持库命令数量");
    const Str file = "installed/e/lib/eAPI.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.types.value(0) == sdk.types.value(0) &&
                    api.typeEnglish.value(0) == sdk.typeEnglish.value(0) &&
                    api.enumOrder.value(1) == sdk.enumOrder.value(1) &&
                    api.enums.value(1) == sdk.enums.value(1),
                "应用接口原版枚举和成员编号");
        for (int id : {2, 5, 10, 11})
            require(api.types.value(id - 1) == sdk.types.value(id - 1) &&
                        api.typeEnglish.value(id - 1) == sdk.typeEnglish.value(id - 1) &&
                        api.props.value(id) == sdk.props.value(id) &&
                        api.propTypes.value(id) == sdk.propTypes.value(id) &&
                        api.memberEnglish.value(id) == sdk.memberEnglish.value(id),
                    "应用接口数据类型 " + sdk.types.value(id - 1));
        for (int i : commands) {
            auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(api.nativeSymbols.contains(i) && api.commands.value(i) == sdk.commands.value(i) &&
                        a.result == b.result && a.args == b.args && a.english == b.english &&
                        a.defaults == b.defaults && a.variadic == b.variadic,
                    "应用接口原版命令 " + sdk.commands.value(i));
        }
    }
    auto body = Str::fromUtf8(R"ecc(
.局部变量 版本, 文件版本信息
.局部变量 目标, 文本型
.局部变量 参数, 文本型
.局部变量 目录, 文本型
.局部变量 图标, 文本型
.局部变量 方式, 整数型
.局部变量 热键, 文本型
.局部变量 键值, 整数型
.局部变量 说明, 文本型
.局部变量 像素, 字节集
.局部变量 快捷样本, 字节集
调试输出 (格式化文本 (“%s ％ %d %03d %.2f %X %o %c %%”, “中文”, -42, 5, 1.25, 255, 9, 65))
调试输出 (格式化文本 (“[%4s][%-4s][%.3s][%#08x][%+d]”, “字”, “XY”, “文字”, 15, 5))
调试输出 (格式化文本 (“%d %d”, 1) ＝ “”, 格式化文本 (“%9999999s”, “a”) ＝ “”, 格式化文本 (“%n”, 1) ＝ “”)
调试输出 (格式化文本 (“[%*.*s]%I64d/%lld/%#I64X”, -6, 3, “中文”, 到长整数 (“4294967297”), 到长整数 (-2), 到长整数 (-1)))
调试输出 (格式化文本 (“%hhd %hu %hd %I32u %ld %*.*f”, 255, -1, 65535, -1, 41, 6, 2, 1.25))
调试输出 (格式化文本 (“%ls/%S/%s”, 文本到UTF16 (“测试”), 文本到UTF16 (“W”), {65,0,66}))
写到文件 (“资源.bin”, @版本@)
调试输出 (取文件版本信息 (“资源.bin”, 版本), 版本.文件版本, 版本.产品版本, 版本.语言)
快捷样本 ＝ @链接@
调试输出 (写到文件 (“示例.lnk”, 快捷样本), 写到文件 (“副本.LNK”, 快捷样本))
调试输出 (取快捷方式目标 (“示例.lnk”, 目标, 参数, 目录, 图标, 方式, 热键, 说明), 目标, 参数, 目录, 图标, 方式, 热键, 说明)
调试输出 (取快捷方式目标 (“示例.lnk”, , , , , , 键值), 键值, 取快捷方式目标 (“示例.lnk”))
调试输出 (取快捷方式目标 (“副本.LNK”), 写到文件 (“示例.txt”, {1,2,3}))
调试输出 (读入文件 (“示例.lnk”) ＝ 快捷样本, 读入文件 (“副本.LNK”) ＝ 快捷样本, 取图片宽度 (“示例.lnk”))
调试输出 (写到文件 (“示例.lnk”, {76,0,0,0}), 写到文件 (“损坏.lnk”, {76,0,0,0}))
调试输出 (取快捷方式目标 (“示例.lnk”) ＝ “”, 读入文件 (“示例.lnk”) ＝ {76,0,0,0}, 读入文件 (“示例.txt”) ＝ {1,2,3})
调试输出 (取快捷方式目标 (“损坏.lnk”) ＝ “”, 取文件版本信息 (“损坏.lnk”, 版本), 提取资源文件图标 (“损坏.lnk”))
像素 ＝ @图标@
写到文件 (“样本.ico”, 像素)
调试输出 (提取资源文件图标 (“样本.ico”), 提取资源文件图标 (“样本.ico”, 0, “副本.ico”), 读入文件 (“副本.ico”) ＝ 像素)
调试输出 (提取资源文件图标 (“样本.ico”, 0, “图标.bmp”, 0), 取图片宽度 (“图标.bmp”), 取图片高度 (“图标.bmp”))
调试输出 (取字节集中间 (读入文件 (“图标.bmp”), 55, 6) ＝ {0,0,255,0,255,0}, 提取资源文件图标 (“样本.ico”, 0, “图标.bmp”, 1))
返回 (0)
)ecc");
    const auto icon = Bytes::fromHex("00000100010002010000010020003400000016000000"
                                     "280000000200000002000000010020000000000008000000"
                                     "000000000000000000000000000000000000ffff00ff00ff00000000");
    body.replace("@版本@", literal(versionFile()))
        .replace("@链接@", literal(shortcutFile()))
        .replace("@图标@", literal(icon));
    expectRun(
        "eAPI", body,
        "中文 ％ -42 005 1.25 FF 11 A %\n[  字][XY  ][文][0x00000f][+5]\n真 真 真\n"
        "[中    ]4294967297/-2/0XFFFFFFFFFFFFFFFF\n-1 65535 -1 4294967295 41   1.25\n测试/W/A\n"
        "真 1.2.3.4 5.6.7.8 0804\n真 真\n示例.txt 示例.txt 示例参数 子目录 图标.ico,2 3 Ctrl + Shift + A 备注\n"
        "示例.txt 833 示例.txt\n示例.txt 真\n真 真 0\n真 真\n真 真 真\n真 假 0\n1 1 真\n1 2 1\n真 0\n");
    auto wide = Project::create("宽文本格式化", false);
    wide.files[wide.paths("源码").first()] = R"ecc(.版本 2
.支持库 ePlatform
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 参数, 通用型, , "0"
调试输出 (平台格式化宽参数 (文本到UTF16 (“”), 参数) ＝ {0,0}, 平台格式化宽参数 ({65}, 参数) ＝ {})
加入成员 (参数, 文本到UTF16 (“甲𠀀乙”))
加入成员 (参数, 文本到UTF16 (“甲𠀀乙”))
加入成员 (参数, 到字节集 (“汉”))
加入成员 (参数, 20013)
调试输出 (UTF16到文本 (平台格式化宽参数 (文本到UTF16 (“[%4.2s][%.3s]%hs/%c”), 参数)))
调试输出 (平台格式化宽参数 (文本到UTF16 (“前缀%n”), 参数) ＝ {}, 平台格式化宽参数 (文本到UTF16 (“%p”), 参数) ＝ {})
清除数组 (参数)
加入成员 (参数, -65537)
调试输出 (平台格式化参数 (“%*s”, 参数) ＝ “”, 平台格式化宽参数 (文本到UTF16 (“%*d”), 参数) ＝ {})
返回 (0)
)ecc";
    expectNative(wide, "真 真\n[   甲][甲𠀀]汉/中\n真 真\n真 真\n");
    auto p = Project::create("eAPI");
    const auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{
        Json{{"名称", "按钮1"}, {"类型", "按钮"}, {"左边", 20}, {"顶边", 15}, {"宽度", 70}, {"高度", 24}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 eAPI
.支持库 BmpOperate
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 窗, 整数型
.局部变量 按钮号, 整数型
.局部变量 图, 位图
.局部变量 名称表, 文本型, , "0"
.局部变量 密度, 双精度小数型
.局部变量 显示, 显示模式信息
.局部变量 模式, 显示模式信息, , "0"
.局部变量 区域, 矩形数据
.局部变量 位图数据, 字节集
.局部变量 保存, 逻辑型
窗 ＝ _启动窗口.取窗口句柄 ()
按钮号 ＝ 按钮1.取窗口句柄 ()
_启动窗口.标题 ＝ “应用窗口”
按钮1.标题 ＝ “按钮标题”
设置窗口透明度 (窗, 128)
设置窗口透明度 (窗, )
调试输出 (取窗口标题 (窗), 取窗口标题 (按钮号), 取窗口类名 (按钮号) ≠ “”, 取窗口标题 (-1) ＝ “”, 取窗口类名 (0) ＝ “”)
调试输出 (捕获鼠标 (0), 捕获鼠标 (窗), 捕获鼠标 (按钮号) ＝ 窗, 释放鼠标 (), 释放鼠标 (), 取鼠标所在窗口句柄 () ≥ 0)
调试输出 (#接口常量.像素, #接口常量.英寸, #接口常量.毫米, #接口常量.厘米)
密度 ＝ 屏幕单位转换 (1, #接口常量.英寸, #接口常量.像素)
调试输出 (密度 ＞ 0, 屏幕单位转换 (密度, , #接口常量.英寸), 屏幕单位转换 (2, 1, 2), 屏幕单位转换 (1, 3, 2), 屏幕单位转换 (7.5, , ))
调试输出 (图.创建 (3, 2, 24, 0), 写到文件 (“三乘二.bmp”, 图.取位图数据 ()))
调试输出 (取图片宽度 (“三乘二.bmp”), 取图片高度 (“三乘二.bmp”), 取图片宽度 (“无此图片.bmp”))
写到文件 (“损坏图片.gif”, {1,2,3})
调试输出 (取图片高度 (“损坏图片.gif”))
复制数组 (名称表, 取系统字体列表 ())
调试输出 (取数组成员数 (名称表) ＞ 0)
复制数组 (名称表, 取打印机列表 ())
调试输出 (取数组成员数 (名称表) ≥ 0, 取文本长度 (取默认打印机 ()) ≥ 0)
复制数组 (名称表, 取所有窗口列表 ())
调试输出 (取数组成员数 (名称表), 名称表 [1] ＝ 到文本 (窗))
显示 ＝ 取当前显示模式 ()
复制数组 (模式, 取显示模式列表 ())
调试输出 (显示.宽度 ＞ 0, 显示.高度 ＞ 0, 显示.颜色位数 ＞ 0, 取数组成员数 (模式), 模式 [1].宽度 ＝ 显示.宽度)
位图数据 ＝ 截取屏幕区域 (, #接口常量.到字节集)
调试输出 (图.载入数据 (位图数据), 图.取宽度 () ＞ 0, 图.取高度 () ＞ 0)
保存 ＝ 截取屏幕区域 (, #接口常量.到文件, “窗口.bmp”)
调试输出 (保存, 取图片宽度 (“窗口.bmp”) ＝ 图.取宽度 (), 取图片高度 (“窗口.bmp”) ＝ 图.取高度 ())
区域.左边 ＝ _启动窗口.左边 ＋ 100
区域.顶边 ＝ _启动窗口.顶边 ＋ 100
区域.右边 ＝ 区域.左边 ＋ 4
区域.底边 ＝ 区域.顶边 ＋ 3
位图数据 ＝ 截取屏幕区域 (区域, 2)
调试输出 (图.载入数据 (位图数据), 图.取宽度 (), 图.取高度 ())
区域.左边 ＝ -2000000000
区域.右边 ＝ 2000000000
位图数据 ＝ 截取屏幕区域 (区域, 2)
保存 ＝ 截取屏幕区域 (区域, 0, “越界.bmp”)
调试输出 (取字节集长度 (位图数据), 保存, 文件是否存在 (“越界.bmp”), 打开打印机对话框 (-1))
结束 ()
)ecc";
    expectProject(
        p,
        "应用窗口 按钮标题 真 真 真\n0 0 真 真 假 真\n0 1 2 3\n真 1 50.8 10 7.5\n真 真\n3 2 0\n0\n真\n真 真\n"
        "1 真\n真 真 真 1 真\n真 真 真\n真 真 真\n真 4 3\n0 假 假 2\n");
}
} // namespace e::test
