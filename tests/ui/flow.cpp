#include "suite.hpp"
#include <QCryptographicHash>

namespace e::ide {
void UiTest::flowDrawing(CompletionIndex symbols, const Str &file) {
    const Str source = R"ecc(.版本 2
.程序集 图例
.子程序 测试
.判断循环首 (真)
    .如果真 (真)
        .计次循环首 (5, )
            .如果真 (真)
                返回 ()
            .如果真结束
        .计次循环尾 ()
        .如果真 (假)
            返回 ()
        .如果真结束
    .如果真结束
    跳出循环 ()
.判断循环尾 ()

.如果 (真)
    调试输出 (1)
.否则
    调试输出 (2)
.如果结束

.判断开始 (真)
    调试输出 (3)
.判断 (假)
    调试输出 (4)
.默认
    调试输出 (5)
.判断结束

返回 ()
)ecc";
    Editor page(file, source, &symbols);
    page.resize(525, 825);
    page.show();
    flush();
    auto edit = page.textEdit();
    page.go(4);
    flush();
    auto block = [&](int n) {
        return edit->document()->findBlockByNumber(n - 1);
    };
    auto y = [&](int n) {
        return edit->cursorRect(QTextCursor(block(n))).center().y();
    };
    auto screen = edit->viewport()->grab().toImage();
    auto ink = [&](int left, int top, int w, int h) {
        auto scale = screen.devicePixelRatio();
        int count = 0;
        for (int px = qRound(left * scale); px < qRound((left + w) * scale); ++px)
            for (int py = qRound(top * scale); py < qRound((top + h) * scale); ++py)
                if (screen.valid(px, py) && screen.pixelColor(px, py) == QColor("#808080"))
                    ++count;
        return int(qRound(count / (scale * scale)));
    };
    snapshot("branches", &page);
    for (auto pair : {qMakePair(10, 48), qMakePair(16, 4)}) {
        int x = pair.second, cy = y(pair.first);
        check(ink(x + 2, cy - 2, 14, 5) >= 4 && ink(x - 4, cy + 2, 9, 7) == 0,
              Str("循环尾 %1 只画直角，不应悬挂向下箭头").arg(pair.first));
    }
    check(ink(15, y(4) - 5, 6, 11) >= 10 && ink(59, y(6) - 5, 6, 11) >= 10, "内外层循环首向右进入");
    check(ink(66, y(8) + 3, 10, 12) >= 9, "如果真的结束箭头保留在最后一条语句下方");
    check(ink(14, y(21) - 5, 7, 11) >= 10 && ink(6, y(21) + 4, 9, 12) >= 9,
          "否则入口向右，条件汇合后的出口位于第二条竖线");
    check(ink(14, y(26) - 9, 7, 11) >= 10 && ink(14, y(29) - 5, 7, 11) >= 10,
          "判断的后继条件和默认分支分别有入口");
    page.go(11);
    page.toggleFold();
    flush();
    screen = edit->viewport()->grab().toImage();
    check(!block(12).isVisible() && ink(22, y(11) + 4, 9, 12) >= 9 && page.source() == source,
          "折叠后外层出口跟随最后一条可见语句");
    page.toggleFold();
    flush();
    symbols.settings.flowLines = false;
    screen = edit->viewport()->grab().toImage();
    check(ink(0, y(4) - 4, 20, 12) == 0 && page.source() == source, "关闭流程线不改变代码");
}

void UiTest::dragToEnd(QScrollBar *bar) {
    check(bar->isEnabled() && bar->maximum() > bar->minimum(), "应有可拖动的垂直滚动条");
    QStyleOptionSlider opt;
    opt.initFrom(bar);
    opt.orientation = Qt::Vertical;
    opt.minimum = bar->minimum();
    opt.maximum = bar->maximum();
    opt.pageStep = bar->pageStep();
    opt.sliderPosition = opt.sliderValue = bar->value();
    auto thumb = bar->style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarSlider, bar);
    auto end = QPoint(thumb.center().x(), bar->height() - 2);
    QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, thumb.center());
    QMouseEvent drag(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar, &drag);
    QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, end);
    flush();
    check(bar->value() == bar->maximum(), "实际拖动滑块应到达滚动上限");
}

