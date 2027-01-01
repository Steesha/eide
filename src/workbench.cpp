#include "workbench.hpp"
#include "native_source.hpp"
#include "cmake_paths.hpp"
#include "preprocessor.hpp"
#include <QThreadPool>
#include <atomic>

namespace e::ide {
void Workbench::RemoveBuild::operator()(BuildDirectory *dir) const {
#ifdef Q_OS_WIN
    // Waiting for a just-exited program to release its executable must
    // not delay the next edit or F5. Only the temporary directory moves.
    if (!QCoreApplication::closingDown()) {
        QThreadPool::globalInstance()->start([dir] { delete dir; });
        return;
    }
#endif
    delete dir;
}
namespace {
const Str filter =
    "易语言程序和工程 (*.eproj *.ecc *.e *.ec);;易工程 (*.eproj);;易源码 (*.ecc);;易程序 (*.e);;易模块 (*.ec)";
#ifdef Q_OS_WIN
const Str nativeSuffix = ".exe";
#else
const Str nativeSuffix;
#endif
// Only the value data is built off-thread. Keep the editor, native dialogs
// and the application's event loop on the GUI thread, including on first launch.
template <class Task>
auto background(Workbench *window, const Str &title, const Str &file, const QStringList &steps, Task task) {
    using namespace std::chrono;
    std::atomic<int> stage{0};
    auto pending = std::async(std::launch::async, [&] { return task(stage); });
    if (pending.wait_for(milliseconds(180)) != std::future_status::ready) {
        struct Progress final : QDialog {
            using QDialog::QDialog;
            void reject() override {} // No cancellation point while decoding a legacy section.
        } dialog(window, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
        dialog.setObjectName("projectProgress");
        dialog.setWindowTitle(title);
        auto layout = new QVBoxLayout(&dialog);
        auto label = new QLabel;
        label->setTextFormat(Qt::PlainText);
        layout->addWidget(label);
        auto bar = new QProgressBar;
        bar->setMinimumWidth(340);
        bar->setRange(0, steps.size() + 1);
        bar->setTextVisible(false);
        layout->addWidget(bar);
        const auto name = label->fontMetrics().elidedText(QFileInfo(file).fileName(), Qt::ElideMiddle, 320);
        auto update = [&] {
            const int index = stage.load();
            label->setText(steps.at(index) + "    " + name);
            bar->setValue(index + 1);
        };
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
            if (pending.wait_for(milliseconds(0)) == std::future_status::ready) {
                bar->setValue(bar->maximum());
                dialog.accept();
            } else
                update();
        });
        update();
        timer.start(40);
        dialog.exec();
    }
    return pending.get();
}
bool validSupportName(const Str &name) {
    return !name.isEmpty() && name.size() <= 128 && name == safeName(name) &&
           !name.contains(QRegularExpression("[,，\\s]"));
}
Str droppedFile(const QMimeData &data) {
    auto urls = data.urls();
    if (urls.size() != 1 || !urls.first().isLocalFile())
        return {};
    QFileInfo file(urls.first().toLocalFile());
    if (file.isDir()) {
        auto entries =
            QDir(file.absoluteFilePath()).entryInfoList({"*.eproj"}, QDir::Files | QDir::Readable);
        if (entries.size() != 1)
            return {};
        file = entries.first();
    }
    static const QStringList formats{"e", "ec", "ecc", "eproj"};
    if (!file.isFile() || !file.isReadable() || !formats.contains(file.suffix(), Qt::CaseInsensitive))
        return {};
    return file.absoluteFilePath();
}
QIcon toolIcon(int i) {
    auto icon = art().strip(133, i);
    if (!icon.isNull())
        return icon;
    static const QMap<int, QStyle::StandardPixmap> fallback{
        {0, QStyle::SP_FileIcon},
        {1, QStyle::SP_DirOpenIcon},
        {2, QStyle::SP_DialogSaveButton},
        {3, QStyle::SP_TrashIcon},
        {4, QStyle::SP_FileDialogDetailedView},
        {5, QStyle::SP_DialogApplyButton},
        {7, QStyle::SP_ArrowRight},
        {8, QStyle::SP_ArrowLeft},
        {10, QStyle::SP_ToolBarHorizontalExtensionButton},
        {11, QStyle::SP_ToolBarVerticalExtensionButton},
        {12, QStyle::SP_FileDialogListView},
        {13, QStyle::SP_MediaPlay},
        {14, QStyle::SP_MediaStop},
        {15, QStyle::SP_DialogApplyButton},
        {21, QStyle::SP_DialogHelpButton},
        {22, QStyle::SP_FileDialogContentsView}};
    if (!fallback.contains(i))
        return {};
    return qApp->style()->standardIcon(fallback[i]);
}
} // namespace

bool Application::event(QEvent *event) {
    if (event->type() == QEvent::FileOpen) {
        auto url = static_cast<QFileOpenEvent *>(event)->url();
        if (url.isLocalFile()) {
            requestFile(url.toLocalFile());
            return true;
        }
    }
    return QApplication::event(event);
}
void Application::acceptFiles(Workbench *w) {
    target = w;
    drain();
}
void Application::requestFile(const Str &file) {
    if (file.isEmpty())
        return;
    auto path = QFileInfo(file).absoluteFilePath();
    if (!pending.contains(path))
        pending.append(path);
    drain();
}
void Application::drain() {
    if (!target || opening || pending.isEmpty())
        return;
    if (auto modal = activeModalWidget(); modal && modal->objectName() == "projectProgress") {
        QTimer::singleShot(100, this, [this] { drain(); });
        return;
    }
    QScopedValueRollback<bool> guard(opening, true);
    while (target && !pending.isEmpty()) {
        auto file = pending.takeFirst();
        auto &w = *target;
        w.guarded([&] { w.focusOrOpen(file); });
        if (w.isMinimized())
            w.showNormal();
        w.raise();
        w.activateWindow();
    }
}

