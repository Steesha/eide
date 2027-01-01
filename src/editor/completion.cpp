#include "editor/sheet.hpp"
#include "native_source.hpp"

namespace e::ide {
using namespace table;

void Editor::Sheet::closePopup() {
    delay.stop();
    popup->hide();
    tip->hide();
    picking = manual = false;
}

void Editor::Sheet::focusOutEvent(QFocusEvent *e) {
    closePopup();
    QPlainTextEdit::focusOutEvent(e);
}

void Editor::Sheet::showEvent(QShowEvent *e) {
    QPlainTextEdit::showEvent(e);
    measurePage();
    // The sheet positions its first cell before the tab has a usable
    // viewport. Qt can keep that temporary offset when the tab opens.
    if (!e->spontaneous())
        alignLeft();
}

void Editor::Sheet::alignLeft() {
    if (!raw)
        horizontalScrollBar()->setValue(horizontalScrollBar()->minimum());
}

void Editor::Sheet::hideEvent(QHideEvent *e) {
    closePopup();
    QPlainTextEdit::hideEvent(e);
}

void Editor::Sheet::positionPopup(QWidget *widget, int y) {
    auto cursor = caret();
    QPoint pos = viewport()->mapToGlobal(cursor.bottomLeft() + QPoint(0, 2 + y));
    auto screen = QGuiApplication::screenAt(pos);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    auto bounds = screen->availableGeometry();
    pos.setX(qMax(bounds.left(), qMin(pos.x(), bounds.right() - widget->width())));
    if (pos.y() + widget->height() > bounds.bottom())
        pos.setY(qMax(bounds.top(), viewport()->mapToGlobal(cursor.topLeft()).y() - widget->height() - 2));
    widget->move(pos);
    widget->show();
}

void Editor::Sheet::describe(int i) {
    if (i < 0 || i >= choices.entries.size())
        return;
    auto &entry = choices.entries[i];
    if (owner->describe)
        owner->describe(entry.description());
}

void Editor::Sheet::accept(int index, bool withCall) {
    if (isReadOnly())
        return;
    if (index < 0 || index >= choices.entries.size())
        return;
    auto entry = choices.entries[index];
    closePopup();
    QTextCursor c = textCursor();
    int start = c.block().position();
    c.setPosition(start + choices.start);
    c.setPosition(start + choices.end, QTextCursor::KeepAnchor);
    auto right = c.block().text().mid(choices.end).trimmed();
    auto value = virtualSeparators + entry.name;
    int back = 0;
    if (withCall && entry.callable && !right.startsWith('(') && !right.startsWith("（")) {
        value += " ()";
        if (!entry.args.isEmpty() || entry.variadic || entry.category == "流程控制")
            back = 1;
    } else if (entry.category == "预处理指令" && right.isEmpty() && entry.help != "#else" &&
               entry.help != "#endif")
        value += " ";
    else if (choices.directive && !entry.callable && entry.category == "声明" && right.isEmpty())
        value += " ";
    c.beginEditBlock();
    c.insertText(value);
    c.endEditBlock();
    pending = true;
    if (back)
        c.movePosition(QTextCursor::PreviousCharacter);
    setTextCursor(c);
    if (back)
        complete(false);
}

void Editor::Sheet::selectCandidate(int i) {
    auto item = popup->topLevelItem(qBound(0, i, popup->topLevelItemCount() - 1));
    if (!item)
        return;
    if (!picking) {
        picking = true;
        popup->setStyleSheet("QTreeWidget {background:white; border:1px solid #666; padding:1px;}"
                             "QTreeWidget::item {height:15px;}"
                             "QTreeWidget::item:selected {color:white; background:#0078d7;}");
    }
    popup->setCurrentItem(item);
    popup->scrollToItem(item);
    describe(popup->indexOfTopLevelItem(item));
}

bool Editor::Sheet::popupKey(QKeyEvent *e) {
    // A fast typist may press the selection key before the queued
    // completion refresh. Resolve the current token, never the old list.
    if (delay.isActive() && !raw &&
        !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) {
        switch (e->key()) {
            case Qt::Key_Space:
            case Qt::Key_Tab:
            case Qt::Key_Up:
            case Qt::Key_Down:
            case Qt::Key_PageUp:
            case Qt::Key_PageDown:
                complete(false);
                break;
        }
    }
    if (e->key() == Qt::Key_Escape && (popup->isVisible() || tip->isVisible())) {
        closePopup();
        return true;
    }
    if (!popup->isVisible())
        return false;
    int i = popup->indexOfTopLevelItem(popup->currentItem());
    switch (e->key()) {
        case Qt::Key_Tab:
            if (manual || picking || raw)
                accept(i, manual || raw);
            else
                selectCandidate(i);
            return true;
        case Qt::Key_Space:
            if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))
                return false;
            accept(i);
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (e->modifiers() & Qt::ShiftModifier)
                return false;
            if (!manual && !picking && !raw)
                return false;
            accept(i, manual || raw);
            return true;
        case Qt::Key_Up:
            --i;
            break;
        case Qt::Key_Down:
            ++i;
            break;
        case Qt::Key_PageUp:
            i -= 8;
            break;
        case Qt::Key_PageDown:
            i += 8;
            break;
        default:
            return false;
    }
    i = qBound(0, i, popup->topLevelItemCount() - 1);
    selectCandidate(i);
    return true;
}

