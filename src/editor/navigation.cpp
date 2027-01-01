#include "editor/sheet.hpp"
#include "native_source.hpp"

namespace e::ide {
using namespace table;

void Editor::Sheet::go(int line) {
    resetField();
    reveal(line - 1);
    auto b = document()->findBlockByNumber(qBound(0, line - 1, document()->blockCount() - 1));
    while (b.isValid() && !b.isVisible())
        b = b.next();
    if (!b.isValid())
        return;
    if (row(b.blockNumber()))
        locate(b.blockNumber(), 0, 0);
    else
        setTextCursor(QTextCursor(b));
    ensureCursorVisible();
    // Navigation within the same tab does not produce a show event.
    alignLeft();
}

Str Editor::Sheet::word() const {
    auto c = textCursor();
    if (c.hasSelection())
        return c.selectedText();
    for (const auto &t : Lexer(c.block().text()).all()) {
        if (t.offset <= c.positionInBlock() && t.offset + t.length >= c.positionInBlock() &&
            (t.kind == TokenKind::Identifier || t.kind == TokenKind::Boolean ||
             t.kind == TokenKind::Directive))
            return t.spelling;
    }
    return {};
}

Editor::Location Editor::Sheet::location() const {
    auto c = textCursor();
    c.clearSelection();
    return {c, c.position(), field() ? activeField : -1};
}

void Editor::Sheet::restoreArgument(int i) {
    auto c = textCursor();
    if (i < 0 || i >= fieldCount(c.block()))
        return;
    auto &item = BlockView::get(c.block())->rows.at(i);
    if (c.positionInBlock() >= item.begin && c.positionInBlock() <= item.end)
        showField(i, c.positionInBlock());
}

void Editor::Sheet::goDisplayed(int line) {
    if (!raw)
        for (int i = 0; i < rows.size(); ++i) {
            const int part = line - rows[i].number;
            if (rows[i].number <= 0 || part < 0 || part > rows[i].extraRows())
                continue;
            go(i + 1);
            if (part)
                locate(i, part + 3, 0);
            return;
        }
    go(line);
}

void Editor::Sheet::definition() {
    if (highlight->native) {
        auto cursor = textCursor();
        if (cursor.block().previous().userState() == 1)
            return;
        auto target = nativeReference(owner->file, cursor.block().text(), cursor.positionInBlock());
        if (target.file.isEmpty() || !owner->navigate ||
            (target.file == owner->file && target.line == cursor.blockNumber() + 1))
            return;
        Symbol s;
        s.name = s.nativeName = target.symbol;
        s.file = target.file;
        s.line = target.line;
        s.category = "原生实现";
        owner->navigate(s);
        return;
    }
    closePopup();
    index();
    if (!symbols)
        return;
    auto c = textCursor();
    auto found = symbols->lookup(owner->file, c.blockNumber() + 1, c.block().text(), c.positionInBlock(),
                                 true, true);
    if (found.entries.isEmpty())
        return;
    auto first = found.entries.first();
    if (owner->describe)
        owner->describe(first.description());
    if (owner->navigate && (!first.library.isEmpty() ||
                            (isReadOnly() && !first.file.isEmpty() && first.file != owner->file))) {
        // Validate SDK entries and other files in a source library before
        // recording a visit, including private declarations in the library.
        owner->navigate(first);
        return;
    }
    if (!first.file.isEmpty() && owner->beforeNavigate)
        owner->beforeNavigate();
    if (first.file == owner->file)
        go(first.line);
    else if ((first.imported || !first.file.isEmpty()) && owner->navigate)
        owner->navigate(first);
}
} // namespace e::ide
