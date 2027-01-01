#include "port_test.hpp"

namespace e::test {
void sockTests() {
    auto api = nativeLibrary("sock");
    require(!api.sourceProject.isEmpty() && api.nativeTypes.size() == 3 && api.nativeSymbols.size() == 18 &&
                api.extensionCommands.size() == 1 &&
                api.unavailableCommands.keys() == QList<int>{16, 17, 19, 20, 21, 22},
            "网络通讯公开方法及保留槽位");
    const Str file = "installed/e/lib/sock.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.types == sdk.types && api.typeEnglish == sdk.typeEnglish &&
                    api.memberEnglish == sdk.memberEnglish && api.propTypes == sdk.propTypes &&
                    api.props.value(4) == sdk.props.value(4),
                "网络通讯原版数据类型");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            const auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(api.commands.value(i) == sdk.commands.value(i) && a.result == b.result &&
                        a.args == b.args && a.english == b.english && a.defaults == b.defaults &&
                        a.variadic == b.variadic,
                    "网络通讯 SDK 命令 " + Str::number(i) + " " + sdk.commands.value(i));
            for (int t = 1; t <= 3; ++t)
                require(api.members.value(t).contains(i) == sdk.members.value(t).contains(i),
                        "网络通讯 SDK 成员归属 " + Str::number(i));
        }
    }
    // Every peer in this test is created here. No service addresses, host
    // names or fixed ports are looked up in the test environment.
    expectRun(
        "sock", R"ecc(
.局部变量 甲, 网络数据报
.局部变量 乙, 网络数据报
.局部变量 单字节, 字节型
.局部变量 短数值, 短整数型
.局部变量 单精度, 小数型
.局部变量 目标, 对方信息
.局部变量 来源, 对方信息
.局部变量 内容, 字节集
.局部变量 成功, 逻辑型
.局部变量 服务, 网络服务器
.局部变量 客户, 网络客户端
调试输出 (甲.取本机端口 (), 甲.配置 (-1), 甲.配置 (), 乙.配置 (0), 乙.配置 ())
目标.对方IP ＝ “127.0.0.1”
目标.对方端口 ＝ 乙.取本机端口 ()
调试输出 (目标.对方端口 ＞ 0, 甲.取本机端口 () ≠ 目标.对方端口, 甲.发送 (目标, {0,1,255,0}, 500))
内容 ＝ 乙.接收 (2000, 来源, 成功)
调试输出 (成功, 内容 ＝ {0,1,255,0}, 来源.对方IP, 来源.对方端口 ＝ 甲.取本机端口 ())
调试输出 (乙.发送 (来源, “本地测试”, -1), 甲.接收 (2000, 来源) ＝ 到字节集 (“本地测试”))
调试输出 (甲.发送 (目标, 123456, 0), 乙.接收 (2000, 来源) ＝ 到字节集 (123456))
单字节 ＝ 255
短数值 ＝ -1234
单精度 ＝ 1.25
调试输出 (甲.发送 (目标, 单字节, 500), 乙.接收 (2000, 来源) ＝ {255})
调试输出 (甲.发送 (目标, 短数值, 500), 乙.接收 (2000, 来源) ＝ 到字节集 (短数值))
调试输出 (甲.发送 (目标, 单精度, 500), 乙.接收 (2000, 来源) ＝ {0,0,160,63})
调试输出 (甲.发送 (目标, {}, 200))
内容 ＝ 乙.接收 (2000, 来源, 成功)
调试输出 (成功, 取字节集长度 (内容))
内容 ＝ 乙.接收 (-1, 来源, 成功)
调试输出 (成功, 取字节集长度 (内容), 来源.对方端口 ＝ 甲.取本机端口 ())
内容 ＝ 到字节集 (取重复文本 (20481, “a”))
成功 ＝ 甲.发送 (目标, 内容, 500)
.如果 (成功)
    内容 ＝ 乙.接收 (2000, 来源, 成功)
.否则
    内容 ＝ {}
.如果结束
调试输出 (成功, 取字节集长度 (内容), 甲.发送 (目标, {9,0,8}, 500), 乙.接收 (2000, 来源) ＝ {9,0,8})
调试输出 (甲.关闭 (), 乙.关闭 (), 甲.取本机端口 (), 甲.发送 (目标, {1}, 10))
调试输出 (服务.监听 (-1), 服务.启动 (-1), 服务.启动 (0), 服务.监听 (-1), 服务.监听 (3))
内容 ＝ 服务.接收 (0, 3, 成功)
调试输出 (成功, 服务.取客户IP (0) ＝ “”, 服务.取客户端口 (0), 服务.发送 (0, “无连接”, 1), 服务.断开连接 (0), 服务.停止 ())
调试输出 (客户.连接 (“127.0.0.1”, 0), 客户.发送 ({0}, -1), 客户.取本机端口 (), 客户.断开 ())
内容 ＝ 客户.接收 (-1, 成功)
调试输出 (成功, 取字节集长度 (内容))
返回 (0)
)ecc",
        "-1 假 真 真 假\n真 真 真\n真 真 127.0.0.1 真\n真 真\n真 真\n真 真\n真 真\n真 真\n真\n真 0\n假 0 真\n假 0 真 真\n真 真 -1 假\n"
        "-1 假 真 0 0\n假 真 -1 假 假 真\n假 假 -1 假\n假 0\n");
    // The original SDK exposes no query for the TCP listening port. The
    // native extension keeps this test independent of any fixed port.
    auto project = Project::create("回环通讯", false);
    auto &source = project.files[project.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 sock
.支持库 EThread
.程序集 回环测试
.程序集变量 服务, 网络服务器
.程序集变量 接收内容, 字节集
.程序集变量 接收成功, 逻辑型
.程序集变量 监听结果, 整数型
.子程序 _启动子程序, 整数型
.局部变量 甲, 网络客户端
.局部变量 乙, 网络客户端
.局部变量 端口, 整数型
.局部变量 一号, 整数型
.局部变量 二号, 整数型
.局部变量 线程, 整数型
.局部变量 成功, 逻辑型
.局部变量 内容, 字节集
.局部变量 累计, 整数型
.局部变量 长度, 整数型
调试输出 (服务.取监听端口 (), 服务.启动 (0), 服务.取监听端口 () ＞ 0)
端口 ＝ 服务.取监听端口 ()
调试输出 (甲.连接 (“127.0.0.1”, 端口), 乙.连接 (“localhost”, 端口))
一号 ＝ 服务.监听 (2000)
二号 ＝ 服务.监听 (2000)
调试输出 (一号 ＞ 0, 二号 ＞ 0, 一号 ≠ 二号, 服务.取客户IP (一号), 服务.取客户端口 (一号) ＝ 甲.取本机端口 (), 服务.取客户端口 (二号) ＝ 乙.取本机端口 ())
调试输出 (启动线程 (＆读取客户, 一号, 线程), 甲.发送 (“消息”, 1000), 等待线程 (线程, 3000), 关闭线程句柄 (线程))
调试输出 (接收成功, 接收内容 ＝ 到字节集 (“消息”))
内容 ＝ {0,1,2,0,255}
调试输出 (服务.发送 (二号, 内容, 1000), 乙.接收 (2000, 成功) ＝ 内容, 成功)
内容 ＝ 甲.接收 (-1, 成功)
调试输出 (成功, 取字节集长度 (内容), 服务.断开连接 (二号), 服务.取客户端口 (二号))
内容 ＝ 到字节集 (取重复文本 (40000, “a”))
调试输出 (甲.发送 (内容, 1000))
.判断循环首 (累计 ＜ 40000)
    内容 ＝ 服务.接收 (一号, 2000, 成功)
    长度 ＝ 取字节集长度 (内容)
    .如果真 (成功 ＝ 假 或 长度 ≤ 0 或 长度 ＞ 20480)
        跳出循环 ()
    .如果真结束
    累计 ＝ 累计 ＋ 长度
.判断循环尾 ()
调试输出 (累计, 甲.断开 (), 甲.取本机端口 ())
调试输出 (启动线程 (＆等候连接, , 线程), 等待线程 (线程, 10), 服务.停止 (), 等待线程 (线程, 2000), 关闭线程句柄 (线程), 监听结果, 服务.取监听端口 ())
返回 (0)
.子程序 等候连接
监听结果 ＝ 服务.监听 (0)
.子程序 读取客户
.参数 编号, 整数型
接收内容 ＝ 服务.接收 (编号, 0, 接收成功)
)ecc";
    expectNative(
        project,
        "-1 真 真\n真 真\n真 真 真 127.0.0.1 真 真\n真 真 真 真\n真 真\n真 真 真\n假 0 真 -1\n真\n40000 真 -1\n真 假 真 真 真 -1 -1\n");
    bool rejected = false;
    try {
        encodeLegacy(project, {});
    } catch (const Error &error) {
        rejected = error.message.contains("扩展命令");
    }
    require(rejected, "TCP 监听端口扩展需要原版导出诊断");
    for (const auto &method : QStringList{"取本机名", "取本机IP", "取本机端口"}) {
        source = (".版本 2\n.支持库 sock\n.程序集 测试\n.子程序 _启动子程序, 整数型\n" + method +
                  " ()\n返回 (0)\n")
                     .toUtf8();
        try {
            compile(project, Output::Check);
        } catch (const Error &error) {
            require(error.message.contains(method), "网络通讯保留命令漏报 " + error.message);
            continue;
        }
        fail("网络通讯保留命令不应生成调用 " + method);
    }
}
} // namespace e::test
