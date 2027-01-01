#include "suite.hpp"

namespace e::ide {
void UiTest::classicInput(CompletionIndex symbols, const Str &file) {
    Str header = ".版本 2\n.程序集 窗口程序集1\n.子程序 试验\n";
    Editor page(file, header + "\n返回 ()\n", &symbols);
    page.resize(880, 580);
    page.show();
    flush();
    QApplication::setActiveWindow(&page);
    auto edit = page.textEdit();
    auto doc = edit->document();
    auto gutter = page.findChild<QWidget *>("lineNumbers");
    auto popup = page.findChild<QTreeWidget *>("completion");
    auto line = [&](int n) {
        return doc->findBlockByNumber(n - 1);
    };
    auto key = [&](Qt::Key k, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::keyClick(edit, k, mods);
        flush();
    };
    auto type = [&](Str s) {
        QTest::keyClicks(edit, s);
        flush();
    };
    auto y = [&](int n) {
        return edit->cursorRect(QTextCursor(line(n))).center().y();
    };
    auto expand = [&](int y) {
        QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, {gutter->width() - 16, y});
        flush();
    };
    auto snap = [&](const Str &name, QWidget *widget = nullptr) {
        snapshot(name, widget ? widget : &page);
    };
    page.go(4);
    edit->setFocus();
    auto candidate = [&](const Str &name) {
        return QTest::qWaitFor(
            [&] {
                return popup->isVisible() && popup->currentItem() && popup->currentItem()->text(0) == name;
            },
            1500);
    };
    for (auto pair : {qMakePair(Str("for"), Str("变量循环")), qMakePair(Str("while"), Str("判断循环")),
                      qMakePair(Str("counter"), Str("计次循环"))}) {
        auto before = page.source();
        type(pair.first);
        key(Qt::Key_Return);
        check(line(4).text().startsWith("." + pair.second + "首 (") && line(5).text() == "    " &&
                  line(6).text() == "." + pair.second + "尾 ()" && edit->textCursor().block() == line(5),
              "英文回车生成循环首尾，光标进入缩进后的循环体 " + page.source());
        page.undo();
        flush();
        check(line(4).text() == pair.first, "一次撤销还原英文命令");
        key(Qt::Key_F10);
        key(Qt::Key_Insert);
        check(page.source() == before, "恢复空行");
    }
    type("bq");
    check(candidate("并且"), "输入 bq 弹出补全");
    check(popup->isVisible() && popup->topLevelItemCount() > 1 && popup->columnCount() == 1 &&
              popup->currentItem()->text(0) == "并且" && !popup->topLevelItem(1)->icon(0).isNull(),
          "自动首拼和图标");
    snap("bq", popup);
    type("1.");
    check(candidate("左边") && line(4).text() == "bq1.", "保留缩写的组件点号提示 " + line(4).text());
    type("bt");
    check(candidate("标题"), "缩写组件的属性提示 " + line(4).text());
    type(" = \"1\"");
    key(Qt::Key_Return);
    check(line(4).text() == "标签1.标题 ＝ “1”" && edit->textCursor().blockNumber() == 4,
          "快速输入整行 " + page.source());
    page.undo();
    flush();
    check(line(4).text().startsWith("bq1.") && doc->blockCount() == 6, "一次撤销回车转换");
    page.redo();
    flush();
    page.go(5);
    type("bq1.ks=jia");
    check(candidate("假"), "赋值的逻辑候选");
    key(Qt::Key_Return);
    check(line(5).text() == "标签1.可视 ＝ 假" && edit->textCursor().blockNumber() == 5,
          "未手选候选按回车提交语句 " + page.source());
    type("jia");
    check(candidate("假"), "逻辑候选");
    key(Qt::Key_Return);
    check(line(6).text() == "假", "直接输入假");
    type("xxk(dwb(1+2))");
    key(Qt::Key_Return, Qt::ShiftModifier);
    auto before = page.source();
    check(line(7).text() == "信息框 (到文本 (1 ＋ 2), 0, , )" && edit->textCursor().blockNumber() == 6,
          "编译当前行保留位置 " + page.source());
    page.go(4);
    int first = y(4), below = y(5);
    expand(first);
    int step = (y(5) - below) / 2;
    check(step >= 14 && step <= 32 && page.source() == before && edit->textCursor().block() == line(4),
          Str("展开赋值保留源码和行号 %1 %2 %3").arg(first).arg(below).arg(y(5)));
    snap("assignment");
    key(Qt::Key_Down);
    key(Qt::Key_Home);
    key(Qt::Key_End, Qt::ShiftModifier);
    check(edit->textCursor().selectedText() == "标签1.标题",
          "参数行内选择左值 " + edit->textCursor().selectedText());
    key(Qt::Key_Tab);
    key(Qt::Key_Home);
    key(Qt::Key_End, Qt::ShiftModifier);
    check(edit->textCursor().selectedText() == "“1”", "Tab 移到右值");
    type("\"");
    check(line(4).text() == "标签1.标题 ＝ \"" && y(5) == below + 2 * step, "未闭合字符串持续同步");
    type("2\"");
    key(Qt::Key_Return);
    check(line(4).text() == "标签1.标题 ＝ “2”" && edit->textCursor().block() == line(5), "提交展开值");
    expand(first);
    check(y(5) == below && page.source() != before, "收起赋值保留修改");
    auto parent = y(7);
    int normal = y(8) - parent;
    page.go(7);
    expand(parent);
    check(y(8) - parent == normal + 4 * step, "信息框展开四个参数");
    key(Qt::Key_Down);
    expand(parent + step);
    key(Qt::Key_Down);
    expand(parent + 2 * step);
    check(y(8) - parent == normal + 7 * step, "递归展开到加法");
    auto point = QPoint(390, parent + 4 * step);
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, point);
    key(Qt::Key_Home);
    key(Qt::Key_End, Qt::ShiftModifier);
    check(edit->textCursor().selectedText() == "2", "单击展开的第二个加数");
    type("25");
    check(line(7).text() == "信息框 (到文本 (1 ＋ 25), 0, , )" && y(8) - parent == normal + 7 * step,
          "多级同步编辑");
    snap("nested");
    page.undo();
    flush();
    check(line(7).text().contains("1 ＋ 2)"), "撤销展开值 " + line(7).text());
    page.redo();
    flush();
    check(line(7).text().contains("1 ＋ 25)"), "重做展开值");
    expand(parent);
    page.go(7);
    key(Qt::Key_End);
    key(Qt::Key_Return);
    type("rgz(bq1.ks=zhen)");
    key(Qt::Key_Return);
    type("jcxhs(5,)");
    key(Qt::Key_Return);
    type("bq1.bt=dwb(1+2)");
    key(Qt::Key_Return, Qt::ShiftModifier);
    check(
        page.source().contains(
            ".如果真 (标签1.可视 ＝ 真)\n    .计次循环首 (5, )\n        标签1.标题 ＝ 到文本 (1 ＋ 2)\n    .计次循环尾 ()\n    \n.如果真结束"),
        "嵌套自动缩进 " + page.source());
    snap("flow");
    auto saved = page.source();
    page.showSource(true);
    flush();
    check(line(13).isVisible() && page.source() == saved, "纯文本源码能直接编辑结束指令");
    page.showSource(false);
    flush();
    check(!line(13).isVisible() && page.source() == saved, "表格视图保留结束指令原文");
    page.go(10);
    key(Qt::Key_K, Qt::ControlModifier);
    check(line(10).text().startsWith("        .禁用 标签1.标题"), "屏蔽含有缩进的语句 " + line(10).text());
    key(Qt::Key_M, Qt::ControlModifier);
    check(page.source() == saved, "解除屏蔽恢复语句");
    key(Qt::Key_Insert);
    check(line(10).text() == "        " && line(11).text().contains("标签1.标题"), "Ins 带缩进插入");
    key(Qt::Key_F10);
    check(page.source() == saved, "删除新行");
    page.go(10);
    page.execute(Editor::SwitchBookmark);
    page.go(4);
    page.execute(Editor::NextBookmark);
    check(edit->textCursor().blockNumber() == 9, "跳到书签");
    key(Qt::Key_L, Qt::ControlModifier);
    check(line(4).text().trimmed() == ".局部变量" && edit->textCursor().block() == line(4),
          "在方法头插入变量");
    type("count");
    key(Qt::Key_Tab);
    type("zsx");
    key(Qt::Key_Return);
    check(line(4).text() == ".局部变量 count, 整数型" && line(5).text().trimmed() == ".局部变量",
          "类型转换和连续插入表格 " + page.source());
    key(Qt::Key_F10);
    page.go(5);
    page.wrap("如果真");
    check(page.source().contains(".如果真 ()\n    标签1.标题 ＝ “2”\n.如果真结束"), "将当前行包入分支");
    page.go(5);
    page.wrap("判断开始", true);
    page.execute(Editor::InsertCase);
    check(page.source().contains(
              ".判断开始 ()\n    标签1.标题 ＝ “2”\n.判断 ()\n    \n.默认\n    \n.判断结束"),
          "转换和增加分支 " + page.source());
    page.go(3);
    key(Qt::Key_Return);
    check(line(4).text().trimmed() == ".参数", "子程序行回车插入参数");
    page.close();

    Editor fast(file, header + "\n", &symbols);
    fast.resize(720, 400);
    fast.show();
    flush();
    QApplication::setActiveWindow(&fast);
    fast.go(4);
    auto quick = fast.textEdit();
    quick->setFocus();
    QTest::keyClicks(quick, "bq1.bt ");
    check(quick->textCursor().block().text() == "bq1.标题", "连续输入时空格补齐当前属性");
    QTest::keyClicks(quick, "=jia");
    QTest::keyClick(quick, Qt::Key_Tab);
    QTest::keyClick(quick, Qt::Key_Return);
    check(quick->textCursor().block().text() == "bq1.标题=假", "不等待提示窗就能用 Tab 和回车选词");
    fast.close();

    Editor shortCall(file, header + "信息框 (“提示”)\n返回 ()\n", &symbols);
    shortCall.resize(700, 400);
    shortCall.show();
    flush();
    QApplication::setActiveWindow(&shortCall);
    edit = shortCall.textEdit();
    doc = edit->document();
    gutter = shortCall.findChild<QWidget *>("lineNumbers");
    shortCall.go(4);
    edit->setFocus();
    flush();
    expand(y(4));
    for (int i = 0; i < 3; ++i)
        key(Qt::Key_Down);
    type("bq1.bt");
    key(Qt::Key_Return);
    check(line(4).text() == "信息框 (“提示”, , 标签1.标题)",
          "省略参数写入和缩写补全 " + shortCall.source());
    key(Qt::Key_Up);
    key(Qt::Key_Home);
    key(Qt::Key_End, Qt::ShiftModifier);
    QInputMethodEvent ime;
    ime.setCommitString("“中文标题”");
    QApplication::sendEvent(edit, &ime);
    flush();
    check(line(4).text() == "信息框 (“提示”, , “中文标题”)", "展开区输入法和选中替换 " + line(4).text());
    shortCall.go(4);
    key(Qt::Key_End);
    type(" ");
    check(y(5) - y(4) == normal, "直接改父行收起下级");
    shortCall.close();

    Editor math(file, header + "数值 ＝ 2 × 3\n返回 ()\n", &symbols);
    math.resize(740, 400);
    math.show();
    flush();
    QApplication::setActiveWindow(&math);
    edit = math.textEdit();
    doc = edit->document();
    gutter = math.findChild<QWidget *>("lineNumbers");
    math.go(4);
    edit->setFocus();
    flush();
    expand(y(4));
    key(Qt::Key_Down);
    key(Qt::Key_Down);
    key(Qt::Key_Return, Qt::AltModifier);
    key(Qt::Key_Down);
    key(Qt::Key_Down);
    key(Qt::Key_A, Qt::ControlModifier);
    check(edit->textCursor().selectedText() == "3", "选中展开参数");
    key(Qt::Key_Right, Qt::ShiftModifier);
    check(edit->textCursor().selectedText() == "3", "扩展选择不会超出参数");
    math.pasteText("1+\n2");
    key(Qt::Key_Return, Qt::ShiftModifier);
    check(line(4).text() == "数值 ＝ 2 × (1 ＋ 2)", "替换参数保持运算优先级 " + math.source());
    math.close();

    Editor list(file, header + "值 ＝ 1 ＋ 2 ＋ 3\n返回 ()\n", &symbols);
    list.resize(600, 320);
    list.show();
    flush();
    QApplication::setActiveWindow(&list);
    edit = list.textEdit();
    doc = edit->document();
    gutter = list.findChild<QWidget *>("lineNumbers");
    list.go(4);
    edit->setFocus();
    flush();
    expand(y(4));
    key(Qt::Key_Down);
    auto initial = list.source();
    key(Qt::Key_Insert);
    check(initial == list.source(), "固定参数不能新增行");
    key(Qt::Key_Down);
    key(Qt::Key_Return, Qt::AltModifier);
    key(Qt::Key_Down);
    key(Qt::Key_Down);
    auto height = y(5) - y(4);
    key(Qt::Key_Insert);
    check(y(5) - y(4) > height && line(4).text() == "值 ＝ 1 ＋  ＋ 2 ＋ 3",
          "在可变参数前插入一格 " + list.source());
    type("10");
    key(Qt::Key_Return, Qt::ShiftModifier);
    check(line(4).text() == "值 ＝ 1 ＋ 10 ＋ 2 ＋ 3", "新增加数 " + list.source());
    key(Qt::Key_F10);
    check(list.source() == initial && y(5) - y(4) == height, "删除多余参数及运算符 " + list.source());
    list.undo();
    flush();
    check(line(4).text() == "值 ＝ 1 ＋ 10 ＋ 2 ＋ 3" && y(5) - y(4) > height,
          "撤销后恢复参数树 " + list.source());
    list.redo();
    flush();
    check(list.source() == initial && y(5) - y(4) == height, "重做后恢复参数树");
    list.go(4);
    for (int n = 0; n < 5; ++n)
        key(Qt::Key_Down);
    key(Qt::Key_Return);
    type("4");
    check(line(4).text() == "值 ＝ 1 ＋ 2 ＋ 3 ＋ 4", "在末项回车追加参数 " + list.source());
    list.resize(600, 176);
    flush();
    for (int n = 5; n <= 24; ++n) {
        key(Qt::Key_Return);
        type(Str::number(n));
    }
    auto caret = edit->inputMethodQuery(Qt::ImCursorRectangle).toRect();
    check(line(4).text().endsWith(" ＋ 23 ＋ 24") && edit->viewport()->geometry().contains(caret.center()),
          Str("长参数列表随光标翻页 %1 %2 ").arg(caret.y()).arg(edit->height()) + list.source());
    key(Qt::Key_PageUp);
    key(Qt::Key_A, Qt::ControlModifier);
    check(edit->textCursor().selectedText().toInt() > 0 && edit->textCursor().selectedText().toInt() < 24,
          "展开区向上翻页 " + edit->textCursor().selectedText());
    list.close();
}

