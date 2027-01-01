#include "suite.hpp"

namespace e::ide {
void UiTest::signatureTable() {
    const Str source = R"ecc(.版本 2
.程序集 启动程序集
.子程序 _启动子程序, 整数型
返回 (0)

.子程序 ReadVersion_Get, 文本型, 公开
.参数 NeedServer, 文本型, 可空, 测试，甲, 乙
.参数 版本号, 文本型, 参考
.参数 条目, 整数型, 数组
.局部变量 sr, 文本型
.局部变量 t, 文本型

t ＝ “1.5.24”
.如果真 (版本号 ＝ “10”)
    t ＝ “1.5.25”
.如果真结束
sr ＝ “中文 ABC.xyz 说” ＋ “12345”
返回 (t)

.子程序 取项, 整数型, , 第二个子程序的说明比参数长
.参数 a, 整数型
.参数 b, 整数型, 可空
返回 (a)
)ecc";
    Editor page("样式.ecc", source);
    page.resize(588, 636);
    page.show();
    flush();
    page.go(3);
    flush();
    auto edit = page.textEdit();
    snapshot("style", &page);
    auto line = [&](int n) {
        return edit->document()->findBlockByNumber(n - 1);
    };
    auto y = [&](int n) {
        return edit->cursorRect(QTextCursor(line(n))).center().y();
    };
    auto key = [&](Qt::Key k) {
        QTest::keyClick(edit, k);
        flush();
    };
    auto click = [&](int x, int n) {
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, {x, y(n)});
        flush();
    };
    // The native text cursor can vary by a pixel with a fallback glyph.
    // Measure the actual block geometry for exact row and gap sizes.
    auto height = [&](int n) {
        return qRound(edit->document()->documentLayout()->blockBoundingRect(line(n)).height());
    };
    auto row = height(8);
    check(row >= 21 && height(7) == 2 * row && height(9) == row && height(10) == 2 * row + 4,
          "参数表头紧接子程序，局部变量另起一表");
    auto grid = [&](int n, int offset = 0) {
        auto shot = edit->viewport()->grab().toImage();
        auto scale = shot.devicePixelRatio();
        auto center = y(n) + offset;
        QVector<int> xs;
        bool last = false;
        for (int x = 0; x < shot.width(); ++x) {
            auto bar = [&](int dy) {
                return shot.pixelColor(x, qRound((center + dy) * scale)) == QColor("#888888");
            };
            bool column = bar(0) && bar(7) && bar(-7);
            if (column && !last)
                xs.append(qRound(x / scale));
            last = column;
        }
        return xs;
    };
    auto joined = [&](int n) {
        auto proc = grid(n), args = grid(n + 1);
        check(proc.size() == 6 && args.size() == 7 && args.mid(0, 5) == proc.mid(0, 5) &&
                  args.last() == proc.last(),
              "子程序和参数前四列对齐，共用左右边界");
        return args;
    };
    auto initial = joined(6), other = joined(20);
    check(grid(9) == initial && grid(22) == other && initial[1] > other[1] &&
              grid(10).value(1, INT_MAX) < initial[1],
          "每个子程序的列宽独立，长备注跨两列");
    auto shot = edit->viewport()->grab().toImage();
    auto background = [&](int n) {
        return shot.pixelColor(qRound(3 * shot.devicePixelRatio()),
                               qRound((y(n) - row) * shot.devicePixelRatio()));
    };
    check(background(6) == QColor("#e6eee4") && background(7) == background(6) &&
              background(10) == QColor("#dbe5ef"),
          "参数表和子程序底色相同，局部变量浅蓝色");
    auto checkSpacing = [&] {
        auto b = line(13);
        edit->cursorRect(QTextCursor(b));
        auto run = b.layout()->lineAt(0);
        auto begin = b.text().indexOf("“");
        auto end = b.text().indexOf("”");
        QFontMetricsF metrics(edit->font());
        check(begin >= 0 && end > begin, "源文保留引号");
        for (int i = begin; i <= end; ++i)
            check(qAbs(run.cursorToX(i + 1) - run.cursorToX(i) -
                       metrics.horizontalAdvance(b.text().at(i))) < 0.6,
                  "引号、版本号和小数点保留字体原始字距");
    };
    checkSpacing();
    page.showSource(true);
    flush();
    checkSpacing();
    page.showSource(false);
    flush();
    check(page.source() == source && joined(6) == initial, "切换源码视图不改变字体间距和声明");
    click((initial[3] + initial[4]) / 2, 7);
    check(line(7).text() == ".参数 NeedServer, 文本型, , 测试，甲, 乙", "点击参数表的可空列");
    key(Qt::Key_Space);
    check(page.source() == source, "空格切换可空不影响备注");
    click(initial[5] + 6, 7);
    key(Qt::Key_End);
    check(edit->textCursor().blockNumber() == 6 && edit->textCursor().atBlockEnd(),
          "备注中的中英文逗号仍在同一个可编辑单元格中");
    QTest::keyClick(edit, Qt::Key_X);
    flush();
    check(line(7).text().endsWith("测试，甲, 乙x"), "在参数备注末尾追加内容");
    page.undo();
    flush();
    check(page.source() == source, "备注撤销保留原始逗号与空格");
    click(7, 9);
    key(Qt::Key_End);
    QInputMethodEvent ime;
    ime.setCommitString("这是一个很长的测试参数名称");
    QApplication::sendEvent(edit, &ime);
    flush();
    check(joined(6)[1] > initial[1] && grid(7) == grid(9) && joined(20) == other, "输入长参数名时整组联动");
    page.undo();
    flush();
    check(joined(6) == initial && page.source() == source, "撤销长参数名后重新收窄列宽");
    page.go(3);
    key(Qt::Key_Return);
    check(line(4).text().trimmed() == ".参数" && height(4) == 2 * row && joined(3).size() == 7,
          "回车插入的首个参数并入子程序表");
    key(Qt::Key_F10);
    check(page.source() == source && joined(6) == initial, "删除最后一个参数后保留独立的子程序");
    page.go(6);
    page.toggleFold();
    flush();
    check(!line(7).isVisible() && !line(10).isVisible() && line(20).isVisible(),
          "折叠子程序时一并隐藏参数和局部变量");
    page.toggleFold();
    flush();
    check(joined(6) == initial && page.source() == source, "展开后表格位置恢复");

    const Str types = R"ecc(.版本 2
