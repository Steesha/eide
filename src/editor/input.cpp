#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

QRect Editor::Sheet::caret() const {
    auto c = textCursor();
    if (auto s = field()) {
        auto box = fieldRect(activeBlock, activeField);
        int len = qBound(0, c.positionInBlock() - s->begin, s->end - s->begin);
        int x = valueLeft(activeBlock, *s) +
                fontMetrics().horizontalAdvance(activeBlock.text().mid(s->begin, len));
        if (preediting)
            x += fontMetrics().horizontalAdvance(composing.left(compositionCursor));
        return {x, box.top(), 2, box.height()};
    }
    auto r = row(c.blockNumber());
    if (!r)
        return cursorRect();
    auto ix = columnAt(*r, c);
    auto rect = cell(c.block(), *r, ix);
    auto &col = r->columns[ix];
    int x = fontMetrics().horizontalAdvance(
        col.value.left(qBound(0, c.positionInBlock() - col.begin, col.value.size())));
    if (preediting)
        x += fontMetrics().horizontalAdvance(composing.left(compositionCursor));
    return {rect.left() + 5 + x, rect.top(), 2, rect.height()};
}

QVariant Editor::Sheet::inputMethodQuery(Qt::InputMethodQuery query) const {
    if (query == Qt::ImCursorRectangle && (field() || row(textCursor().blockNumber())))
        return caret().translated(viewport()->pos());
    return QPlainTextEdit::inputMethodQuery(query);
}

void Editor::Sheet::prepareColumn(const Str &input) {
    auto cursor = textCursor();
    if (auto item = field()) {
        if (!item->prefix.isEmpty()) {
            cursor.insertText(item->prefix);
            setTextCursor(cursor);
        }
        return;
    }
    auto r = row(cursor.blockNumber());
    if (!r || cursor.hasSelection())
        return;
    auto col = columnAt(*r, cursor);
    auto cell = r->columns[col];
    if (cell.check)
        return;
    int realColumn = cell.field;
    bool quoteImport = r->subrow(col) && !cell.quoted && cell.value.isEmpty() && !input.startsWith('"') &&
                       !input.startsWith("“") && !input.contains('\n');
    auto line = splitLine(cursor.block().text(), 1, {});
    if (cell.missing) {
        int add = realColumn - line.fields.size() + 1;
        cursor.setPosition(cursor.block().position() + cell.end);
        cursor.insertText(Str(", ").repeated(add));
    } else if (cursor.positionInBlock() < cell.begin || cursor.positionInBlock() > cell.end)
        cursor.setPosition(cursor.block().position() + cell.begin);
    if (realColumn == 0 && cursor.positionInBlock() > 0 &&
        cursor.block().text().left(cursor.positionInBlock()).endsWith(line.directive) &&
        cell.value.isEmpty())
        cursor.insertText(" ");
    if (quoteImport) {
        cursor.insertText("“”");
        cursor.movePosition(QTextCursor::PreviousCharacter);
    }
    setTextCursor(cursor);
}

void Editor::Sheet::inputMethodEvent(QInputMethodEvent *e) {
    if (isReadOnly() || longTextCell()) {
        e->ignore();
        return;
    }
    composing = e->preeditString();
    compositionCursor = composing.size();
    for (auto &a : e->attributes())
        if (a.type == QInputMethodEvent::Cursor)
            compositionCursor = a.start;
    preediting = !composing.isEmpty();
    auto transaction = textCursor();
    bool edit = !e->commitString().isEmpty() && (field() || row(transaction.blockNumber())) &&
                !transaction.hasSelection();
    if (edit) {
        transaction.beginEditBlock();
        prepareColumn(e->commitString());
    }
    QPlainTextEdit::inputMethodEvent(e);
    if (edit)
        transaction.endEditBlock();
    if (field()) {
        viewport()->update();
        ensureFieldVisible();
    } else
        ensureImportVisible();
    if (preediting)
        closePopup();
    else if (!e->commitString().isEmpty()) {
        pending = true;
        delay.start();
    }
}

void Editor::Sheet::insertFromMimeData(const QMimeData *data) {
    if (isReadOnly() || longTextCell())
        return;
    auto transaction = textCursor();
    bool inArgument = field() != nullptr;
    bool inCell = (inArgument || row(transaction.blockNumber())) && !transaction.hasSelection();
    if (inCell) {
        transaction.beginEditBlock();
        prepareColumn(data->text());
    }
    if (inArgument && data->hasText()) {
        auto value = data->text();
        insertPlainText(value.replace(QRegularExpression("[\\n\\r\\x{2028}\\x{2029}]+"), " "));
    } else
        QPlainTextEdit::insertFromMimeData(data);
    if (inCell)
        transaction.endEditBlock();
    ensureImportVisible();
    pending = data->hasText() && (inArgument || !data->text().contains('\n'));
}

QMimeData *Editor::Sheet::createMimeDataFromSelection() const {
    auto value = QPlainTextEdit::createMimeDataFromSelection();
    if (owner->copied && value && value->hasText())
        owner->copied(value->text());
    return value;
}

