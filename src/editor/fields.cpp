#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

const ArgumentRow *Editor::Sheet::field() const {
    if (raw || activeField < 0 || !activeBlock.isValid() || textCursor().block() != activeBlock)
        return nullptr;
    auto view = BlockView::get(activeBlock);
    if (!view || activeField >= view->rows.size())
        return nullptr;
    const auto &s = view->rows.at(activeField);
    auto c = textCursor();
    if (c.selectionStart() < activeBlock.position() + s.begin ||
        c.selectionEnd() > activeBlock.position() + s.end)
        return nullptr;
    return &s;
}

void Editor::Sheet::resetField() {
    activeBlock = {};
    activeField = dragField = -1;
}

const EditorSettings &Editor::Sheet::settings() const {
    static const EditorSettings fallback;
    return symbols ? symbols->settings : fallback;
}

Str Editor::Sheet::fieldLabel(const ArgumentRow &arg) const {
    return settings().argumentNames ? "※" + arg.name + "：" : Str{};
}

int Editor::Sheet::textLeft(QTextBlock b) const {
    if (!b.isValid() || !b.layout()->lineCount())
        return 4;
    auto &r = rows.at(b.blockNumber());
    return qRound(
        b.layout()->lineAt(0).cursorToX(qMin(b.length() - 1, r.leading + int(EditLanguage::flow(r.tag)))));
}

QRect Editor::Sheet::fieldRect(QTextBlock b, int i) const {
    auto rect = statementArea(b);
    return {rect.left(), rect.bottom() + 1 + (i - firstArgument(b)) * layout->argumentHeight, rect.width(),
            layout->argumentHeight};
}

int Editor::Sheet::fieldLeft(QTextBlock b, const ArgumentRow &item) const {
    return int(contentOffset().x()) + textLeft(b) + branchStep * item.depth + 22;
}

int Editor::Sheet::valueLeft(QTextBlock b, const ArgumentRow &item) const {
    return fieldLeft(b, item) + fontMetrics().horizontalAdvance(fieldLabel(item)) + 5;
}

int Editor::Sheet::fieldAtPoint(QTextBlock b, int y) const {
    if (!fieldCount(b))
        return -1;
    int offset = y - statementArea(b).bottom() - 1;
    int i = firstArgument(b) + offset / layout->argumentHeight;
    return offset < 0 || i >= pastArguments(b) ? -1 : i;
}

QTextBlock Editor::Sheet::blockAt(int y) const {
    for (auto b = firstVisibleBlock(); b.isValid(); b = b.next()) {
        if (!b.isVisible())
            continue;
        auto bounds = area(b);
        if (bounds.top() > y)
            break;
        if (y <= bounds.bottom())
            return b;
    }
    return cursorForPosition({0, y}).block();
}

int Editor::Sheet::fieldHit(QTextBlock b, int i, int x) const {
    auto &arg = BlockView::get(b)->rows.at(i);
    auto value = b.text().mid(arg.begin, arg.end - arg.begin);
    QTextLayout text(value, font());
    text.setFormats(formatsFor(value, symbols));
    text.beginLayout();
    auto line = text.createLine();
    line.setLineWidth(1e7);
    text.endLayout();
    return arg.begin + line.xToCursor(x - valueLeft(b, arg));
}