.数据类型 类型表, 公开, 示例
.成员 值, 整数型
.成员 VeryLongNumberMemberName, 长整数型, , , 说明
.成员 坐标, 短整数型, , "2,3", 末项
.数据类型 第二个类型名, , 这是一条比所有成员都要长的类型说明
.成员 one, 整数型
.成员 二, 字节型, 参考
.数据类型 第三个类型
.成员 长度, 整数型)ecc";
    page.resize(790, 462);
    edit->setPlainText(types);
    flush();
    page.go(2);
    flush();
    snapshot("record", &page);
    auto recordTable = [&](int n) {
        auto head = grid(n), members = grid(n + 1);
        check(head.size() == 4 && members.size() == 6 && head.mid(0, 3) == members.mid(0, 3) &&
                  head.last() == members.last() && height(n) == 2 * row + 8 && height(n + 1) == 2 * row,
              "类型和成员共用前两列与外框，成员表头紧贴类型名");
        return members;
    };
    auto firstType = recordTable(2), secondType = recordTable(6), thirdType = recordTable(9);
    check(grid(4) == firstType && grid(5) == firstType && height(5) == row &&
              firstType[1] > secondType[1] && secondType.last() > thirdType.last(),
          "长成员名撑开本组首列，长类型说明撑开本组备注");
    shot = edit->viewport()->grab().toImage();
    check(background(2) == QColor("#e6eee4") && background(3) == background(2),
          "数据类型和成员共用浅绿表头");
    click((secondType[2] + secondType[3]) / 2, 8);
    check(line(8).text() == ".成员 二, 字节型", "成员传址列取消参考");
    key(Qt::Key_Space);
    check(page.source() == types, "成员传址列恢复标准参考标志");
    click(firstType[3] + 6, 5);
    key(Qt::Key_End);
    key(Qt::Key_4);
    check(line(5).text() == R"(.成员 坐标, 短整数型, , "2,34", 末项)",
          "成员数组列可编辑维度并保留引号和备注");
    page.undo();
    flush();
    click(7, 4);
    key(Qt::Key_End);
    key(Qt::Key_X);
    check(recordTable(2)[1] > firstType[1] && grid(5) == grid(3) && recordTable(6) == secondType,
          "编辑成员名时只更新所属类型的列宽");
    page.undo();
    flush();
    page.go(2);
    page.toggleFold();
    flush();
    check(!line(3).isVisible() && !line(5).isVisible() && line(6).isVisible(), "折叠类型只隐藏自己的成员");
    page.toggleFold();
    flush();
    check(recordTable(2) == firstType && page.source() == types, "展开类型还原列宽和源码");
    edit->setPlainText(".版本 2\n.数据类型 新类型");
    flush();
    page.go(2);
    key(Qt::Key_Return);
    check(line(3).text().trimmed() == ".成员" && recordTable(2).size() == 6,
          "新增的首个成员接在类型名下方");

    const Str imports = R"ecc(.版本 2
