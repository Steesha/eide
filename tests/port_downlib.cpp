#include "local_origin.hpp"

namespace e::test {
void downlibTests() {
    auto lib = nativeLibrary("downlib");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.size() == 3 &&
                lib.nativeRecords == QSet<int>{4} && lib.nativeSymbols.size() == 18 &&
                lib.extensionCommands.size() == 3,
            "单文件下载源码接口");
    auto file = Str("installed/e/lib/downlib.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.memberEnglish == sdk.memberEnglish && lib.enums == sdk.enums &&
                    lib.enumOrder == sdk.enumOrder,
                "传送常量与任务参数别名");
        for (int i = 1; i <= 4; ++i)
            require(lib.props.value(i) == sdk.props.value(i) &&
                        lib.propTypes.value(i) == sdk.propTypes.value(i),
                    "任务参数和下载对象类型 " + Str::number(i));
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
            bool ok = lib.commands.value(i) == sdk.commands.value(i) && a.args == b.args &&
                      a.result == b.result && a.english == b.english && a.defaults == b.defaults &&
                      a.variadic == b.variadic;
            for (int k = 1; k <= 3; ++k)
                ok = ok && lib.members.value(k).contains(i) == sdk.members.value(k).contains(i);
            require(ok, "下载 SDK 槽位及签名 " + Str::number(i) + " " + sdk.commands.value(i));
        }
    }
    expectRun("downlib", R"ecc(
.局部变量 任务, 下载对象
.局部变量 副本, 下载对象
.局部变量 设置, 任务参数
.局部变量 快照, 字节集
副本 ＝ 任务
调试输出 (网络通讯设置 (), 网络通讯设置 (0, , ), 取总下载速度 ())
设重试时间 ()
调试输出 (任务.取对象信息 () ＞ 0, 副本.取对象信息 () ＝ 任务.取对象信息 (), 任务.取已下载长 (), 任务.取重试次数 ())
调试输出 (任务.停止指定任务 (快照, ), 任务.取任务数据 (快照), 任务.取任务数据项 ({1, 2}, 1, ))
设置.类型 ＝ #传送常量.下载
设置.文件地址 ＝ “没有此源.dat”
设置.本地文件路径 ＝ “测试.dat”
调试输出 (设置.类型, 任务.增加新任务 (设置), 文件是否存在 (“测试.dat”))
返回 (0)
)ecc",
              "真 假 0\n真 真 0 0\n假 假 -1\n4096 假 假\n");
    auto p = Project::create("下载测试", false);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 downlib
.程序集 本地传输
.子程序 _启动子程序, 整数型
.局部变量 任务, 下载对象
.局部变量 其他, 下载对象
.局部变量 设置, 任务参数
.局部变量 源, 字节集
.局部变量 快照, 字节集
.局部变量 线程, 整数型, , "0"
.局部变量 进度, 整数型
源 ＝ {65, 0, 66, 255, 0, 1, 2, 3}
.计次循环首 (8, )
    源 ＝ 源 ＋ 源
.计次循环尾 ()
写到文件 (“source.bin”, 源)
设置.文件地址 ＝ “source.bin”
设置.本地文件路径 ＝ “result.bin”
设置.类型 ＝ #传送常量.下载
设置.下载速度 ＝ 128
设置.接收大小 ＝ 32
设置.默认线程数 ＝ 1
调试输出 (网络通讯设置 (2048, 0, 0), 任务.增加新任务 (设置), 任务.取下载状态 (), 任务.等待下载完成 (0))
调试输出 (任务.取线程信息 (线程), 取数组成员数 (线程), 线程 [1] ＞ 0)
.计次循环首 (100, )
    .如果真 (任务.取已下载长 () ＞ 0)
        跳出循环 ()
    .如果真结束
    延时 (10)
