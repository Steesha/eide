#include "suite.hpp"
#include "argument_rows.hpp"

namespace e::ide {
void UiTest::buildModule(const Str &path) {
    QTemporaryDir temp;
    check(temp.isValid(), "创建模块导出目录");
    const auto file = temp.filePath("生成.ec");
    Workbench w;
    w.show();
    flush();
    check(w.open(path, false) && w.runnable() && !w.buildsProgram() &&
              originalFormat(w.project) == LegacyFormat::Program,
          "未识别 .e 模块源码");
    if (auto target = w.findChild<QAction *>("buildTarget-win32"))
        check(target->isChecked(), "原版模块默认 Windows x86");
    check(w.buildTarget.name() == "Windows-x86" &&
              w.runAction->isEnabled() == w.buildTarget.runnableHere() && w.buildAction->isEnabled() &&
              !w.findChild<QAction *>("recoverModule")->isEnabled(),
          "模块源码在可用的 Windows x86 目标上允许直接运行，保留 F7 编译");
    QApplication::setActiveWindow(&w);
    flush();
    w.checkAction->trigger();
    check(w.log->toPlainText().contains(".ec 生成和回读校验通过") && !w.modified &&
              !QFileInfo::exists(file),
          "Win32 模块检查使用 F7 的原格式分支\n" + w.log->toPlainText().right(300));
    // The offscreen plugin has no window manager to reactivate the
    // editor when the progress dialog closes.
    flush();
    QApplication::setActiveWindow(&w);
    flush();
    bool picked = false;
    QTimer choose;
    QObject::connect(&choose, &QTimer::timeout, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        auto picker = qobject_cast<QFileDialog *>(dialog);
        if (!picker)
            return;
        choose.stop();
        picked = picker->selectedNameFilter().contains("*.ec)") && picker->windowTitle().contains("x86");
        picker->setDirectory(temp.path());
        picker->selectFile(file);
        if (auto edit = picker->findChild<QLineEdit *>("fileNameEdit"))
            edit->setText(file);
        dialog->accept();
    });
    choose.start(25);
    QTest::keyClick(&w, Qt::Key_F7);
    choose.stop();
    check(picked && QFileInfo::exists(file) && !w.modified,
          "Win32 模块源码 F7 生成 .ec\n" + w.log->toPlainText().right(300));
    Stats stats;
    const auto exported = e::open(file, &stats);
    check(originalFormat(exported) == LegacyFormat::Module && stats.methods > 0 &&
              encodeLegacy(exported, {}) == readFile(file),
          "编译得到的 .ec 可以再次解析及逐字节回写");
    std::printf("F7 Windows-x86: %lld bytes, %s\n", static_cast<long long>(QFileInfo(file).size()),
                stats.summary().toUtf8().constData());
}

void UiTest::runProject(const Str &platform, const Str &path, const Str &module) {
    Workbench w;
    w.show();
    flush();
    QSet<Str> stages;
    QTimer sample;
    QObject::connect(&sample, &QTimer::timeout, &w, [&] {
        auto dialog = QApplication::activeModalWidget();
        if (!dialog || dialog->objectName() != "projectProgress")
            return;
        if (auto label = dialog->findChild<QLabel *>())
            stages.insert(label->text());
    });
    sample.start(50);
    const auto target = MacroTarget::parse(platform);
    const auto key = target.name() == MacroTarget::host().name() ? Str("host") : platform;
    auto action = w.findChild<QAction *>("buildTarget-" + key);
    check(action, "没有编译目标 " + platform);
    if (module.isEmpty()) {
        check(w.open(path, false), "未打开工程");
    } else {
        auto p = e::open(path);
        Dependencies::addModule(p, module, true);
        w.setProject(std::move(p), path);
    }
    action->trigger();
    flush();
    check(w.buildTarget.name() == target.name(), "编译目标未切换");
    check(w.dependencies.problems().isEmpty(), w.dependencies.problems().join("\n"));
    QApplication::setActiveWindow(&w);
    flush();
    QTest::keyClick(&w, Qt::Key_F5);
    sample.stop();
    QElapsedTimer timer;
    timer.start();
    while (w.stopAction->isEnabled() && timer.elapsed() < 120000)
        QTest::qWait(25);
    auto log = w.log->toPlainText();
    std::printf("progress=%d\n%s\n", int(stages.size()), log.right(600).toUtf8().constData());
    check(!w.stopAction->isEnabled() && log.contains("退出码 0") && !w.modified,
          "F5 执行失败 " + log.right(600));
}