.DLL命令 BringWindowToTop, 逻辑型, “user32.dll”, “BringWindowToTop”, 公开, 窗口置顶
.参数 hwnd, 整数型, , "hwnd,欲带至顶部的那个窗口的句柄"
.参数 第二项, 整数型, 参考 数组
.DLL命令 GetTickCount, 整数型, “kernel32.dll”, “GetTickCount”
.外部命令 取长度, 整数型, “libc”, “strlen”, Linux, 公开, 取文本长度
.参数 内容, 文本型
)ecc";
    page.resize(900, 555);
    edit->setPlainText(imports);
    flush();
    page.go(2);
    flush();
    snapshot("dll", &page);
    auto importTable = [&](int n) {
        auto head = grid(n), args = grid(n + 1);
        check(head.size() == 5 && args.size() == 6 && args.mid(0, 4) == head.mid(0, 4) &&
                  head.last() == args.last() && height(n + 1) == 2 * row,
              "DLL 命令前三列和外框与参数表对齐");
        QVector<int> span{head.first(), head.last()};
        check(grid(n, 2 * row) == span && grid(n, 4 * row) == span && height(n) == 6 * row + 8,
              "库文件名与入口名各占一行并横跨整表");
        return head;
    };
    auto dll = importTable(2), dllArgs = grid(3);
    check(dllArgs == grid(4) && height(4) == row && page.displayedLine(3) == 4 &&
              page.displayedLine(5) == 6 && page.displayedLineCount() == 11,
          "每条 DLL 命令显示三个行号，参数顺延");
    shot = edit->viewport()->grab().toImage();
    check(background(2) == QColor("#e6eee4") && background(3) == background(2),
          "DLL 参数使用命令表的表头底色");
    auto next = grid(5), external = grid(6), params = grid(7);
    check(height(5) == 6 * row + 8 && next.size() == 5 && next != dll, "相邻的 DLL 命令独立排版");
    check(height(7) == 2 * row && external.size() == 8 && params.size() == 7 &&
              external.mid(0, 6) == params.mid(0, 6) && external.last() == params.last(),
          "外部命令参数备注跨列");
    click((dll[2] + dll[3]) / 2, 2);
    check(line(2).text().endsWith("“BringWindowToTop”, , 窗口置顶"), "公开列仍对应源文第五个字段");
    key(Qt::Key_Space);
    click((dllArgs[2] + dllArgs[3]) / 2, 3);
    check(line(3).text() == R"(.参数 hwnd, 整数型, 参考, "hwnd,欲带至顶部的那个窗口的句柄")",
          "DLL 传址列写入标准参考标志，带逗号的备注不变");
    key(Qt::Key_Space);
    check(page.source() == imports, "切换 DLL 参数标志保留原始声明和备注");
    auto caretY = [&] {
        return edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().center().y() - edit->viewport()->y();
    };
    click(7, 2);
    key(Qt::Key_Down);
    check(page.displayedLine() == 2 && qAbs(caretY() - y(2) - 2 * row) < 2, "下移到库文件名");
    key(Qt::Key_Home);
    key(Qt::Key_X);
    check(line(2).text().contains("“xuser32.dll”, “BringWindowToTop”"), "编辑库名时保留引号");
    page.undo();
    flush();
    page.goDisplayed(3);
    flush();
    check(page.displayedLine() == 3 && edit->textCursor().blockNumber() == 1 &&
              qAbs(caretY() - y(2) - 4 * row) < 2,
          "按显示行号跳到入口名，输入法光标紧随对应单元格");
    key(Qt::Key_End);
    key(Qt::Key_X);
    check(line(2).text().contains("“user32.dll”, “BringWindowToTopx”, 公开"), "入口名行独立编辑");
    page.undo();
    flush();
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, {8, y(2) + 2 * row});
    flush();
    check(page.displayedLine() == 2, "直接点击库名行");
    key(Qt::Key_Tab);
    check(page.displayedLine() == 3, "Tab 按可见表格顺序跳转");
    key(Qt::Key_Down);
    check(edit->textCursor().blockNumber() == 2 && page.displayedLine() == 4, "入口名下移到首个参数");
    key(Qt::Key_Up);
    key(Qt::Key_Up);
    check(page.displayedLine() == 2, "首个参数向上穿过入口名和库名");
    key(Qt::Key_Down);
    key(Qt::Key_Down);
    key(Qt::Key_End);
    QInputMethodEvent extra;
    extra.setCommitString("一个足以撑宽整张表的很长的窗口句柄参数名");
    QApplication::sendEvent(edit, &extra);
    flush();
    check(importTable(2)[1] > dll[1] && grid(3) == grid(4) && grid(5) == next,
          "长参数名只撑宽对应 DLL 命令");
    page.undo();
    flush();
    check(page.source() == imports && importTable(2) == dll && grid(3) == dllArgs, "撤销后 DLL 表重新收窄");
    page.go(2);
    key(Qt::Key_Return);
    check(line(5).text().trimmed() == ".参数" && grid(5) == grid(3), "命令名处回车在已有参数末尾新增一行");
    page.undo();
    flush();
    page.goDisplayed(3);
    key(Qt::Key_Return);
    check(line(3).text().trimmed() == ".参数" && line(4).text().contains("hwnd"),
          "入口名处回车插入首个参数");
    page.undo();
    flush();
    page.go(5);
    key(Qt::Key_Return);
    check(line(6).text().trimmed() == ".参数" && importTable(5).size() == 5,
          "回车新增参数直接接在 DLL 命令下面");
    key(Qt::Key_F10);
    check(page.source() == imports && grid(5) == next, "删除最后一个参数后恢复独立 DLL 命令");
    page.go(2);
    page.toggleFold();
    flush();
    check(!line(3).isVisible() && !line(4).isVisible() && line(5).isVisible(),
          "折叠仅包括本条 DLL 命令的参数");
    page.toggleFold();
    flush();
    check(importTable(2) == dll && grid(3) == dllArgs && page.source() == imports,
          "展开 DLL 命令恢复完整表格");
    page.showSource(true);
    flush();
    check(page.displayedLine(3) == 3 && page.displayedLineCount() == 8 && page.source() == imports,
          "源码视图恢复实际行号和单行声明");
    page.showSource(false);
    flush();
    edit->setPlainText(".版本 2\n.DLL命令 示例, 整数型\n.参数 文本, 文本型, 可空");
    flush();
    check(grid(3).size() == 7, "扩展语法已经使用可空时不隐藏该列");
    page.goDisplayed(2);
    page.pasteText("user32.dll");
    flush();
    page.goDisplayed(3);
    page.pasteText("MessageBoxW");
    flush();
    check(line(2).text() == ".DLL命令 示例, 整数型, “user32.dll”, “MessageBoxW”",
          "空库名和入口名可独立粘贴，自动补上分隔符与引号");
    page.resize(420, 99);
    flush();
    page.goDisplayed(3);
    flush();
    check(caretY() >= row / 2 && caretY() + row / 2 < edit->viewport()->height(),
          "编辑区高度不足一条 DLL 命令时也能跳到入口名");
    key(Qt::Key_Up);
    key(Qt::Key_Up);
    check(page.displayedLine() == 1 && caretY() >= row / 2, "小窗口内可从 DLL 入口名回到命令名");
    page.goDisplayed(2);
    key(Qt::Key_F10);
    check(line(2).text() == ".DLL命令 示例, 整数型, “”, “MessageBoxW”", "库文件名行按删除行只清空库名");
    page.undo();
    flush();
    check(line(2).text().contains("“user32.dll”"), "撤销清空库名");
    check(page.search("MessageBoxW") && caretY() >= row / 2 &&
              caretY() + row / 2 < edit->viewport()->height(),
          "从库名查找入口名时可自动滚入可视区域");
    key(Qt::Key_F10);
    check(line(2).text().endsWith("“user32.dll”, “”"), "入口名内的选区按删除行也不能误删命令");
    page.undo();
    flush();
    page.resize(930, 440);
    flush();
    const Str wide = ".版本 2\n.DLL命令 示例, 整数型, “" + Str("a").repeated(86) +
                     ".dll”, “E”\n"
                     ".参数 这个参数名称超过了命令名, 整数型";
    // Compare the drawn right edges directly. Fractional display
    // scaling can round a logical font width by a pixel on Windows.
    edit->setPlainText(wide.section('\n', 0, 1));
    flush();
    page.go(2);
    flush();
    auto libraryOnly = grid(2);
    edit->setPlainText(wide);
    flush();
    page.go(2);
    flush();
    auto widened = importTable(2);
    check(libraryOnly.size() == 5 && libraryOnly.last() > next.last() && widened[1] > libraryOnly[1] &&
              widened.last() == libraryOnly.last(),
          "长库名与长参数名同时存在时，表宽只需容纳较长的一行");
    page.toggleFold();
    flush();
    key(Qt::Key_Return);
    check(line(4).text().trimmed() == ".参数" && line(4).isVisible(), "收起 DLL 命令后新增参数会自动展开");
}