.计次循环尾 ()
调试输出 (任务.限制速度 (1), 任务.取任务数据 (快照), 任务.取任务数据项 (快照, 1), 任务.取任务数据项 (快照, 3))
调试输出 (任务.停止指定任务 (快照), 任务.取下载状态 (), 文件是否存在 (“result.bin”))
进度 ＝ 任务.取已下载长 ()
调试输出 (进度 ＞ 0, 进度 ＜ 2048, 任务.取任务数据项 (快照, 2) ＝ 进度, 任务.取任务数据项 (快照, 4, 1), 任务.取任务数据项 (快照, 5, 1), 任务.取任务数据项 (快照, 6, 1) ＝ 进度)
调试输出 (任务.取任务数据项 (快照, 6, 2), 其他.继续下载任务 (设置, 快照), 任务.继续下载任务 (设置, {1, 2}))
设置.本地文件路径 ＝ “wrong.bin”
调试输出 (任务.继续下载任务 (设置, 快照), 文件是否存在 (“wrong.bin”))
设置.本地文件路径 ＝ “result.bin”
设置.下载速度 ＝ 0
调试输出 (任务.继续下载任务 (设置, 快照), 任务.等待下载完成 (3000), 任务.取下载状态 ())
调试输出 (任务.取已下载长 (), 任务.取下载速度 (), 任务.取下载速度 (), 取总下载速度 (), 读入文件 (任务.取本地文件路径 ()) ＝ 源)
设置.类型 ＝ 位或 (#传送常量.下载, #传送常量.覆盖)
写到文件 (“result.bin”, {5, 6})
调试输出 (任务.增加新任务 (设置), 任务.取下载错误 () ≠ “”, 读入文件 (“result.bin”) ＝ {5, 6})
设置.类型 ＝ 位或 (#传送常量.下载, #传送常量.改名)
调试输出 (任务.增加新任务 (设置), 任务.等待下载完成 (), 读入文件 (任务.取本地文件路径 ()) ＝ 源, 读入文件 (“result.bin”) ＝ {5, 6})
设置.类型 ＝ #传送常量.下载
设置.本地文件路径 ＝ “late.bin”
设置.下载速度 ＝ 1
调试输出 (任务.增加新任务 (设置))
写到文件 (“late.bin”, {4, 3})
调试输出 (任务.限制速度 (0), 任务.等待下载完成 (3000), 任务.取下载状态 (), 读入文件 (“late.bin”) ＝ {4, 3})
设置.本地文件路径 ＝ “ignored.bin”
设置.日志回调函数 ＝ &保留
调试输出 (任务.增加新任务 (设置), 寻找文本 (任务.取下载错误 (), “回调”, , ) ＞ 0, 文件是否存在 (“ignored.bin”))
返回 (0)

.子程序 保留
)ecc";
    expectNative(p, "真 真 1 假\n真 1 真\n真 真 2048 1\n真 2 假\n真 真 真 0 2048 真\n-1 假 假\n假 假\n"
                    "真 真 3\n2048 2048 0 2048 真\n假 真 真\n真 真 真 真\n真\n真 假 -1 真\n假 真 假\n");
    bool rejected = false;
    try {
        encodeLegacy(p, {});
    } catch (const Error &err) {
        rejected = err.message.contains("扩展命令");
    }
    require(rejected, "下载扩展命令不可写回原版");
    LocalOrigin origin;
    source = Str(R"ecc(.版本 2
.支持库 downlib
.程序集 回环传输
.子程序 _启动子程序, 整数型
.局部变量 内容, 字节集
.局部变量 设置, 任务参数
.局部变量 任务, 下载对象
内容 ＝ 到字节集 (“abcdefgh”)
.计次循环首 (10, )
    内容 ＝ 内容 ＋ 内容
.计次循环尾 ()
检查断点 (“ok”)
调试输出 (读入文件 (“ok.bin”) ＝ 内容)
检查断点 (“etag”)
检查断点 (“changed”)
检查断点 (“invalid”)
设置.文件地址 ＝ “%1/short”
设置.本地文件路径 ＝ “short.bin”
调试输出 (任务.增加新任务 (设置), 任务.等待下载完成 (5000), 任务.取下载状态 (), 文件是否存在 (“short.bin”))
设置.文件地址 ＝ “%1/retry”
设置.本地文件路径 ＝ “retry.bin”
调试输出 (网络通讯设置 (20480, 10, 1), 任务.增加新任务 (设置), 任务.等待下载完成 (5000))
调试输出 (任务.取重试次数 (), 读入文件 (“retry.bin”) ＝ 内容)
返回 (0)

.子程序 检查断点
.参数 文件名, 文本型
.局部变量 任务, 下载对象
.局部变量 设置, 任务参数
.局部变量 快照, 字节集
设置.文件地址 ＝ “%1/” ＋ 文件名
设置.本地文件路径 ＝ 文件名 ＋ “.bin”
设置.下载速度 ＝ 1024
任务.增加新任务 (设置)
.计次循环首 (300, )
    .如果真 (任务.取已下载长 () ＞ 0)
        跳出循环 ()
    .如果真结束
    延时 (10)
.计次循环尾 ()
任务.停止指定任务 (快照)
设置.下载速度 ＝ 0
调试输出 (文件名, 任务.继续下载任务 (设置, 快照), 任务.等待下载完成 (5000), 任务.取下载状态 (), 文件是否存在 (设置.本地文件路径), 任务.取下载错误 () ≠ “”)
)ecc")
                 .arg(origin.address())
                 .toUtf8();
    expectNative(p, "ok 真 真 3 真 假\n真\netag 真 假 -1 假 真\nchanged 真 假 -1 假 真\n"
                    "invalid 真 假 -1 假 真\n真 假 -1 假\n真 真 真\n1 真\n");
    require(origin.ranges.load() == 3, "强 ETag 断点才使用 Range");
    source = R"ecc(.版本 2
.支持库 downlib
.程序集 单流
.子程序 _启动子程序, 整数型
.局部变量 下载, 下载对象
下载.增加线程 ()
返回 (0)
)ecc";
    try {
        compile(p, Output::Check);
    } catch (const Error &err) {
        require(err.message.contains("单个数据流"), "多线程下载不可用诊断 " + err.message);
        return;
    }
    fail("单流下载对象不应开放多线程命令");
}
} // namespace e::test