void UiTest::installedKit(const Str &path) {
    Workbench w;
    w.show();
    flush();
    check(!w.projectOpen && !w.docs->count(), "安装版启动时应为空白工作区");
#ifdef Q_OS_WIN
    check(QCoreApplication::testAttribute(Qt::AA_EnableHighDpiScaling) &&
              QGuiApplication::highDpiScaleFactorRoundingPolicy() ==
                  Qt::HighDpiScaleFactorRoundingPolicy::PassThrough &&
              w.size().boundedTo(w.screen()->availableSize()) == w.size(),
          "安装版应按系统缩放，初始窗口应在工作区内");
#endif
    w.open(path, false);
    w.runArguments =
        QStringList{"--ecc-test", "--set=编辑框1.内容=小易", "--click=按钮1", "--read=标签1.标题"};
    QApplication::setActiveWindow(&w);
    flush();
    QTest::keyClick(&w, Qt::Key_F5);
    QElapsedTimer timer;
    timer.start();
    while (w.stopAction->isEnabled() && timer.elapsed() < 45000)
        QTest::qWait(15);
    const auto log = w.log->toPlainText();
    check(log.contains("你好，小易！") && log.contains("退出码 0") && !w.modified,
          "安装版 F5 未能运行窗口事件\n" + log);
#ifdef Q_OS_WIN
    if (QFileInfo::exists(QCoreApplication::applicationDirPath() + "/targets/Windows-x86/ert.lib")) {
        const auto original = w.cmake.build;
        w.findChild<QAction *>("buildTarget-win32")->trigger();
        flush();
        check(w.buildTarget.cpu == "x86" && w.cmake.build != original, "编译目标切换应隔离 CMake 缓存");
        QTest::keyClick(&w, Qt::Key_F5);
        timer.restart();
        while (w.stopAction->isEnabled() && timer.elapsed() < 45000)
            QTest::qWait(15);
        const auto report = w.log->toPlainText();
        check(report.contains("Windows-x86") && report.contains("你好，小易！") &&
                  report.contains("退出码 0"),
              "交叉编译后在 Windows 上执行 x86 窗口事件\n" + report);
        w.findChild<QAction *>("buildTarget-host")->trigger();
        check(w.cmake.build == original && !w.modified, "切回本机应恢复原构建目录，工程没有变动");
    }
#endif
}