void UiTest::scaledTables() {
    check(qApp->devicePixelRatio() > 1, "声明表缩放回归需要高分屏");
    signatureTable();
    horizontalNavigation();
}

void UiTest::horizontalNavigation() {
    auto p = Project::create("横向定位", false);
    const auto main = p.paths("源码").first();
    p.files[main] += "\n.程序集 第二页\n.子程序 测试\n' " + Bytes(420, 'w') + "\n";
    const Str names = "源码/常量.ecc";
    Str declarations = ".版本 2\n";
    for (int i = 0; i < 100; ++i)
        declarations += Str(".常量 项目%1, “内容”, , ").arg(i) + Str(240, 'W') + "\n";
    p.add("源码", names, declarations.toUtf8());
    Workbench w;
    w.setProject(p, {});
    w.resize(930, 640);
    w.show();
    flush();
    w.activate(names);
    flush();
    auto page = w.editor();
    auto edit = page->textEdit();
    auto x = edit->horizontalScrollBar(), y = edit->verticalScrollBar();
    check(x->maximum() > 100 && x->value() == 0,
          Str("首次打开宽常量表时应看到完整首列  x=%1/%2").arg(x->value()).arg(x->maximum()));
    page->go(56);
    flush();
    const auto top = y->value(), pos = edit->textCursor().position();
    x->setValue(96);
    flush();
    check(top > 0 && x->value() == 96, "查看宽表时可以独立横向滚动");
    w.activate(main);
    flush();
    w.docs->setCurrentWidget(page);
    flush();
    check(x->value() == 0 && y->value() == top && edit->textCursor().position() == pos,
          Str("切回常量表应显示首列，保留行和光标  x=%1 y=%2/%3").arg(x->value()).arg(y->value()).arg(top));
    w.activate(main);
    flush();
    auto code = w.editor()->textEdit();
    code->horizontalScrollBar()->setValue(90);
    flush();
    check(code->horizontalScrollBar()->value() == 90, "程序集有足够的横向滚动空间");
    w.activate(main, 6);
    flush();
    check(code->horizontalScrollBar()->value() == 0 && w.editor()->currentUnit() == "第二页" && !w.modified,
          "同一文件内切换程序集也从最左边显示");
}

