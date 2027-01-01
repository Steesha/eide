#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

QSet<int> Editor::Sheet::breakpoints() const {
    QSet<int> result;
    for (auto &mark : stops)
        if (!mark.cursor.isNull())
            result.insert(mark.cursor.blockNumber() + 1);
    return result;
}

QMap<int, Str> Editor::Sheet::breakpointConditions() const {
    QMap<int, Str> result;
    for (auto &mark : stops)
        if (!mark.condition.isEmpty() && !mark.cursor.isNull())
            result[mark.cursor.blockNumber() + 1] = mark.condition;
    return result;
}

void Editor::Sheet::setBreakpointConditions(const QMap<int, Str> &conditions) {
    for (auto &mark : stops)
        mark.condition = conditions.value(mark.cursor.blockNumber() + 1);
    gutter->update();
}

QList<int> Editor::Sheet::bookmarkLines() const {
    QList<int> result;
    for (auto &cursor : bookmarks)
        if (!cursor.isNull())
            result << cursor.blockNumber() + 1;
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}

void Editor::Sheet::setBookmarks(const QList<int> &lines) {
    bookmarks.clear();
    for (int n : lines) {
        auto block = document()->findBlockByNumber(n - 1);
        if (block.isValid())
            bookmarks.append(QTextCursor(block));
    }
    gutter->update();
}

int Editor::Sheet::displayedLine(int n) const {
    if (n == 0) {
        const auto c = textCursor();
        const auto r = row(c.blockNumber());
        if (r && r->dll())
            return r->number + r->subrow(columnAt(*r, c));
        n = c.blockNumber() + 1;
    }
    return !raw && n > 0 && n <= rows.size() && rows[n - 1].number > 0 ? rows[n - 1].number : n;
}

int Editor::Sheet::displayedLineCount() const {
    if (raw)
        return document()->blockCount();
    for (auto it = rows.crbegin(); it != rows.crend(); ++it)
        if (it->number > 0)
            return it->number + it->extraRows();
    return 1;
}

void Editor::Sheet::setBreakpoints(const QSet<int> &lines) {
    auto conditions = breakpointConditions();
    stops.clear();
    for (int n : lines) {
        auto block = document()->findBlockByNumber(n - 1);
        if (block.isValid())
            stops.append(Breakpoint{QTextCursor(block), conditions.value(n)});
    }
    gutter->update();
}

bool Editor::Sheet::executable(int number) const {
    if (isReadOnly())
        return false;
    auto block = document()->findBlockByNumber(number - 1);
    if (!block.isValid() || inactive(block))
        return false;
    try {
        auto line = splitLine(block.text(), number, owner->file);
        if (line.directive == "作用域" || line.directive == "作用域结束")
            return false;
        if (line.text.isEmpty() || Lexer(line.text).next().kind == TokenKind::Preprocessor)
            return false;
        return line.directive.isEmpty() || EditLanguage::flow(line.directive);
    } catch (const Error &) {
        return false;
    }
}

void Editor::Sheet::toggleBreakpoint(int number) {
    auto marks = breakpoints();
    if (!marks.remove(number)) {
        if (!executable(number)) {
            if (owner->describe)
                owner->describe("请在可执行语句上设置断点。");
            return;
        }
        marks.insert(number);
    }
    setBreakpoints(marks);
    if (owner->breakpointsChanged)
        owner->breakpointsChanged();
}

void Editor::Sheet::setExecutionLine(int number) {
    executionLine = number;
    QList<QTextEdit::ExtraSelection> lines;
    if (number > 0) {
        auto block = document()->findBlockByNumber(number - 1);
        if (block.isValid()) {
            QTextEdit::ExtraSelection line;
            line.format.setBackground(QColor("#fff3b6"));
            line.format.setProperty(QTextFormat::FullWidthSelection, true);
            line.cursor = QTextCursor(block);
            lines.append(line);
        }
    }
    if (!highlighted.isEmpty()) {
        QTextCursor found(document());
        for (int n = 0; n < 5000; ++n) {
            found = document()->find(highlighted, found);
            if (found.isNull())
                break;
            QTextEdit::ExtraSelection item;
            item.cursor = found;
            item.format.setBackground(QColor("#fff07a"));
            lines.append(item);
        }
    }
    setExtraSelections(lines);
    gutter->update();
}
} // namespace e::ide