Workbench::Workbench() {
    setObjectName("workbench");
    setWindowIcon(art().strip(619, 0));
    setAcceptDrops(true);
    QSize initial(1250, 815);
#ifdef Q_OS_WIN
    if (auto display = screen()) {
        // availableGeometry excludes the taskbar, but includes the title
        // bar and resize borders around the client area passed to resize().
        const auto title = style()->pixelMetric(QStyle::PM_TitleBarHeight, nullptr, this);
        initial = initial.boundedTo(display->availableGeometry().size() - QSize(32, 32 + title));
    }
#endif
    resize(initial);
    menuBar()->setNativeMenuBar(false);
    symbols.settings = EditorSettings::load();
    createActions();
    createPanes();
    debugActions(true);
    platforms = new QLabel;
    platforms->setObjectName("targets");
    statusBar()->addPermanentWidget(platforms);
    statusBar()->setSizeGripEnabled(true);
    reindex.setSingleShot(true);
    reindex.setInterval(200);
    auto scanError = [this](const Str &message) {
        platforms->setText("依赖声明需要修正");
        platforms->setToolTip(message);
    };
    // Refresh local symbols promptly while a single worker follows the
    // external module graph. An old result must not replace the index of a
    // different project, a different target or a newer edit.
    auto scan = [this] {
        // Coalesce edits made during a long module scan. Once the current
        // result arrives, process the newest snapshot without another debounce.
        if (dependencyScan.valid()) {
            scanPending = true;
            return;
        }
        scanPending = false;
        scanRevision = revision;
        dependencyScan =
            std::async(std::launch::async, [p = project, target = buildTarget, previous = dependencies] {
                DependencyUpdate update;
                auto next = Dependencies::inspect(p, target);
                bool changed = next.declaredLibraries != previous.declaredLibraries ||
                               next.modules.size() != previous.modules.size();
                for (int i = 0; !changed && i < next.modules.size(); ++i) {
                    const auto &a = next.modules.at(i), &b = previous.modules.at(i);
                    changed = a.path != b.path || a.project.index != b.project.index ||
                              a.project.files != b.project.files;
                }
                if (changed)
                    update.library =
                        std::make_unique<PreparedLibrary>(prepareLibrary(p, target, {}, &next));
                else
                    update.dependencies = std::move(next);
                return update;
            });
        scanFinished.start();
    };
    scanFinished.setInterval(25);
    connect(&scanFinished, &QTimer::timeout, this, [this, scan, scanError] {
        if (dependencyScan.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        scanFinished.stop();
        try {
            auto next = dependencyScan.get();
            if (scanRevision == revision && next.library) {
                fillLibrary(next.library.get());
                for (auto editor : editors)
                    editor->refreshColors();
                refreshIndex();
            } else if (scanRevision == revision) {
                dependencies = std::move(next.dependencies);
                refreshPlatforms();
            }
        } catch (const std::exception &e) {
            if (scanRevision == revision)
                scanError(Str::fromUtf8(e.what()));
        }
        if (scanPending && projectOpen && !reindex.isActive()) {
            try {
                scan();
            } catch (const std::exception &e) {
                scanError(Str::fromUtf8(e.what()));
            }
        }
    });
    connect(&reindex, &QTimer::timeout, this, [this, scan, scanError] {
        try {
            sync(false);
            refreshIndex();
            scan();
        } catch (const std::exception &e) {
            scanError(Str::fromUtf8(e.what()));
        }
    });
    process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process, &QProcess::started, this, [this] {
        outputDecoder.reset(QTextCodec::codecForName("UTF-8")->makeDecoder());
        auto cursor = log->textCursor();
        cursor.movePosition(QTextCursor::End);
        if (!cursor.block().text().isEmpty())
            cursor.insertBlock();
        log->setTextCursor(cursor);
    });
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] { processOutput(); });
    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            &Workbench::processFinished);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError code) {
        if (code == QProcess::FailedToStart) {
            showError(process.errorString());
            processFinished(-1, QProcess::CrashExit);
        }
    });
    clearProject();
    qApp->installEventFilter(this);
}
Workbench::~Workbench() {
    stopMcp();
    qApp->removeEventFilter(this);
    stop();
    if (process.state() != QProcess::NotRunning)
        process.waitForFinished(2000);
    disconnectDebugger();
}
void Workbench::createActions() {
    auto file = menuBar()->addMenu("&F.程序");
    auto edit = menuBar()->addMenu("&E.编辑");
    auto view = menuBar()->addMenu("&V.查看");
    auto insert = menuBar()->addMenu("&I.插入");
    auto data = menuBar()->addMenu("&B.数据库");
    auto run = menuBar()->addMenu("&R.运行");
    auto build = menuBar()->addMenu("&C.编译");
    auto options = menuBar()->addMenu("&T.工具");
    auto windows = menuBar()->addMenu("&W.窗口");
    auto help = menuBar()->addMenu("&H.帮助");
    projectActions = new QActionGroup(this);
    projectActions->setExclusive(false);
    auto add = [this](QMenu *menu, const Str &label, int icon, const QKeySequence &key,
                      std::function<void()> fn) {
        auto action = menu->addAction(toolIcon(icon), label);
        projectActions->addAction(action);
        if (!key.isEmpty())
            action->setShortcut(key);
        connect(action, &QAction::triggered, this, [this, fn] { guarded(fn); });
        return action;
    };
    // Keep the IDE bindings on each action as its alternate profile. Qt
    // then shows the active sequence in menus and tooltips automatically.
    auto original = [this](QAction *action, std::initializer_list<Str> keys) {
        Shortcut binding{action, {}, action->shortcuts()};
        for (const auto &key : keys)
            binding.classic << QKeySequence(key);
        shortcuts << binding;
        return action;
    };
    auto create = add(file, "新建程序(&N)...", 0, QKeySequence("Ctrl+Shift+N"), [this] { newProject(); });
    auto openAction = add(file, "打开(&O)...", 1, QKeySequence::Open, [this] {
        auto name = QFileDialog::getOpenFileName(this, "打开程序", QFileInfo(path).absolutePath(), filter);
        if (!name.isEmpty())
            focusOrOpen(name);
    });
    auto closeProjectAction =
        add(file, "关闭项目(&C)", -1, QKeySequence("Ctrl+Shift+W"), [this] { closeProject(); });
    closeProjectAction->setObjectName("closeProject");
    file->addSeparator();
    auto saveAction = add(file, "保存(&S)", 2, QKeySequence::Save, [this] { save(false); });
    add(file, "另存为工程(&A)...", -1, QKeySequence::SaveAs, [this] { save(true); });
    file->addSeparator();
    add(file, "导出为易语言原格式...", -1, {}, [this] {
        exportOriginal();
    })->setObjectName("exportOriginal");
    add(file, "从易模块恢复源码 (.e)...", -1, {}, [this] {
        exportOriginal(LegacyFormat::Program);
    })->setObjectName("recoverModule");
    original(add(file, "打印源码...", -1, {}, [this] { printSource(); }), {"Ctrl+P"});
    file->addSeparator();
    auto exitAction = original(add(file, "退出(&X)", -1, QKeySequence::Quit, [this] { close(); }), {});
    auto undo = add(edit, "撤销(&U)", 8, QKeySequence::Undo, [this] {
        if (auto e = editor())
            e->undo();
        else if (auto d = designer())
            d->undo();
    });
    auto redo = add(edit, "重做(&R)", 7, QKeySequence::Redo, [this] {
        if (auto e = editor())
            e->redo();
        else if (auto d = designer())
            d->redo();
    });
    edit->addSeparator();
    original(redo, {"Ctrl+Y", "Ctrl+Shift+Z"});
    auto transfer = [this](int op) {
        if (auto entry = qobject_cast<QLineEdit *>(QApplication::focusWidget())) {
            if (!op)
                entry->cut();
            else if (op == 1)
                entry->copy();
            else
                entry->paste();
        } else if (auto d = designer()) {
            if (op < 2 && d->selectedIndex() >= 0) {
                auto c = d->selected();
                c.remove("编号");
                c.remove("原格式");
                auto mime = new QMimeData;
                mime->setData("application/x-ecc-component", dump(c));
                QApplication::clipboard()->setMimeData(mime);
                if (!op)
                    d->removeSelected();
            } else if (op == 2) {
                auto mime = QApplication::clipboard()->mimeData();
                if (mime && mime->hasFormat("application/x-ecc-component"))
                    d->paste(json(mime->data("application/x-ecc-component")));
            }
        } else if (auto e = editor())
            e->transfer(op);
    };
    auto cut = add(edit, "剪切(&T)", 3, QKeySequence::Cut, [=] { transfer(0); });
    auto copy = add(edit, "复制(&C)", 4, QKeySequence::Copy, [=] { transfer(1); });
    auto paste = add(edit, "粘贴(&P)", 5, QKeySequence::Paste, [=] { transfer(2); });
    writingActions << cut << paste << undo << redo;
    auto command = [&](QMenu *menu, const Str &name, const Str &key, Editor::Action op) {
        auto action = add(menu, name, -1, QKeySequence(key), [this, op] {
            if (auto e = editor())
                e->execute(op);
        });
        if (op <= Editor::InsertCase && op != Editor::ExpandParameters && op != Editor::DeleteLine)
            writingActions << action;
        return action;
    };
    deleteLineAction = command(edit, "删除行", "F10", Editor::DeleteLine);
    command(edit, "插入新行", "Ins", Editor::InsertLine);
    command(edit, "编译当前行", "Shift+Return", Editor::CompileLine);
    command(edit, "展开或收起参数", "Alt+Return", Editor::ExpandParameters);
    edit->addSeparator();
    writingActions << add(edit, "自动完成命令或变量", -1, QKeySequence("Ctrl+Space"), [this] {
        if (auto e = editor())
            e->complete();
    });
    add(edit, "跳转到定义处", -1, QKeySequence("Ctrl+B"), [this] {
        auto item = libraries->currentItem();
        if (libraries->hasFocus() && libraryCommands.contains(item))
            navigate(libraryCommands.value(item));
        else if (auto e = editor())
            e->definition();
    });
    add(edit, "跳回先前位置", -1, QKeySequence("Ctrl+J"), [this] { returnToPosition(); });
    add(edit, "到对应窗口或程序集", -1, QKeySequence("Ctrl+U"), [this] {
        if (designer())
            codeView();
        else
            formView();
    });
    auto move = edit->addMenu("相对光标移动");
    command(move, "到上相关位置", "Ctrl+Shift+Up", Editor::PreviousRelative);
    command(move, "到下相关位置", "Ctrl+Shift+Down", Editor::NextRelative);
    command(move, "到上一组件", "Ctrl+Alt+Up", Editor::PreviousMethod);
    command(move, "到下一组件", "Ctrl+Alt+Down", Editor::NextMethod);
    edit->addSeparator();
    auto search = add(edit, "查找(&F)...", 22, QKeySequence::Find, [this] { findText(false); });
    add(edit, "寻找下一个", -1, QKeySequence("F3"), [this] { findNext(); });
    add(edit, "寻找上一个", -1, QKeySequence("Shift+F3"), [this] { findNext(true); });
    writingActions << add(edit, "寻找替换...", -1, QKeySequence("Ctrl+H"),
                          [this] { findText(false, true); });
    auto searchProject =
        add(edit, "整体搜寻...", -1, QKeySequence("Ctrl+Alt+F"), [this] { findText(true); });
    searchProject->setShortcuts({QKeySequence("Ctrl+Alt+F"), QKeySequence("Ctrl+Shift+F")});
    original(searchProject, {"Ctrl+Alt+F"});
    original(command(edit, "高亮标记待寻找单词", "", Editor::HighlightWord), {"Ctrl+Q"});
    add(edit, "跳转到指定行...", -1, QKeySequence("Ctrl+W"), [this] {
        auto e = editor();
        if (!e)
            return;
        bool accepted = false;
        int line = e->displayedLine();
        auto n = QInputDialog::getInt(this, "跳转到指定行", "行号", line, 1, e->displayedLineCount(), 1,
                                      &accepted);
        if (accepted) {
            rememberPosition();
            e->goDisplayed(n);
        }
    });
    edit->addSeparator();
    auto folds = edit->addMenu("收缩展开/屏蔽");
    add(folds, "收缩或展开当前段", -1, QKeySequence("Ctrl+Shift+["), [this] {
        if (auto e = editor())
            e->toggleFold();
    });
    add(folds, "展开所有子程序", -1, QKeySequence("Ctrl+Shift+M"), [this] {
        if (auto e = editor())
            e->unfoldAll();
    });
    folds->addSeparator();
    command(folds, "屏蔽", "Ctrl+K", Editor::Mask);
    command(folds, "解除屏蔽", "Ctrl+M", Editor::Unmask);
    for (bool convert : {false, true}) {
        auto menu = edit->addMenu(convert ? "转换为" : "加到当前块首尾");
        writingActions << menu->menuAction();
        for (Str kind :
             {"如果", "如果真", "判断开始", "判断循环首", "循环判断首", "计次循环首", "变量循环首"}) {
            if (kind == "判断循环首")
                menu->addSeparator();
            add(menu, kind == "判断开始" ? "判断" : kind, -1, {}, [this, kind, convert] {
                if (auto e = editor())
                    e->wrap(kind, convert);
            });
        }
    }
    command(edit, "插入判断分支", "", Editor::InsertCase);
    auto toggle = [&](const Str &name, int ix, const QKeySequence &seq, std::function<void()> fn,
                      bool enabled = true) {
        auto item = add(view, name, ix, seq, fn);
        item->setCheckable(true);
        item->setChecked(enabled);
        return item;
    };
    showLeft = toggle("工作夹", 10, QKeySequence("Alt+1"),
                      [this] { leftPane->setVisible(showLeft->isChecked()); });
    showBottom = toggle("输出夹", 11, QKeySequence("Alt+2"),
                        [this] { outputPane->setVisible(showBottom->isChecked()); });
    auto both = original(add(view, "同时显示或隐藏工作夹和输出夹", -1, {},
                             [this] {
                                 bool show = !showLeft->isChecked() || !showBottom->isChecked();
                                 if (showLeft->isChecked() != show)
                                     showLeft->trigger();
                                 if (showBottom->isChecked() != show)
                                     showBottom->trigger();
                             }),
                         {"Alt+3"});
    showPalette = toggle("组件箱", 12, QKeySequence("Alt+3"), [this] {
        if (!designer()) {
            showPalette->setChecked(true);
            formView();
        }
        palettePane->setVisible(showPalette->isChecked() && designer());
    });
    original(showPalette, {"Alt+4"});
    view->addSeparator();
    command(view, "到最近修改处", "Ctrl+Backspace", Editor::LastEdit);
    command(view, "设置或取消书签", "Ctrl+F6", Editor::SwitchBookmark);
    command(view, "到前书签", "Shift+F6", Editor::PreviousBookmark);
    command(view, "到后书签", "F6", Editor::NextBookmark);
    original(add(view, "书签跳转...", -1, {}, [this] { chooseBookmark(); }), {"Ctrl+F7"});
    view->addSeparator();
    original(add(view, "查看程序代码", -1, QKeySequence("F7"), [this] { codeView(); }), {});
    original(add(view, "查看窗口设计", -1, QKeySequence("Shift+F7"), [this] { formView(); }), {});
    previewAction = original(add(view, "预览窗口", -1, {},
                                 [this] {
                                     if (auto d = designer())
                                         d->preview();
                                 }),
                             {"Ctrl+Return", "Ctrl+Enter"});
    topAction = original(add(view, "到最顶层", -1, {},
                             [this] {
                                 if (auto d = designer())
                                     d->raiseSelection();
                             }),
                         {"Ctrl+T"});
    sourceView = toggle(
        "纯文本源码", -1, QKeySequence("Ctrl+Shift+T"), [this] { codeView(sourceView->isChecked()); },
        false);
    command(insert, "现行单元", "Ctrl+N", Editor::InsertUnit);
    insert->addSeparator();
    add(insert, "程序集...", -1, {}, [this] { addSource(false); });
    add(insert, "类...", -1, {}, [this] { newClass(); })->setObjectName("insertClass");
    writingActions << add(insert, "重写基类方法...", -1, {}, [this] { overrideMethod(); });
    writingActions.last()->setObjectName("overrideMethod");
    add(insert, "窗口...", -1, {}, [this] { addSource(true); })->setObjectName("insertWindow");
    original(add(insert, "菜单编辑器...", -1, QKeySequence("Ctrl+Shift+E"),
                 [this] {
                     if (!designer())
                         formView();
                     if (auto d = designer())
                         d->editCollection("菜单");
                 }),
             {"Ctrl+E"});
    writingActions << original(add(insert, "文件名...", -1, {}, [this] { insertFileName(); }), {"F2"});
    writingActions << add(insert, "子程序...", -1, {}, [this] { newProcedure(); });
    command(insert, "全局变量", "Ctrl+G", Editor::InsertGlobal);
    command(insert, "参数", "", Editor::InsertParameter);
    command(insert, "局部变量", "Ctrl+L", Editor::InsertLocal);
    command(insert, "程序集变量", "", Editor::InsertMember);
    insert->addSeparator();
    add(insert, "新长文本常量...", -1, {}, [this] {
        Str name, value;
        if (!longTextDialog(this, name, value))
            return;
        sync();
        for (const auto &file : project.editableSources())
            for (const auto &symbol : symbols.fileSymbols(file))
                if ((symbol.category == "常量" || symbol.category == "图片" || symbol.category == "声音") &&
                    symbol.name.compare(name, Qt::CaseInsensitive) == 0)
                    fail("常量或资源名称已存在 " + name);
        const Str list = "源码/常量资源.ecc";
        if (!project.files.contains(list))
            project.add("源码", list, ".版本 2\n");
        activate(list);
        editor()->appendText(declaration("长文本", {name, quote(value)}) + "\n");
        dirty();
        refreshIndex();
    })->setObjectName("newLongText");
    add(insert, "置入资源...", -1, {}, [this] { addResource(); });
    add(insert, "引入支持库...", -1, {}, [this] { addLibrary(); });
    add(insert, "引用源码支持库...", -1, {}, [this] {
        addLibrary(true);
    })->setObjectName("importSourceLibrary");
    add(insert, "引用模块工程或 .ec...", -1, {}, [this] { addModule(); });
    add(data, "查看数据库命令", -1, {}, [this] {
        showLeft->setChecked(true);
        leftPane->show();
        left->setCurrentIndex(0);
        auto hits = libraries->findItems("数据库", Qt::MatchContains | Qt::MatchRecursive);
        if (!hits.isEmpty()) {
            libraries->setCurrentItem(hits.first());
            hits.first()->setExpanded(true);
        } else
            showInfo("当前支持库没有数据库命令分类。");
    });
    runAction = add(run, "运行(&R)", 13, QKeySequence("F5"), [this] { debugCommand("run"); });
    stopAction = add(run, "停止(&S)", 14, QKeySequence("Shift+F5"), [this] { stop(); });
    original(stopAction, {"Ctrl+F5"});
    stopAction->setEnabled(false);
    pauseAction = add(run, "中断运行", 20, QKeySequence("Ctrl+Pause"), [this] { debugCommand("pause"); });
    run->addSeparator();
    stepOverAction = add(run, "逐过程执行", 16, QKeySequence("F10"), [this] { debugCommand("over"); });
    stepIntoAction = add(run, "逐语句执行", 17, QKeySequence("F11"), [this] { debugCommand("into"); });
    stepOutAction = add(run, "执行到返回", 18, QKeySequence("Shift+F11"), [this] { debugCommand("out"); });
    original(stepIntoAction, {"Shift+F8", "F11"});
    original(stepOutAction, {"Ctrl+Shift+F8", "Shift+F11"});
    runToAction = original(add(run, "执行到光标处", -1, {}, [this] { runToCursor(); }), {"Ctrl+F8"});
    executionAction = original(add(run, "到现行执行位置", -1, {},
                                   [this] {
                                       if (paused && calls->currentItem() == calls->topLevelItem(0))
                                           showFrame(0);
                                       else if (paused)
                                           calls->setCurrentItem(calls->topLevelItem(0));
                                   }),
                               {"Ctrl+."});
    run->addSeparator();
    breakpointAction = add(run, "设置或取消断点", 19, QKeySequence("F9"), [this] {
        if (auto page = editor())
            page->toggleBreakpoint();
        else
            showInfo("请先打开源码页。");
    });
    original(add(run, "条件断点...", -1, {}, [this] { editCondition(); }), {"Ctrl+F9"});
    add(run, "清除全部断点", -1, QKeySequence("Ctrl+Shift+F9"), [this] {
        breakpoints.clear();
        conditions.clear();
        for (auto page : editors)
            page->setBreakpoints({});
        updateBreakpoints();
    });
    add(run, "加入监视表…", -1, QKeySequence("Shift+F9"), [this] {
        Str name;
        if (auto page = editor()) {
            auto cursor = page->textEdit()->textCursor();
            if (!cursor.hasSelection())
                cursor.select(QTextCursor::WordUnderCursor);
            name = cursor.selectedText();
        }
        bool ok = false;
        name = QInputDialog::getText(this, "加入监视表", "变量名、成员或数组下标", QLineEdit::Normal, name,
                                     &ok);
        if (ok && !name.trimmed().isEmpty())
            addWatch(name.trimmed());
    });
    run->addSeparator();
    add(run, "运行参数...", -1, {}, [this] {
        bool ok;
        auto p = QInputDialog::getText(this, "运行参数", "使用双引号包围含空格的参数", QLineEdit::Normal,
                                       runArguments.join(' '), &ok);
        if (ok)
            runArguments = QProcess::splitCommand(p);
    })->setObjectName("runArguments");
    checkAction = add(build, "检查程序(&K)", 15, QKeySequence("Ctrl+F7"), [this] { step(false, true); });
    buildAction = add(build, "编译(&C)...", -1, QKeySequence("F8"), [this] { step(false, false); });
    add(build, "编译为易模块 (.ec)...", -1, {}, [this] {
        exportOriginal(LegacyFormat::Module);
    })->setObjectName("compileModule");
    original(checkAction, {"Ctrl+Shift+B"});
    original(buildAction, {"F7", "Shift+F7"});
    targetMenu = build->addMenu("编译目标");
    targetMenu->setObjectName("buildTarget");
    auto targets = new QActionGroup(targetMenu);
    auto selectTarget = [this](const MacroTarget &target) {
        if (buildTarget.name() == target.name())
            return;
        sync();
        auto prepared = background(
            this, "切换编译目标", path, {"正在解析依赖", "正在建立补全索引"},
            [p = project, target](auto &stage) { return prepareLibrary(p, target, [&] { stage = 1; }); });
        changeBuildTarget(target);
        fillLibrary(&prepared);
        refreshIndex();
        for (auto e : editors)
            e->refreshColors();
        debugActions(true);
    };
    for (const auto &key : QStringList{"host", "win32", "win64", "windows-arm64", "linux-x64",
                                       "linux-arm64", "linux-x86", "macos-x64", "macos-arm64"}) {
        auto target = MacroTarget::parse(key);
        if (key != "host" && target.name() == MacroTarget::host().name())
            continue;
        auto action = targetMenu->addAction((key == "host" ? Str("本机  ") : Str{}) + target.name());
        targets->addAction(action);
        action->setData(target.name());
        action->setObjectName("buildTarget-" + key);
        action->setCheckable(true);
        action->setChecked(key == "host");
        connect(action, &QAction::triggered, this, [this, target, selectTarget] {
            guarded([&] { selectTarget(target); });
            for (auto item : targetMenu->actions())
                if (item->data() == buildTarget.name())
                    item->setChecked(true);
        });
    }
    targetMenu->addSeparator();
    auto prefer = add(targetMenu, "将当前目标设为工程默认值", -1, {}, [this] {
        const Str value =
            buildTarget.name() == MacroTarget::host().name() ? Str("host") : buildTarget.name();
        if (project.index["编译目标"] == value)
            return;
        project.index["编译目标"] = value;
        dirty();
    });
    prefer->setObjectName("setProjectTarget");
    auto reset = add(targetMenu, "清除工程默认目标", -1, {}, [this, selectTarget] {
        if (!project.index.contains("编译目标"))
            return;
        auto p = project;
        p.index.remove("编译目标");
        selectTarget(MacroTarget::projectDefault(p));
        project.index.remove("编译目标");
        dirty();
    });
    reset->setObjectName("clearProjectTarget");
    connect(targetMenu, &QMenu::aboutToShow, this,
            [this, reset] { reset->setEnabled(project.index.contains("编译目标")); });
    original(add(options, "在模块及支持库中查找...", -1, {}, [this] { findLibrarySymbol(); }),
             {"Ctrl+Shift+F"});
    add(options, "支持库和易模块配置...", -1, QKeySequence("Alt+L"), [this] { manageDependencies(); });
    add(build, "检查目标平台...", -1, {}, [this] {
        sync();
        dependencies = Dependencies::inspect(project, buildTarget);
        refreshPlatforms();
        showInfo(dependencies.summary(), true);
    });
    add(build, "工程宏定义和预处理预览...", -1, {}, [this] {
        macroSettings();
    })->setObjectName("macroSettings");
    createCMakeMenu(build);
    add(options, "支持库浏览...", -1, {}, [this] {
        leftPane->show();
        showLeft->setChecked(true);
        left->setCurrentIndex(0);
    });
    auto prefs = add(options, "系统配置...", -1, {}, [this] { editorSettings(); });
    add(options, "刷新支持库和程序树", -1, {}, [this] {
        refreshSupport();
    })->setObjectName("refreshSupport");
    options->addSeparator();
    add(options, "MCP 连接...", -1, {}, [this] { mcpSettings(); })->setObjectName("mcpConnection");
    add(windows, "下一个窗口", -1, QKeySequence::NextChild, [this] {
        if (docs->count())
            docs->setCurrentIndex((docs->currentIndex() + 1) % docs->count());
    });
    // Ctrl+W already belongs to the line-number dialog on every platform.
    add(windows, "关闭当前窗口", -1, QKeySequence("Ctrl+F4"), [this] { removePage(docs->currentIndex()); });
    original(add(help, "即时帮助", -1, {}, [this] { quickHelp(); }), {"F1", "Ctrl+/"});
    auto fontLicense = add(help, "界面字体许可...", -1, {}, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle("界面字体许可");
        auto layout = new QVBoxLayout(&dialog);
        auto terms = new QPlainTextEdit;
        terms->setReadOnly(true);
        terms->setPlainText(utf8(readFile(":/fonts/OFL.txt")));
        layout->addWidget(terms);
        auto close = new QDialogButtonBox(QDialogButtonBox::Close);
        close->button(QDialogButtonBox::Close)->setText("关闭");
        connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(close);
        dialog.resize(610, 450);
        dialog.exec();
    });
    projectActions->removeAction(fontLicense);
    auto about = add(help, "关于易语言 IDE", 21, QKeySequence::HelpContents, [this] {
        auto intro =
            symbols.settings.classicShortcuts
                ? Str("F7 编译，F8 单步跟踪，Shift+F8 进入调用。\nCtrl+U 切换窗口与程序集，F1 查看即时帮助。")
                : Str("F7 查看代码，Shift+F7 设计窗口，F8 编译。");
        QMessageBox::about(
            this, "关于易语言 IDE",
            "易语言跨平台开发环境\n\n双击组件编辑事件，F5 编译运行。\n" + intro +
                "\n可在工具菜单的系统配置中切换快捷键。\n\n当前版本支持部分易语言语法、核心命令和组件。\n原文件导入后，在独立工程目录中保存。");
    });
    original(about, {});
