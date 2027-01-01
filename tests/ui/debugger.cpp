#include "suite.hpp"

namespace e::ide {
void UiTest::debugger(Workbench &w) {
    w.symbols.settings.classicShortcuts = true;
    w.applyShortcuts();
    auto paused = [&](int row, int depth) {
        QElapsedTimer timer;
        timer.start();
        while (!w.paused && w.stopAction->isEnabled() && timer.elapsed() < 15000)
            QTest::qWait(10);
        check(w.paused && w.editor() && w.editor()->textEdit()->textCursor().blockNumber() + 1 == row &&
                  w.calls->topLevelItemCount() == depth && w.selectedFrame == 0,
              Str("调试器停在 %1 行，应有 %2 层调用\n").arg(row).arg(depth) + w.log->toPlainText());
    };
    auto finish = [&] {
        QElapsedTimer timer;
        timer.start();
        while (w.stopAction->isEnabled() && timer.elapsed() < 10000)
            QTest::qWait(10);
        check(!w.stopAction->isEnabled() && !w.paused && w.runAction->isEnabled() && !w.debugSocket &&
                  w.calls->topLevelItemCount() == 0 && !w.debugServer.isListening(),
              "运行后释放调试会话");
    };
    w.open("examples/循环求和/循环求和.eproj");
    flush();
    const Str main = "源码/程序集1.ecc", other = "源码/运算.ecc";
    QApplication::setActiveWindow(&w);
    w.activate(main, 6);
    flush();
    auto page = w.editor();
    auto gutter = page->findChild<QWidget *>("lineNumbers");
    check(gutter && gutter->isVisible(), "断点栏可见");
    auto edit = page->textEdit();
    QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, {8, edit->cursorRect().center().y()});
    flush();
    check(page->breakpoints() == QSet<int>{6} && !w.modified, "点左侧设置断点");
    QTest::keyClick(edit, Qt::Key_F9);
    flush();
    check(page->breakpoints().isEmpty(), "F9 去掉断点");
    QTest::keyClick(edit, Qt::Key_F9);
    flush();
    check(page->breakpoints() == QSet<int>{6}, "F9 设置断点");
    w.addWatch("数列[3]");
    w.addWatch("合计");
    w.removePage(w.docs->currentIndex());
    w.activate(main);
    flush();
    check(w.editor()->breakpoints() == QSet<int>{6}, "重新打开源码页保留断点");
    w.runAction->trigger();
    paused(6, 1);
    check(w.currentFile() == main && w.watches->topLevelItem(0)->text(1) == "5" &&
              w.variables->topLevelItem(0)->childCount() == 5,
          "暂停时可查看整数数组及监视项");
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8, Qt::ShiftModifier);
    paused(7, 2);
    check(w.currentFile() == other && w.calls->topLevelItem(0)->text(0) == "求和",
          "Shift+F8 跨文件进入子程序");
    w.calls->setCurrentItem(w.calls->topLevelItem(1));
    flush();
    check(w.currentFile() == main && w.variables->topLevelItemCount() == 1, "切换到调用方的变量和位置");
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_Period, Qt::ControlModifier);
    flush();
    check(w.currentFile() == other && w.variables->topLevelItemCount() == 3, "Ctrl+. 返回当前执行位置");
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F10);
    paused(8, 2);
    check(w.watches->topLevelItem(1)->text(1) == "0", "单步前的监视值");
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8);
    paused(9, 2);
    check(w.watches->topLevelItem(1)->text(1) == "2", "单步后刷新监视值");
    check(w.calls->topLevelItem(0)->text(3) == "8" && w.statusBar()->currentMessage().contains("第 8 行"),
          "表格视图中的调试行号不包含已隐藏的版本声明");
    w.editor()->go(8);
    QTimer::singleShot(0, &w, [&] {
        if (auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
            dialog->setTextValue("下标 ＝ 3 且 数列[下标] ＝ 5");
            dialog->accept();
        }
    });
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F9, Qt::ControlModifier);
    flush();
    check(w.editor()->breakpointConditions().contains(8), "Ctrl+F9 设置条件断点");
    w.runAction->trigger();
    paused(8, 2);
    check(w.watches->topLevelItem(1)->text(1) == "5", "跳过不符合条件的断点");
    QApplication::setActiveWindow(&w);
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F9);
    w.editor()->go(9);
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8, Qt::ControlModifier);
    paused(9, 2);
    check(w.watches->topLevelItem(1)->text(1) == "10" && w.editor()->breakpoints().isEmpty() &&
              !w.runToLine && w.statusBar()->currentMessage().contains("执行到光标处"),
          "Ctrl+F8 临时运行到光标");
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8, Qt::ControlModifier | Qt::ShiftModifier);
    paused(7, 1);
    w.runAction->trigger();
    finish();
    check(w.log->toPlainText().contains("合计为 28") && !w.modified, "运行到返回后继续执行");
    w.open("examples/源码模块/时长/时长.eproj");
    flush();
    check(w.runnable() && !w.buildsProgram() && w.runAction->isEnabled(), "易模块可以直接试跑");
    auto test = w.editor()->textEdit()->document()->find("调试输出");
    check(!test.isNull(), "模块测试语句");
    const int testLine = test.blockNumber() + 1;
    w.editor()->go(testLine);
    w.editor()->toggleBreakpoint();
    QApplication::setActiveWindow(&w);
    flush();
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_F5);
    paused(testLine, 2);
    check(w.calls->topLevelItem(0)->text(0) == "_临时子程序" &&
              w.calls->topLevelItem(1)->text(0) == "_启动子程序",
          "F5 从模块初始化进入临时子程序，支持断点和调用栈");
    w.runAction->trigger();
    finish();
    check(w.log->toPlainText().count("时长模块自测 3723") == 1 && !w.modified,
          "继续运行模块测试一次且不修改源码");
    auto resources = Project::create("自动清理", false);
    const auto entry = resources.editableSources().first();
    resources.files[entry] = R"ecc(.版本 2