void UiTest::mouseNavigation(const Str &path) {
    Workbench w;
    w.symbols.settings = EditorSettings{};
    // Qt's offscreen screen has only 400 logical pixels at 2x. Keep
    // the fixture's source and expanded argument targets in view.
    w.resize(980, 640);
    w.open(path);
    w.show();
    flush();
    QApplication::setActiveWindow(&w);
    auto code = w.editor();
    auto edit = code->textEdit();
    auto source = code->source();
    auto hit = [](Editor *e, int n, const Str &word) {
        auto edit = e->textEdit();
        auto b = edit->document()->findBlockByNumber(n - 1);
        auto i = b.text().indexOf(word);
        check(i >= 0, "测试用标识符 " + word);
        QTextCursor c(b);
        c.setPosition(b.position() + i);
        auto left = edit->cursorRect(c);
        c.setPosition(c.position() + word.size());
        return QPoint((left.x() + edit->cursorRect(c).x()) / 2, left.center().y());
    };
    auto jump = [&](QPlainTextEdit *target, QPoint pt) {
        auto bounds = target->viewport()->rect();
        check(bounds.contains(pt), Str("跳转目标 (%1,%2) 超出编辑区 %3×%4")
                                       .arg(pt.x())
                                       .arg(pt.y())
                                       .arg(bounds.width())
                                       .arg(bounds.height()));
        QTest::mouseClick(target->viewport(), Qt::LeftButton, Qt::ShiftModifier, pt);
        check(!target->textCursor().hasSelection(), "Shift 单击不从前一个插入点延伸选区");
        QTest::mouseDClick(target->viewport(), Qt::LeftButton, Qt::ShiftModifier, pt);
        flush();
    };
    auto back = [&] {
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_J, Qt::ControlModifier);
        flush();
    };
    const Str call = "生成问候语";
    auto definition = [&] {
        check(w.editor() != code &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + call),
              "Shift 双击跳到另一个源码文件中的实现");
    };
    code->go(5);
    flush();
    auto point = hit(code, 4, call);
    QTest::mouseMove(edit->viewport(), point);
    flush();
    check(edit->viewport()->cursor().shape() == Qt::ArrowCursor, "代码编辑区默认使用箭头指针");
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::ShiftModifier, point);
    check(!edit->textCursor().hasSelection() && code->currentWord() == call && w.history.isEmpty(),
          "Shift 单击跨行移动光标，等待双击再跳转");
    QTest::keyClick(edit, Qt::Key_Right, Qt::ShiftModifier);
    check(edit->textCursor().selectedText().size() == 1, "Shift 加方向键仍可选择字符");
    jump(edit, point);
    definition();
    auto other = w.editor();
    jump(other->textEdit(), hit(other, 6, "名字"));
    check(other->textEdit()->textCursor().block().text().startsWith(".参数 名字"),
          "定位到当前子程序的参数");
    back();
    check(w.editor() == other && other->textEdit()->textCursor().blockNumber() == 5, "跳回参数引用");
    back();
    check(w.editor() == code && code->currentWord() == call && !edit->textCursor().hasSelection(),
          "跳回调用位置时光标未选中任何字符");
    code->showSource(true);
    flush();
    jump(edit, hit(code, 4, call));
    definition();
    back();
    check(w.editor() == code && code->currentIndex() == 1, "源码视图也能跳转并返回");
    code->showSource(false);
    code->go(4);
    code->execute(Editor::ExpandParameters);
    flush();
    QTest::keyClick(edit, Qt::Key_Down);
    QTest::keyClick(edit, Qt::Key_Tab);
    flush();
    auto arg = edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().center() - edit->viewport()->pos();
    arg.rx() += edit->fontMetrics().horizontalAdvance(call) / 2;
    jump(edit, arg);
    definition();
    back();
    check(w.editor() == code && code->location().argument == 1 && code->currentWord() == call,
          "跳回展开参数中原来的词");
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::ControlModifier, arg);
    flush();
    definition();
    back();
    code->go(4);
    code->execute(Editor::ExpandParameters);
    flush();
    jump(edit, hit(code, 5, "再问候一次"));
    check(w.editor() == code && w.history.isEmpty() && code->source() == source,
          "双击字符串不会跳转或修改程序");
    QTest::mouseDClick(edit->viewport(), Qt::LeftButton, Qt::AltModifier, hit(code, 4, call));
    flush();
    auto marks = edit->extraSelections();
    check(marks.size() == 1 && marks[0].cursor.selectedText() == call, "Alt 双击高亮鼠标所指的单词");
    QTest::mouseDClick(edit->viewport(), Qt::LeftButton, Qt::AltModifier, hit(code, 4, call));
    flush();
    check(edit->extraSelections().isEmpty(), "再次高亮时取消标记");
    w.hide();
}