void Editor::Sheet::index() {
    if (!highlight->native && symbols && indexDirty) {
        indexDirty = false;
        if (symbols->update(owner->file, toPlainText())) {
            QScopedValueRollback<bool> guard(adjusting, true);
            highlight->rehighlight();
            viewport()->update();
        }
        expandCache.block = -1;
    }
}

void Editor::Sheet::complete(bool force) {
    closePopup();
    if (isReadOnly() || !symbols || preediting || textCursor().hasSelection() ||
        (!force && !settings().automatic))
        return;
    index();
    auto c = textCursor();
    auto text = c.block().text();
    auto cursor = c.positionInBlock();
    virtualSeparators.clear();
    if (auto r = row(c.blockNumber())) {
        auto column = columnAt(*r, c);
        const auto &cell = r->columns.at(column);
        if (cell.check)
            return;
        if (cell.missing) {
            auto l = splitLine(text, 1, owner->file);
            int count = cell.field - l.fields.size() + 1;
            virtualSeparators = Str(", ").repeated(qMax(0, count));
            text.insert(cell.end, virtualSeparators);
            cursor = cell.end + virtualSeparators.size();
        }
    }
    if (auto arg = field()) {
        auto value = text.mid(arg->begin, arg->end - arg->begin);
        choices = symbols->lookup(owner->file, c.blockNumber() + 1, value, cursor - arg->begin, force);
        choices.start += arg->begin;
        choices.end += arg->begin;
        virtualSeparators = arg->prefix;
        if (choices.signature.isEmpty() && owner->describe)
            owner->describe(arg->hint);
    } else
        choices = symbols->lookup(owner->file, c.blockNumber() + 1, text, cursor, force);
    if (!field() && !virtualSeparators.isEmpty()) {
        choices.start -= virtualSeparators.size();
        choices.end -= virtualSeparators.size();
    }
    if (choices.entries.isEmpty() && choices.signature.isEmpty())
        return;
    if (!choices.signature.isEmpty()) {
        tip->setText(choices.signature);
        tip->setWordWrap(false);
        tip->adjustSize();
        if (tip->width() > 600) {
            tip->setWordWrap(true);
            tip->resize(560, tip->heightForWidth(560));
        }
        positionPopup(tip, 0);
        if (owner->describe)
            owner->describe(choices.signature +
                            (choices.parameterHelp.isEmpty() ? Str{} : "\n" + choices.parameterHelp));
    }
    if (!choices.entries.isEmpty()) {
        popup->setUpdatesEnabled(false);
        popup->clear();
        manual = force;
        popup->setStyleSheet("QTreeWidget {background:white; border:1px solid #666; padding:1px;}"
                             "QTreeWidget::item {height:15px;}"
                             "QTreeWidget::item:selected {color:black; background:#efefef;}");
        int width = 222;
        for (auto &entry : choices.entries) {
            auto item = new QTreeWidgetItem(popup, {entry.name});
            item->setIcon(0, art().completion(entry));
            width = qMax(width, fontMetrics().horizontalAdvance(entry.name) + 46);
        }
        popup->resize(qMin(420, width), 15 * 11 + 4);
        popup->setCurrentItem(popup->topLevelItem(0));
        popup->scrollToTop();
        popup->setUpdatesEnabled(true);
        if (force)
            selectCandidate(0);
        popupPointer = QCursor::pos();
        positionPopup(popup, tip->isVisible() ? tip->height() : 0);
        describe(0);
    }
}
} // namespace e::ide