void Editor::Sheet::showField(int i, int pos, bool select) {
    auto b = textCursor().block();
    if (i < 0 || i >= fieldCount(b)) {
        resetField();
        return;
    }
    auto &item = BlockView::get(b)->rows.at(i);
    activeField = i;
    activeBlock = b;
    auto c = textCursor();
    c.setPosition(b.position() + qBound(item.begin, pos, item.end),
                  select ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
    setTextCursor(c);
    if (owner->describe)
        owner->describe(item.hint);
    ensureFieldVisible();
    viewport()->update();
    gutter->update();
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
}

void Editor::Sheet::ensureFieldVisible() {
    auto arg = field();
    if (!arg)
        return;
    int top = firstArgument(activeBlock);
    if (activeField < top)
        scrollArguments(activeBlock, activeField - top);
    else if (activeField >= pastArguments(activeBlock))
        scrollArguments(activeBlock, activeField - pastArguments(activeBlock) + 1);
    ensureProjectedCaret(activeBlock);
}

void Editor::Sheet::ensureProjectedCaret(QTextBlock block) {
    auto scroll = verticalScrollBar();
    for (int k = 0; k < document()->blockCount() && scroll->value() < block.firstLineNumber() &&
                    caret().bottom() >= viewport()->height();
         ++k) {
        auto y = scroll->value();
        scroll->setValue(y + 1);
        if (scroll->value() == y)
            break;
    }
    auto r = caret();
    if (auto declaration = row(block.blockNumber()); declaration && declaration->dll()) {
        int below = r.bottom() + 1 - viewport()->height();
        int above = r.top() - qBound(0, viewport()->height() - r.height(), layout->rowHeight);
        scrollImport(block, below > 0 ? below : qMin(0, above));
    }
    auto bar = horizontalScrollBar();
    if (r.left() < 0)
        bar->setValue(bar->value() + r.left() - 4);
    if (r.right() >= viewport()->width()) {
        int goal = bar->value() + r.right() - viewport()->width() + 12;
        bar->setMaximum(qMax(goal, bar->maximum()));
        bar->setValue(goal);
    }
}

bool Editor::Sheet::canExpand(QTextBlock b, int i) const {
    if (raw || !b.isValid() || !symbols || row(b.blockNumber()))
        return false;
    auto data = BlockView::get(b);
    if (data && data->open(i))
        return true;
    auto code = b.text();
    if (i >= 0) {
        if (!data || i >= data->rows.size())
            return false;
        auto &s = data->rows.at(i);
        code = code.mid(s.begin, s.end - s.begin);
    }
    if (expandCache.block != b.blockNumber() || expandCache.statement != (i < 0) ||
        expandCache.value != code) {
        expandCache = {code, b.blockNumber(), i < 0, !language(b).arguments(code, i < 0).isEmpty()};
    }
    return expandCache.possible;
}

void Editor::Sheet::toggleArguments(QTextBlock b, int i) {
    if (raw || !b.isValid() || row(b.blockNumber()))
        return;
    index();
    auto &data = BlockView::ensure(b);
    if (data.open(i))
        data.collapse(i);
    else if (!data.expand(i, b.text(), language(b)))
        return;
    resetField();
    closePopup();
    layout->projectionChanged();
    auto c = QTextCursor(b);
    c.setPosition(b.position() + (i < 0 ? leading(b.text()) : data.rows.at(i).begin));
    setTextCursor(c);
    if (i >= 0)
        showField(i);
    refreshGutter();
    viewport()->update();
}

void Editor::Sheet::finishField(bool force) {
    if (isReadOnly())
        return;
    auto item = field();
    if (!item || preediting || (!force && !pending))
        return;
    pending = false;
    auto b = activeBlock;
    auto value = b.text().mid(item->begin, item->end - item->begin);
    if (value.trimmed().isEmpty())
        return;
    index();
    auto updated = language(b).format(value, true, item->precedence);
    if (!updated.error.isEmpty()) {
        if (owner->describe)
            owner->describe(item->hint + "\n" + updated.error);
        return;
    }
    if (updated.text == value)
        return;
    QTextCursor c(b);
    c.setPosition(b.position() + item->begin);
    c.setPosition(b.position() + item->end, QTextCursor::KeepAnchor);
    c.beginEditBlock();
    c.insertText(updated.text);
    c.endEditBlock();
    setTextCursor(c);
}

bool Editor::Sheet::spliceField(int action) {
    if (!field() || isReadOnly())
        return false;
    finishField();
    auto block = activeBlock;
    auto view = BlockView::get(block);
    BlockView::Edit edit;
    if (!view || !view->splice(activeField, action, edit))
        return false;
    resetField();
    auto c = QTextCursor(block);
    c.setPosition(block.position() + edit.begin);
    c.setPosition(block.position() + edit.end, QTextCursor::KeepAnchor);
    c.beginEditBlock();
    if (edit.insert.isEmpty())
        c.removeSelectedText();
    else
        c.insertText(edit.insert);
    c.endEditBlock();
    layout->projectionChanged();
    setTextCursor(c);
    showField(edit.select);
    return true;
}

bool Editor::Sheet::fieldKey(QKeyEvent *e) {
    auto c = textCursor();
    auto b = c.block();
    bool shift = e->modifiers() & Qt::ShiftModifier;
    auto item = field();
    int key = e->key();
    if (!item) {
        if (!shift && !c.hasSelection() && key == Qt::Key_Down && fieldCount(b)) {
            showField(0);
            return true;
        }
        if (!shift && !c.hasSelection() && key == Qt::Key_Up) {
            auto prev = b.previous();
            while (prev.isValid() && !prev.isVisible())
                prev = prev.previous();
            if (prev.isValid() && fieldCount(prev)) {
                finishLine(false);
                setTextCursor(QTextCursor(prev));
                showField(fieldCount(prev) - 1);
                return true;
            }
        }
        return false;
    }
    int position = c.positionInBlock();
    if (key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
        int n = qMax(1, layout->capacity - 1);
        int target = activeField + (key == Qt::Key_PageUp ? -n : n);
        finishField();
        showField(qBound(0, target, fieldCount(b) - 1));
        return true;
    }
    if (key == Qt::Key_Home || key == Qt::Key_End) {
        showField(activeField, key == Qt::Key_Home ? item->begin : item->end, shift);
        return true;
    }
    if (key == Qt::Key_Escape) {
        finishField();
        resetField();
        setTextCursor(QTextCursor(b));
        viewport()->update();
        gutter->update();
        return true;
    }
    if (!c.hasSelection() && ((key == Qt::Key_Backspace && position <= item->begin) ||
                              (key == Qt::Key_Delete && position >= item->end)))
        return true;
    bool left = key == Qt::Key_Left && !c.hasSelection() && position <= item->begin;
    bool right = key == Qt::Key_Right && !c.hasSelection() && position >= item->end;
    if (shift && (left || right))
        return true;
    bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
    if (left || right || enter || key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_Down ||
        key == Qt::Key_Up) {
        if (enter && !shift && item->last && !item->separator.isEmpty() && spliceField(1))
            return true;
        bool previous =
            left || key == Qt::Key_Backtab || key == Qt::Key_Up || (key == Qt::Key_Tab && shift);
        int next = activeField + (previous ? -1 : 1);
        finishField(enter);
        if (enter && shift)
            return true;
        if (next >= 0 && next < fieldCount(b)) {
            showField(next, left ? INT_MAX : -1);
        } else {
            auto target = b;
            if (next >= 0) {
                target = b.next();
                while (target.isValid() && !target.isVisible())
                    target = target.next();
            }
            resetField();
            if (target.isValid())
                setTextCursor(QTextCursor(target));
            else {
                auto pos = QTextCursor(b);
                pos.movePosition(QTextCursor::EndOfBlock);
                setTextCursor(pos);
                if (enter)
                    finishLine(true, true);
            }
            viewport()->update();
            gutter->update();
        }
        return true;
    }
    return false;
}

bool Editor::Sheet::fieldNavigation(QKeyEvent *e) {
    auto item = field();
    if (!item)
        return false;
    auto c = textCursor();
    bool previous =
        e->matches(QKeySequence::MoveToPreviousWord) || e->matches(QKeySequence::SelectPreviousWord);
    bool next = e->matches(QKeySequence::MoveToNextWord) || e->matches(QKeySequence::SelectNextWord);
    bool drop = e->matches(QKeySequence::DeleteEndOfWord);
    bool extend = e->modifiers() & Qt::ShiftModifier;
    bool left = e->key() == Qt::Key_Left;
    bool right = e->key() == Qt::Key_Right;
    if (e->matches(QKeySequence::SelectAll)) {
        showField(activeField, item->begin);
        showField(activeField, item->end, true);
        return true;
    }
    // Word movement and extending a selection must stop at the boundaries
    // of this argument, even when the parent expression is on one line.
    if (!previous && !next && !drop && !((left || right) && extend))
        return false;
    if (drop && !c.hasSelection()) {
        auto end = activeBlock.position() + item->end;
        if (c.position() >= end)
            return true;
        auto start = c.position();
        c.movePosition(QTextCursor::NextWord);
        int stop = qBound(start, c.position(), end);
        c.setPosition(start);
        c.setPosition(stop, QTextCursor::KeepAnchor);
    }
    if (drop) {
        if (!isReadOnly()) {
            c.removeSelectedText();
            setTextCursor(c);
            pending = true;
        }
        return true;
    }
    if (previous || next)
        c.movePosition(previous ? QTextCursor::PreviousWord : QTextCursor::NextWord);
    else
        c.movePosition(left ? QTextCursor::Left : QTextCursor::Right);
    showField(activeField, c.position() - activeBlock.position(), extend);
    return true;
}
} // namespace e::ide