void UiTest::editProgram(Workbench &w) {
    auto editor = w.editor();
    inputLanguage(w.symbols, w.currentFile());
    inheritedCompletion();
    languageExtensions();
    conditionalLibraryDialog();
    conditionalInput();
    signatureTable();
    flowDrawing(w.symbols, w.currentFile());
    scrollProjection(w.symbols, w.currentFile());
    horizontalNavigation();
    classicInput(w.symbols, w.currentFile());
    QApplication::setActiveWindow(&w);
    editor->textEdit()->setFocus();
    flush();
    auto edit = editor->textEdit();
    check(editor->currentWidget() == edit && edit->hasFocus() && !w.modified, "整页编辑器");
    auto original = editor->source();
    auto doc = edit->document();
    auto point = [&](int line, bool end = false) {
        auto c = QTextCursor(doc->findBlockByNumber(line - 1));
        if (end)
            c.movePosition(QTextCursor::EndOfBlock);
        return edit->cursorRect(c).bottomLeft() - QPoint(0, 8);
    };
    auto ime = [&](Str value) {
        QInputMethodEvent event;
        event.setCommitString(value);
        QApplication::sendEvent(edit, &event);
        flush();
    };
    // Single click, across a declaration and two statement lines.
    auto start = point(3);
    start.setX(6);
    auto stop = point(5, true);
    QTest::mousePress(edit->viewport(), Qt::LeftButton, Qt::NoModifier, start);
    check(edit->textCursor().blockNumber() == 2, "单击声明表格定位");
    QMouseEvent move(QEvent::MouseMove, stop, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(edit->viewport(), &move);
    QTest::mouseRelease(edit->viewport(), Qt::LeftButton, Qt::NoModifier, stop);
    auto selection = edit->textCursor().selectedText();
    check(selection.contains("_按钮1_被单击") && selection.contains("再问候一次"),
          "跨声明和多行语句拖选 " + selection);
    editor->transfer(1);
    check(QApplication::clipboard()->text().contains("生成问候语"), "复制多行");
    QApplication::clipboard()->setText("_按钮1_被单击\n标签1.标题 ＝ “表格编辑”\n按钮1.标题 ＝ “粘贴”");
    editor->transfer(2);
    check(w.modified && editor->source().contains("粘贴") && !editor->source().contains("生成问候语"),
          "多行粘贴");
    w.codeView(true);
    check(editor->source().contains("表格编辑") && editor->currentWidget() == edit, "切换时保留同一文档");
    editor->undo();
    check(editor->source() == original, "一次撤销整个粘贴");
    w.codeView(false);
    flush();
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, start);
    QTest::keyClick(edit, Qt::Key_End);
    QInputMethodEvent composition("test", {});
    QApplication::sendEvent(edit, &composition);
    check(editor->source() == original, "中文输入法组词不改源码");
    ime("测试");
    check(editor->source().contains(".子程序 _按钮1_被单击测试"), "声明表格输入中文");
    w.sync();
    editor->undo();
    flush();
    w.sync();
    check(editor->source() == original && utf8(w.project.files.value(w.currentFile())) == original,
          "编译同步后撤销声明名称");
    editor->go(3);
    QTest::keyClick(edit, Qt::Key_Tab);
    editor->complete();
    flush();
    auto types = edit->findChild<QTreeWidget *>("completion");
    auto texts = types->findItems("文本型", Qt::MatchExactly);
    check(types->isVisible() && !texts.isEmpty() && editor->source() == original, "空声明列的类型补全");
    types->setCurrentItem(texts.first());
    QTest::keyClick(edit, Qt::Key_Return);
    check(editor->source().contains(".子程序 _按钮1_被单击, 文本型"), "选定补全后写入缺失列");
    editor->undo();
    flush();
    editor->go(3);
    QTest::keyClick(edit, Qt::Key_Tab);
    ime("整数型");
    check(editor->source().contains(".子程序 _按钮1_被单击, 整数型"),
          "Tab 编辑返回类型 " + editor->source());
    editor->undo();
    check(editor->source() == original, "一次撤销返回类型及自动补入的分隔符");
    editor->go(3);
    editor->toggleFold();
    flush();
    check(!doc->findBlockByNumber(3).isVisible() && editor->source() == original, "折叠子程序保留源文本");
    check(editor->search("再问候一次") && doc->findBlockByNumber(4).isVisible(), "查找自动展开");
    editor->go(3);
    editor->toggleFold();
    w.codeView(true);
    check(doc->findBlockByNumber(3).isVisible(), "源码模式显示所有折叠行");
    w.codeView(false);
    editor->unfoldAll();
    editor->go(5);
    QTest::keyClick(edit, Qt::Key_End);
    QTest::keyClick(edit, Qt::Key_Return);
    ime("标签1.");
    QTest::qWait(170);
    auto popup = edit->findChild<QTreeWidget *>("completion");
    check(popup && popup->isVisible() && !popup->findItems("标题", Qt::MatchExactly).isEmpty(),
          "对象成员自动补全");
    ime("bt");
    editor->complete();
    check(popup->currentItem() && popup->currentItem()->text(0) == "标题", "属性按名称匹配");
    QTest::keyClick(edit, Qt::Key_Tab);
    check(edit->textCursor().block().text() == "标签1.标题", "Tab 确认补全");
    ime(" ＝ scwhy");
    editor->complete();
    check(popup->isVisible() && popup->currentItem()->text(0) == "生成问候语", "跨文件拼音补全");
    QTest::keyClick(edit, Qt::Key_Return);
    auto tip = edit->findChild<QLabel *>("signature");
    check(edit->textCursor().block().text() == "标签1.标题 ＝ 生成问候语 ()" && tip && tip->isVisible() &&
              tip->text().contains("名字 文本型"),
          "函数补全与签名");
    QTest::keyClick(edit, Qt::Key_Escape);
    check(!tip->isVisible(), "关闭参数提示");
    check(hasSuggestion(suggestions(w, "编辑框1."), "加入文本") &&
              !hasSuggestion(suggestions(w, "编辑框1."), "画点"),
          "对象类型过滤");
    check(hasSuggestion(suggestions(w, "编辑框1."), "获取焦点"), "通用窗口命令");
    check(hasSuggestion(suggestions(w, "#hs"), "红色"), "常量补全");
    check(hasSuggestion(suggestions(w, ".支持库 icon"), "iconv") &&
              hasSuggestion(suggestions(w, ".支持库 农历"), "CnCalendar"),
          "支持库按文件名和库名补全");
    check(hasSuggestion(suggestions(w, "shengchengwenhouyu"), "生成问候语") &&
              hasSuggestion(suggestions(w, "chongdingyishuzu"), "重定义数组") &&
              hasSuggestion(suggestions(w, "zhongdingyi"), "重定义数组"),
          "全拼及多音字补全");
    check(hasSuggestion(suggestions(w, ".局部变量 a, wb"), "文本型") &&
              !hasSuggestion(suggestions(w, ".参数 a, "), "按钮1"),
          "声明类型过滤");
    check(hasSuggestion(suggestions(w, ".jc"), "计次循环首"), "流程控制补全");
    check(suggestions(w, "' 标签1.").entries.isEmpty() &&
              suggestions(w, "标签1.标题 ＝ “文").entries.isEmpty(),
          "字符串和注释内不补全");
    auto sig = suggestions(w, "寻找文本 (到文本 (1), “，”, ").signature;
    check(sig.contains("第 3 个参数") && sig.contains("起始搜寻位置"), "嵌套调用参数 " + sig);
    auto line = edit->textCursor();
    line.movePosition(QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor, 3);
    edit->setTextCursor(line);
    editor->definition();
    flush();
    check(w.editor() != editor &&
              w.editor()->textEdit()->textCursor().block().text().contains(".子程序 生成问候语"),
          "跨文件转到定义");
    w.removePage(w.docs->currentIndex());
    flush();
    check(w.editor() == editor, "转到定义后关闭");
    for (int i = 0; i < 12 && editor->source() != original; ++i)
        editor->undo();
    check(editor->source() == original, "编辑后完整撤销");
    editor->go(5);
    QTest::keyClick(edit, Qt::Key_End);
    QTest::keyClick(edit, Qt::Key_Return);
    ime(".如果真 (真)");
    QTest::keyClick(edit, Qt::Key_Return);
    check(editor->source().contains(".如果真 (真)\n    \n.如果真结束"), "结构补全缩进");
    for (int i = 0; i < 6 && editor->source() != original; ++i)
        editor->undo();
    check(editor->source() == original, "结构补全撤销");
}
} // namespace e::ide