void UiTest::scrollProjection(CompletionIndex symbols, const Str &file) {
    Str source = ".版本 2\n.程序集 窗口程序集1\n.子程序 第一段\n";
    source += Str("调试输出 (1)\n").repeated(224);
    const int head = source.count('\n') + 1;
    source += ".子程序 第二段\n.参数 次数, 整数型\n.局部变量 i, 整数型\n";
    source += Str("调试输出 (i)\n").repeated(85);
    source += "信息框 (到文本 (1 ＋ 2), 0, , )\n返回 ()";
    Editor page(file, source, &symbols);
    page.restoreFolds({{head, 0}});
    page.resize(810, 325);
    page.show();
    flush();
    auto edit = page.textEdit();
    auto doc = edit->document();
    auto bar = edit->verticalScrollBar();
    auto gutter = page.findChild<QWidget *>("lineNumbers");
    auto rect = [&](const QTextBlock &block) {
        return edit->cursorRect(QTextCursor(block));
    };
    auto bottom = [&](const QTextBlock &last, const Str &what) {
        bar->setValue(bar->maximum());
        flush();
        const auto box = rect(last);
        check(last.isVisible() && box.top() >= 0 && box.bottom() < edit->viewport()->height(),
              what + Str(" 拖到底应显示最后一行，最大值 %1，页长 %2，末行 %3 至 %4，视口 %5")
                         .arg(bar->maximum())
                         .arg(bar->pageStep())
                         .arg(box.top())
                         .arg(box.bottom())
                         .arg(edit->viewport()->height()));
    };
    auto toggle = [&](const QTextBlock &block) {
        auto point = QPoint(gutter->width() - 16, rect(block).center().y());
        check(gutter->rect().contains(point), "加减号应在视口内");
        QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, point);
        flush();
    };
    auto header = doc->findBlockByNumber(head - 1), last = doc->lastBlock();
    page.go(head);
    flush();
    bottom(header, "原版折叠状态");
    auto folded = bar->maximum();
    toggle(header);
    check(last.isVisible() && bar->maximum() > folded + 70,
          Str("展开子程序应立即延长滚动范围 %1 → %2，行数 %3")
              .arg(folded)
              .arg(bar->maximum())
              .arg(doc->lineCount()));
    bottom(last, "展开子程序");
    auto unfolded = bar->maximum();
    page.go(head);
    page.toggleFold();
    flush();
    check(!last.isVisible() && bar->maximum() == folded, "收缩子程序应恢复原滚动范围");
    page.unfoldAll();
    flush();
    check(last.isVisible() && bar->maximum() == unfolded, "全部展开应恢复完整滚动范围");
    bottom(last, "展开所有子程序");
    page.go(last.blockNumber());
    flush();
    auto call = last.previous();
    toggle(call);
    check(bar->maximum() > unfolded, "展开参数也应计入页面高度");
    bottom(last, "展开信息框的四个参数");
    toggle(call);
    check(bar->maximum() == unfolded, "收起参数应恢复滚动范围");
    bottom(last, "收起参数");
    // The caret can be hundreds of lines away when the user scrolls
    // with the mouse. A margin click must leave the header in view.
    page.go(head);
    page.toggleFold();
    page.go(3);
    flush();
    bottom(header, "光标仍在文档开头");
    toggle(header);
    check(last.isVisible() && edit->viewport()->rect().contains(rect(header).center()) &&
              edit->textCursor().blockNumber() == 2,
          "鼠标展开应留在原阅读位置，不跳回远处的光标");
    bottom(last, "滚动到别处再展开");
    page.go(head);
    page.toggleFold();
    page.showSource(true);
    flush();
    bottom(last, "文本视图显示全文");
    page.showSource(false);
    flush();
    check(!last.isVisible() && bar->maximum() == folded, "切回表格时按折叠状态恢复滚动范围");
    page.go(last.blockNumber() + 1);
    flush();
    bottom(last, "跳转展开子程序");
    symbols.settings.lineGap += 9;
    page.refreshColors();
    flush();
    check(bar->maximum() > unfolded, "增大行距时应重新计算整页可容纳的行数");
    bottom(last, "修改行距");
    check(page.source() == source && !doc->isModified() && !doc->isUndoAvailable(),
          "折叠和滚动不改变源码、撤销栈或保存状态");
    // A restored procedure may fit entirely in the window until its
    // first expansion. Drag the actual thumb without moving the caret.
    Editor shortPage(
        file, ".版本 2\n.程序集 程序集1\n.子程序 入口\n" + Str("调试输出 (1)\n").repeated(80) + "返回 ()",
        &symbols);
    shortPage.restoreFolds({{3, 0}});
    shortPage.resize(760, 385);
    shortPage.show();
    flush();
    edit = shortPage.textEdit();
    bar = edit->verticalScrollBar();
    gutter = shortPage.findChild<QWidget *>("lineNumbers");
    auto entry = edit->document()->findBlockByNumber(2);
    auto tail = edit->document()->lastBlock();
    check(!tail.isVisible() && bar->maximum() == 0, "折叠后的短文档应整页可见");
    toggle(entry);
    check(bar->maximum() > 60 && bar->isEnabled(), "从无滚动范围展开到多页");
    dragToEnd(bar);
    check(bar->value() == bar->maximum() && rect(tail).top() >= 0 &&
              rect(tail).bottom() < edit->viewport()->height(),
          "第一次展开即可把右侧滑块拖到最后一行");
    bar->setValue(0);
    flush();
    toggle(entry);
    check(bar->maximum() == 0 && !tail.isVisible(), "收起唯一子程序后恢复为单页");
    shortPage.hide();
    shortPage.unfoldAll();
    shortPage.resize(760, 255);
    shortPage.show();
    flush();
    bottom(tail, "在后台页展开再切回");
    const auto range = bar->maximum();
    edit->moveCursor(QTextCursor::End);
    edit->insertPlainText(Str("\n调试输出 (2)").repeated(25));
    flush();
    check(bar->maximum() == range + 25, "展开后在末尾继续编辑应增加实际行数");
    bottom(edit->document()->lastBlock(), "展开后追加代码");
    shortPage.undo();
    flush();
    check(bar->maximum() == range && edit->document()->lastBlock().text() == "返回 ()",
          "撤销追加的代码后恢复展开时的滚动范围");
    bottom(edit->document()->lastBlock(), "撤销末尾编辑");
    // Table headers have no corresponding text line. Check different
    // partial rows at the top, including a last block with no newline.
    Str tables = ".版本 2\n";
    for (int i = 0; i < 12; ++i)
        tables += ".DLL命令 测试" + Str::number(i) + ", 整数型, “例子.dll”, “例子”\n.参数 输入, 整数型\n";
    tables.chop(1);
    Editor declarations(file, tables, &symbols);
    declarations.show();
    edit = declarations.textEdit();
    bar = edit->verticalScrollBar();
    for (int height : {194, 205, 231, 287, 320, 428, 500}) {
        declarations.resize(800, height);
        flush();
        bar->setValue(0);
        flush();
        bottom(edit->document()->lastBlock(), "高度不同的声明表格");
        // Laying out a previously unseen block can discover its width
        // and emit another size change after the thumb reached the end.
        auto layout = edit->document()->documentLayout();
        Q_EMIT layout->documentSizeChanged(layout->documentSize());
        flush();
        check(bar->value() == bar->maximum(), Str("二次布局不能把滑块从底端弹回，高度 %1，位置 %2 / %3")
                                                  .arg(height)
                                                  .arg(bar->value())
                                                  .arg(bar->maximum()));
        declarations.resize(780, height);
        flush();
        check(bar->value() == bar->maximum(), "只改变宽度应保留已拖到底的位置");
        declarations.hide();
        flush();
        declarations.show();
        flush();
        check(bar->value() == bar->maximum(), "再次显示同一页应保留已拖到底的位置");
    }
}

