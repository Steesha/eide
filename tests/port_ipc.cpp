#include "port_test.hpp"
#include "support.hpp"

namespace e::test {
void ipcTests() {
    auto lib = nativeLibrary("EInterProcess");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.size() == 3 && lib.nativeSymbols.size() == 20 &&
                lib.implementations.size() == 20,
            "进程通讯支持库的公开方法数量");
    for (int i : {7, 12}) {
        require(lib.commands[i] == "创建" && lib.commands[i + 2] == lib.commands[i] && lib.group[i] == 0 &&
                    !lib.nativeSymbols.contains(i) && !lib.implementations.contains(i) &&
                    lib.group[i + 2] < 0 && lib.nativeSymbols.contains(i + 2) &&
                    lib.implementations.contains(i + 2),
                "隐藏构造函数和公开创建方法同名时只显示后者");
    }
    for (bool hidden : {false, true}) {
        auto project = Project::read(lib.sourceProject);
        auto slotsList = project.index.value("不可用命令").toArray();
        auto item = slotsList.first().toObject();
        if (hidden) {
            item["编号"] = 26;
            slotsList.append(item);
        } else {
            item["隐藏"] = false;
            slotsList[0] = item;
        }
        project.index["不可用命令"] = slotsList;
        try {
            sourceInterface(project, lib.sourceProject);
        } catch (const Error &e) {
            require(e.message.contains("名称无效或重复 邮槽服务器.创建"), "重名方法诊断 " + e.message);
            continue;
        }
        fail("只允许一个隐藏构造函数与同类型公开方法同名");
    }
    const auto file = Str("installed/e/lib/EInterProcess.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.commands == sdk.commands && lib.members == sdk.members,
                "进程通讯支持库原版类型和全部命令编号");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto original = sdk.signatures.value(i);
            if (!original.abi || (original.abi->flags & 12)) {
                auto hidden = lib.signatures.value(i);
                require(!lib.nativeSymbols.contains(i) && lib.group[i] == 0 &&
                            hidden.english == original.english && hidden.args == original.args,
                        "隐式生命周期命令保留声明");
                continue;
            }
            auto port = lib.signatures.value(i);
            auto label = Str("进程通讯支持库原版命令 %1 %2").arg(i).arg(sdk.commands[i]);
            require(lib.nativeSymbols.contains(i) && lib.commands[i] == sdk.commands[i] &&
                        lib.group[i] == sdk.group[i] && port.abi && port.result == original.result &&
                        port.args == original.args && port.english == original.english &&
                        port.defaults == original.defaults,
                    label);
            for (auto it = sdk.members.cbegin(); it != sdk.members.cend(); ++it)
                require(it->contains(i) == lib.members.value(it.key()).contains(i), label + " 所属类型");
        }
    }
    auto body = Str(R"ecc(
.局部变量 名称, 文本型
.局部变量 服务端, 整数型
.局部变量 客户端, 整数型
.局部变量 包, 字节集
.局部变量 邮局, 邮槽服务器
.局部变量 发信, 邮槽客户机
.局部变量 发送, 内存映射文件
.局部变量 接收, 内存映射文件
名称 ＝ “本机测试@key@”
调试输出 (连接命名管道 (名称, 5), 读命名管道 (0, 包))
服务端 ＝ 创建命名管道 (名称)
客户端 ＝ 连接命名管道 (名称, 2000)
调试输出 (服务端 ＞ 0, 客户端 ＞ 0, 监听命名管道 (服务端))
调试输出 (写命名管道 (客户端, 到字节集 (65537)), 写命名管道 (客户端, 取空白字节集 (262144)))
调试输出 (读命名管道 (服务端, 包), 取字节集数据 (包, #整数型), 读命名管道 (服务端, 包), 取字节集长度 (包))
调试输出 (写命名管道 (服务端, 到字节集 (“答”)), 读命名管道 (客户端, 包), 到文本 (包))
断开管道连接 (服务端)
关闭命名管道 (客户端)
调试输出 (写命名管道 (客户端, 包), 监听命名管道 (客户端))
客户端 ＝ 连接命名管道 (名称, 2000)
调试输出 (客户端 ＞ 0, 监听命名管道 (服务端))
断开管道连接 (客户端)
关闭命名管道 (服务端)
调试输出 (连接命名管道 (名称, 5))

调试输出 (邮局.创建 (名称), 发信.创建 (“*”, 名称), 发信.创建 (“.”, 名称))
调试输出 (发信.写数据 (到字节集 (“一”)), 发信.写数据 (到字节集 (“二”)), 发信.写数据 (取空白字节集 (425)))
调试输出 (邮局.读数据 (包), 到文本 (包), 邮局.读数据 (包), 到文本 (包))
调试输出 (发信.写数据 (取空白字节集 (423)), 发信.写数据 (取空白字节集 (424)), 邮局.读数据 (包), 取字节集长度 (包))
发信.关闭 ()
邮局.关闭 ()
调试输出 (发信.写数据 (包), 邮局.读数据 (包))

调试输出 (发送.创建映射文件 (“映射数据.bin”, 真, 65552, 名称), 接收.打开映射文件 (名称))
调试输出 (发送.映射到内存 (1, 8), 发送.映射到内存 (65536, 0), 接收.映射到内存 (0, 0))
调试输出 (发送.写数据 (12, 到字节集 (197121)), 接收.读数据 (65548, 4, 包), 取字节集数据 (包, #整数型))
调试输出 (发送.写数据 (13, 包), 发送.读数据 (-1, 1, 包), 接收.读数据 (65550, 4, 包), 取字节集数据 (包, #整数型))
调试输出 (接收.写数据 (65536, 到字节集 (“易”)), 发送.读数据 (0, 2, 包), 到文本 (包))
调试输出 (发送.解除映射 (), 发送.读数据 (0, 1, 包))
发送.关闭映射文件 ()
接收.关闭映射文件 ()
调试输出 (接收.打开映射文件 (名称), 接收.创建映射文件 (“映射数据.bin”, 假, 0, ), 接收.映射到内存 (65536, 4))
调试输出 (接收.读数据 (0, 2, 包), 到文本 (包), 接收.解除映射 ())
接收.关闭映射文件 ()
返回 (0))ecc");
    body.replace("@key@", QUuid::createUuid().toString(QUuid::WithoutBraces));
    expectRun("EInterProcess", body,
              "0 假\n真 真 真\n4 262144\n真 65537 真 262144\n2 真 答\n0 假\n真 真\n0\n"
              "真 假 真\n真 真 假\n真 一 真 二\n真 假 真 423\n假 假\n真 真\n假 真 真\n真 真 197121\n"
              "假 假 假 197121\n真 真 易\n真 假\n假 真 真\n真 易 真\n");
}
} // namespace e::test