#ifdef Q_OS_MACOS
    // Qt uses Command for portable Ctrl shortcuts on macOS. Also accept the
    // physical Control key in the original profile, independent of UI language.
    if (!QCoreApplication::testAttribute(Qt::AA_MacDontSwapCtrlAndMeta)) {
        for (auto action : menuBar()->findChildren<QAction *>()) {
            auto keys = action->shortcuts();
            if (keys.isEmpty() || std::any_of(shortcuts.cbegin(), shortcuts.cend(),
                                              [action](const Shortcut &s) { return s.action == action; }))
                continue;
            shortcuts.append(Shortcut{action, keys, keys});
        }
        for (auto &binding : shortcuts) {
            const auto keys = binding.classic;
            for (auto key : keys)
                if (key.count() == 1 && (key[0] & Qt::CTRL) && !(key[0] & Qt::META))
                    binding.classic.append(QKeySequence(key[0] ^ Qt::CTRL ^ Qt::META));
        }
    }
#endif
    applyShortcuts();
    for (auto a : {create, openAction, exitAction, showLeft, showBottom, both, prefs, about})
        projectActions->removeAction(a);
    auto bar = [this](const Str &title, int height) {
        auto b = addToolBar(title);
        b->setMovable(false);
        b->setFloatable(false);
        b->setIconSize({16, 15});
        b->setFixedHeight(height);
        b->setStyleSheet(
            "QToolBar {border-top: 1px solid white; border-bottom: 1px solid #acacac; spacing: 1px; padding: 0px 4px;} QToolButton {min-width: 19px; min-height: 17px;}");
        return b;
    };
    auto main = bar("标准", 24);
    for (auto group : QList<QList<QAction *>>{{create, openAction, saveAction},
                                              {cut, copy, paste},
                                              {undo, redo, search},
                                              {showLeft, showBottom, showPalette},
                                              {runAction, stopAction, stepOverAction, stepIntoAction,
                                               stepOutAction, breakpointAction, pauseAction, checkAction},
                                              {about}}) {
        if (!main->actions().isEmpty())
            main->addSeparator();
        main->addActions(group);
    }
    addToolBarBreak();
    auto align = bar("窗口设计", 23);
    align->setObjectName("layoutTools");
    QStringList labels{"选择",         "左对齐",       "右对齐",       "顶边对齐",    "底边对齐",
                       "水平居中",     "垂直居中",     "宽度相同",     "高度相同",    "大小相同",
                       "水平间距相同", "垂直间距相同", "水平中心对齐", "垂直中心对齐"};
    for (int i = 0; i < labels.size(); ++i) {
        if (i == 1 || i == 5 || i == 7 || i == 10 || i == 12)
            align->addSeparator();
        auto icon = art().strip(297, i);
        auto a = align->addAction(icon, icon.isNull() ? labels[i].left(2) : labels[i]);
        a->setToolTip(labels[i]);
        connect(a, &QAction::triggered, this, [this, i] {
            if (auto d = designer()) {
                if (i)
                    d->align(i);
                else {
                    d->setTool({});
                    tools->button(0)->setChecked(true);
                }
            }
        });
    }
    addToolBarBreak();
    auto nav = bar("程序导航", 23);
    nav->setObjectName("navigationTools");
    files = new QComboBox;
    procedures = new QComboBox;
    for (auto *c : {files, procedures}) {
        c->setFixedSize(c == files ? 205 : 305, 21);
        nav->addWidget(c);
    }
    connect(files, qOverload<int>(&QComboBox::activated), this, [this](int i) {
        activate(files->itemData(i).toString(), files->itemData(i, Qt::UserRole + 1).toInt());
        updateNavigation();
    });
    connect(procedures, qOverload<int>(&QComboBox::activated), this, [this](int i) {
        if (editor())
            editor()->go(procedures->itemData(i).toInt());
        else if (designer())
            designer()->select(procedures->itemData(i).toInt());
    });
}

