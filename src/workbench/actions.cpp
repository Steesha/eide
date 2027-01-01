#include "workbench.hpp"
#include "workbench/progress.hpp"

namespace e::ide {
namespace {
const Str filter =
    "易语言程序和工程 (*.eproj *.ecc *.e *.ec);;易工程 (*.eproj);;易源码 (*.ecc);;易程序 (*.e);;易模块 (*.ec)";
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

QAction *Workbench::addCommand(QMenu *menu, const Str &label, int icon, const QKeySequence &key,
                               std::function<void()> fn) {
    auto action = menu->addAction(toolIcon(icon), label);
    projectActions->addAction(action);
    if (!key.isEmpty())
        action->setShortcut(key);
    connect(action, &QAction::triggered, this, [this, fn] { guarded(fn); });
    return action;
}
// Keep the IDE bindings on each action as its alternate profile. Qt
// then shows the active sequence in menus and tooltips automatically.
QAction *Workbench::bindOriginal(QAction *action, std::initializer_list<Str> keys) {
    Shortcut binding{action, {}, action->shortcuts()};
    for (const auto &key : keys)
        binding.classic << QKeySequence(key);
    shortcuts << binding;
    return action;
}
QAction *Workbench::editorCommand(QMenu *menu, const Str &name, const Str &key, Editor::Action op) {
    auto action = addCommand(menu, name, -1, QKeySequence(key), [this, op] {
        if (auto e = editor())
            e->execute(op);
    });
    if (op <= Editor::InsertCase && op != Editor::ExpandParameters && op != Editor::DeleteLine)
        writingActions << action;
    return action;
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

    auto groups = fileCommands(file);
    groups.append(editCommands(edit));
    viewCommands(view);
    insertCommands(insert, data);
    runCommands(run);
    buildCommands(build);
    auto about = toolCommands(options, windows, help);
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

    createToolbars(groups, about);
}

QList<QList<QAction *>> Workbench::fileCommands(QMenu *file) {
    auto create =
        addCommand(file, "新建程序(&N)...", 0, QKeySequence("Ctrl+Shift+N"), [this] { newProject(); });
    auto openAction = addCommand(file, "打开(&O)...", 1, QKeySequence::Open, [this] {
        auto name = QFileDialog::getOpenFileName(this, "打开程序", QFileInfo(path).absolutePath(), filter);
        if (!name.isEmpty())
            focusOrOpen(name);
    });
    auto closeProjectAction =
        addCommand(file, "关闭项目(&C)", -1, QKeySequence("Ctrl+Shift+W"), [this] { closeProject(); });
    closeProjectAction->setObjectName("closeProject");
    file->addSeparator();
    auto saveAction = addCommand(file, "保存(&S)", 2, QKeySequence::Save, [this] { save(false); });
    addCommand(file, "另存为工程(&A)...", -1, QKeySequence::SaveAs, [this] { save(true); });
    file->addSeparator();
    addCommand(file, "导出为易语言原格式...", -1, {}, [this] {
        exportOriginal();
    })->setObjectName("exportOriginal");
    addCommand(file, "从易模块恢复源码 (.e)...", -1, {}, [this] {
        exportOriginal(LegacyFormat::Program);
    })->setObjectName("recoverModule");
    bindOriginal(addCommand(file, "打印源码...", -1, {}, [this] { printSource(); }), {"Ctrl+P"});
    file->addSeparator();
    auto exitAction =
        bindOriginal(addCommand(file, "退出(&X)", -1, QKeySequence::Quit, [this] { close(); }), {});

    for (auto action : {create, openAction, exitAction})
        projectActions->removeAction(action);
    return {{create, openAction, saveAction}};
}

QList<QList<QAction *>> Workbench::editCommands(QMenu *edit) {
    auto undo = addCommand(edit, "撤销(&U)", 8, QKeySequence::Undo, [this] {
        if (auto e = editor())
            e->undo();
        else if (auto d = designer())
            d->undo();
    });
    auto redo = addCommand(edit, "重做(&R)", 7, QKeySequence::Redo, [this] {
        if (auto e = editor())
            e->redo();
        else if (auto d = designer())
            d->redo();
    });
    edit->addSeparator();
    bindOriginal(redo, {"Ctrl+Y", "Ctrl+Shift+Z"});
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
    auto cut = addCommand(edit, "剪切(&T)", 3, QKeySequence::Cut, [=] { transfer(0); });
    auto copy = addCommand(edit, "复制(&C)", 4, QKeySequence::Copy, [=] { transfer(1); });
    auto paste = addCommand(edit, "粘贴(&P)", 5, QKeySequence::Paste, [=] { transfer(2); });
    writingActions << cut << paste << undo << redo;
    deleteLineAction = editorCommand(edit, "删除行", "F10", Editor::DeleteLine);
    editorCommand(edit, "插入新行", "Ins", Editor::InsertLine);
    editorCommand(edit, "编译当前行", "Shift+Return", Editor::CompileLine);
    editorCommand(edit, "展开或收起参数", "Alt+Return", Editor::ExpandParameters);
    edit->addSeparator();
    writingActions << addCommand(edit, "自动完成命令或变量", -1, QKeySequence("Ctrl+Space"), [this] {
        if (auto e = editor())
            e->complete();
    });
    addCommand(edit, "跳转到定义处", -1, QKeySequence("Ctrl+B"), [this] {
        auto item = libraries->currentItem();
        if (libraries->hasFocus() && libraryCommands.contains(item))
            navigate(libraryCommands.value(item));
        else if (auto e = editor())
            e->definition();
    });
    addCommand(edit, "跳回先前位置", -1, QKeySequence("Ctrl+J"), [this] { returnToPosition(); });
    addCommand(edit, "到对应窗口或程序集", -1, QKeySequence("Ctrl+U"), [this] {
        if (designer())
            codeView();
        else
            formView();
    });
    auto move = edit->addMenu("相对光标移动");
    editorCommand(move, "到上相关位置", "Ctrl+Shift+Up", Editor::PreviousRelative);
    editorCommand(move, "到下相关位置", "Ctrl+Shift+Down", Editor::NextRelative);
    editorCommand(move, "到上一组件", "Ctrl+Alt+Up", Editor::PreviousMethod);
    editorCommand(move, "到下一组件", "Ctrl+Alt+Down", Editor::NextMethod);
    edit->addSeparator();
    auto search = addCommand(edit, "查找(&F)...", 22, QKeySequence::Find, [this] { findText(false); });
    addCommand(edit, "寻找下一个", -1, QKeySequence("F3"), [this] { findNext(); });
    addCommand(edit, "寻找上一个", -1, QKeySequence("Shift+F3"), [this] { findNext(true); });
    writingActions << addCommand(edit, "寻找替换...", -1, QKeySequence("Ctrl+H"),
                                 [this] { findText(false, true); });
    auto searchProject =
        addCommand(edit, "整体搜寻...", -1, QKeySequence("Ctrl+Alt+F"), [this] { findText(true); });
    searchProject->setShortcuts({QKeySequence("Ctrl+Alt+F"), QKeySequence("Ctrl+Shift+F")});
    bindOriginal(searchProject, {"Ctrl+Alt+F"});
    bindOriginal(editorCommand(edit, "高亮标记待寻找单词", "", Editor::HighlightWord), {"Ctrl+Q"});
    addCommand(edit, "跳转到指定行...", -1, QKeySequence("Ctrl+W"), [this] {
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
    addCommand(folds, "收缩或展开当前段", -1, QKeySequence("Ctrl+Shift+["), [this] {
        if (auto e = editor())
            e->toggleFold();
    });
    addCommand(folds, "展开所有子程序", -1, QKeySequence("Ctrl+Shift+M"), [this] {
        if (auto e = editor())
            e->unfoldAll();
    });
    folds->addSeparator();
    editorCommand(folds, "屏蔽", "Ctrl+K", Editor::Mask);
    editorCommand(folds, "解除屏蔽", "Ctrl+M", Editor::Unmask);
    for (bool convert : {false, true}) {
        auto menu = edit->addMenu(convert ? "转换为" : "加到当前块首尾");
        writingActions << menu->menuAction();
        for (Str kind :
             {"如果", "如果真", "判断开始", "判断循环首", "循环判断首", "计次循环首", "变量循环首"}) {
            if (kind == "判断循环首")
                menu->addSeparator();
            addCommand(menu, kind == "判断开始" ? "判断" : kind, -1, {}, [this, kind, convert] {
                if (auto e = editor())
                    e->wrap(kind, convert);
            });
        }
    }
    editorCommand(edit, "插入判断分支", "", Editor::InsertCase);

    return {{cut, copy, paste}, {undo, redo, search}};
}

void Workbench::viewCommands(QMenu *view) {
    auto toggle = [&](const Str &name, int ix, const QKeySequence &seq, std::function<void()> fn,
                      bool enabled = true) {
        auto item = addCommand(view, name, ix, seq, fn);
        item->setCheckable(true);
        item->setChecked(enabled);
        return item;
    };
    showLeft = toggle("工作夹", 10, QKeySequence("Alt+1"),
                      [this] { leftPane->setVisible(showLeft->isChecked()); });
    showBottom = toggle("输出夹", 11, QKeySequence("Alt+2"),
                        [this] { outputPane->setVisible(showBottom->isChecked()); });
    auto both = bindOriginal(addCommand(view, "同时显示或隐藏工作夹和输出夹", -1, {},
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
    bindOriginal(showPalette, {"Alt+4"});
    view->addSeparator();
    editorCommand(view, "到最近修改处", "Ctrl+Backspace", Editor::LastEdit);
    editorCommand(view, "设置或取消书签", "Ctrl+F6", Editor::SwitchBookmark);
    editorCommand(view, "到前书签", "Shift+F6", Editor::PreviousBookmark);
    editorCommand(view, "到后书签", "F6", Editor::NextBookmark);
    bindOriginal(addCommand(view, "书签跳转...", -1, {}, [this] { chooseBookmark(); }), {"Ctrl+F7"});
    view->addSeparator();
    bindOriginal(addCommand(view, "查看程序代码", -1, QKeySequence("F7"), [this] { codeView(); }), {});
    bindOriginal(addCommand(view, "查看窗口设计", -1, QKeySequence("Shift+F7"), [this] { formView(); }),
                 {});
    previewAction = bindOriginal(addCommand(view, "预览窗口", -1, {},
                                            [this] {
                                                if (auto d = designer())
                                                    d->preview();
                                            }),
                                 {"Ctrl+Return", "Ctrl+Enter"});
    topAction = bindOriginal(addCommand(view, "到最顶层", -1, {},
                                        [this] {
                                            if (auto d = designer())
                                                d->raiseSelection();
                                        }),
                             {"Ctrl+T"});
    sourceView = toggle(
        "纯文本源码", -1, QKeySequence("Ctrl+Shift+T"), [this] { codeView(sourceView->isChecked()); },
        false);

    for (auto action : {showLeft, showBottom, both})
        projectActions->removeAction(action);
}

void Workbench::insertCommands(QMenu *insert, QMenu *data) {
    editorCommand(insert, "现行单元", "Ctrl+N", Editor::InsertUnit);
    insert->addSeparator();
    addCommand(insert, "程序集...", -1, {}, [this] { addSource(false); });
    addCommand(insert, "类...", -1, {}, [this] { newClass(); })->setObjectName("insertClass");
    writingActions << addCommand(insert, "重写基类方法...", -1, {}, [this] { overrideMethod(); });
    writingActions.last()->setObjectName("overrideMethod");
    addCommand(insert, "窗口...", -1, {}, [this] { addSource(true); })->setObjectName("insertWindow");
    bindOriginal(addCommand(insert, "菜单编辑器...", -1, QKeySequence("Ctrl+Shift+E"),
                            [this] {
                                if (!designer())
                                    formView();
                                if (auto d = designer())
                                    d->editCollection("菜单");
                            }),
                 {"Ctrl+E"});
    writingActions << bindOriginal(addCommand(insert, "文件名...", -1, {}, [this] { insertFileName(); }),
                                   {"F2"});
    writingActions << addCommand(insert, "子程序...", -1, {}, [this] { newProcedure(); });
    editorCommand(insert, "全局变量", "Ctrl+G", Editor::InsertGlobal);
    editorCommand(insert, "参数", "", Editor::InsertParameter);
    editorCommand(insert, "局部变量", "Ctrl+L", Editor::InsertLocal);
    editorCommand(insert, "程序集变量", "", Editor::InsertMember);
    insert->addSeparator();
    addCommand(insert, "新长文本常量...", -1, {}, [this] {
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
    addCommand(insert, "置入资源...", -1, {}, [this] { addResource(); });
    addCommand(insert, "引入支持库...", -1, {}, [this] { addLibrary(); });
    addCommand(insert, "引用源码支持库...", -1, {}, [this] {
        addLibrary(true);
    })->setObjectName("importSourceLibrary");
    addCommand(insert, "引用模块工程或 .ec...", -1, {}, [this] { addModule(); });
    addCommand(data, "查看数据库命令", -1, {}, [this] {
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
}

void Workbench::runCommands(QMenu *run) {
    runAction = addCommand(run, "运行(&R)", 13, QKeySequence("F5"), [this] { debugCommand("run"); });
    stopAction = addCommand(run, "停止(&S)", 14, QKeySequence("Shift+F5"), [this] { stop(); });
    bindOriginal(stopAction, {"Ctrl+F5"});
    stopAction->setEnabled(false);
    pauseAction =
        addCommand(run, "中断运行", 20, QKeySequence("Ctrl+Pause"), [this] { debugCommand("pause"); });
    run->addSeparator();
    stepOverAction =
        addCommand(run, "逐过程执行", 16, QKeySequence("F10"), [this] { debugCommand("over"); });
    stepIntoAction =
        addCommand(run, "逐语句执行", 17, QKeySequence("F11"), [this] { debugCommand("into"); });
    stepOutAction =
        addCommand(run, "执行到返回", 18, QKeySequence("Shift+F11"), [this] { debugCommand("out"); });
    bindOriginal(stepIntoAction, {"Shift+F8", "F11"});
    bindOriginal(stepOutAction, {"Ctrl+Shift+F8", "Shift+F11"});
    runToAction =
        bindOriginal(addCommand(run, "执行到光标处", -1, {}, [this] { runToCursor(); }), {"Ctrl+F8"});
    executionAction =
        bindOriginal(addCommand(run, "到现行执行位置", -1, {},
                                [this] {
                                    if (paused && calls->currentItem() == calls->topLevelItem(0))
                                        showFrame(0);
                                    else if (paused)
                                        calls->setCurrentItem(calls->topLevelItem(0));
                                }),
                     {"Ctrl+."});
    run->addSeparator();
    breakpointAction = addCommand(run, "设置或取消断点", 19, QKeySequence("F9"), [this] {
        if (auto page = editor())
            page->toggleBreakpoint();
        else
            showInfo("请先打开源码页。");
    });
    bindOriginal(addCommand(run, "条件断点...", -1, {}, [this] { editCondition(); }), {"Ctrl+F9"});
    addCommand(run, "清除全部断点", -1, QKeySequence("Ctrl+Shift+F9"), [this] {
        breakpoints.clear();
        conditions.clear();
        for (auto page : editors)
            page->setBreakpoints({});
        updateBreakpoints();
    });
    addCommand(run, "加入监视表…", -1, QKeySequence("Shift+F9"), [this] {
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
    addCommand(run, "运行参数...", -1, {}, [this] {
        bool ok;
        auto p = QInputDialog::getText(this, "运行参数", "使用双引号包围含空格的参数", QLineEdit::Normal,
                                       runArguments.join(' '), &ok);
        if (ok)
            runArguments = QProcess::splitCommand(p);
    })->setObjectName("runArguments");
}

void Workbench::buildCommands(QMenu *build) {
    checkAction =
        addCommand(build, "检查程序(&K)", 15, QKeySequence("Ctrl+F7"), [this] { step(false, true); });
    buildAction = addCommand(build, "编译(&C)...", -1, QKeySequence("F8"), [this] { step(false, false); });
    addCommand(build, "编译为易模块 (.ec)...", -1, {}, [this] {
        exportOriginal(LegacyFormat::Module);
    })->setObjectName("compileModule");
    bindOriginal(checkAction, {"Ctrl+Shift+B"});
    bindOriginal(buildAction, {"F7", "Shift+F7"});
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
    auto prefer = addCommand(targetMenu, "将当前目标设为工程默认值", -1, {}, [this] {
        const Str value =
            buildTarget.name() == MacroTarget::host().name() ? Str("host") : buildTarget.name();
        if (project.index["编译目标"] == value)
            return;
        project.index["编译目标"] = value;
        dirty();
    });
    prefer->setObjectName("setProjectTarget");
    auto reset = addCommand(targetMenu, "清除工程默认目标", -1, {}, [this, selectTarget] {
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
    addCommand(build, "检查目标平台...", -1, {}, [this] {
        sync();
        dependencies = Dependencies::inspect(project, buildTarget);
        refreshPlatforms();
        showInfo(dependencies.summary(), true);
    });
    addCommand(build, "工程宏定义和预处理预览...", -1, {}, [this] {
        macroSettings();
    })->setObjectName("macroSettings");
    createCMakeMenu(build);
}

QAction *Workbench::toolCommands(QMenu *options, QMenu *windows, QMenu *help) {
    bindOriginal(addCommand(options, "在模块及支持库中查找...", -1, {}, [this] { findLibrarySymbol(); }),
                 {"Ctrl+Shift+F"});
    addCommand(options, "支持库和易模块配置...", -1, QKeySequence("Alt+L"),
               [this] { manageDependencies(); });
    addCommand(options, "支持库浏览...", -1, {}, [this] {
        leftPane->show();
        showLeft->setChecked(true);
        left->setCurrentIndex(0);
    });
    auto prefs = addCommand(options, "系统配置...", -1, {}, [this] { editorSettings(); });
    addCommand(options, "刷新支持库和程序树", -1, {}, [this] {
        refreshSupport();
    })->setObjectName("refreshSupport");
    options->addSeparator();
    addCommand(options, "MCP 连接...", -1, {}, [this] { mcpSettings(); })->setObjectName("mcpConnection");
    addCommand(windows, "下一个窗口", -1, QKeySequence::NextChild, [this] {
        if (docs->count())
            docs->setCurrentIndex((docs->currentIndex() + 1) % docs->count());
    });
    // Ctrl+W already belongs to the line-number dialog on every platform.
    addCommand(windows, "关闭当前窗口", -1, QKeySequence("Ctrl+F4"),
               [this] { removePage(docs->currentIndex()); });
    bindOriginal(addCommand(help, "即时帮助", -1, {}, [this] { quickHelp(); }), {"F1", "Ctrl+/"});
    auto mcpGuide = addCommand(help, "MCP 使用说明...", -1, {}, [this] { mcpHelp(); });
    mcpGuide->setObjectName("mcpHelp");
    projectActions->removeAction(mcpGuide);
    auto fontLicense = addCommand(help, "界面字体许可...", -1, {}, [this] {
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
    auto about = addCommand(help, "关于易语言 IDE", 21, QKeySequence::HelpContents, [this] {
        auto intro =
            symbols.settings.classicShortcuts
                ? Str("F7 编译，F8 单步跟踪，Shift+F8 进入调用。\nCtrl+U 切换窗口与程序集，F1 查看即时帮助。")
                : Str("F7 查看代码，Shift+F7 设计窗口，F8 编译。");
        QMessageBox::about(
            this, "关于易语言 IDE",
            "易语言跨平台开发环境\n\n双击组件编辑事件，F5 编译运行。\n" + intro +
                "\n可在工具菜单的系统配置中切换快捷键。\n\n当前版本支持部分易语言语法、核心命令和组件。\n原文件导入后，在独立工程目录中保存。");
    });
    bindOriginal(about, {});

    projectActions->removeAction(prefs);
    projectActions->removeAction(about);
    return about;
}

void Workbench::createToolbars(QList<QList<QAction *>> groups, QAction *about) {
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

    groups.append(QList<QAction *>{showLeft, showBottom, showPalette});
    groups.append(QList<QAction *>{runAction, stopAction, stepOverAction, stepIntoAction, stepOutAction,
                                   breakpointAction, pauseAction, checkAction});
    groups.append(QList<QAction *>{about});
    for (const auto &group : std::as_const(groups)) {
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
} // namespace e::ide
