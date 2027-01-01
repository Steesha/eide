#include "editor/sheet.hpp"
#include "native_source.hpp"

namespace e::ide {
using namespace table;

void Editor::Sheet::locate(int index, int column, int pos, bool keep) {
    resetField();
    auto r = row(index);
    auto b = document()->findBlockByNumber(index);
    if (!r || !b.isValid())
        return;
    column = qBound(0, column, r->columns.size() - 1);
    auto &col = r->columns[column];
    auto cursor = textCursor();
    cursor.setPosition(b.position() + (col.longText ? col.begin
                                       : pos < 0    ? col.end
                                                    : qBound(col.begin, pos, col.end)),
                       keep ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
    setTextCursor(cursor);
    columnBlock = index;
    columnOverride = column;
    ensureCursorVisible();
    ensureProjectedCaret(b);
    gutter->update();
    viewport()->update();
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
}

int Editor::Sheet::hit(QPoint pt, int &column, QTextBlock &block) const {
    auto c = cursorForPosition(pt);
    block = raw ? c.block() : blockAt(pt.y());
    auto r = row(block.blockNumber());
    column = -1;
    if (!r)
        return c.position();
    const int band = r->dll() ? qBound(0,
                                       (pt.y() + importOffset(block) - area(block).top() - r->headerGap) /
                                           (2 * layout->rowHeight),
                                       2)
                              : 0;
    for (int i = 0; i < r->columns.size(); ++i) {
        if (r->subrow(i) != band)
            continue;
        auto rect = cell(block, *r, i);
        if (pt.x() > rect.right() && !r->rightEdge(i))
            continue;
        column = i;
        auto &col = r->columns[i];
        if (col.longText)
            return block.position() + col.begin;
        int x = pt.x() - rect.left() - 5;
        int pos = 0, last = 0;
        for (; pos < col.value.size(); ++pos) {
            int width = fontMetrics().horizontalAdvance(col.value.left(pos + 1));
            if (x < (last + width) / 2)
                break;
            last = width;
        }
        return block.position() + qMin(col.end, col.begin + pos);
    }
    return c.position();
}

void Editor::Sheet::toggle(const Row &r, int i) {
    if (isReadOnly())
        return;
    auto cursor = textCursor();
    auto l = splitLine(cursor.block().text(), 1, owner->file);
    auto updated = toggleFlag(l, flagName(r.columns[i].title), r.columns[i].field);
    cursor.setPosition(cursor.block().position());
    cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    cursor.insertText(updated);
    locate(cursor.blockNumber(), i);
}

int Editor::Sheet::characterAt(const QTextLine &line, qreal x) {
    if (x < line.x() || x >= line.x() + line.horizontalAdvance())
        return -1;
    return line.xToCursor(x, QTextLine::CursorOnCharacter);
}

int Editor::Sheet::projectedCharacter(const Str &value, int x) const {
    if (x < 0 || value.isEmpty())
        return -1;
    QTextLayout layout(value, font());
    layout.beginLayout();
    auto line = layout.createLine();
    line.setLineWidth(1e7);
    layout.endLayout();
    return characterAt(line, x);
}

void Editor::Sheet::wordGesture(QPoint pt, bool mark) {
    closePopup();
    anchor = dragField = -1;
    auto b = blockAt(pt.y());
    if (!b.isValid() || !area(b).contains(pt))
        return;
    int part = fieldAtPoint(b, pt.y());
    int pos = -1;
    auto text = b.text();
    if (part >= 0) {
        auto &arg = BlockView::get(b)->rows.at(part);
        auto offset =
            projectedCharacter(text.mid(arg.begin, arg.end - arg.begin), pt.x() - valueLeft(b, arg));
        if (offset >= 0)
            pos = arg.begin + offset;
    } else if (auto r = row(b.blockNumber())) {
        for (int i = 0; i < r->columns.size(); ++i) {
            auto rect = cell(b, *r, i);
            if (!rect.contains(pt))
                continue;
            auto &col = r->columns[i];
            if (col.check || col.title == "备 注")
                return;
            auto offset = projectedCharacter(col.value, pt.x() - rect.left() - 5);
            if (offset >= 0)
                pos = col.begin + offset;
            break;
        }
    } else if (b.layout()->lineCount()) {
        pos = characterAt(b.layout()->lineAt(0), pt.x() - contentOffset().x());
    }
    if (pos < 0)
        return;
    if (highlight->native && !mark) {
        QTextCursor cursor(b);
        cursor.setPosition(b.position() + pos);
        setTextCursor(cursor);
        definition();
        return;
    }
    for (const auto &token : Lexer(text).all()) {
        if (pos < token.offset || pos >= token.offset + token.length)
            continue;
        if (token.kind != TokenKind::Identifier && token.kind != TokenKind::Boolean &&
            token.kind != TokenKind::Directive)
            return;
        resetField();
        QTextCursor cursor(b);
        cursor.setPosition(b.position() + pos);
        setTextCursor(cursor);
        if (part >= 0)
            showField(part, pos);
        if (mark)
            highlightWord(token.spelling);
        else
            definition();
        return;
    }
}

void Editor::Sheet::highlightWord(const Str &word) {
    highlighted = highlighted == word ? Str{} : word;
    setExecutionLine(executionLine);
    viewport()->update();
}

void Editor::Sheet::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        wordGesture(e->pos(), false);
        return;
    }
    closePopup();
    auto under = blockAt(e->y());
    int part = fieldAtPoint(under, e->y());
    // Shift+left is the first half of a jump gesture. Place the caret
    // here, so neither a single click nor a slow double click selects
    // everything back to the old caret. Keyboard selection is unchanged.
    if (field() && (under != activeBlock || part != activeField))
        finishField();
    if (part >= 0 && part < fieldCount(under) && e->button() == Qt::LeftButton) {
        int pos = fieldHit(under, part, e->x());
        if (under != textCursor().block()) {
            finishLine(false);
            setTextCursor(QTextCursor(under));
        }
        showField(part, pos);
        dragField = part;
        e->accept();
        return;
    }
    resetField();
    int col;
    QTextBlock b;
    int pos = hit(e->pos(), col, b);
    if (pending && b != textCursor().block()) {
        finishLine(false);
        pos = hit(e->pos(), col, b);
    }
    anchor = -1;
    if (e->button() != Qt::LeftButton || col < 0) {
        if (e->button() == Qt::LeftButton && (e->modifiers() & Qt::ShiftModifier)) {
            QMouseEvent click(e->type(), e->localPos(), e->windowPos(), e->screenPos(), e->button(),
                              e->buttons(), e->modifiers() & ~Qt::ShiftModifier, e->source());
            QPlainTextEdit::mousePressEvent(&click);
            e->setAccepted(click.isAccepted());
        } else
            QPlainTextEdit::mousePressEvent(e);
        if (e->button() == Qt::LeftButton)
            anchor = textCursor().anchor();
        return;
    }
    locate(b.blockNumber(), col, pos - b.position(), false);
    anchor = textCursor().anchor();
    auto r = row(b.blockNumber());
    if (r && !(e->modifiers() & Qt::ShiftModifier) && r->columns[col].check &&
        e->y() >= cell(b, *r, col).top()) {
        toggle(*r, col);
        anchor = -1;
    }
}

