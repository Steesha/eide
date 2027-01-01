#include "suite.hpp"

namespace e::ide {
void UiTest::projectLifecycle(const Str &path, const Str &folder) {
    Workbench w;
    w.show();
    flush();
    QApplication::setActiveWindow(&w);
    auto close = w.findChild<QAction *>("closeProject");
    auto empty = [&] {
        return !w.projectOpen && !w.editor() && !w.designer() && !w.docs->count() &&
               w.project.files.isEmpty() && w.path.isEmpty() && !w.modified && !w.reindex.isActive() &&
               !w.files->count() && !w.procedures->count() && !w.program->topLevelItemCount() &&
               !w.libraries->topLevelItemCount() && !w.props->rowCount() && !w.runAction->isEnabled() &&
               !w.buildAction->isEnabled() && !close->isEnabled() && w.windowTitle() == "易语言";
    };
    check(close && empty(), "空白启动，没有默认项目或活动的编译动作");
    auto drag = [&](QWidget *target, const QStringList &paths) {
        QMimeData data;
        QList<QUrl> urls;
        for (auto &p : paths)
            urls.append(QUrl::fromLocalFile(p));
        data.setUrls(urls);
        QDragEnterEvent enter({8, 8}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &enter);
        if (!enter.isAccepted())
            return false;
        QDropEvent drop({8, 8}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(target, &drop);
        flush();
        return drop.isAccepted() && drop.dropAction() == Qt::CopyAction;
    };
    auto respond = [&](QDialogButtonBox::StandardButton button) {
        QTimer::singleShot(0, &w, [button] {
            auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            auto buttons = d->findChild<QDialogButtonBox *>();
            if (d->objectName() == "saveChanges" && buttons && buttons->button(button))
                buttons->button(button)->click();
            else
                d->reject();
        });
    };
    auto legacy = QDir(folder).filePath("拖入.E");
    auto standalone = QDir(folder).filePath("单独源码.ECC");
    saveFile(legacy, encodeLegacy(Project::create("测试", false), libraryPath()));
    saveFile(standalone, ".版本 2\n.程序集 独立\n.子程序 入口\n返回 ()\n");
    check(!drag(w.docs, {path, legacy}) && !drag(w.docs, {path + ".missing"}) && empty(),
          "忽略多文件及无效拖放");
    check(drag(w.docs, {folder}) && w.editor() && w.path == path && close->isEnabled() &&
              w.runAction->isEnabled(),
          "单工程目录拖到空白区域");
    auto original = w.editor();
    auto view = original->textEdit()->viewport();
    original->textEdit()->appendPlainText("' 正在编辑");
    auto changed = original->source();
    check(drag(view, {path}) && w.editor() == original && w.modified && original->source() == changed,
          "重复拖入当前工程不替换编辑器");
    respond(QDialogButtonBox::Cancel);
    check(!drag(view, {legacy}) && w.editor() == original && original->source() == changed,
          "拖放取消后保留更改");
    respond(QDialogButtonBox::Cancel);
    close->trigger();
    flush();
    check(w.editor() == original && w.modified, "取消关闭工程");
    respond(QDialogButtonBox::Discard);
    check(drag(view, {legacy}) && w.editor() && w.path == legacy && !w.modified &&
              !w.editor()->source().contains("file:"),
          "拖入原版程序时不粘贴路径");
    auto line = w.editor()->textEdit()->document()->find("返回").blockNumber() + 1;
    w.editor()->go(line);
    w.editor()->toggleBreakpoint();
    w.rememberPosition();
    check(line > 0 && w.editor()->breakpoints().contains(line) && !w.history.isEmpty(),
          "关闭前设置断点及跳转历史");
    close->trigger();
    flush();
    check(empty() && w.history.isEmpty() && w.breakpoints.isEmpty() && w.isVisible(),
          "关闭项目，保留 IDE 主窗口");
    check(drag(&w, {standalone}) && w.path == standalone && w.editor(), "关闭后可拖入单个源码文件");
    w.setProject(w.project, w.path);
    check(w.path == standalone && w.canSaveSingleSource(), "重载工程时保留传入的当前路径");
    for (auto key : {"模块", "宏定义", "依赖位置"}) {
        w.project.index[key] =
            Str(key) == "模块" ? QJsonValue(List{"示例.ec"}) : QJsonValue(Json{{"A", "1"}});
        check(!w.canSaveSingleSource(), Str("单文件另存为工程以保留") + key);
        w.project.index.remove(key);
    }
    w.editor()->textEdit()->appendPlainText("' 确认保存");
    respond(QDialogButtonBox::Save);
    close->trigger();
    flush();
    check(empty() && readFile(standalone).endsWith("确认保存"), "关闭项目可保存修改");
    check(drag(w.docs, {path}) && w.path == path && w.editor(), "从空白窗口拖入工程文件");
    w.hide();
}

void UiTest::openEvents(Workbench &w, const QTemporaryDir &temp, const Str &path) {
    w.resize(980, 640); // The drag selection below needs both ends of the statement visible.
    w.symbols.settings = EditorSettings{};
    auto app = static_cast<Application *>(qApp);
    QFileOpenEvent first(QUrl::fromLocalFile(path));
    QApplication::sendEvent(qApp, &first);
    app->acceptFiles(&w);
    w.show();
    flush();
    check(w.path == path && w.editor() && w.docs->count() == 2 && !w.palettePane->isVisible(),
          "启动文件与代码页");
    auto before = w.editor();
    auto request = [&](const Str &file) {
        QFileOpenEvent event(file);
        QApplication::sendEvent(qApp, &event);
        flush();
    };
    request(temp.filePath("不存在.e"));
    check(w.path == path && w.editor() == before && !w.log->toPlainText().isEmpty(),
          "打开失败应保留工程并显示错误");
    before->textEdit()->appendPlainText("' 未保存的修改");
    check(w.modified, "输入文本后文档有变动");
    request(path);
    check(w.editor() == before && w.editor()->source().contains("未保存的修改"),
          "重复文件通知应保留编辑内容");
    bool asked = false;
    auto answer = [&](QDialogButtonBox::StandardButton value) {
        QTimer::singleShot(0, &w, [&, value] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto buttons = dialog->findChild<QDialogButtonBox *>();
            if (dialog->objectName() == "saveChanges" && buttons && buttons->button(value)) {
                asked = true;
                buttons->button(value)->click();
            } else
                dialog->reject();
        });
    };
    auto alternate = temp.filePath("新程序.e");
    saveFile(alternate, encodeLegacy(Project::create("新程序", true), libraryPath()));
    answer(QDialogButtonBox::Cancel);
    request(alternate);
    check(asked && w.path == path && w.modified && w.editor() == before, "新文件请求可以取消");
    asked = false;
    answer(QDialogButtonBox::Discard);
    request(alternate);
    check(asked && w.path == alternate && !w.modified && w.editor(), "接收已运行时的易程序文件请求");
    request(path);
    check(w.path == path && !w.modified && w.editor(), "切换回工程文件");
}

void UiTest::reopenProgram(Workbench &w, const Str &path) {
    w.open(path);
    check(w.editor() && w.editor()->source().contains("点到了"), "重新打开工程");
    w.codeView(true);
    auto raw = w.editor()->textEdit();
    auto unchanged = w.editor()->source();
    auto pos = raw->textCursor();
    pos.movePosition(QTextCursor::Start);
    pos.movePosition(QTextCursor::NextBlock);
    pos.insertText(".支持库 iconv\n");
    auto indexed = [&] {
        return QTest::qWaitFor(
            [&] { return !w.reindex.isActive() && !w.dependencyScan.valid() && !w.scanPending; }, 5000);
    };
    check(indexed() && hasSuggestion(suggestions(w, "编码转"), "编码转换") &&
              w.dependencies.nativeTargets() == allPlatforms(),
          "即时加载支持库补全");
    w.editor()->undo();
    check(indexed() && w.editor()->source() == unchanged &&
              !hasSuggestion(suggestions(w, "编码转"), "编码转换"),
          "撤销支持库声明同步索引");
    check(w.save(false), "保存恢复后的引用");
    Dependencies::addNativeLibrary(w.project, "iext2");
    w.fillLibrary();
    auto groups = w.componentGroup;
    int ext = groups->findText("扩展界面支持库二");
    check(ext > 0, "扩展支持库组件箱");
    groups->setCurrentIndex(ext);
    check(w.findChild<QToolButton *>("tool_超级按钮") && w.findChild<QToolButton *>("tool_分隔条"),
          "已移植的扩展组件可用");
    auto programData = w.program->topLevelItem(0);
    check(programData && programData->text(0) == "程序数据" &&
              !w.program->findItems("窗口程序集1", Qt::MatchRecursive | Qt::MatchExactly).isEmpty(),
          "程序数据树");
}

void UiTest::unitNavigation() {
    auto p = Project::create("窗口与源码");
    auto first = p.paths("窗口").first(), file = p.paths("源码").first();
    auto form = json(readFile("examples/窗口问候/窗口/_启动窗口.efrm"));
    p.files[first] = dump(form);
    form["名称"] = "第二窗口";
    form["程序集"] = "窗口程序集2";
    auto second = Str("窗口/第二窗口.efrm");
    p.add("窗口", second, dump(form));
    const Str source = R"ecc(.版本 2
.程序集 工具
.子程序 准备
返回 ()
.程序集   窗口程序集1, , , 第一窗口
.子程序 _按钮1_被单击
标签1.标题 ＝ “甲”
.程序集 窗口程序集2, , , 第二窗口
.子程序 _按钮1_被单击
标签1.标题 ＝ “乙”
.子程序 更新标签
返回 ()
.类 尾部
.子程序 方法
返回 ()
)ecc";
    const Str path = "源码/合并后的源码.ecc";
    p.files.remove(file);
    p.index["源码"] = List{};
    p.add("源码", "源码/声明.ecc", ".版本 2\n.全局变量 计数, 整数型\n");
    p.add("源码", path, source.toUtf8());
    Workbench w;
    w.setProject(p, {});
    w.show();
    flush();
    auto code = w.editor();
    auto line = [&] {
        return code->textEdit()->textCursor().blockNumber() + 1;
    };
    check(w.currentFile() == path && code && line() == 5 && w.files->currentText() == "窗口程序集1" &&
              w.procedures->count() == 1,
          "按窗口程序集名定位，跳过全局声明和同文件内其他程序集");
    w.activate(second);
    w.designer()->select(0);
    w.goToEvent("被单击");
    flush();
    check(w.editor() == code && line() == 9 && w.files->currentText() == "窗口程序集2" &&
              w.procedures->count() == 2 && code->source() == source,
          "双击同名控件时定位本窗口的已有事件");
    code->go(12);
    check(w.procedures->currentText() == "更新标签", "光标跨方法时更新子程序列表");
    code->go(10);
    QTest::keyClick(code->textEdit(), Qt::Key_Right);
    auto pos = code->textEdit()->textCursor().position();
    code->definition();
    flush();
    check(w.currentFile() == second && w.designer() && w.designer()->selectedIndex() == 1,
          "跳到定义时选中本窗口的标签组件");
    w.returnToPosition();
    check(w.editor() == code && code->textEdit()->textCursor().position() == pos,
          "从设计器回到原始代码位置");
    w.formView();
    check(w.currentFile() == second, "程序集包含备注时切换到对应的窗口");
    w.designer()->select(1);
    w.goToEvent("被单击");
    flush();
    auto edited = code->source();
    check(edited.contains(".子程序 _标签1_被单击\n\n.类 尾部") && code->currentUnit() == "窗口程序集2",
          "新事件在指定程序集末尾插入 " + edited);
    code->undo();
    flush();
    check(code->source() == source, "一次撤销新增事件");
    w.refreshIndex();
    auto i = w.files->findText("工具");
    check(i >= 0, "下拉框可选择同一文件的其他程序集");
    w.files->setCurrentIndex(i);
    w.files->activated(i);
    check(line() == 2 && w.procedures->count() == 1 && w.procedures->currentText() == "准备",
          "从下拉框切换程序集");
    code->selectMethod("新命令");
    check(code->source().contains(".子程序 新命令\n\n.程序集   窗口程序集1"), "在当前程序集插入子程序");
    code->undo();
    flush();
    w.hide();
    auto empty = Project::create("空窗口");
    empty.files[empty.paths("源码").first()] = ".版本 2\n.程序集 窗口程序集1\n";
    empty.add("源码", "源码/执行.ecc", ".版本 2\n.程序集 执行\n.子程序 _启动子程序, 整数型\n返回 (0)\n");
    w.setProject(empty, {});
    check(w.editor() && w.editor()->currentUnit() == "执行",
          "存在空窗口程序集时优先打开有代码的启动程序集");
    w.activate(empty.paths("窗口").first());
    w.codeView();
    check(w.editor()->currentUnit() == "窗口程序集1", "用户主动切换时仍能编辑空窗口程序集");
    empty.files[empty.paths("源码").first()] += ".子程序 _按钮1_被单击\n返回 ()\n";
    w.setProject(empty, {});
    check(w.editor()->currentUnit() == "执行", "同时存在启动子程序和窗口事件时默认进入启动程序集");
}

