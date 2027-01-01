#include "port_test.hpp"

namespace e::test {
void xmlrpcTests() {
    auto api = nativeLibrary("Exmlrpc");
    require(api.nativeTypes.size() == 2 && api.nativeSymbols.size() == 25 &&
                api.implementations.size() == 25,
            "远程服务支持库的实例类型和源码实现数");
    auto sdkFile = Str("installed/e/lib/Exmlrpc.fne");
    if (QFileInfo::exists(sdkFile)) {
        auto sdk = Library::fromFile(sdkFile);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.types == sdk.types && api.typeEnglish == sdk.typeEnglish,
                "远程服务支持库的 SDK 类型和版本");
        int count = 0;
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto original = sdk.signatures.value(i);
            if (!original.abi || original.abi->flags & 12)
                continue;
            ++count;
            auto sig = api.signatures.value(i);
            auto owner = i < 13 || i == 27 ? 1 : 2;
            require(api.commands.value(i) == sdk.commands[i] && api.members.value(owner).contains(i) &&
                        api.group.value(i) == sdk.group.value(i) && api.nativeSymbols.contains(i) &&
                        sig.english == original.english && sig.args == original.args &&
                        sig.result == original.result && sig.defaults == original.defaults,
                    "远程服务支持库的 SDK 命令 " + Str::number(i) + " " + sdk.commands[i]);
        }
        require(count == 22, "远程服务支持库公开方法数");
    }

    auto p = Project::create("Exmlrpc", false);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 Exmlrpc
.程序集 主程序
.程序集变量 服务端, 远程服务
.程序集变量 客户端, 请求客户端
.子程序 _启动子程序, 整数型
.局部变量 结果, 文本型
.局部变量 客户, 整数型, , "0"
调试输出 (服务端.取客户数 (), 服务端.取消息类型 (1), 客户端.取消息类型 (1), 客户端.同步发送文本 (“无连接”, 结果, 50))
调试输出 (服务端.置线程池大小 (0, 1), 服务端.置线程池大小 (2, 1), 服务端.置线程池大小 (1, 2))
调试输出 (服务端.启动 (-1, ＆处理, ), 服务端.启动 (0, ＆处理, 假), 服务端.置线程池大小 (1, 1))
调试输出 (服务端.取客户数组 (客户), 取数组成员数 (客户), 服务端.发送文本 (1, “无请求”), 服务端.发送字节集 (“”, {1}))
调试输出 (客户端.连接 (0, “localhost”, 真, ), 客户端.连接 (1, “localhost”, 假, ), 客户端.异步发送文本 (“未连接”))
服务端.停止 ()
客户端.断开 ()
返回 (0)
.子程序 处理
.参数 编号, 整数型
返回 ()
)ecc";
    expectProject(p, "0 -1 -1 -1\n假 假 真\n假 真 假\n真 0 假 假\n假 假 假\n");

    // Port zero makes the OS allocate a private loopback endpoint for this
    // test. The query for the allocated port is a native source extension.
    source = R"ecc(.版本 2
.支持库 Exmlrpc
.支持库 EThread
.程序集 主程序
.程序集变量 服务端, 远程服务
.程序集变量 客户端, 请求客户端
.程序集变量 许可, 整数型
.程序集变量 通知次数, 整数型
.程序集变量 异步内容, 文本型
.程序集变量 异步数据, 字节集
.子程序 _启动子程序, 整数型
.局部变量 端口, 整数型
.局部变量 结果, 文本型
.局部变量 数据, 字节集
.局部变量 客户, 整数型, , "0"
许可 ＝ 创建进入许可证 ()
调试输出 (服务端.启动 (0, ＆处理, ), 服务端.取端口号 () ＞ 0)
端口 ＝ 服务端.取端口号 ()
调试输出 (客户端.连接 (端口, “127.0.0.1”, 真, ), 客户端.置方法名 (“bad name”), 客户端.置方法名 (“echo.local”))
调试输出 (客户端.同步发送文本 (“本机<&>”, 结果, 5000), 结果)
调试输出 (客户端.同步发送字节集 ({0,1,255,0}, 数据, 5000), 数据 ＝ {0,1,255,0})
调试输出 (客户端.异步发送文本 (“模式不符”), 服务端.取客户数 (), 服务端.取客户数组 (客户), 取数组成员数 (客户))
.如果真 (取数组成员数 (客户) ＝ 1)
    服务端.断开连接 (客户[1])