void Editor::Sheet::finishCell() {
    auto c = textCursor();
    auto r = row(c.blockNumber());
    if (!r || c.hasSelection() || !symbols || columnAt(*r, c) != 1)
        return;
    auto s = r->columns.at(1);
    if (s.longText || s.value.isEmpty())
        return;
    index();
    auto resolved = symbols->resolve(owner->file, c.blockNumber() + 1, c.block().text(), s.end);
    if (!resolved || (resolved->category != "数据类型" && resolved->category != "类") ||
        resolved->name == s.value)
        return;
    int base = c.block().position();
    c.setPosition(base + s.begin);
    c.setPosition(base + s.end, QTextCursor::KeepAnchor);
    c.insertText(resolved->name);
    setTextCursor(c);
}

bool Editor::Sheet::tableKey(QKeyEvent *e) {
    auto c = textCursor();
    auto r = row(c.blockNumber());
    if (!r || c.hasSelection())
        return false;
    int key = e->key();
    auto col = columnAt(*r, c);
    auto &s = r->columns[col];
    bool shift = e->modifiers() & Qt::ShiftModifier;
    if (s.longText) {
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
            editLongText(c.block());
            return true;
        }
        if (key == Qt::Key_Backspace || key == Qt::Key_Delete || key == Qt::Key_Home ||
            key == Qt::Key_End || (!e->text().isEmpty() && e->text()[0].isPrint()))
            return true;
    }
    if (s.check && key == Qt::Key_Space) {
        toggle(*r, col);
        return true;
    }
    if (key == Qt::Key_Tab || key == Qt::Key_Backtab ||
        (key == Qt::Key_Right && !shift && (s.longText || c.positionInBlock() >= s.end)) ||
        (key == Qt::Key_Left && !shift && c.positionInBlock() <= s.begin)) {
        auto next = (key == Qt::Key_Backtab || key == Qt::Key_Left || shift) ? col - 1 : col + 1;
        bool dll = r->dll();
        int count = r->columns.size();
        finishCell();
        if (next >= 0 && next < count) {
            locate(c.blockNumber(), next, key == Qt::Key_Right ? 0 : -1);
            return true;
        }
        if (!c.movePosition(next < 0 ? QTextCursor::PreviousBlock : QTextCursor::NextBlock))
            return true;
        if (auto dest = row(c.blockNumber()); dest && (dll || dest->dll())) {
            locate(c.blockNumber(), next < 0 ? dest->columns.size() - 1 : 0, next < 0 ? -1 : 0);
            return true;
        }
        if (next < 0)
            c.movePosition(QTextCursor::EndOfBlock);
        setTextCursor(c);
        return true;
    }
    if (key == Qt::Key_Home || key == Qt::Key_End) {
        locate(c.blockNumber(), col, key == Qt::Key_Home ? s.begin : s.end, shift);
        return true;
    }
    if (key == Qt::Key_Up || key == Qt::Key_Down) {
        const bool down = key == Qt::Key_Down;
        const int part = r->subrow(col);
        bool dll = r->dll();
        if (!shift)
            finishCell();
        if (dll && (down ? part < 2 : part > 0)) {
            const int band = part + (down ? 1 : -1);
            locate(c.blockNumber(), band ? band + 3 : 0, -1, shift);
            return true;
        }
        auto move = down ? QTextCursor::NextBlock : QTextCursor::PreviousBlock;
        if (!c.movePosition(move, shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor))
            return true;
        if (auto dest = row(c.blockNumber())) {
            if (part)
                col = 0;
            if (dest->dll())
                col = down ? qMin(col, dest->firstRowSize() - 1) : dest->columns.size() - 1;
            locate(c.blockNumber(), col, -1, shift);
        } else
            setTextCursor(c);
        return true;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        Str next = childTable(r->tag);
        const bool appendParameter = r->dll() && r->subrow(col) != 2;
        if (next.isEmpty())
            next = r->tag;
        if (next == "程序集")
            next = "程序集变量";
        else if (next == "类")
            next = "类变量";
        c.beginEditBlock();
        finishCell();
        if (!shift) {
            if (appendParameter)
                while (c.blockNumber() + 1 < rows.size() && rows[c.blockNumber() + 1].tag == "参数")
                    c.setPosition(c.block().next().position());
            c.movePosition(QTextCursor::EndOfBlock);
            c.insertText("\n." + next + " ");
        }
        c.endEditBlock();
        if (!shift) {
            if (!c.block().isVisible())
                reveal(c.blockNumber());
            locate(c.blockNumber(), 0);
        }
        pending = false;
        return true;
    }
    if (key == Qt::Key_Backspace && c.positionInBlock() <= s.begin) {
        if (col > 0)
            locate(c.blockNumber(), col - 1);
        else if (s.value.isEmpty()) {
            c.select(QTextCursor::BlockUnderCursor);
            c.removeSelectedText();
            setTextCursor(c);
        }
        return true;
    }
    if (key == Qt::Key_Delete && c.positionInBlock() >= s.end)
        return true;
    if (s.check && !e->text().isEmpty() && e->text()[0].isPrint())
        return true;
    return false;
}
} // namespace e::ide
