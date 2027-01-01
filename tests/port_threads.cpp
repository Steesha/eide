#include "port_test.hpp"

namespace e::test {
void threadsTests() {
    auto lib = nativeLibrary("EThread");
    require(!lib.sourceProject.isEmpty() && lib.nativeSymbols.size() == 8 &&
                lib.implementations.size() == 8,
            "多线程支持库的公开方法和源码跳转");
    const auto file = Str("installed/e/lib/EThread.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.commands == sdk.commands,
                "多线程支持库原版命令编号");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto original = sdk.signatures.value(i);
            auto port = lib.signatures.value(i);
            require(lib.nativeSymbols.contains(i) && port.abi && port.result == original.result &&
                        port.args == original.args && port.english == original.english &&
                        port.defaults == original.defaults,
                    Str("多线程支持库原版命令 %1 %2").arg(i).arg(sdk.commands[i]));
        }
    }
    auto project = Project::create("EThread", false);
    auto &source = project.files[project.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 EThread
.程序集 主程序
.程序集变量 许可证, 整数型
.程序集变量 状态锁, 整数型
.程序集变量 总数, 整数型
.程序集变量 运行中, 逻辑型
.子程序 _启动子程序, 整数型
.局部变量 甲, 整数型
.局部变量 乙, 整数型
.局部变量 已启动, 逻辑型
许可证 ＝ 创建进入许可证 ()
状态锁 ＝ 创建进入许可证 ()
进入许可区 (许可证)
进入许可区 (许可证)
调试输出 (许可证 ＞ 0, 启动线程 (＆累加, 2, 甲), 删除进入许可证 (许可证), 等待线程 (甲, 5))
退出许可区 (许可证)
调试输出 (等待线程 (甲, 5), 启动线程 (＆累加, 3, 乙))
退出许可区 (许可证)
调试输出 (等待线程 (甲, 0), 等待线程 (乙, -1), 总数)
调试输出 (等待线程 (甲, ), 关闭线程句柄 (甲), 关闭线程句柄 (乙), 关闭线程句柄 (甲))
调试输出 (强制结束线程 (甲), 等待线程 (甲, 5), 删除进入许可证 (甲))

启动线程 (＆保持许可, , 甲)
.计次循环首 (2000, )
    进入许可区 (状态锁)
    已启动 ＝ 运行中
    退出许可区 (状态锁)
    .如果真 (已启动)
        跳出循环 ()
    .如果真结束
    延时 (1)
.计次循环尾 ()
调试输出 (已启动, 强制结束线程 (甲), 等待线程 (甲, 2000), 关闭线程句柄 (甲))
调试输出 (删除进入许可证 (许可证), 删除进入许可证 (许可证), 删除进入许可证 (状态锁))
调试输出 (启动线程 (＆后台, , 乙), 关闭线程句柄 (乙), 等待线程 (乙, 1), 启动线程 (＆后台, , ))
返回 (0)
.子程序 累加
.参数 数量, 整数型
.计次循环首 (200, )
    进入许可区 (许可证)
    总数 ＝ 总数 ＋ 数量
    退出许可区 (许可证)
.计次循环尾 ()
.子程序 保持许可
进入许可区 (许可证)
进入许可区 (许可证)
进入许可区 (状态锁)
运行中 ＝ 真
退出许可区 (状态锁)
.判断循环首 (真)
    总数 ＝ 总数 ＋ 1
.判断循环尾 ()
.子程序 后台
延时 (60000)
)ecc";
    expectProject(
        project,
        "真 真 假 假\n假 真\n真 真 1000\n真 真 真 假\n假 假 假\n真 真 真 真\n真 假 真\n真 真 假 真\n");
    source = R"ecc(.版本 2
.支持库 EThread
.程序集 主程序
.程序集变量 值, 整数型
.子程序 _启动子程序, 整数型
.局部变量 句柄, 整数型
调试输出 (启动线程 (＆无参, , 句柄), 等待线程 (句柄), 值, 关闭线程句柄 (句柄))
调试输出 (启动线程 (＆有参, 0, 句柄), 等待线程 (句柄), 值, 关闭线程句柄 (句柄))
返回 (0)
.子程序 无参, 文本型
值 ＝ 7
返回 (到文本 (值))
.子程序 有参, 字节集
.参数 数, 整数型
值 ＝ 数
返回 (到字节集 (值))
)ecc";
    expectProject(project, "真 真 7 真\n真 真 0 真\n");
    for (const auto &arg :
         QStringList{"123", "＆后台, 1", "＆累加", "＆错误入口, 1", "＆参考入口, 0", "＆可空入口, 0"}) {
        source =
            (".版本 2\n.支持库 EThread\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n启动线程 (" + arg +
             ")\n返回 (0)\n.子程序 后台\n.子程序 累加\n.参数 数量, 整数型\n.子程序 错误入口\n.参数 文, 文本型\n"
             ".子程序 参考入口\n.参数 量, 整数型, 参考\n.子程序 可空入口\n.参数 量, 整数型, 可空\n")
                .toUtf8();
        try {
            compile(project, Output::Check);
        } catch (const Error &e) {
            require(e.message.contains("线程"), "错误的线程入口诊断 " + e.message);
            continue;
        }
        fail("未拒绝不合法线程入口 " + arg);
    }
}
} // namespace e::test