.如果真结束
客户端.断开 ()
调试输出 (客户端.连接 (端口, “localhost”, 真, ), 客户端.同步发送文本 (“不回复”, 结果, 40))
客户端.断开 ()
调试输出 (客户端.连接 (端口, “localhost”, 假, ＆接收), 客户端.同步发送文本 (“模式不符”, 结果, 20))
调试输出 (客户端.异步发送文本 (“异步”), 客户端.异步发送字节集 ({255,0,2}), 等待通知 (2))
进入许可区 (许可)
调试输出 (异步内容, 异步数据 ＝ {255,0,2})
退出许可区 (许可)
服务端.停止 ()
调试输出 (等待通知 (3), 服务端.取端口号 (), 服务端.取客户数 ())
客户端.断开 ()
删除进入许可证 (许可)
返回 (0)
.子程序 处理
.参数 编号, 整数型
.局部变量 客户, 整数型
.局部变量 地址, 文本型
.局部变量 代码, 文本型
.局部变量 内容, 文本型
.局部变量 数据, 字节集
.如果真 (服务端.取消息类型 (编号) ≠ 2)
    返回 ()
.如果真结束
服务端.取客户句柄 (编号, 客户)
服务端.取客户IP (客户, 地址)
.如果真 (服务端.取请求文本 (编号, 代码, 内容))
    .如果真 (内容 ＝ “不回复”)
        返回 ()
    .如果真结束
    .如果真 (内容 ＝ “异步”)
        服务端.发送文本 (客户, 内容)
        返回 ()
    .如果真结束
    服务端.发送文本 (代码, 服务端.取方法名 (编号) ＋ “/” ＋ 地址 ＋ “/” ＋ 内容)
.如果真结束
.如果真 (服务端.取请求字节集 (编号, 代码, 数据))
    服务端.发送字节集 (代码, 数据)
.如果真结束
.子程序 接收
.参数 编号, 整数型
进入许可区 (许可)
.如果真 (客户端.取消息类型 (编号) ＝ 1)
    客户端.取返回文本 (编号, 异步内容)
    客户端.取返回字节集 (编号, 异步数据)
.如果真结束
通知次数 ＝ 通知次数 ＋ 1
退出许可区 (许可)
.子程序 等待通知, 逻辑型
.参数 数量, 整数型
.局部变量 已收到, 逻辑型
.计次循环首 (5000, )
    进入许可区 (许可)
    已收到 ＝ (通知次数 ≥ 数量)
    退出许可区 (许可)
    .如果真 (已收到)
        返回 (真)
    .如果真结束
    延时 (1)
.计次循环尾 ()
返回 (假)
)ecc";
    expectNative(
        p,
        "真 真\n真 假 真\n1 echo.local/127.0.0.1/本机<&>\n1 真\n假 1 真 1\n真 0\n真 -1\n真 真 真\n异步 真\n真 0 0\n");
    source.replace(".子程序 处理\n.参数 编号, 整数型", ".子程序 处理\n.参数 编号, 文本型");
    try {
        compile(p, Output::Check);
    } catch (const Error &e) {
        require(e.message.contains("回调") && e.message.contains("整数"),
                "错误的远程处理函数签名诊断 " + e.message);
        return;
    }
    fail("远程服务不应接受文本型参数的回调");
}
} // namespace e::test
