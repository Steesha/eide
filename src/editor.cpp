#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

bool longTextDialog(QWidget *parent, Str &name, Str &value, bool readOnly) {
    QDialog dialog(parent);
    const bool create = name.isEmpty() && !readOnly;
    dialog.setObjectName("longTextDialog");
    dialog.setWindowTitle(create ? "新长文本常量" : (readOnly ? "查看长文本常量" : "编辑长文本常量"));
    dialog.resize(QSize(620, 414).boundedTo(parent->screen()->availableSize() - QSize(40, 60)));
    auto layout = new QVBoxLayout(&dialog);
    auto fields = new QFormLayout;
    auto title = new QLineEdit(name);
    title->setObjectName("constantName");
    title->setReadOnly(!create);
    fields->addRow("常量名(&N)", title);
    layout->addLayout(fields);
    auto edit = new QPlainTextEdit;
    edit->setObjectName("constantValue");
    edit->setFont(sourceFont());
    edit->setReadOnly(readOnly);
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    edit->setPlainText(value);
    const auto raw = [&] {
        return edit->document()->toRawText().replace(QChar::ParagraphSeparator, '\n');
    };
    const auto before = raw();
    layout->addWidget(edit);
    auto buttons = new QDialogButtonBox(readOnly ? QDialogButtonBox::Close
                                                 : QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    if (!readOnly) {
        auto ok = buttons->button(QDialogButtonBox::Ok);
        ok->setText("确定(&O)");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消(&C)");
        if (create) {
            auto validator =
                new QRegularExpressionValidator(QRegularExpression("[\\p{L}_][\\p{L}\\p{N}_]*"), title);
            title->setValidator(validator);
            ok->setEnabled(false);
            QObject::connect(title, &QLineEdit::textChanged, ok,
                             [=] { ok->setEnabled(title->hasAcceptableInput()); });
        }
        QObject::connect(new QShortcut(QKeySequence("Ctrl+Return"), &dialog), &QShortcut::activated, ok,
                         &QPushButton::click);
    } else
        buttons->button(QDialogButtonBox::Close)->setText("关闭(&C)");
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (create)
        title->setFocus();
    else
        edit->setFocus();
    if (dialog.exec() != QDialog::Accepted || readOnly)
        return false;
    name = title->text();
    auto after = raw();
    if (before == after)
        return create;
    // Qt normalizes paragraph separators. Keep the original convention and
    // use CRLF for new multi-line values, as the Windows editor does.
    const Str newline = value.contains("\r\n") ? "\r\n"
                        : value.contains('\n') ? "\n"
                        : value.contains('\r') ? "\r"
                                               : "\r\n";
    value = after.replace("\n", newline);
    return true;
}

Editor::Editor(const Str &path, const Str &text, CompletionIndex *index) : file(path) {
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    sheet = new Sheet(this, index, text);
    layout->addWidget(sheet);
    setFocusProxy(sheet);
}
QWidget *Editor::currentWidget() const {
    return sheet;
}
QPlainTextEdit *Editor::textEdit() const {
    return sheet;
}
int Editor::currentIndex() const {
    return sheet->raw ? 1 : 0;
}
void Editor::showSource(bool plain) {
    commit();
    sheet->sourceMode(plain);
    sheet->setFocus();
}
Str Editor::source() const {
    return sheet->toPlainText();
}
void Editor::commit() {
    if (sheet->hasFocus())
        QGuiApplication::inputMethod()->commit();
    sheet->submit();
}
void Editor::go(int line) {
    commit();
    sheet->go(line);
}
void Editor::insertText(const Str &s) {
    if (sheet->isReadOnly())
        return;
    commit();
    auto c = sheet->textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::EndOfBlock);
    if (!c.block().text().trimmed().isEmpty())
        c.insertBlock();
    c.insertText(s);
    c.endEditBlock();
    sheet->setTextCursor(c);
    sheet->ensureCursorVisible();
}
void Editor::appendText(const Str &s) {
    if (sheet->isReadOnly())
        return;
    sheet->moveCursor(QTextCursor::End);
    insertText(s);
}
Str Editor::currentUnit() const {
    for (auto b = sheet->textCursor().block(); b.isValid(); b = b.previous()) {
        if (sheet->inactive(b))
            continue;
        Line l;
        if (declarationRow(b.text(), l) && (l.directive == "程序集" || l.directive == "类"))
            return l.name();
    }
    return {};
}
void Editor::selectMethod(const Str &name, const Library::Signature &prototype, const Str &unit,
                          const Str &modifiers) {
    if (sheet->isReadOnly())
        return;
    commit();
    auto target = unit.isEmpty() ? currentUnit() : unit;
    bool inside = false;
    QTextBlock next;
    // Stop at the end of this unit's branch. A nested condition introducing
    // the next unit belongs to it, not to the method being inserted.
    QVector<QTextBlock> nested;
    for (auto b = sheet->document()->firstBlock(); b.isValid(); b = b.next()) {
        auto text = b.text().trimmed();
        if (inside && (text.startsWith('#') || text.startsWith("＃"))) {
            auto head = Lexer(text).next();
            if (head.kind == TokenKind::Preprocessor) {
                auto directive = head.spelling;
                if (conditionalStart(directive))
                    nested << b;
                else if (conditionalBranch(directive) || directive == "#endif") {
                    if (nested.isEmpty()) {
                        next = b;
                        break;
                    }
                    if (directive == "#endif")
                        nested.removeLast();
                }
                continue;
            }
        }
        if (sheet->inactive(b))
            continue;
        Line l;
        if (!declarationRow(text, l))
            continue;
        if (l.directive == "程序集" || l.directive == "类") {
            if (inside) {
                next = nested.isEmpty() ? b : nested.first();
                break;
            }
            inside = target.isEmpty() || l.name().compare(target, Qt::CaseInsensitive) == 0;
        }
        if (inside && l.directive == "子程序" && l.name().compare(name, Qt::CaseInsensitive) == 0) {
            go(b.blockNumber() + 1);
            return;
        }
    }
    require(inside, target.isEmpty() ? "请先选择程序集或类" : "找不到程序集或类 " + target);
    auto declaration = e::declaration("子程序", {name, prototype.result, modifiers});
    for (const auto &arg : prototype.args)
        declaration += "\n.参数 " + arg;
    auto last = next.isValid() ? next.previous() : sheet->document()->lastBlock();
    QTextCursor c(last);
    c.beginEditBlock();
    c.movePosition(QTextCursor::EndOfBlock);
    if (!last.text().trimmed().isEmpty())
        c.insertBlock();
    c.insertText(declaration);
    c.insertBlock();
    c.endEditBlock();
    sheet->go(c.blockNumber() + 1);
}
void Editor::undo() {
    sheet->historyStep(false);
}
void Editor::redo() {
    sheet->historyStep(true);
}
void Editor::transfer(int op) {
    commit();
    if (!op)
        sheet->cut();
    else if (op == 1)
        sheet->copy();
    else
        sheet->paste();
}
void Editor::complete() {
    sheet->complete(true);
}
void Editor::pasteText(const Str &text) {
    if (!sheet->isReadOnly())
        sheet->pasteValue(text);
}
void Editor::refreshColors() {
    sheet->refreshColors();
}
void Editor::restoreFolds(const QMap<int, int> &ranges) {
    sheet->restoreFolds(ranges);
}
void Editor::toggleFold() {
    sheet->toggleFold();
}
void Editor::toggleBreakpoint() {
    sheet->toggleBreakpoint(sheet->textCursor().blockNumber() + 1);
}
void Editor::setBreakpoints(const QSet<int> &lines) {
    sheet->setBreakpoints(lines);
}
int Editor::executableLine() const {
    int n = sheet->textCursor().blockNumber() + 1;
    return sheet->executable(n) ? n : 0;
}
QMap<int, Str> Editor::breakpointConditions() const {
    return sheet->breakpointConditions();
}
void Editor::setBreakpointConditions(const QMap<int, Str> &conditions) {
    sheet->setBreakpointConditions(conditions);
}
QList<int> Editor::bookmarkLines() const {
    return sheet->bookmarkLines();
}
void Editor::setBookmarks(const QList<int> &lines) {
    sheet->setBookmarks(lines);
}
QSet<int> Editor::breakpoints() const {
    return sheet->breakpoints();
}
void Editor::setExecutionLine(int line) {
    sheet->setExecutionLine(line);
}
int Editor::displayedLine(int line) const {
    return sheet->displayedLine(line);
}
int Editor::displayedLineCount() const {
    return sheet->displayedLineCount();
}
void Editor::unfoldAll() {
    sheet->unfoldAll();
}
void Editor::definition() {
    sheet->definition();
}
void Editor::execute(Action action) {
    sheet->execute(action);
}
void Editor::goDisplayed(int line) {
    commit();
    sheet->goDisplayed(line);
}
Str Editor::currentWord() const {
    return sheet->word();
}
Editor::Location Editor::location() const {
    return sheet->location();
}
void Editor::restore(const Location &where) {
    selectRange(where.position(), 0);
    sheet->restoreArgument(where.argument);
}
void Editor::selectRange(int start, int length) {
    auto doc = sheet->document();
    start = qBound(0, start, doc->characterCount() - 1);
    auto c = QTextCursor(doc);
    c.setPosition(start);
    sheet->go(c.blockNumber() + 1);
    // Metadata and structural end markers are only visible in source mode.
    if (!c.block().isVisible())
        sheet->sourceMode(true);
    c.setPosition(qBound(start, start + length, doc->characterCount() - 1), QTextCursor::KeepAnchor);
    sheet->setTextCursor(c);
    sheet->ensureCursorVisible();
    sheet->ensureImportVisible();
}
bool Editor::search(const Str &text) {
    auto doc = sheet->document();
    auto cursor = doc->find(text, sheet->textCursor().selectionEnd());
    if (cursor.isNull())
        cursor = doc->find(text);
    if (cursor.isNull())
        return false;
    sheet->go(cursor.blockNumber() + 1);
    sheet->setTextCursor(cursor);
    sheet->ensureCursorVisible();
    sheet->ensureImportVisible();
    return true;
}
} // namespace e::ide