.全局变量 全局资源, 记录
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 局部资源, 记录
.作用域
.自动释放 (调试输出 (“完成清理”))
#if 0
调试输出 (“跳过”)
#endif
返回 (局部资源.使用 () ＋ 全局资源.使用 ())
.作用域结束
)ecc";
    auto cleanup = Str("源码/记录.ecc");
    resources.add("源码", cleanup,
                  ".版本 2\n.类 记录\n.析构\n调试输出 (“析构”)\n.子程序 使用, 整数型, 公开\n返回 (0)\n");
    w.setProject(resources, {});
    flush();
    w.activate(entry, 6);
    auto start = w.editor();
    for (int row : {6, 8, 9, 10, 12}) {
        start->go(row);
        start->toggleBreakpoint();
    }
    check(start->breakpoints().isEmpty(), "作用域标记、宏指令和未启用分支不可设置断点");
    for (int row : {7, 11}) {
        start->go(row);
        start->toggleBreakpoint();
    }
    w.activate(cleanup, 4);
    w.editor()->toggleBreakpoint();
    w.runAction->trigger();
    paused(11, 1);
    check(w.currentFile() == entry, "跨文件类清理的返回值先求值");
    for (QTreeWidgetItemIterator it(w.variables); *it; ++it)
        check(!(*it)->text(0).startsWith("__ecc_返回值"), "隐藏自动清理使用的临时变量");
    w.runAction->trigger();
    paused(7, 1);
    w.runAction->trigger();
    paused(4, 2);
    check(w.currentFile() == cleanup && w.calls->topLevelItem(1)->text(0) == "_启动子程序",
          "局部析构断点保留调用方，返回行不重复触发");
    w.runAction->trigger();
    paused(4, 1);
    check(w.currentFile() == cleanup, "全局析构前调试会话仍可用");
    w.runAction->trigger();
    finish();
    check(w.log->toPlainText().contains("完成清理") && !w.log->toPlainText().contains("跳过"),
          "自动清理和预处理后的实际运行结果");
    auto p = Project::create("断点测试", false);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.全局变量 次数, 整数型