void UiTest::searches(const Str &path) {
    Workbench w;
    w.symbols.settings = EditorSettings{};
    w.open(path);
    w.show();
    flush();
    QApplication::setActiveWindow(&w);
    auto a = w.currentFile();
    auto files = w.project.editableSources();
    files.removeAll(a);
    auto b = files.value(0);
    check(!b.isEmpty() && !w.editors.contains(b), "全程序查找准备");
    auto name = Str("生成问候语");
    w.search = {name, "构建问候语", true, true, true, 1};
    check(w.findAll() == 2 && w.results[1]->count() == 2 && w.results[0]->count() == 0 &&
              !w.editors.contains(b),
          "全字搜寻不打开无关标签页");
    w.editor()->go(4);
    w.findNext();
    auto selection = [&] {
        return w.editor()->textEdit()->textCursor().selectedText();
    };
    check(selection() == name, "从光标搜寻");
    w.findNext();
    check(w.currentFile() == b && selection() == name, "跨文件继续搜寻");
    w.findNext(true);
    check(w.currentFile() == a && selection() == name, "反向搜寻");
    w.returnToPosition();
    check(w.currentFile() == b, "跳回跨文件搜寻前位置");
    w.results[1]->itemActivated(w.results[1]->item(0));
    check(selection() == name && w.currentFile() == a, "激活搜寻结果");
    w.symbols.settings.clipboardLimit = 2;
    w.rememberCopy("甲");
    w.rememberCopy("乙");
    w.rememberCopy("丙");
    w.rememberCopy("乙");
    check(w.clips->count() == 2 && w.clips->item(0)->text() == "乙" && w.clips->item(1)->text() == "丙",
          "剪辑历史去重与容量");
    auto initial = w.editor()->source();
    w.clips->itemActivated(w.clips->item(1));
    check(w.editor()->source().contains("丙 (编辑框1.内容)"), "剪辑历史替换选区");
    w.editor()->undo();
    check(initial == w.editor()->source(), "撤销插入历史");
    check(w.findAll(true) == 2 && w.currentFile() == a, "跨页替换");
    for (auto file : {a, b}) {
        auto page = w.editors.value(file);
        check(page && page->source().contains("构建问候语"), "搜索替换写入编辑器");
        page->undo();
        check(page->source().contains(name), "每个页签一次撤销");
    }
    w.search = {".如果真结束", {}, true, false, true, 0};
    w.findNext();
    check(w.currentFile() == b && w.editor()->currentIndex() == 1 && selection() == w.search.term,
          "切换纯文本显示隐藏的结束语句");
    w.activate(a, 4);
    auto edit = w.editor()->textEdit();
    edit->setFocus();
    flush();
    QTest::keyClick(edit, Qt::Key_K, Qt::ControlModifier);
    flush();
    check(w.editor()->source().contains(".禁用 标签1.标题"), "主窗口屏蔽快捷键");
    QTest::keyClick(edit, Qt::Key_M, Qt::ControlModifier);
    flush();
    check(initial == w.editor()->source(), "主窗口解除屏蔽快捷键");
    QTest::keyClick(edit, Qt::Key_Insert);
    flush();
    check(edit->textCursor().block().text().trimmed().isEmpty(), "主窗口插入行");
    QTest::keyClick(edit, Qt::Key_F10);
    flush();
    check(initial == w.editor()->source(), "非调试状态 F10 删除行");
    w.hide();
}