void UiTest::openOnly(const Str &path, bool prompt) {
    // Exercise the same editor and designer as a user opening an external
    // sample. Do not save, build or execute anything from the project.
    Workbench w;
    bool continued = false;
    QTimer promptTimer;
    QObject::connect(&promptTimer, &QTimer::timeout, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != "dependencies")
            return;
        promptTimer.stop();
        auto tree = dialog->findChild<QTreeWidget *>("references");
        auto ok = dialog->findChild<QPushButton *>("acceptDependencies");
        auto locate = dialog->findChild<QPushButton *>("locate");
        continued =
            tree && tree->currentItem() && ok && ok->text() == "继续编辑" && locate && locate->isEnabled();
        if (continued)
            ok->click();
        else
            dialog->reject();
    });
    if (prompt)
        promptTimer.start(20);
    w.open(path, prompt);
    promptTimer.stop();
    w.show();
    flush();
    if (prompt)
        check(continued && !w.dependencies.problems().isEmpty(), "缺失依赖时显示定位对话框并允许继续编辑");
    check(!w.modified && w.docs->count() > 0, "载入后应有打开的文档");
    auto files = w.project.editableSources();
    if (!files.isEmpty())
        check(w.editor() != nullptr, "程序应在编辑器中打开");
    auto entry = w.currentFile();
    int dragged = 0, expanded = 0, restored = 0;
    for (auto &file : files) {
        w.activate(file);
        flush();
        check(w.editor() && w.currentFile() == file, "切换源码页失败");
        auto edit = w.editor()->textEdit();
        auto horizontal = edit->horizontalScrollBar();
        check(horizontal->value() == horizontal->minimum(),
              Str("切换到 %1 后首列被裁切，横向偏移 %2").arg(file).arg(horizontal->value()));
        auto bar = edit->verticalScrollBar();
        auto doc = edit->document();
        auto clickExpand = [&](const QTextBlock &b) {
            bar->setValue(b.firstLineNumber());
            flush();
            auto gutter = w.editor()->findChild<QWidget *>("lineNumbers");
            auto point = QPoint(gutter->width() - 16, edit->cursorRect(QTextCursor(b)).center().y());
            check(
                gutter->rect().contains(point),
                Str("子程序展开标记不在可视区域内 %1:%2，纵坐标 %3，视口高度 %4，起始行 %5，滚动位置 %6 / %7，页长 %8，可见行 %9")
                    .arg(file)
                    .arg(b.blockNumber() + 1)
                    .arg(point.y())
                    .arg(gutter->height())
                    .arg(b.firstLineNumber())
                    .arg(bar->value())
                    .arg(bar->maximum())
                    .arg(bar->pageStep())
                    .arg(doc->lineCount()));
            const int before = doc->lineCount();
            QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, point);
            flush();
            auto data = BlockView::get(b);
            check((!data || !data->folded) && doc->lineCount() >= before &&
                      bar->maximum() + bar->pageStep() == doc->lineCount(),
                  Str("展开后滚动范围应覆盖全部可见行 %1:%2，最大值 %3，页长 %4，可见行 %5")
                      .arg(file)
                      .arg(b.blockNumber() + 1)
                      .arg(bar->maximum())
                      .arg(bar->pageStep())
                      .arg(doc->lineCount()));
        };
        // Open each saved procedure directly, before a command like
        // Unfold All or a cursor jump can reset the actual imported state.
        for (auto b = doc->firstBlock(); b.isValid(); b = b.next()) {
            auto data = BlockView::get(b);
            if (b.isVisible() && data && data->folded && b.text().trimmed().startsWith(".子程序 ")) {
                clickExpand(b);
                ++restored;
            }
        }
        w.editor()->unfoldAll();
        flush();
        if (bar->maximum() > 0) {
            const int full = bar->maximum();
            // Repeat the user's workflow on the last substantial
            // procedure. Scrolling must work before a cursor jump or resize.
            const int visible = doc->lineCount();
            int lines = 0;
            for (auto b = doc->lastBlock(); b.isValid(); b = b.previous()) {
                if (!b.isVisible())
                    continue;
                if (!b.text().trimmed().startsWith(".子程序 ")) {
                    ++lines;
                    continue;
                }
                if (lines < 2) {
                    lines = 0;
                    continue;
                }
                w.editor()->restoreFolds({{b.blockNumber() + 1, 0}});
                flush();
                if (doc->lineCount() < visible) {
                    clickExpand(b);
                    check(doc->lineCount() == visible && bar->maximum() == full,
                          "点击子程序展开标记恢复整页滚动范围 " + file);
                    ++expanded;
                }
                break;
            }
            if (bar->value() == bar->maximum()) {
                bar->setValue(bar->minimum());
                flush();
            }
            dragToEnd(bar);
            ++dragged;
        }
        auto last = doc->lastBlock();
        while (last.isValid() && !last.isVisible())
            last = last.previous();
        if (last.isValid()) {
            auto box = edit->cursorRect(QTextCursor(last));
            check(box.top() >= 0 && box.bottom() < edit->viewport()->height(),
                  Str("全部展开后最后一行不可见 %1  行 %2  滚动上限 %3  位置 %4  视口高度 %5")
                      .arg(file)
                      .arg(last.blockNumber() + 1)
                      .arg(bar->maximum())
                      .arg(box.bottom())
                      .arg(edit->viewport()->height()));
        }
        edit->moveCursor(QTextCursor::End);
        edit->ensureCursorVisible();
        flush();
        check(!w.modified, "浏览源码不应产生修改");
    }
    if (!entry.isEmpty())
        w.activate(entry);
    w.sync();
    check(!w.modified, "打开原程序不应产生修改");
    if (path.endsWith(".e", Qt::CaseInsensitive) || path.endsWith(".ec", Qt::CaseInsensitive))
        check(encodeLegacy(w.project, {}) == readFile(path), "编辑器同步后原文件数据应一致");
    auto methods = [&](const Str &file) {
        int count = 0;
        for (auto &s : w.symbols.fileSymbols(file))
            if (s.category == "子程序")
                ++count;
        return count;
    };
    int local = 0, cached = 0;
    for (auto &file : files)
        local += methods(file);
    for (auto &d : w.dependencies.items)
        if (d.kind == DependencyKind::Module && d.missing() && d.owner.isEmpty())
            cached += methods("#" + QFileInfo(d.requested).fileName());
    std::printf("IDE 打开成功，%d 个源码文件，%d 个窗口，%d 项未解析依赖，文档未修改\n"
                "本地子程序 %d，当前页子程序 %d，保存的模块子程序签名 %d\n"
                "按原文件展开 %d 个子程序，重新收放 %d 页，拖动滚动条到底 %d 页\n",
                files.size(), w.project.paths("窗口").size(), w.dependencies.problems().size(), local,
                methods(w.currentFile()), cached, restored, expanded, dragged);
}
} // namespace e::ide