Str Workbench::currentFile() const {
    auto page = docs->currentWidget();
    return page ? page->property("path").toString() : Str();
}
// A library gets the same editor and navigation gestures as a project page.
// Only this page owns its private declarations and their completion index.
struct Workbench::LibraryPage final : Editor {
    std::unique_ptr<CompletionIndex> names;
    QLabel *banner = nullptr;
    QToolButton *refresh = nullptr;
    Str status, error;
    LibraryPage(const Str &file, const Str &text, const Str &origin, std::unique_ptr<CompletionIndex> index)
        : Editor(file, text, index.get()), names(std::move(index)) {
        auto edit = textEdit();
        edit->setReadOnly(true);
        edit->setUndoRedoEnabled(false);
        edit->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        edit->setAcceptDrops(false);
        banner = new QLabel(this);
        banner->setObjectName("librarySource");
        banner->setTextFormat(Qt::PlainText);
        auto category = nativeSourceFile(file) ? Str("原生实现    ") : Str("外部支持库    ");
        status =
            category + origin + "    " + QFileInfo(file).fileName() + "    只读    Ctrl+J 跳回先前位置";
        banner->setText(status);
        banner->setToolTip(QDir::toNativeSeparators(file));
        banner->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        banner->setStyleSheet(
            "background:#fffadc;color:#3b3315;padding:3px 7px;border-bottom:1px solid #d7cb9c;");
        auto box = static_cast<QVBoxLayout *>(layout());
        box->setSpacing(0);
        if (nativeSourceFile(file))
            box->insertWidget(0, banner);
        else {
            auto header = new QHBoxLayout;
            header->setSpacing(0);
            header->addWidget(banner, 1);
            refresh = new QToolButton(this);
            refresh->setObjectName("reloadLibrarySource");
            refresh->setFocusPolicy(Qt::NoFocus);
            refresh->setText("刷新支持库");
            refresh->setToolTip("重新读取支持库源码、更新命令和程序树");
            header->addWidget(refresh);
            box->insertLayout(0, header);
        }
    }
    void setUnavailable(const Str &reason) {
        error = reason;
        banner->setText(error.isEmpty() ? status : "当前显示上次读取的版本    " + error);
        banner->setToolTip(error.isEmpty() ? QDir::toNativeSeparators(property("path").toString()) : error);
    }
    void replaceSource(Str next) {
        next.replace("\r\n", "\n").replace('\r', '\n');
        const auto before = source();
        if (before == next)
            return;
        // Preserve QTextCursor positions in the unchanged prefix and suffix,
        // including Ctrl+J history and any expanded arguments on other lines.
        int first = 0, last = before.size(), end = next.size();
        while (first < last && first < end && before[first] == next[first])
            ++first;
        while (last > first && end > first && before[last - 1] == next[end - 1]) {
            --last;
            --end;
        }
        if (first > 0 && before.at(first - 1).isHighSurrogate())
            --first;
        if (end < next.size() && next.at(end).isLowSurrogate()) {
            ++last;
            ++end;
        }
        auto edit = textEdit();
        QSignalBlocker blockSignals(edit);
        auto saved = edit->textCursor();
        auto pos = saved.position();
        auto offset = saved.positionInBlock();
        QTextCursor change(edit->document());
        change.setPosition(first);
        change.setPosition(last, QTextCursor::KeepAnchor);
        change.insertText(next.mid(first, end - first));
        if (pos >= first && pos < last) {
            auto block = edit->document()->findBlock(qMin(first, edit->document()->characterCount() - 1));
            saved.setPosition(block.position() + qMin(offset, block.length() - 1));
        }
        edit->setTextCursor(saved);
        edit->document()->setModified(false);
    }
};
Editor *Workbench::editorFor(const Str &file) const {
    if (auto external = libraryPages.value(file))
        return external;
    return editors.value(file);
}
Editor *Workbench::editor() const {
    return editorFor(currentFile());
}
CompletionIndex &Workbench::activeSymbols() {
    if (auto external = libraryPages.value(currentFile()))
        return *external->names;
    return symbols;
}
CompletionIndex Workbench::librarySymbols(const Str &file, const Str &library, const Str &entry,
                                          Str &text) const {
    QFileInfo info(file);
    if (entry.isEmpty() && nativeSourceFile(file)) {
        if (text.isNull())
            text = utf8(readFile(file));
        CompletionIndex result;
        result.settings = symbols.settings;
        return result;
    }
    require(info.isAbsolute() && info.suffix().compare("ecc", Qt::CaseInsensitive) == 0 && info.isFile() &&
                info.isReadable(),
            "无法读取支持库源码 " + file);
    if (entry.isEmpty()) {
        require(!info.isSymLink(), "无法读取支持库源码 " + file);
        if (text.isNull())
            text = utf8(readFile(file));
        return symbols.forLibrary(file, text);
    }
    // Project::read validates member paths and rejects symlinks. Never open
    // an arbitrary file merely because a private declaration refers to it.
    QFileInfo manifest(entry);
    require(manifest.isAbsolute() && manifest.suffix().compare("eproj", Qt::CaseInsensitive) == 0 &&
                manifest.isFile() && !manifest.isSymLink(),
            "无法读取支持库工程 " + entry);
    auto p = Project::read(entry);
    const auto name = p.index.value("名称").toString().trimmed();
    bool sameProject = !name.compare(library, Qt::CaseInsensitive);
    if (!sameProject) {
        // Compatibility names may only point back to their registered project.
        const auto port = nativeLibrary(library);
        sameProject = !name.isEmpty() && port.sourceModule == name && port.sourceProject == entry;
    }
    require((isSupport(p) || p.isModule()) && sameProject, "工程与命令来源不符 " + entry);
    auto member = QDir(p.root).relativeFilePath(file);
    require(p.editableSources().contains(member), "支持库 " + library + " 未登记此源码文件 " + file);
    if (text.isNull())
        text = utf8(p.files.value(member));
    else
        p.files[member] = text.toUtf8();
    // The library owns its macros and SDK. In particular dependencies of
    // this library are not necessarily available directly to its caller.
    auto refs = Dependencies::inspectTarget(p, buildTarget);
    QVector<Library> sdk;
    for (const auto &d : refs.items)
        if (d.kind == DependencyKind::Library && d.owner.isEmpty() && !d.missing())
            sdk << d.library;
    CompletionIndex result;
    result.settings = symbols.settings;
    result.target = buildTarget;
    result.reset(p, sdk, true);
    for (const auto &module : refs.modules)
        result.addModule(module.project, QFileInfo(module.path).fileName());
    return result;
}
void Workbench::refreshSupport() {
    sync();
    fillLibrary();
    refreshIndex();
}
void Workbench::refreshLibraryPages(bool reload) {
    for (auto it = libraryPages.cbegin(); it != libraryPages.cend(); ++it) {
        auto page = it.value();
        const bool readSource = reload && page->refresh;
        Str text;
        if (!readSource)
            text = page->source();
        try {
            *page->names = librarySymbols(it.key(), libraryOrigins.value(it.key()),
                                          libraryProjects.value(it.key()), text);
            if (readSource) {
                page->replaceSource(text);
                page->setUnavailable({});
            }
        } catch (const Error &problem) {
            // Moving a library must not break the editable project. Keep the
            // displayed snapshot and validate all subsequent jumps anew.
            page->names->settings = symbols.settings;
            if (readSource)
                page->setUnavailable(problem.message);
        }
        page->refreshColors();
    }
}
void Workbench::linkEditor(Editor *e) {
    e->describe = [this](const Str &s) {
        hint->setPlainText(s);
    };
    e->navigate = [this](const Symbol &s) {
        navigate(s);
    };
    e->beforeNavigate = [this] {
        rememberPosition();
    };
    e->goBack = [this] {
        returnToPosition();
    };
    e->showForm = [this] {
        formView();
    };
    e->copied = [this](const Str &value) {
        rememberCopy(value);
    };
    connect(e->textEdit(), &QPlainTextEdit::cursorPositionChanged, this, [this, e] {
        if (editor() == e)
            updateNavigation(false);
    });
}
void Workbench::openImplementation(const Str &file, const Str &library, int line, const Str &entry,
                                   const Symbol *target) {
    auto page = libraryPages.value(file);
    std::unique_ptr<CompletionIndex> names;
    Str source;
    if (!page)
        names = std::make_unique<CompletionIndex>(librarySymbols(file, library, entry, source));
    else {
        require(entry == libraryProjects.value(file), "此文件正在另一个支持库中显示，请先关闭该页。");
        if (target)
            require(page->error.isEmpty(), page->error);
    }
    if (target && !target->nativeName.isEmpty()) {
        require(nativeDefinitionMatches(file, page ? page->source() : source, target->nativeName, line),
                "原生实现与已载入的版本不符，无法定位 " + target->nativeName);
        rememberPosition();
    } else if (target) {
        auto command = target->sourceName.isEmpty() ? target->name : target->sourceName;
        auto category = target->category;
        if (!target->library.isEmpty()) {
            if (category == "命令")
                category = "子程序";
            if (category == "属性")
                category = "成员";
        }
        const auto declarations = (page ? page->names : names)->fileSymbols(file);
        const bool found = std::any_of(declarations.cbegin(), declarations.cend(), [&](const Symbol &s) {
            return s.line == line && s.category == category &&
                   !s.name.compare(command, Qt::CaseInsensitive) &&
                   (category != "成员" || !s.owner.compare(target->owner, Qt::CaseInsensitive));
        });
        require(found, "未在第 " + Str::number(line) + " 行找到" + category + " “" + command +
                           "”。请刷新支持库后重试。");
        rememberPosition();
    }
    if (!page) {
        page = new LibraryPage(file, source, library, std::move(names));
        if (page->refresh)
            connect(page->refresh, &QToolButton::clicked, this,
                    [this] { guarded([this] { refreshSupport(); }); });
        linkEditor(page);
        libraryPages.insert(file, page);
        libraryOrigins.insert(file, library);
        libraryProjects.insert(file, entry);
        page->setProperty("path", file);
        int tab = docs->addTab(page, art().strip(146, 0), display(file) + " [" + library + " · 只读]");
        docs->setTabToolTip(tab, "支持库 " + library + "\n" + QDir::toNativeSeparators(file));
    }
    docs->setCurrentWidget(page);
    if (line > 0)
        page->go(line);
    page->textEdit()->setFocus();
}
void Workbench::navigate(const Symbol &s) {
    if (!s.library.isEmpty()) {
        if (s.file.isEmpty()) {
            showInfo(s.description() + "\n\n支持库 " + s.library + " 未提供此命令的 .ecc 源码。");
            return;
        }
        try {
            openImplementation(s.file, s.library, s.line, s.sourceProject, &s);
        } catch (const Error &e) {
            showInfo(s.description() + "\n\n" + e.message);
        }
        return;
    }
    auto page = currentFile();
    if (libraryPages.contains(page) && !s.file.isEmpty() && QFileInfo(s.file).isAbsolute()) {
        auto entry = libraryProjects.value(page);
        if (entry.isEmpty() && s.nativeName.isEmpty())
            return;
        try {
            openImplementation(s.file, libraryOrigins.value(page), s.line, entry, &s);
        } catch (const Error &e) {
            showInfo(s.description() + "\n\n" + e.message);
        }
        return;
    }
    if (s.imported) {
        auto items = libraries->findItems(s.name, Qt::MatchExactly | Qt::MatchRecursive);
        for (auto item : items) {
            if (item->data(0, Qt::UserRole + 3) != s.unit || item->data(0, Qt::UserRole + 4) != s.owner)
                continue;
            showLeft->setChecked(true);
            leftPane->show();
            left->setCurrentWidget(libraries);
            for (auto p = item->parent(); p; p = p->parent())
                p->setExpanded(true);
            libraries->setCurrentItem(item);
            libraries->scrollToItem(item, QAbstractItemView::PositionAtCenter);
            showInfo(item->data(0, Qt::UserRole).toString());
            break;
        }
        return;
    }
    activate(s.file, s.line);
    if (auto d = designer()) {
        int index = -1;
        if (s.category == "组件") {
            auto controls = d->data()["组件"].toArray();
            for (int i = 0; i < controls.size(); ++i)
                if (controls.at(i).toObject()["名称"] == s.name) {
                    index = i;
                    break;
                }
        }
        d->select(index);
    }
}
Designer *Workbench::designer() const {
    return designers.value(currentFile());
}
void Workbench::activate(const Str &file, int line) {
    if (libraryOrigins.contains(file)) {
        guarded([&] {
            openImplementation(file, libraryOrigins.value(file), line, libraryProjects.value(file));
        });
        return;
    }
    if (file.isEmpty() || !project.files.contains(file))
        return;
    QWidget *page = editors.value(file);
    if (!page)
        page = designers.value(file);
    if (!page) {
        bool form = project.paths("窗口").contains(file);
        if (form) {
            auto d = new Designer(json(project.files.value(file)));
            designers.insert(file, d);
            d->resource = [this](const Str &ref) {
                return project.files.value(ref);
            };
            d->changed = [this, file, d] {
                project.files[file] = dump(d->data());
                symbols.updateForms(project);
                dirty();
            };
            d->selectionChanged = [this, d] {
                if (d == designer()) {
                    left->setCurrentIndex(2);
                    refreshProps();
                }
            };
            d->toolDone = [this] {
                tools->button(0)->setChecked(true);
            };
            d->editEvent = [this](Str ev) {
                guarded([&] { goToEvent(ev); });
            };
            page = d;
        } else if (project.editableSources().contains(file)) {
            auto e = new Editor(file, utf8(project.files.value(file)), &symbols);
            e->restoreFolds(legacyFolds(project, file));
            e->setBreakpoints(breakpoints.value(file));
            e->setBreakpointConditions(conditions.value(file));
            e->setBookmarks(savedBookmarks.take(file));
            e->breakpointsChanged = [this] {
                updateBreakpoints();
            };
            linkEditor(e);
            editors.insert(file, e);
            connect(e->textEdit()->document(), &QTextDocument::contentsChange, this,
                    [this](int, int removed, int added) {
                        if (removed || added)
                            dirty();
                    });
            page = e;
        } else if (project.paths("资源").contains(file)) {
            auto data = project.files[file];
            QByteArray info = Str("%1    %2 字节").arg(file).arg(data.size()).toUtf8();
            QImage img;
            if (data.size() <= 16 * 1024 * 1024)
                img = QImage::fromData(data);
            if (!img.isNull()) {
                QDialog dialog(this);
                dialog.setWindowTitle(Str::fromUtf8(info));
                auto box = new QVBoxLayout(&dialog);
                auto picture = new QLabel;
                picture->setPixmap(QPixmap::fromImage(img.scaled(
                    img.size().boundedTo({800, 540}), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
                box->addWidget(picture);
                dialog.exec();
            } else
                showInfo(Str::fromUtf8(info));
            return;
        } else {
            showInfo(utf8(project.files[file]));
            return;
        }
        page->setProperty("path", file);
        docs->addTab(page, art().strip(146, form ? 2 : 1), display(file));
    }
    docs->setCurrentWidget(page);
    if (auto e = editor()) {
        if (line)
            e->go(line);
        e->currentWidget()->setFocus();
    } else
        page->setFocus();
}
void Workbench::removePage(int i) {
    if (i < 0)
        return;
    auto page = docs->widget(i);
    auto key = page->property("path").toString();
    if (!libraryPages.remove(key))
        sync();
    if (auto e = editors.value(key)) {
        breakpoints[key] = e->breakpoints();
        conditions[key] = e->breakpointConditions();
        savedBookmarks[key] = e->bookmarkLines();
        symbols.update(key, e->source());
    }
    editors.remove(key);
    designers.remove(key);
    docs->removeTab(i);
    page->deleteLater();
}
void Workbench::activePage() {
    auto d = designer();
    if (auto bar = findChild<QToolBar *>("layoutTools"))
        bar->setEnabled(d);
    previewAction->setEnabled(d);
    topAction->setEnabled(d);
    palettePane->setVisible(d && showPalette->isChecked());
    showPalette->setEnabled(projectOpen && (d || !project.paths("窗口").isEmpty()));
    if (d) {
        d->setTool({});
        tools->button(0)->setChecked(true);
        left->setCurrentIndex(2);
        refreshProps();
    } else if (left->currentIndex() == 2)
        left->setCurrentIndex(1);
    sourceView->setChecked(editor() && editor()->currentIndex() == 1);
    sourceView->setEnabled(!libraryPages.contains(currentFile()) || !nativeSourceFile(currentFile()));
    const auto reading = libraryPages.contains(currentFile());
    for (auto action : writingActions)
        action->setEnabled(projectOpen && !reading);
    deleteLineAction->setEnabled(projectOpen && !reading && !stopAction->isEnabled());
    updateNavigation();
    updateTitle();
}
void Workbench::updateNavigation(bool rebuild) {
    auto file = currentFile();
    int index = files->findData(file);
    auto e = editor();
    if (!e) {
        files->setCurrentIndex(index);
        procedures->clear();
        if (auto d = designer()) {
            procedures->addItem(d->data()["名称"].toString(), -1);
            for (auto item : d->data()["组件"].toArray())
                procedures->addItem(item.toObject()["名称"].toString(), procedures->count() - 1);
            procedures->setCurrentIndex(d->selectedIndex() + 1);
        }
        return;
    }
    int line = e->textEdit()->textCursor().blockNumber() + 1;
    while (index >= 0 && index + 1 < files->count() && files->itemData(index + 1) == file &&
           files->itemData(index + 1, Qt::UserRole + 1).toInt() <= line)
        ++index;
    if (rebuild || files->currentIndex() != index) {
        files->setCurrentIndex(index);
        procedures->clear();
        auto unit = files->itemData(index, Qt::UserRole + 1).toInt() ? files->itemText(index) : Str{};
        for (const auto &s : activeSymbols().fileSymbols(file))
            if (s.category == "子程序" && (unit.isEmpty() || s.unit == unit))
                procedures->addItem(s.name, s.line);
    }
    int method = procedures->count() - 1;
    while (method > 0 && procedures->itemData(method).toInt() > line)
        --method;
    procedures->setCurrentIndex(method);
}
std::optional<Symbol> Workbench::sourceUnit(const Str &name, bool opening) const {
    // One .ecc may contain multiple declarations. The form names its unit,
    // independently of the file name, additional fields or whitespace.
    std::optional<Symbol> requested, first, code;
    bool hasWindowCode = false;
    auto entry = project.index.value("初始化子程序").toString("_启动子程序");
    for (auto &file : project.editableSources()) {
        std::optional<Symbol> unit;
        for (auto &s : symbols.fileSymbols(file)) {
            if (s.category == "程序集" || s.category == "类") {
                unit = s;
                if (!first)
                    first = s;
                if (!name.isEmpty() && !name.compare(s.name, Qt::CaseInsensitive)) {
                    if (!opening)
                        return s;
                    requested = s;
                }
            } else if (s.category == "子程序" && unit) {
                if (requested && requested->file == unit->file && requested->line == unit->line)
                    hasWindowCode = true;
                if (!code)
                    code = unit;
                if (opening && s.owner.isEmpty() && !s.name.compare(entry, Qt::CaseInsensitive))
                    return unit;
            }
        }
    }
    if (!opening && !name.isEmpty())
        return {};
    if (hasWindowCode)
        return requested;
    if (code)
        return code;
    return requested ? requested : first;
}
void Workbench::codeView(bool plain) {
    if (!editor()) {
        auto name = designer() ? designer()->data()["程序集"].toString() : Str();
        if (reindex.isActive())
            refreshIndex();
        auto unit = sourceUnit(name);
        require(name.isEmpty() || unit.has_value(), "没有找到窗口对应的程序集 " + name);
        if (unit) {
            auto page = editors.value(unit->file);
            bool here = page && !page->currentUnit().compare(unit->name, Qt::CaseInsensitive);
            activate(unit->file, here ? 0 : unit->line);
        } else
            activate(project.editableSources().value(0));
    }
    if (auto e = editor()) {
        e->showSource(plain);
        sourceView->setChecked(e->currentIndex() == 1);
    }
}
void Workbench::formView() {
    auto forms = project.paths("窗口");
    if (forms.isEmpty() || designer())
        return;
    auto target = forms.first();
    auto unit = editor() ? editor()->currentUnit() : display(currentFile());
    for (auto &f : forms)
        if (!json(project.files[f])["程序集"].toString().compare(unit, Qt::CaseInsensitive)) {
            target = f;
            break;
        }
    activate(target);
}
void Workbench::goToEvent(const Str &event) {
    auto d = designer();
    if (!d || event.isEmpty())
        return;
    auto name = "_" + d->selected()["名称"].toString() + "_" + event;
    auto kind = d->selected()["类型"].toString("窗口");
    Library::Signature prototype;
    for (const auto &dep : dependencies.items) {
        int id = dep.library.types.indexOf(kind) + 1;
        if (id > 0) {
            prototype = dep.library.eventSignature(id, event);
            break;
        }
    }
    auto unit = d->data()["程序集"].toString();
    codeView();
    if (auto e = editor()) {
        e->selectMethod(name, prototype, unit);
    }
}
void Workbench::updateTitle() {
    Str state = paused ? " [运行暂停]"
                : stopAction->isEnabled()
                    ? ((launching || cmake.task != CMakeTask::Idle) ? " [正在编译]" : " [正在运行]")
                    : "";
    if (!projectOpen) {
        setWindowTitle("易语言");
        return;
    }
    setWindowTitle(project.index["名称"].toString() + (modified ? " *" : "") +
                   (isSupport(project) ? " [支持库]" : "") + state + " - 易语言  [" +
                   (currentFile().isEmpty() ? "程序" : display(currentFile())) + "]");
}
void Workbench::dirty() {
    if (!projectOpen)
        return;
    ++revision;
    modified = true;
    updateTitle();
    reindex.start();
}
void Workbench::sync(bool commit, const Str &only) {
    for (auto it = editors.cbegin(); it != editors.cend(); ++it) {
        if (!only.isEmpty() && only != it.key())
            continue;
        auto e = it.value();
        if (commit)
            e->commit();
        // The document's clean mark belongs to Qt's undo stack. A previous
        // sync may already have staged an edit which the user has since undone.
        auto &bytes = project.files[it.key()];
        auto old = utf8(bytes);
        bool crlf = old.contains("\r\n");
        auto text = e->source();
        if (old.replace("\r\n", "\n").replace('\r', '\n') != text) {
            if (crlf)
                text.replace("\n", "\r\n");
            bytes = (bytes.startsWith("\xef\xbb\xbf") ? Bytes("\xef\xbb\xbf") : Bytes{}) + text.toUtf8();
        }
    }
}
void Workbench::clearProject() {
    stopMcp();
    ++revision;
    scanPending = false;
    projectOpen = false;
    targetMenu->setEnabled(false);
    projectActions->setEnabled(false);
    findChild<QToolBar *>("navigationTools")->setEnabled(false);
    reindex.stop();
    history.clear();
    {
        QSignalBlocker block(docs);
        while (docs->count()) {
            auto page = docs->widget(0);
            docs->removeTab(0);
            page->deleteLater();
        }
    }
    editors.clear();
    designers.clear();
    libraryPages.clear();
    libraryOrigins.clear();
    libraryProjects.clear();
    libraryCommands.clear();
    conditions.clear();
    savedBookmarks.clear();
    breakpoints.clear();
    watches->clear();
    updateWatches();
    project = Project{};
    path.clear();
    modified = false;
    resetCMake();
    auto prefs = symbols.settings;
    symbols = CompletionIndex{};
    symbols.settings = prefs;
    dependencies = Dependencies{};
    platforms->clear();
    platforms->setToolTip({});
    statusBar()->clearMessage();
    files->clear();
    procedures->clear();
    program->clear();
    libraries->clear();
    objects->clear();
    events->clear();
    {
        QSignalBlocker quiet(props);
        props->setRowCount(0);
    }
    search = Search{};
    log->clear();
    hint->clear();
    results[0]->clear();
    results[1]->clear();
    bottom->setCurrentIndex(0);
    if (searchPanel)
        searchPanel->close();
    runArguments.clear();
    activePage();
}
void Workbench::closeProject() {
    if (projectOpen && canClose())
        clearProject();
}
void Workbench::setProject(Project p, Str file, PreparedLibrary *prepared) {
    if (!prepared)
        p.validate();
    const auto target = MacroTarget::projectDefault(p);
    clearProject();
    project = std::move(p);
    path = std::move(file);
    projectOpen = true;
    if (!path.isEmpty())
        project.entryPath = QFileInfo(path).absoluteFilePath();
    changeBuildTarget(target);
    resetCMake();
    projectActions->setEnabled(true);
    findChild<QAction *>("exportOriginal")->setEnabled(!isSupport(project));
    findChild<QAction *>("recoverModule")->setEnabled(originalFormat(project) == LegacyFormat::Module);
    findChild<QAction *>("compileModule")->setEnabled(!isSupport(project));
    findChild<QAction *>("insertWindow")->setEnabled(!isSupport(project));
    findChild<QAction *>("runArguments")->setEnabled(runnable());
    buildAction->setToolTip(isSupport(project) ? "直接编译生成目标文件，使用 CMake 构建静态库。"
                            : buildsProgram()
                                ? "编译所选平台的程序，静态链接易语言运行库，Qt 仍使用动态库。"
                                : "选择 Windows x86 时编译为 .ec，其他目标生成 LLVM 目标文件。");
    findChild<QToolBar *>("navigationTools")->setEnabled(true);
    debugActions(true);
    fillLibrary(prepared);
    refreshIndex();
    openFirstPage();
    left->setCurrentIndex(0);
    updateTitle();
}
void Workbench::openFirstPage() {
    auto forms = project.paths("窗口");
    if (!forms.isEmpty())
        activate(forms.first());
    auto unit = forms.isEmpty() ? Str{} : json(project.files[forms.first()])["程序集"].toString();
    if (auto start = sourceUnit(unit, true))
        activate(start->file, start->line);
    else if (!project.editableSources().isEmpty())
        activate(project.editableSources().first());
    else
        activePage();
}
bool Workbench::focusOrOpen(const Str &file) {
    if (projectOpen && !path.isEmpty() && QFileInfo(file) == QFileInfo(path)) {
        if (!docs->count())
            openFirstPage();
        else if (auto e = editor())
            e->textEdit()->setFocus();
        return true;
    }
    return open(file);
}
bool Workbench::open(const Str &file, bool prompt) {
    // Read the replacement first. An invalid drop must leave all open
    // documents, including their undo stacks and dirty flags, untouched.
    auto loaded = background(
        this, "打开工程", file, {"正在读取工程", "正在解析依赖", "正在建立补全索引"}, [file](auto &stage) {
            auto p = e::open(file);
            p.validate();
            stage = 1;
            auto prepared = prepareLibrary(p, MacroTarget::projectDefault(p), [&] { stage = 2; });
            return std::make_pair(std::move(p), std::move(prepared));
        });
    if (!canClose())
        return false;
    setProject(std::move(loaded.first), QFileInfo(file).absoluteFilePath(), &loaded.second);
    if (prompt && !dependencies.problems().isEmpty())
        manageDependencies(true);
    return true;
}
bool Workbench::canClose() {
    if (!projectOpen)
        return true;
    sync();
    if (modified) {
        QDialog dialog(this);
        dialog.setObjectName("saveChanges");
        dialog.setWindowTitle("易语言");
        auto layout = new QVBoxLayout(&dialog);
        auto prompt = new QLabel("是否保存对“" + project.index.value("名称").toString() + "”的修改？");
        prompt->setTextFormat(Qt::PlainText);
        prompt->setWordWrap(true);
        prompt->setMinimumWidth(315);
        prompt->setMargin(8);
        layout->addWidget(prompt);
        using Buttons = QDialogButtonBox;
        auto buttons = new Buttons(Buttons::Save | Buttons::Discard | Buttons::Cancel);
        layout->addWidget(buttons);
        buttons->button(Buttons::Save)->setText("保存(&S)");
        buttons->button(Buttons::Save)->setDefault(true);
        buttons->button(Buttons::Discard)->setText("不保存(&N)");
        buttons->button(Buttons::Cancel)->setText("取消");
        connect(buttons, &Buttons::clicked, &dialog,
                [&](QAbstractButton *button) { dialog.done(buttons->standardButton(button)); });
        auto action = dialog.exec();
        if (action != Buttons::Discard && (action != Buttons::Save || !save(false)))
            return false;
    }
    if (process.state() != QProcess::NotRunning) {
        if (QMessageBox::question(this, "易语言", "程序仍在运行，是否停止运行？") != QMessageBox::Yes)
            return false;
        stop();
        if (process.state() != QProcess::NotRunning && !process.waitForFinished(5000))
            return false;
    }
    return true;
}
void Workbench::closeEvent(QCloseEvent *event) {
    event->ignore();
    guarded([&] {
        if (canClose())
            event->accept();
    });
}
bool Workbench::eventFilter(QObject *watched, QEvent *event) {
    auto type = event->type();
    if (type != QEvent::DragEnter && type != QEvent::DragMove && type != QEvent::Drop)
        return QMainWindow::eventFilter(watched, event);
    // Text edits accept URI lists as plain text themselves. Intercept file
    // drags for this window only, including its editor and designer viewports.
    auto widget = qobject_cast<QWidget *>(watched);
    auto drop = static_cast<QDropEvent *>(event);
    if (!widget || widget->window() != this || !drop->mimeData()->hasUrls())
        return false;
    drop->ignore();
    auto action = drop->possibleActions() & Qt::CopyAction ? Qt::CopyAction : Qt::LinkAction;
    if (!(drop->possibleActions() & action))
        return true;
    auto file = droppedFile(*drop->mimeData());
    if (file.isEmpty())
        return true;
    guarded([&] {
        if (type == QEvent::Drop && !focusOrOpen(file))
            return;
        drop->setDropAction(action);
        drop->accept();
    });
    return true;
}
bool Workbench::canSaveSingleSource() const {
    const QFileInfo file(path);
    if (file.suffix().compare("ecc", Qt::CaseInsensitive) || project.files.size() != 1 ||
        !project.files.contains(file.fileName()))
        return false;
    // Only the default index can be reconstructed by reopening a bare .ecc.
    // A module reference or dependency location needn't add a second file.
    Project single;
    single.index["名称"] = file.completeBaseName();
    single.add("源码", file.fileName(), {});
    return single.index == project.index;
}
bool Workbench::save(bool choose) {
    if (!projectOpen)
        return false;
    sync();
    auto target = path;
    if (!choose && canSaveSingleSource()) {
        saveFile(path, project.files.first());
    } else {
        if (choose || !target.endsWith(".eproj", Qt::CaseInsensitive)) {
            auto name = safeName(project.index["名称"].toString());
            auto folder = QFileDialog::getExistingDirectory(this, "选择保存位置，将在其中新建 “" + name +
                                                                      "” 工程文件夹");
            if (folder.isEmpty())
                return false;
            bool ok;
            name = QInputDialog::getText(this, "另存为工程", "工程名", QLineEdit::Normal, name, &ok);
            if (!ok)
                return false;
            require(!name.isEmpty() && name == safeName(name), "无效的工程名");
            require(!isSupport(project) || validSupportName(name),
                    "支持库名称不能含空白和逗号，最长 128 个字符");
            target = QDir(folder).filePath(name + "/" + name + ".eproj");
            auto copy = project;
            copy.index["名称"] = name;
            Dependencies::rebase(copy, QFileInfo(target).absolutePath());
            copy.write(target);
            project = std::move(copy);
        } else
            project.write(target, true);
        if (path != target) {
            stopMcp();
            path = target;
            project.entryPath = QFileInfo(path).absoluteFilePath();
            resetCMake();
            fillLibrary();
            refreshIndex();
        }
    }
    modified = false;
    updateTitle();
    mcpSaved();
    showInfo("已保存 " + target);
    return true;
}
void Workbench::exportOriginal(LegacyFormat format) {
    require(!isSupport(project), "源码支持库无法导出为 .e 或 .ec。请通过 CMake 构建静态库。");
    sync();
    const auto module =
        (format == LegacyFormat::Preserve ? originalFormat(project) : format) == LegacyFormat::Module;
    const Str ext = module ? ".ec" : ".e";
    const auto title = module                            ? "编译易模块（Windows x86）"
                       : format == LegacyFormat::Program ? "恢复易模块源码"
                                                         : "导出易语言原格式";
    auto name = QFileDialog::getSaveFileName(
        this, title, safeName(project.index["名称"].toString()) + "_导出" + ext, "易语言 (*" + ext + ")");
    if (name.isEmpty())
        return;
    if (!name.endsWith(ext, Qt::CaseInsensitive))
        name += ext;
    require(!QFileInfo::exists(name), "该文件已存在，请使用新文件名以保留原件");
    auto modules = background(this, title, name, {"正在转换 Windows x86 源码", "正在完成导出"},
                              [p = project, lib = libraryPath(path), name, format](auto &stage) {
                                  auto files = saveLegacy(p, name, lib, format);
                                  stage = 1;
                                  return files;
                              });
    auto message = "已导出 " + name +
                   (format == LegacyFormat::Program ? "  原模块未保留的名称使用编号代替。"
                                                    : "  （原版易语言使用 Windows x86 编译）");
    if (!modules.isEmpty())
        message += "\n配套易模块，请与主文件一同保留\n" + modules.join("\n");
    showInfo(message, true);
}
void Workbench::newProject() {
    QDialog dialog(this);
    dialog.setObjectName("newProject");
    dialog.setWindowTitle("新建程序");
    auto layout = new QVBoxLayout(&dialog);
    auto choices = new QListWidget;
    choices->setObjectName("projectTypes");
    for (auto title : {"窗口程序", "控制台程序", "易模块", "支持库"}) {
        auto row = new QListWidgetItem(art().strip(146, choices->count()), title, choices);
        row->setSizeHint({305, 25});
    }
    choices->setCurrentRow(0);
    choices->setFixedHeight(110);
    layout->addWidget(choices);
    auto name = new QLineEdit("未命名");
    name->setObjectName("projectName");
    auto form = new QFormLayout;
    form->addRow("程序名称", name);
    layout->addLayout(form);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto info = new QLabel;
    info->setWordWrap(true);
    layout->addWidget(info);
    auto update = [&] {
        const bool support = choices->currentRow() == 3;
        const bool valid = !support || validSupportName(name->text());
        info->setVisible(support);
        info->setText(valid
                          ? "公开子程序和常量供其他工程引用。直接编译生成目标文件，使用 CMake 构建静态库。"
                          : "请输入有效的支持库名称，不能含空白和逗号，最长 128 个字符。");
        buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
    };
    connect(choices, &QListWidget::currentRowChanged, &dialog, update);
    connect(name, &QLineEdit::textChanged, &dialog, update);
    update();
    buttons->button(QDialogButtonBox::Ok)->setText("确定");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (!dialog.exec() || !canClose())
        return;
    int type = choices->currentRow();
    auto p = type == 3   ? Project::createSupport(name->text())
             : type == 2 ? Project::createModule(name->text())
                         : Project::create(name->text(), type == 0);
    setProject(std::move(p), {});
    if (type == 0)
        formView();
    if (type == 3)
        showInfo("把子程序或常量设为公开，即可由其他工程通过“插入 → 引用源码支持库”使用。\n" +
                 buildAction->toolTip());
}
void Workbench::addSource(bool form) {
    require(!form || !isSupport(project), "支持库工程不支持窗口");
    bool ok;
    auto label = Str(form ? "窗口" : "程序集");
    int n = 1;
    auto names = project.paths(form ? "窗口" : "源码");
    while (std::any_of(names.begin(), names.end(),
                       [&](const Str &f) { return display(f) == label + Str::number(n); }))
        ++n;
    auto name = QInputDialog::getText(this, "插入" + label, label + "名称", QLineEdit::Normal,
                                      label + Str::number(n), &ok);
    if (!ok)
        return;
    require(name.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")), "名称必须以文字或下划线开头");
    auto unit = form ? name + "程序集" : name;
    auto src = "源码/" + unit + ".ecc";
    auto win = "窗口/" + name + ".efrm";
    require(!project.files.contains(src) && (!form || !project.files.contains(win)), "名称重复 " + name);
    project.add("源码", src, (".版本 2\n.程序集 " + unit + "\n").toUtf8());
    if (form)
        project.add("窗口", win,
                    dump({{"名称", name},
                          {"程序集", unit},
                          {"标题", name},
                          {"左边", 50},
                          {"顶边", 50},
                          {"宽度", 460},
                          {"高度", 300},
                          {"组件", List{}}}));
    dirty();
    refreshIndex();
    activate(form ? win : src);
}
void Workbench::addResource() {
    auto f = QFileDialog::getOpenFileName(this, "置入资源");
    if (f.isEmpty())
        return;
    auto name = display(f);
    name.replace(QRegularExpression("[^\\p{L}\\p{N}_]"), "_");
    if (name.isEmpty() || name.at(0).isNumber())
        name = "资源_" + name;
    bool ok;
    auto id = QInputDialog::getText(this, "置入资源", "资源名称", QLineEdit::Normal, name, &ok);
    if (!ok)
        return;
    require(id.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")), "无效的资源名称");
    auto ext = QFileInfo(f).suffix().toLower();
    auto file = project.uniquePath("资源", id, "." + (ext.isEmpty() ? "bin" : safeName(ext)));
    project.add("资源", file, readFile(f));
    Str list = "源码/常量资源.ecc";
    if (!project.files.contains(list))
        project.add("源码", list, ".版本 2\n");
    activate(list);
    auto tag = QStringList{"wav", "mp3", "mid"}.contains(ext) ? "声音" : "图片";
    editor()->appendText(declaration(tag, {id, quote(file)}) + "\n");
    dirty();
    refreshIndex();
}
void Workbench::newProcedure() {
    codeView();
    if (!editor())
        return;
    auto n = QInputDialog::getText(this, "插入子程序", "子程序名");
    if (n.isEmpty())
        return;
    require(n.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")), "无效的子程序名称");
    editor()->selectMethod(n);
}
void Workbench::rememberPosition() {
    if (auto e = editor()) {
        Visit pos{currentFile(), e->location()};
        if (!history.isEmpty() && history.last().file == pos.file &&
            history.last().location.position() == pos.location.position() &&
            history.last().location.argument == pos.location.argument)
            return;
        history.append(pos);
        if (history.size() > 128)
            history.removeFirst();
    }
}
void Workbench::returnToPosition() {
    while (!history.isEmpty()) {
        auto visit = history.takeLast();
        if (!project.files.contains(visit.file) && !libraryOrigins.contains(visit.file))
            continue;
        activate(visit.file);
        if (currentFile() != visit.file)
            continue;
        if (auto e = editor())
            e->restore(visit.location);
        return;
    }
}
void Workbench::guarded(const std::function<void()> &fn) {
    try {
        fn();
    } catch (const std::exception &e) {
        showError(Str::fromUtf8(e.what()));
    }
}
void Workbench::showInfo(const Str &s, bool output) {
    showBottom->setChecked(true);
    outputPane->show();
    auto page = output ? log : hint;
    if (output)
        log->appendPlainText(s);
    else
        hint->setPlainText(s);
    bottom->setCurrentWidget(page);
}
void Workbench::showError(const Str &s) {
    showInfo("错误  " + s, true);
    QApplication::beep();
}
void Workbench::step(bool compileAndRun, bool checkOnly) {
    if (!projectOpen || process.state() != QProcess::NotRunning)
        return;
    require(!compileAndRun || runnable(), project.index["类型"].toString() + "不能单独运行");
    require(!compileAndRun || buildTarget.runnableHere(),
            "本机不能运行 " + buildTarget.name() + "，请使用编译命令。");
    if (useCMake->isChecked()) {
        cmakeStart(checkOnly ? CMakeTask::Check : compileAndRun ? CMakeTask::Run : CMakeTask::Build);
        return;
    }
    if (!compileAndRun && buildTarget.artifactTarget(project).originalFormat) {
        if (checkOnly) {
            sync();
            auto stats =
                background(this, "检查易模块", path, {"正在生成并回读 Windows x86 易模块"},
                           [p = project, lib = libraryPath(path)](auto &) { return checkLegacy(p, lib); });
            showInfo("原版 Windows x86 .ec 生成和回读校验通过  " + stats.summary(), true);
        } else
            exportOriginal(LegacyFormat::Module);
        return;
    }
    sync();
    // F5 needs only the selected branch. The platform panel keeps the
    // multi-target result used by the editor and the dependency dialog.
    auto current = background(
        this, "检查编译依赖", path, {"正在检查 " + buildTarget.name() + " 的依赖"},
        [p = project, target = buildTarget](auto &) { return Dependencies::inspectTarget(p, target); });
    if (!current.problems().isEmpty()) {
        if (!manageDependencies(true))
            return;
        current = dependencies;
    }
    current.check(buildTarget.name());
    buildDir.reset(new BuildDirectory);
    require(buildDir->isValid(), "无法创建编译目录");
    auto temp = buildDir->filePath("程序.eproj");
    auto copy = project;
    Dependencies::rebase(copy, buildDir->path());
    copy.write(temp);
    launching = compileAndRun;
    stopping = false;
    Str cmd = checkOnly ? "check" : (compileAndRun || buildsProgram()) ? "build" : "object";
    QStringList args{cmd, temp, "--target", buildTarget.name()};
    // Rebasing a relative reference from a shared project into a local
    // build directory can turn it into an absolute UNC path. The compiler
    // process only sees the snapshot, not the IDE's in-memory selection.
    for (const auto &item : current.items) {
        if (item.kind == DependencyKind::Module && item.owner.isEmpty() &&
            QDir::fromNativeSeparators(item.path).startsWith("//"))
            args << "--module" << item.path;
    }
    if (!checkOnly) {
        executable = buildDir->filePath("program" + nativeSuffix);
        if (!compileAndRun) {
            const Str suffix = buildTarget.system == "Windows" ? (buildsProgram() ? ".exe" : ".obj")
                                                               : (buildsProgram() ? "" : ".o");
            executable = QFileDialog::getSaveFileName(
                this, (buildsProgram() ? Str("编译") : Str("编译为目标文件")) + "  " + buildTarget.name(),
                safeName(project.index["名称"].toString()) + suffix);
            if (executable.isEmpty()) {
                buildDir.reset();
                return;
            }
            require(!QFileInfo::exists(executable), "文件已存在，请选择其他输出文件名");
        }
        args << executable;
        if (compileAndRun)
            args << "--debug";
    }
    log->clear();
    showInfo("正在检查程序...   当前目标 " + buildTarget.name() + "    依赖允许 " +
                 current.targets.join("、"),
             true);
    debugActions(false);
    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    process.setWorkingDirectory(path.isEmpty() ? QDir::currentPath() : QFileInfo(path).absolutePath());
    process.start(QCoreApplication::applicationDirPath() + "/ecc" + nativeSuffix, args);
}
void Workbench::processOutput() {
    auto bytes = process.readAllStandardOutput();
    auto text = outputDecoder ? outputDecoder->toUnicode(bytes) : Str::fromUtf8(bytes);
#ifdef Q_OS_WIN
    if (!cmake.pendingConfigure.isEmpty()) {
        cmake.pendingOutput += text;
        return;
    }
    if (cmake.task != CMakeTask::Idle && !cmake.configuring)
        text = cmakeBuildMessages(cmake.pendingOutput, text, process.state() == QProcess::NotRunning);
#endif
    if (!text.isEmpty()) {
        auto c = log->textCursor();
        c.movePosition(QTextCursor::End);
        c.insertText(text);
        log->setTextCursor(c);
    }
}
void Workbench::processFinished(int result, QProcess::ExitStatus status) {
    processOutput();
    if (cmake.task != CMakeTask::Idle && cmakeFinished(result, status))
        return;
    if (launching && !result && status == QProcess::NormalExit && !stopping) {
        launching = false;
        showInfo("编译通过，正在运行。", true);
        try {
            listenForDebugger();
        } catch (const Error &e) {
            showError(e.message);
            disconnectDebugger();
            buildDir.reset();
            debugActions(true);
            return;
        }
        process.start(executable, runArguments);
        return;
    }
    showInfo(stopping                         ? "已停止。"
             : status == QProcess::NormalExit ? Str("执行完毕，退出码 %1。").arg(result)
                                              : "进程异常退出。",
             true);
    disconnectDebugger();
    buildDir.reset();
    debugActions(true);
}
void Workbench::stop() {
    stopping = true;
    if (process.state() != QProcess::NotRunning)
        process.kill();
}
} // namespace e::ide