void UiTest::longTextConstants() {
    const Str before = "第一行\r\n“引号”和逗号, " + Str("字").repeated(4000) + "\r\n";
    auto p = Project::create("常量测试", false);
    const Str file = "源码/常量资源.ecc";
    const Str source = ".版本 2\n.长文本 欢迎, " + quote(before) +
                       ", 公开, 备注\n"
                       ".常量 普通常量, 16\n.长文本 短, “短”\n";
    p.add("源码", file, source.toUtf8());
    auto original = encodeLegacy(p, {});
    auto ref = decodeLegacy(original, {});
    auto constants = ref.index["原格式"].toObject()["常量资源"].toArray();
    check(constants.at(0).toObject()["标志"].toInt() == 18 &&
              constants.at(2).toObject()["标志"].toInt() == 16 && ref.files[file] == source.toUtf8() &&
              encodeLegacy(ref, {}) == original,
          "长文本编辑位与公开位应独立保留");
    Workbench w;
    w.setProject(p, {});
    w.show();
    w.activate(file, 2);
    flush();
    auto editor = w.editor();
    auto edit = editor->textEdit();
    auto valueCell = [&](int line) {
        editor->go(line);
        QTest::keyClick(edit, Qt::Key_Tab);
        flush();
        return edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().center() - edit->viewport()->pos();
    };
    auto pos = valueCell(2);
    check(edit->horizontalScrollBar()->maximum() < 500 && pos.x() < 300, "长文本不应撑宽常量表");
    bool opened = false;
    auto dialog = [&](bool confirm) {
        opened = false;
        QTimer::singleShot(0, &w, [&, confirm] {
            auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dlg)
                return;
            auto text = dlg->findChild<QPlainTextEdit *>("constantValue");
            auto name = dlg->findChild<QLineEdit *>("constantName");
            opened = text && name && name->isReadOnly() && name->text() == "欢迎" &&
                     text->toPlainText() == Str(before).replace("\r\n", "\n");
            if (text)
                text->setPlainText("  甲,乙\n“丙”\n");
            if (confirm)
                dlg->accept();
            else
                dlg->reject();
        });
    };
    dialog(false);
    QTest::mouseDClick(edit->viewport(), Qt::LeftButton, {}, pos);
    flush();
    check(opened && !w.modified && editor->source() == source, "双击查看或取消不改动常量");
    QTest::keyClick(edit, Qt::Key_A);
    QTest::keyClick(edit, Qt::Key_Delete);
    check(editor->source() == source, "不能直接改写折叠的值");
    dialog(true);
    QTest::keyClick(edit, Qt::Key_Return);
    flush();
    auto after = Str(source).replace(quote(before), quote("  甲,乙\r\n“丙”\r\n"));
    check(opened && editor->source() == after && w.modified, "回车编辑只应替换常量值，保留换行及备注");
    editor->undo();
    flush();
    check(editor->source() == source, "撤销长文本编辑");
    editor->redo();
    flush();
    check(editor->source() == after, "重做长文本编辑");
    editor->showSource(true);
    check(edit->toPlainText() == after, "源码视图保留转义文本");
    editor->showSource(false);
    valueCell(3);
    QTest::keyClick(edit, Qt::Key_2);
    check(editor->source().contains(".常量 普通常量, 162"), "普通数值常量仍可直接编辑");
    QTimer::singleShot(0, &w, [&] {
        auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dlg)
            return;
        if (auto name = dlg->findChild<QLineEdit *>("constantName"))
            name->setText("新文本");
        if (auto text = dlg->findChild<QPlainTextEdit *>("constantValue"))
            text->setPlainText("一\n二");
        dlg->accept();
    });
    w.findChild<QAction *>("newLongText")->trigger();
    flush();
    check(editor->source().contains(".长文本 新文本, " + quote("一\r\n二")), "通过插入菜单新建长文本常量");
    w.sync();
    auto result = decodeLegacy(encodeLegacy(w.project, {}), {});
    check(result.files[file].contains(quote("  甲,乙\r\n“丙”\r\n").toUtf8()) &&
              result.files[file].contains(".长文本 新文本"),
          "改动后的长文本按原风格保存");
}
} // namespace e::ide