void Editor::Sheet::mouseMoveEvent(QMouseEvent *e) {
    if (dragField >= 0 && field() && (e->buttons() & Qt::LeftButton)) {
        showField(dragField, fieldHit(activeBlock, dragField, e->x()), true);
        return;
    }
    if (anchor < 0 || !(e->buttons() & Qt::LeftButton))
        return QPlainTextEdit::mouseMoveEvent(e);
    int col;
    QTextBlock b;
    int pos = hit(e->pos(), col, b);
    QTextCursor c(document());
    c.setPosition(anchor);
    c.setPosition(pos, QTextCursor::KeepAnchor);
    setTextCursor(c);
    ensureCursorVisible();
}

void Editor::Sheet::mouseReleaseEvent(QMouseEvent *e) {
    if (dragField >= 0) {
        dragField = -1;
        return;
    }
    anchor = -1;
    QPlainTextEdit::mouseReleaseEvent(e);
}

bool Editor::Sheet::longTextCell() const {
    const auto c = textCursor();
    auto r = row(c.blockNumber());
    return r && !c.hasSelection() && r->columns[columnAt(*r, c)].longText;
}

void Editor::Sheet::editLongText(QTextBlock b) {
    auto line = splitLine(b.text(), b.blockNumber() + 1, owner->file);
    auto name = line.name(), literal = line.fields.value(1);
    auto value = literal.isEmpty() ? Str{} : unquote(literal);
    closePopup();
    anchor = -1;
    if (!longTextDialog(this, name, value, isReadOnly()))
        return;
    auto span = row(b.blockNumber())->columns[1];
    QTextCursor c(b);
    c.beginEditBlock();
    c.setPosition(b.position() + span.begin);
    c.setPosition(b.position() + span.end, QTextCursor::KeepAnchor);
    c.insertText((span.missing ? ", " : "") + quote(value));
    c.endEditBlock();
    pending = false;
    locate(b.blockNumber(), 1);
}

void Editor::Sheet::mouseDoubleClickEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton) {
        if (e->modifiers() & Qt::ShiftModifier) {
            wordGesture(e->pos(), false);
            return;
        }
        if (e->modifiers() & Qt::AltModifier) {
            wordGesture(e->pos(), true);
            return;
        }
        if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))
            return;
    }
    if (auto item = field()) {
        showField(activeField, item->begin);
        showField(activeField, item->end, true);
        return;
    }
    int col;
    QTextBlock b;
    hit(e->pos(), col, b);
    if (col < 0)
        return QPlainTextEdit::mouseDoubleClickEvent(e);
    auto span = row(b.blockNumber())->columns[col];
    if (span.longText && e->button() == Qt::LeftButton) {
        if (cell(b, *row(b.blockNumber()), col).contains(e->pos()))
            editLongText(b);
        return;
    }
    QTextCursor c(b);
    c.setPosition(b.position() + span.begin);
    c.setPosition(b.position() + span.end, QTextCursor::KeepAnchor);
    setTextCursor(c);
}
} // namespace e::ide
