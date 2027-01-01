#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

void Editor::Sheet::contextMenuEvent(QContextMenuEvent *e) {
    closePopup();
    QMenu menu(this);
    auto item = [&](const Str &text, auto cb) {
        auto action = menu.addAction(text);
        connect(action, &QAction::triggered, this, cb);
        return action;
    };
    auto command = [&](const Str &name, Editor::Action action) {
        auto result = item(name, [this, action] { execute(action); });
        if (isReadOnly() && action != ExpandParameters && action != HighlightWord)
            result->setEnabled(false);
        return result;
    };
    command("新子程序\tCtrl+N", InsertUnit);
    menu.addSeparator();
    item("撤销\tCtrl+Z", [this] { owner->undo(); })->setEnabled(document()->isUndoAvailable());
    item("重做\tCtrl+Y", [this] { owner->redo(); })->setEnabled(document()->isRedoAvailable());
    item("复制\tCtrl+C", [this] { copy(); })->setEnabled(textCursor().hasSelection());
    item("剪切\tCtrl+X", [this] { cut(); })->setEnabled(!isReadOnly() && textCursor().hasSelection());
    item("粘贴\tCtrl+V", [this] { paste(); })->setEnabled(canPaste() && !isReadOnly());
    item("全选\tCtrl+A", [this] { selectAll(); });
    menu.addSeparator();
    command("删除行\tF10", DeleteLine);
    command("插入新行\tIns", InsertLine);
    command("编译当前行\tShift+Enter", CompileLine);
    command("展开或收起参数\tAlt+Enter", ExpandParameters);
    command("插入局部变量\tCtrl+L", InsertLocal);
    menu.addSeparator();
    for (bool convert : {false, true}) {
        auto flow = menu.addMenu(convert ? "转换为" : "加到当前块首尾");
        flow->setEnabled(!isReadOnly());
        for (Str tag :
             {"如果", "如果真", "判断开始", "判断循环首", "循环判断首", "计次循环首", "变量循环首"}) {
            if (tag == "判断循环首")
                flow->addSeparator();
            auto act = flow->addAction(tag == "判断开始" ? "判断" : tag);
            connect(act, &QAction::triggered, this, [this, tag, convert] { owner->wrap(tag, convert); });
        }
    }
    command("插入判断分支", InsertCase);
    menu.addSeparator();
    auto move = menu.addMenu("相对光标移动");
    auto relative = [&](const Str &text, Editor::Action act) {
        connect(move->addAction(text), &QAction::triggered, this, [this, act] { execute(act); });
    };
    relative("到上相关位置\tCtrl+Shift+↑", PreviousRelative);
    relative("到下相关位置\tCtrl+Shift+↓", NextRelative);
    relative("到上一组件\tCtrl+Alt+↑", PreviousMethod);
    relative("到下一组件\tCtrl+Alt+↓", NextMethod);
    item("跳转到定义处\tCtrl+B / Ctrl+单击 / Shift+双击", [this] { definition(); });
    item("跳回先前位置\tCtrl+J", [this] {
        if (owner->goBack)
            owner->goBack();
    });
    item("到对应窗口\tCtrl+U", [this] {
        if (owner->showForm)
            owner->showForm();
    });
    menu.addSeparator();
    item("收缩或展开当前段", [this] { toggleFold(); });
    item("展开所有子程序", [this] { unfoldAll(); });
    command("屏蔽\tCtrl+K", Mask);
    command("解除屏蔽\tCtrl+M", Unmask);
    command(settings().classicShortcuts ? "高亮标记待寻找单词\tCtrl+Q / Alt+双击"
                                        : "高亮标记待寻找单词\tAlt+双击",
            HighlightWord);
    menu.exec(e->globalPos());
}