.数据类型 信息
.成员 值, 整数型
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 资料, 信息
资料.值 ＝ 7
次数 ＝ 2
检查 (资料.值 ＝ 0)
调试输出 (标准输入 (假))
暂停 ()
返回 (0)
)ecc";
    w.setProject(p, {});
    flush();
    w.runAction->trigger();
    paused(10, 1);
    w.addWatch("资料.值");
    w.addWatch("次数");
    check(w.watches->topLevelItem(0)->text(1) == "7" && w.watches->topLevelItem(1)->text(1) == "2" &&
              w.log->toPlainText().contains("检查条件未成立"),
          "条件断点、成员和全局变量");
    bool input = false;
    QTimer answer;
    QObject::connect(&answer, &QTimer::timeout, &w, [&] {
        auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        if (dialog && dialog->objectName() == "consoleInput") {
            input = dialog->textEchoMode() == QLineEdit::Password;
            dialog->setTextValue("确认输入");
            dialog->accept();
        }
    });
    answer.start(10);
    w.runAction->trigger();
    paused(12, 1);
    answer.stop();
    // Pausing on the explicit command also allows the program to be
    // stopped while it is blocked waiting for a debugger response.
    check(input && w.log->toPlainText().contains("确认输入"), "调试中的标准输入与暂停");
    w.stopAction->trigger();
    finish();
    check(w.log->toPlainText().contains("已停止"), "中止等待调试的子进程");
    // Keep all six worker calls live while inspecting the main stack,
    // then let them enter and leave functions concurrently.
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 EThread
.程序集 线程调试
.程序集变量 锁, 整数型
.程序集变量 就绪, 整数型
.子程序 _启动子程序, 整数型
.局部变量 门, 整数型
.局部变量 句柄, 整数型, , "6"
.局部变量 i, 整数型
.局部变量 已到, 整数型
门 ＝ 创建进入许可证 ()
锁 ＝ 创建进入许可证 ()
进入许可区 (门)
.计次循环首 (6, i)
    .如果真 (启动线程 (＆工作, 门, 句柄[i]) ＝ 假)
        返回 (1)
    .如果真结束
.计次循环尾 ()
.计次循环首 (2000, )
    进入许可区 (锁)
    已到 ＝ 就绪
    退出许可区 (锁)
    .如果真 (已到 ＝ 6)
        跳出循环 ()
    .如果真结束
    延时 (1)
.计次循环尾 ()
暂停 ()
退出许可区 (门)
.计次循环首 (6, i)
    .如果真 (等待线程 (句柄[i], 5000) ＝ 假)
        返回 (2)
    .如果真结束
    关闭线程句柄 (句柄[i])
.计次循环尾 ()
删除进入许可证 (门)
删除进入许可证 (锁)
调试输出 (“线程已退出”, 已到)
返回 (0)
.子程序 工作
.参数 门, 整数型
.局部变量 i, 整数型
进入许可区 (锁)
就绪 ＝ 就绪 ＋ 1
退出许可区 (锁)
进入许可区 (门)
退出许可区 (门)
.计次循环首 (2000, i)
    求和 (i, 1)
.计次循环尾 ()
.子程序 求和, 整数型
.参数 甲, 整数型
.参数 乙, 整数型
返回 (甲 ＋ 乙)
)ecc";
    w.setProject(p, {});
    flush();
    w.runAction->trigger();
    paused(28, 1);
    w.runAction->trigger();
    finish();
    check(w.log->toPlainText().contains("线程已退出 6") && w.log->toPlainText().contains("退出码 0"),
          "多线程回调不应改写主线程的调试栈\n" + w.log->toPlainText());
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 i, 整数型
.判断循环首 (真)
    i ＝ i ＋ 1
.判断循环尾 ()
)ecc";
    w.setProject(p, {});
    w.runAction->trigger();
    QElapsedTimer timer;
    timer.start();
    while (!w.pauseAction->isEnabled() && timer.elapsed() < 15000)
        QTest::qWait(10);
    check(w.pauseAction->isEnabled(), "调试会话连接 " + w.log->toPlainText());
    w.pauseAction->trigger();
    timer.restart();
    while (!w.paused && timer.elapsed() < 3000)
        QTest::qWait(10);
    check(w.paused, "发出中断请求后暂停循环");
    w.editor()->go(6);
    w.breakpointAction->trigger();
    w.runAction->trigger();
    paused(6, 1);
    w.stopAction->trigger();
    finish();
}

void UiTest::delayedImageRelease() {
#ifdef Q_OS_WIN
    QTemporaryDir parent;
    check(parent.isValid(), "建立临时编译根目录");
    std::unique_ptr<BuildDirectory, Workbench::RemoveBuild> build(
        new BuildDirectory(parent.filePath("build-XXXXXX")));
    check(build->isValid(), "建立占用测试目录");
    auto path = build->path();
    FILE *handle = nullptr;
    auto file = build->filePath("program.exe").toStdWString();
    check(_wfopen_s(&handle, file.c_str(), L"wb") == 0, "模拟 Windows 暂时占用生成的程序");
    std::unique_ptr<FILE, decltype(&std::fclose)> lock(handle, &std::fclose);
    build.reset();
    QTest::qWait(1500);
    check(QFileInfo::exists(path), "程序占用期间保留目录");
    lock.reset();
    check(QTest::qWaitFor([&] { return !QFileInfo::exists(path); }, 4000), "程序解除占用后自动清理目录");
#endif
}
} // namespace e::ide