void UiTest::originalFolds() {
    auto p = Project::create("收缩测试", false);
    p.files[p.editableSources().first()] =
        ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 数, 整数型\n"
        "' *** 缩略程序块 ***\n.如果真 (真)\n.禁用   ' 内层\n数 ＝ 1\n.如果真结束\n返回 (数)\n"
        ".子程序 另一段, , 公开\n返回 ()\n";
    p = decodeLegacy(encodeLegacy(p, libraryPath()), libraryPath());
    auto file = p.editableSources().first();
    auto original = p.index["原格式"].toObject();
    auto units = original["程序集"].toArray();
    auto unit = units.at(0).toObject();
    auto methods = unit["子程序"].toArray();
    auto first = methods.at(0).toObject();
    QStringList text;
    const auto source = Source::parse(p);
    for (const auto &line : source.units.first().methods.first().body)
        text.append(line.text + "\t" + line.comment);
    first["源码核对"] = Str::fromLatin1(
        QCryptographicHash::hash(text.join('\n').toUtf8(), QCryptographicHash::Sha256).toHex());
    first["标志"] = 48;
    first["行属性"] = List{List{0, 8, 0, 4}, List{2, 8, 0, 1}};
    methods[0] = first;
    unit["子程序"] = methods;
    units[0] = unit;
    original["程序集"] = units;
    p.index["原格式"] = original;
    auto bytes = encodeLegacy(p, libraryPath());
    auto decoded = decodeLegacy(bytes, libraryPath());
    check(encodeLegacy(decoded, libraryPath()) == bytes &&
              legacyFolds(decoded, file) == QMap<int, int>{{3, 0}, {5, 9}, {7, 8}},
          "子程序和嵌套缩略程序块原格式范围");
    Workbench w;
    w.setProject(decoded, {});
    auto page = w.editor();
    check(page && w.currentFile() == file, "已打开折叠文件");
    auto doc = page->textEdit()->document();
    auto visible = [&](int n) {
        return doc->findBlockByNumber(n - 1).isVisible();
    };
    check(visible(3) && !visible(4) && !visible(10) && visible(11) && visible(12),
          "原版收缩不遮盖下个子程序");
    page->go(3);
    page->toggleFold();
    page->refreshColors();
    check(visible(4) && visible(5) && !visible(6) && !visible(8) && visible(10), "重绘保留收缩的程序块");
    page->go(5);
    page->toggleFold();
    check(visible(6) && visible(7) && !visible(8), "展开外层仍保留内层收缩");
    page->showSource(true);
    check(visible(8) && visible(9), "文本模式显示全部折叠内容");
    page->showSource(false);
    page->go(5);
    page->toggleFold();
    check(!visible(6) && !visible(8), "切回表格仍可收缩");
    page->go(8);
    check(visible(6) && visible(8) && page->textEdit()->textCursor().blockNumber() == 7 && !w.modified &&
              !doc->isUndoAvailable() && page->source().toUtf8() == decoded.files.value(file),
          "跳转展开所有包含目标的缩略范围，不改正文");
    auto edited = decoded;
    edited.files[file].replace("＝ 1", "＝ 2");
    check(legacyFolds(edited, file) == QMap<int, int>{{3, 0}}, "编辑后不再套用过期的程序块长度");
    edited.files[file].replace("_启动子程序", "另一个子程序");
    check(legacyFolds(edited, file).isEmpty(), "改名后不把收缩状态应用到同一位置的其他方法");
}
} // namespace e::ide