bool Editor::Sheet::editingShortcut(QKeyEvent *e) {
    bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
    bool shift = e->modifiers() & Qt::ShiftModifier;
    bool alt = e->modifiers() & Qt::AltModifier;
    int k = e->key();
    if (!ctrl && !shift && !alt && k == Qt::Key_Insert) {
        execute(InsertLine);
        return true;
    }
    if (!ctrl && !alt && !shift && k == Qt::Key_F10) {
        execute(DeleteLine);
        return true;
    }
    if (alt && !ctrl && (k == Qt::Key_Return || k == Qt::Key_Enter)) {
        execute(ExpandParameters);
        return true;
    }
    if (!ctrl)
        return false;
    if ((shift || alt) && (k == Qt::Key_Up || k == Qt::Key_Down)) {
        execute(alt ? (k == Qt::Key_Up ? PreviousMethod : NextMethod)
                    : (k == Qt::Key_Up ? PreviousRelative : NextRelative));
        return true;
    }
    if (alt || shift)
        return false;
    switch (k) {
        case Qt::Key_K:
            execute(Mask);
            return true;
        case Qt::Key_M:
            execute(Unmask);
            return true;
        case Qt::Key_B:
            definition();
            return true;
        case Qt::Key_J:
            if (owner->goBack)
                owner->goBack();
            return true;
        case Qt::Key_U:
            if (owner->showForm)
                owner->showForm();
            return true;
        case Qt::Key_N:
            execute(InsertUnit);
            return true;
        case Qt::Key_L:
            execute(InsertLocal);
            return true;
        case Qt::Key_G:
            execute(InsertGlobal);
            return true;
        case Qt::Key_Q:
            execute(HighlightWord);
            return true;
        case Qt::Key_Backspace:
            execute(LastEdit);
            return true;
        default:
            return false;
    }
}

void Editor::Sheet::keyPressEvent(QKeyEvent *e) {
    if (editingShortcut(e))
        return;
    if (isReadOnly()) {
        if (e->key() == Qt::Key_F12) {
            definition();
            return;
        }
        if (field() && fieldNavigation(e))
            return;
        return QPlainTextEdit::keyPressEvent(e);
    }
    if (popupKey(e))
        return;
    bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
    if (ctrl && e->key() == Qt::Key_Space) {
        complete(true);
        return;
    }
    if (e->key() == Qt::Key_F12) {
        definition();
        return;
    }
    closePopup();
    if (!ctrl && fieldKey(e))
        return;
    if (field() && fieldNavigation(e))
        return;
    if (e->matches(QKeySequence::Undo) || e->matches(QKeySequence::Redo)) {
        historyStep(e->matches(QKeySequence::Redo));
        return;
    }
    if ((e->key() == Qt::Key_Up || e->key() == Qt::Key_Down || e->key() == Qt::Key_PageUp ||
         e->key() == Qt::Key_PageDown) &&
        !(e->modifiers() & Qt::ShiftModifier))
        finishLine(false);
    if (!ctrl && tableKey(e))
        return;
    auto c = textCursor();
    if (!raw && !ctrl && !field() && !row(c.blockNumber())) {
        int initial = leading(c.block().text());
        if (e->key() == Qt::Key_Home && initial && c.positionInBlock() != initial) {
            c.setPosition(c.block().position() + initial, (e->modifiers() & Qt::ShiftModifier)
                                                              ? QTextCursor::KeepAnchor
                                                              : QTextCursor::MoveAnchor);
            setTextCursor(c);
            return;
        }
        if (!c.hasSelection() && ((e->key() == Qt::Key_Backspace && c.atBlockStart() &&
                                   c.block().previous().isValid() && !c.block().previous().isVisible()) ||
                                  (e->key() == Qt::Key_Delete && c.atBlockEnd() &&
                                   c.block().next().isValid() && !c.block().next().isVisible())))
            return;
    }
    if (!ctrl && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !c.hasSelection()) {
        finishLine(!(e->modifiers() & Qt::ShiftModifier), true);
        return;
    }
    if (e->key() == Qt::Key_Tab || e->key() == Qt::Key_Backtab) {
        bool back = e->key() == Qt::Key_Backtab || (e->modifiers() & Qt::ShiftModifier);
        if (c.hasSelection())
            indentSelection(back);
        else if (back) {
            int count = 0;
            while (count < 4 && c.positionInBlock() > count &&
                   c.block().text().at(c.positionInBlock() - count - 1) == ' ')
                ++count;
            c.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor, count);
            c.removeSelectedText();
        } else
            c.insertText(Str(4 - c.positionInBlock() % 4, ' '));
        return;
    }
    auto input = e->text();
    if (!ctrl && !c.hasSelection() && !input.isEmpty() && Str(")）]］}｝”").contains(input) &&
        c.block().text().mid(c.positionInBlock(), 1) == input) {
        c.movePosition(QTextCursor::Right);
        setTextCursor(c);
        return;
    }
    bool edit = !ctrl && (field() || row(c.blockNumber())) && !c.hasSelection() && !input.isEmpty() &&
                input.front().isPrint();
    if (edit) {
        c.beginEditBlock();
        prepareColumn(input);
    }
    QPlainTextEdit::keyPressEvent(e);
    if (edit)
        c.endEditBlock();
    if (field())
        ensureFieldVisible();
    else
        ensureImportVisible();
    if (!ctrl && (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Delete ||
                  (!input.isEmpty() && input.front().isPrint()))) {
        pending = true;
        delay.start();
    }
}

