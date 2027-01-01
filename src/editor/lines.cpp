#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

void Editor::Sheet::indentSelection(bool outdent) {
    auto c = textCursor();
    auto first = document()->findBlock(c.selectionStart());
    int n = document()->findBlock(c.selectionEnd() - 1).blockNumber();
    c.beginEditBlock();
    for (auto b = first; b.isValid() && b.blockNumber() <= n; b = b.next()) {
        if (!b.isVisible() || row(b.blockNumber()))
            continue;
        c.setPosition(b.position());
        if (!outdent)
            c.insertText("    ");
        else {
            auto text = b.text();
            int count = 0;
            if (text.startsWith('\t'))
                count = 1;
            else
                while (count < 4 && count < text.size() && text[count] == ' ')
                    ++count;
            c.setPosition(b.position() + count, QTextCursor::KeepAnchor);
            c.removeSelectedText();
        }
    }
    c.endEditBlock();
    c.setPosition(first.position());
    c.setPosition(document()->findBlockByNumber(n).position(), QTextCursor::KeepAnchor);
    c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    setTextCursor(c);
}

void Editor::Sheet::finishLine(bool newline, bool explicitRequest) {
    if (isReadOnly())
        return;
    if (field()) {
        finishField(explicitRequest);
        return;
    }
    auto c = textCursor();
    if (preediting || (!pending && !newline && !explicitRequest))
        return;
    pending = false;
    if (c.hasSelection())
        return;
    if (row(c.blockNumber())) {
        finishCell();
        return;
    }
    auto block = c.block();
    auto original = block.text();
    auto indent = original.left(leading(original));
    bool atEnd = c.atBlockEnd();
    if (newline && !atEnd && !original.mid(c.positionInBlock()).trimmed().isEmpty() &&
        original.mid(c.positionInBlock()) != ")") {
        c.beginEditBlock();
        c.insertText("\n" + indent.left(qMin(indent.size(), c.positionInBlock())));
        c.endEditBlock();
        setTextCursor(c);
        return;
    }
    closePopup();
    FormattedLine edited{original, {}, {}};
    if (!raw) {
        index();
        edited = language(block).format(original);
        if (!edited.error.isEmpty() && (settings().syntax || explicitRequest) && owner->describe)
            owner->describe("语法提示    " + edited.error);
    }
    int n = block.blockNumber();
    auto tag = edited.tag;
    auto close = EditLanguage::closing(tag);
    bool conditional = !raw && n < rows.size() && rows[n].tag.startsWith('#');
    if (conditional) {
        tag = rows[n].tag;
        if (conditionalStart(tag) && newline) {
            auto text = original.trimmed();
            auto head = Lexer(text).next();
            auto arg = Lexer(text.mid(head.length).trimmed()).next();
            if (!arg.trivia() && arg.kind != TokenKind::End) {
                auto chinese = head.raw.contains("如果");
                close = text.left(1) + (chinese ? "如果结束" : "endif");
            }
        }
    }
    bool opening = !close.isEmpty();
    bool paired = opening && n < rows.size() && rows[n].tag == tag && rows[n].finish > n;
    bool addExit = !block.next().isValid() || !block.next().text().trimmed().isEmpty();
    if (!raw && n < rows.size() && edited.error.isEmpty() && !original.trimmed().isEmpty()) {
        int levels = rows[n].depth;
        if ((tag == "否则" || tag == "默认" || tag == "判断" || tag.endsWith("尾") ||
             tag.endsWith("结束")) &&
            rows[n].tag != tag)
            levels = qMax(0, levels - 1);
        if (levels || !tag.isEmpty()) {
            indent = Str(4 * levels, ' ');
            edited.text = indent + edited.text.mid(leading(edited.text));
        }
    }
    int oldPos = c.positionInBlock();
    if (!newline && edited.text == original && (!opening || paired))
        return;
    c.beginEditBlock();
    if (edited.text != original) {
        c.setPosition(block.position());
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        c.insertText(edited.text);
    } else
        c.movePosition(QTextCursor::EndOfBlock);
    int position = block.position() + (atEnd ? edited.text.size() : qMin(oldPos, edited.text.size()));
    if (opening && !paired) {
        const Str child = indent + "    ";
        c.insertText("\n" + child);
        if (newline)
            position = c.position();
        if (tag == "如果" || tag == "判断开始")
            c.insertText("\n" + indent + (tag == "如果" ? ".否则" : ".默认") + "\n" + child);
        c.insertText("\n" + indent + (conditional ? Str{} : Str(".")) + close +
                     (close.endsWith("尾") ? " ()" : ""));
        if (addExit)
            c.insertText("\n" + indent);
    } else if (newline) {
        if (opening || conditionalBranch(tag) || tag == "否则" || tag == "默认" || tag == "判断")
            indent += "    ";
        if (!raw && original.trimmed().isEmpty() && n < rows.size() && rows[n].depth > 0)
            indent = Str(rows[n].depth * 4, ' ');
        c.insertText("\n" + indent);
        position = c.position();
    }
    c.endEditBlock();
    c.setPosition(position);
    setTextCursor(c);
    ensureCursorVisible();
}
} // namespace e::ide