void UiTest::shortcutProfiles(const Str &path) {
    Workbench w;
    w.symbols.settings = EditorSettings{};
    w.applyShortcuts();
    w.open(path);
    w.show();
    flush();
    auto key = [&](Qt::Key code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QApplication::setActiveWindow(&w);
        auto target = w.editor() ? static_cast<QWidget *>(w.editor()->textEdit())
                                 : static_cast<QWidget *>(w.designer());
        check(target, "快捷键缺少活动页面");
        target->setFocus();
        QTest::keyClick(target, code, modifiers);
        flush();
    };
    auto bindings = [&] {
        QMap<Str, Str> names;
        for (auto action : w.menuBar()->findChildren<QAction *>()) {
            if (!action->isEnabled() || action->shortcutContext() != Qt::WindowShortcut)
                continue;
            for (auto shortcut : action->shortcuts()) {
                auto s = shortcut.toString(QKeySequence::PortableText);
                if (s.isEmpty())
                    continue;
                check(!names.contains(s), "重复快捷键 " + s + " " + names.value(s) + " " + action->text());
                names[s] = action->text();
            }
        }
        return names;
    };
    auto classic = bindings();
    check(w.symbols.settings.classicShortcuts && w.buildAction->shortcut() == QKeySequence("F7") &&
              w.buildAction->shortcuts().contains(QKeySequence("Shift+F7")) &&
              w.stepOverAction->shortcut() == QKeySequence("F8") &&
              w.stopAction->shortcut() == QKeySequence("Ctrl+F5") && classic["Ctrl+F7"].contains("书签") &&
              classic["Alt+4"].contains("组件箱") && classic["Ctrl+Shift+F"].contains("支持库"),
          "默认原版键位");
#ifdef Q_OS_MACOS
    if (!QCoreApplication::testAttribute(Qt::AA_MacDontSwapCtrlAndMeta))
        check(classic["Meta+F7"] == classic["Ctrl+F7"] && classic["Meta+F6"] == classic["Ctrl+F6"],
              "macOS 原版同时接受物理 Control 和 Command");
#endif
    auto page = w.editor();
    auto file = w.currentFile();
    auto pos = page->source().indexOf("生成问候语");
    check(pos > 0, "测试用调用");
    page->selectRange(pos + 2, 0);
    key(Qt::Key_F1);
    check(w.hint->toPlainText().contains("生成问候语"), "F1 显示当前命令的即时帮助");
    key(Qt::Key_Q, Qt::ControlModifier);
    check(!page->textEdit()->extraSelections().isEmpty(), "Ctrl+Q 高亮待查找单词");
    key(Qt::Key_F6, Qt::ControlModifier);
    check(page->bookmarkLines() == QList<int>{4}, "Ctrl+F6 设置书签");
    w.removePage(w.docs->currentIndex());
    w.activate("源码/问候语.ecc");
    flush();
    bool jumped = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            jumped = d->objectName() == "bookmarks";
            d->accept();
        }
    });
    key(Qt::Key_F7, Qt::ControlModifier);
    check(jumped && w.currentFile() == file && w.editor()->executableLine() == 4 &&
              w.editor()->bookmarkLines() == QList<int>{4},
          "Ctrl+F7 也能跳到已关闭页的书签");
    bool searched = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            auto filter = d->findChild<QLineEdit *>();
            searched = d->objectName() == "librarySearch" && filter;
            if (filter)
                filter->setText("信息框");
            d->accept();
        }
    });
    key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
    check(searched && w.libraries->currentItem() && w.libraries->currentItem()->text(0).contains("信息框"),
          "Ctrl+Shift+F 在支持库中定位命令");
    key(Qt::Key_3, Qt::AltModifier);
    check(!w.leftPane->isVisible() && !w.outputPane->isVisible(), "Alt+3 同时隐藏工作夹与输出夹");
    key(Qt::Key_3, Qt::AltModifier);
    check(w.leftPane->isVisible() && w.outputPane->isVisible(), "Alt+3 同时显示工作夹与输出夹");
    key(Qt::Key_U, Qt::ControlModifier);
    auto d = w.designer();
    check(d && w.previewAction->isEnabled(), "Ctrl+U 源码返回窗口");
    auto before = d->data();
    bool preview = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto box = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            preview = box->objectName() == "windowPreview" && box->findChild<QPushButton *>("按钮1");
            box->reject();
        }
    });
    key(Qt::Key_Return, Qt::ControlModifier);
    check(preview && d->data() == before && !w.modified, "Ctrl+回车预览窗口不写回工程");
    d->select(1);
    int width = d->selected()["宽度"].toInt();
    key(Qt::Key_Right, Qt::ShiftModifier);
    check(d->selected()["宽度"] == width + 1, "Shift+方向键调整大小");
    key(Qt::Key_T, Qt::ControlModifier);
    check(d->selectedIndex() == 0 && d->selected()["名称"] == "标签1", "Ctrl+T 置顶后仍选中原组件");
    d->undo();
    d->undo();
    check(d->data() == before, "置顶和调整尺寸能分别撤销");
    key(Qt::Key_U, Qt::ControlModifier);
    check(w.editor() && w.currentFile() == file && !w.previewAction->isEnabled(), "Ctrl+U 窗口返回源码");

    w.symbols.settings.classicShortcuts = false;
    w.applyShortcuts();
    auto previous = bindings();
    check(previous["F7"].contains("代码") && previous["Shift+F7"].contains("设计") &&
              w.buildAction->shortcut() == QKeySequence("F8") &&
              w.checkAction->shortcut() == QKeySequence("Ctrl+F7") &&
              previous["Alt+3"].contains("组件箱") && previous["Ctrl+Shift+F"].contains("整体搜寻") &&
              w.stepOverAction->shortcut() == QKeySequence("Ctrl+F10"),
          "切回原有 IDE 键位");
    check(!previous.contains("Meta+F7"), "切换方案后没有残留的书签跳转");
    key(Qt::Key_F7, Qt::ShiftModifier);
    check(w.designer() == d, "原有 Shift+F7 查看设计");
    key(Qt::Key_F7);
    check(w.editor(), "原有 F7 查看代码");
    bool options = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            auto choice = dialog->findChild<QComboBox *>("shortcutProfile");
            options = choice && choice->count() == 2 && choice->currentIndex() == 1;
            if (choice)
                choice->setCurrentIndex(0);
            dialog->reject();
        }
    });
    w.editorSettings();
    check(options && !w.symbols.settings.classicShortcuts &&
              w.buildAction->shortcut() == QKeySequence("F8"),
          "取消系统配置保留键位");
    w.hide();
}
} // namespace e::ide