void Editor::Sheet::execute(Editor::Action action) {
    auto c = textCursor();
    auto b = c.block();
    closePopup();
    if (action == CompileLine) {
        finishLine(false, true);
        return;
    }
    if (action == ExpandParameters) {
        finishLine(false);
        if (row(b.blockNumber()))
            toggleFold();
        else
            toggleArguments(b, field() ? activeField : -1);
        return;
    }
    if (action == SwitchBookmark) {
        for (int i = 0; i < bookmarks.size(); ++i)
            if (bookmarks[i].block() == b) {
                bookmarks.remove(i);
                gutter->update();
                return;
            }
        bookmarks.append(QTextCursor(b));
        gutter->update();
        return;
    }
    if (action == HighlightWord) {
        highlightWord(owner->currentWord());
        return;
    }
    if (action == LastEdit) {
        if (!lastEdit.isNull()) {
            go(lastEdit.blockNumber() + 1);
            setTextCursor(lastEdit);
            ensureCursorVisible();
        }
        return;
    }
    if (action == NextBookmark || action == PreviousBookmark || action == NextMethod ||
        action == PreviousMethod || action == NextRelative || action == PreviousRelative) {
        int direction = action == NextBookmark || action == NextMethod || action == NextRelative ? 1 : -1;
        int at = b.blockNumber();
        for (int step = 1; step <= rows.size(); ++step) {
            int i = (at + direction * step + rows.size()) % rows.size();
            const auto &r = rows[i];
            bool hit = false;
            if (action == NextBookmark || action == PreviousBookmark) {
                for (auto &mark : bookmarks)
                    if (mark.blockNumber() == i) {
                        hit = true;
                        break;
                    }
            } else if (action == NextMethod || action == PreviousMethod)
                hit = r.tag == "子程序" || !lifecycleName(r.tag).isEmpty();
            else {
                int depth = rows[at].depth;
                if (!rows[at].ending && !rows[at].branch && rows[at].finish < 0)
                    --depth;
                hit = EditLanguage::flow(r.tag) && r.depth == depth;
                if (r.tag == "子程序" || !lifecycleName(r.tag).isEmpty() || r.depth < depth)
                    break;
            }
            if (hit) {
                if (owner->beforeNavigate)
                    owner->beforeNavigate();
                go(i + 1);
                return;
            }
        }
        return;
    }
    if (isReadOnly())
        return;
    if (action == DeleteLine) {
        if (auto r = row(b.blockNumber()); r && r->dll()) {
            int col = columnAt(*r, c);
            const auto &span = r->columns[col];
            if (r->subrow(col) && (!c.hasSelection() || (c.selectionStart() >= b.position() + span.begin &&
                                                         c.selectionEnd() <= b.position() + span.end))) {
                c.setPosition(b.position() + span.begin);
                c.setPosition(b.position() + span.end, QTextCursor::KeepAnchor);
                c.removeSelectedText();
                locate(b.blockNumber(), col);
                return;
            }
        }
    }
    if (action == InsertLine && field()) {
        spliceField(-1);
        return;
    }
    if (action == DeleteLine && field()) {
        if (!field()->separator.isEmpty() && spliceField(0))
            return;
        if (!field())
            return;
        auto value = *field();
        c.setPosition(b.position() + value.begin);
        c.setPosition(b.position() + value.end, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        setTextCursor(c);
        pending = true;
        return;
    }
    if (action != DeleteLine)
        finishLine(false);
    pending = false;
    resetField();
    owner->editRows(action);
}
} // namespace e::ide
