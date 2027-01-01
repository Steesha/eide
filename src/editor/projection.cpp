#include "editor/sheet.hpp"
#include "native_source.hpp"

namespace e::ide {
using namespace table;

void Editor::Sheet::selectionRanges() {
    for (const auto &span : selections) {
        int first = span.first.blockNumber(), last = span.second.blockNumber();
        if (first < 0 || first >= last || last >= rows.size() || !rows[first].tag.isEmpty())
            continue;
        auto text = span.first.block().text().mid(rows[first].leading);
        if (!text.startsWith('\'') && !text.startsWith("’") && !text.startsWith("＇"))
            continue;
        // A new declaration inside the former selection ends its scope.
        for (int n = first + 1; n <= last; ++n) {
            if (!rows[n].columns.isEmpty() || !lifecycleName(rows[n].tag).isEmpty()) {
                last = n - 1;
                break;
            }
        }
        if (last > first)
            rows[first].finish = last;
    }
}

void Editor::Sheet::updateVisibility() {
    int last = -1, previous = -1, alternative = -1;
    for (auto b = document()->firstBlock(); b.isValid(); b = b.next()) {
        int index = b.blockNumber();
        if (index >= rows.size())
            break;
        auto &r = rows[index];
        auto view = BlockView::get(b);
        r.folded = view && view->folded && r.finish > index;
        if (view && !r.folded)
            view->folded = false;
        bool show = raw || (!r.hidden && !r.marker && index > last);
        r.firstJoin = r.join = r.otherwise = r.lastBody = -1;
        // Attach connectors to visible blocks, including a collapsed
        // inner statement that is the last line of an outer arm.
        if (!raw && !r.hidden && index > last) {
            if (r.parent >= 0 && r.branch) {
                auto &head = rows[r.parent];
                if (previous >= r.parent) {
                    if (head.firstJoin < 0)
                        head.firstJoin = previous;
                    rows[previous].join = r.parent;
                }
                if (r.tag != "判断")
                    alternative = r.parent;
            }
            if (r.marker && r.ending && previous >= r.parent) {
                rows[r.parent].lastBody = previous;
                if (alternative == r.parent)
                    alternative = -1;
            }
            if (show) {
                if (alternative >= 0)
                    rows[alternative].otherwise = index;
                alternative = -1;
                previous = index;
            }
        }
        if (show && r.folded)
            last = r.finish;
        if (show == b.isVisible())
            continue;
        b.setVisible(show);
        b.setLineCount(show ? 1 : 0);
    }
    layout->projectionChanged();
}

void Editor::Sheet::reveal(int line) {
    if (raw || line < 0 || line >= rows.size())
        return;
    bool changed = false;
    for (int i = 0; i < line; ++i)
        if (rows[i].folded && rows[i].finish >= line) {
            BlockView::ensure(document()->findBlockByNumber(i)).folded = false;
            changed = true;
        }
    if (changed)
        updateVisibility();
}

void Editor::Sheet::rebuild(int start, int count) {
    if (adjusting)
        return;
    QScopedValueRollback<bool> guard(adjusting, true);
    auto doc = document();
    int end = doc->blockCount();
    int delta = end - rows.size();
    if (highlight->native) {
        rows.resize(end);
        refreshGutter();
        viewport()->update();
        return;
    }
    // Editing just the expression on an existing line changes neither
    // declarations nor scope, folding, line numbers or table widths.
    if (!delta && count == 1 && start >= 0 && start < rows.size()) {
        auto b = doc->findBlockByNumber(start);
        auto &previous = rows[start];
        const auto value = b.text();
        int first = leading(value);
        bool hash = first < value.size() && (value[first] == '#' || value[first] == QChar(0xff03));
        if (hash || (symbols && symbols->conditional(owner->file)))
            indexDirty = true;
        if (!hash && previous.tag.isEmpty() && previous.finish < 0 && previous.columns.isEmpty() &&
            !previous.disabled &&
            (first == value.size() || (value.at(first) != '.' && value.at(first) != QChar(0xff0e)))) {
            previous.leading = first;
            if (auto view = BlockView::get(b)) {
                const int before = fieldCount(b);
                if (!view->update(b == activeBlock ? activeField : -1, value, restoring) &&
                    b == activeBlock)
                    resetField();
                if (fieldCount(b) != before)
                    layout->projectionChanged();
            }
            viewport()->update();
            gutter->update();
            return;
        }
    }
    indexDirty = true;
    expandCache.block = -1;
    if (count < 0) {
        rows.clear();
        rows.resize(end);
    } else {
        start = qBound(0, start, end - 1);
        if (delta > 0)
            rows.insert(qMin(start, rows.size()), delta, Row{});
        else if (delta < 0)
            rows.remove(start, -delta);
        end = qMin(end, start + count + 1);
    }
    auto b = doc->findBlockByNumber(start);
    bool conditionChanged = (count < 0 || delta) && symbols && symbols->conditional(owner->file);
    for (int i = start; i < end && b.isValid(); ++i, b = b.next()) {
        Row r;
        Line l;
        auto line = b.text();
        if (rows[i].tag.startsWith('#'))
            conditionChanged = true;
        if (auto view = BlockView::get(b)) {
            if (!view->update(b == activeBlock ? activeField : -1, line, restoring) && b == activeBlock) {
                activeBlock = {};
                activeField = -1;
            }
        }
        if (declarationRow(line, l))
            r = tableRow(l, line, fontMetrics());
        r.tag = l.directive;
        r.leading = leading(line);
        if (r.leading < line.size() && (line[r.leading] == '#' || line[r.leading] == QChar(0xff03))) {
            auto head = Lexer(line.mid(r.leading)).next();
            if (head.kind == TokenKind::Preprocessor) {
                r.tag = head.spelling;
                conditionChanged = true;
            }
        }
        if (r.tag == "禁用") {
            r.disabled = true;
            r.leading = qMin(line.size(), r.leading + 3);
            while (r.leading < line.size() && line[r.leading].isSpace())
                ++r.leading;
            auto token = Lexer(line.mid(r.leading)).next();
            r.tag = token.kind == TokenKind::Directive ? token.spelling.mid(1) : Str{};
        }
        r.plainEnd = r.tag.endsWith("结束") && l.comment.isEmpty() && l.fields.value(0).isEmpty();
        r.marker = (r.plainEnd || ((r.tag == "默认" || r.tag == "否则") && l.comment.isEmpty())) &&
                   EditLanguage::flow(r.tag);
        rows[i] = std::move(r);
    }
    // A changed condition affects distant declarations, line eligibility
    // and fold ranges immediately, even before the next completion timer.
    if (conditionChanged)
        index();
    projectRows();
}

void Editor::Sheet::projectRows() {
    const auto metrics =
        table::arrange(rows, *document(), fontMetrics(), symbols, owner->file, columnBlock);
    if (metrics.resetColumn)
        columnBlock = columnOverride = -1;
    longest = metrics.longest;
    // A long escaped constant affects the width of raw text, not its table.
    layout->tableWidth = metrics.onlyTables ? longest : 0;
    table::assignScopes(rows, symbols, owner->file);
    selectionRanges();
    updateVisibility();
    refreshGutter();
    viewport()->update();
}

void Editor::Sheet::restoreFolds(const QMap<int, int> &ranges) {
    if (raw || ranges.isEmpty())
        return;
    for (auto it = ranges.cbegin(); it != ranges.cend(); ++it) {
        const int start = it.key() - 1, end = it.value() - 1;
        if (start < 0 || start >= rows.size())
            continue;
        auto head = document()->findBlockByNumber(start);
        if (end == -1) {
            if (rows[start].tag != "子程序" || rows[start].finish <= start)
                continue;
        } else {
            if (end <= start || end >= rows.size() || !rows[start].tag.isEmpty())
                continue;
            selections.append(
                qMakePair(QTextCursor(head), QTextCursor(document()->findBlockByNumber(end))));
        }
        BlockView::ensure(head).folded = true;
    }
    selectionRanges();
    updateVisibility();
    refreshGutter();
    viewport()->update();
}

void Editor::Sheet::toggleFold(int index) {
    if (raw)
        return;
    const bool fromMargin = index >= 0;
    const int line = fromMargin ? index : textCursor().blockNumber();
    index = line;
    while (index >= 0 && (rows[index].finish < line || rows[index].finish <= index))
        --index;
    if (index < 0)
        return;
    auto header = document()->findBlockByNumber(index);
    if (!rows[index].folded && textCursor().blockNumber() > index &&
        textCursor().blockNumber() <= rows[index].finish)
        setTextCursor(QTextCursor(header));
    BlockView::ensure(header).folded = !rows[index].folded;
    updateVisibility();
    // Scrolling with the mouse need not move the insertion point. A
    // gutter click should not jump back to an offscreen caret.
    if (!fromMargin)
        ensureCursorVisible();
    refreshGutter();
    viewport()->update();
}

void Editor::Sheet::unfoldAll() {
    for (auto b = document()->firstBlock(); b.isValid(); b = b.next())
        if (auto data = BlockView::get(b))
            data->folded = false;
    updateVisibility();
    ensureCursorVisible();
    refreshGutter();
    viewport()->update();
}
} // namespace e::ide
