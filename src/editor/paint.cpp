#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

template <class F> void Editor::Sheet::marksIn(const Str &text, F paint) const {
    if (highlighted.isEmpty())
        return;
    int at = 0;
    while ((at = text.indexOf(highlighted, at, Qt::CaseInsensitive)) >= 0) {
        paint(at, highlighted.size());
        at += highlighted.size();
    }
}

void Editor::Sheet::paintText(QPainter &p, const Str &value, int x, const QRect &rect, int begin) {
    auto c = textCursor();
    QTextLayout text(value, font());
    int offset = qBound(0, c.position() - begin, value.size());
    if (begin >= 0 && preediting)
        text.setPreeditArea(offset, composing);
    text.setFormats(formatsFor(value, symbols));
    text.beginLayout();
    auto line = text.createLine();
    line.setLineWidth(1e7);
    text.endLayout();
    QVector<QTextLayout::FormatRange> selected;
    marksIn(value, [&](int start, int length) {
        QTextCharFormat mark;
        mark.setBackground(QColor("#fff07a"));
        selected.append({start, length, mark});
    });
    if (begin >= 0 && c.hasSelection()) {
        int start = qBound(0, c.selectionStart() - begin, value.size()),
            end = qBound(start, c.selectionEnd() - begin, value.size());
        QTextCharFormat ink;
        ink.setForeground(Qt::white);
        ink.setBackground(QColor("#000080"));
        selected.append({start, end - start, ink});
    }
    QPointF pos(x, rect.top() + qFloor((rect.height() - line.height()) / 2.));
    p.setPen(Qt::black);
    text.draw(&p, pos, selected);
    if (begin >= 0 && hasFocus() && !c.hasSelection()) {
        if (preediting) {
            int y = rect.bottom() - 1;
            p.drawLine(x + qRound(line.cursorToX(offset)), y,
                       x + qRound(line.cursorToX(offset + composing.size())), y);
            offset += compositionCursor;
        }
        p.fillRect(x + qRound(line.cursorToX(offset)), rect.top() + 1, 2, rect.height() - 2, Qt::black);
    }
}

void Editor::Sheet::paintFields(QPainter &p, QTextBlock b) {
    auto data = BlockView::get(b);
    if (!data || data->rows.isEmpty())
        return;
    p.save();
    auto source = b.text();
    int active = field() && activeBlock == b ? activeField : -1;
    if (active >= 0) {
        auto main = statementArea(b);
        p.fillRect(main, Qt::white);
        auto &r = rows.at(b.blockNumber());
        int first = r.leading;
        if (EditLanguage::flow(r.tag))
            ++first;
        auto offset = b.layout()->lineAt(0).cursorToX(first);
        auto code = source.mid(first);
        paintText(p, code, main.left() + qRound(offset), main);
    }
    auto gray = QColor("#888888");
    for (int i = firstArgument(b), end = pastArguments(b); i < end; ++i) {
        auto &item = data->rows.at(i);
        auto r = fieldRect(b, i);
        if (r.top() > viewport()->height())
            break;
        if (r.bottom() < 0)
            continue;
        auto x = fieldLeft(b, item);
        auto y = r.center().y();
        int base = r.top() + (r.height() - fontMetrics().height()) / 2 + fontMetrics().ascent();
        p.setPen(settings().argumentLines ? QPen(gray, 1, Qt::DashLine) : QPen(Qt::NoPen));
        for (int j = i; j >= 0; j = data->rows[j].parent) {
            auto &level = data->rows.at(j);
            int pos = fieldLeft(b, level) - 14;
            if (j == i || !level.last)
                p.drawLine(pos, r.top(), pos, level.last ? y : r.bottom());
        }
        p.drawLine(x - 14, y, x - 3, y);
        if (i == item.parent + 1 && settings().argumentLines) {
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(gray);
            p.drawPolygon(QPolygon(
                {QPoint(x - 18, r.top() + 2), QPoint(x - 10, r.top() + 2), QPoint(x - 14, r.top() - 2)}));
            p.restore();
        }
        p.setPen(Qt::black);
        p.drawText(x, base, fieldLabel(item));
        paintText(p, source.mid(item.begin, item.end - item.begin), valueLeft(b, item), r,
                  i == active ? b.position() + item.begin : -1);
    }
    p.restore();
}

bool Editor::Sheet::marginFold(const Row &r, int i) {
    return r.finish > i && (r.tag.isEmpty() || !r.columns.isEmpty() || conditionalStart(r.tag) ||
                            !lifecycleName(r.tag).isEmpty());
}

void Editor::Sheet::paintSide(QPainter &p) {
    p.fillRect(gutter->rect(), Qt::white);
    p.fillRect(0, 0, 19, gutter->height(), QColor("#ececec"));
    p.setFont(font());
    auto c = textCursor();
    auto marks = breakpoints();
    auto conditional = breakpointConditions();
    for (auto b = firstVisibleBlock(); b.isValid(); b = b.next()) {
        if (!b.isVisible())
            continue;
        auto a = area(b);
        if (a.top() > viewport()->height())
            break;
        int i = b.blockNumber();
        if (i < 0 || i >= rows.size())
            break;
        auto &r = rows[i];
        if (r.hidden && !raw)
            continue;
        auto number = raw ? i + 1 : r.number;
        if (number <= 0)
            continue;
        auto h = raw || r.columns.isEmpty() ? statementArea(b).height() : layout->rowHeight;
        int extra = raw ? 0 : r.extraRows();
        auto y = r.columns.isEmpty() || raw ? a.top() : a.bottom() - (1 + 2 * extra) * h + 1;
        if (extra)
            y -= importOffset(b);
        p.setPen(QColor("#000080"));
        if (settings().lineNumbers)
            for (int j = 0; j <= extra; ++j)
                p.drawText(QRect(0, y + 2 * h * j, margin - 27, h), Qt::AlignRight | Qt::AlignVCenter,
                           QString::number(number + j));
        for (const auto &mark : bookmarks)
            if (mark.block() == b) {
                p.save();
                p.setPen(QColor("#003080"));
                p.setBrush(QColor("#84c8ff"));
                p.drawPolygon(QPolygon(
                    {{20, y + 3}, {28, y + 3}, {28, y + h - 3}, {24, y + h - 6}, {20, y + h - 3}}));
                p.restore();
                break;
            }
        bool current = c.blockNumber() == i;
        int target = current && field() ? activeField : -1;
        bool showTarget = target < 0 || (target >= firstArgument(b) && target < pastArguments(b));
        auto mark = target < 0 ? y + h / 2 : fieldRect(b, target).center().y();
        bool fold = marginFold(r, i);
        if (!raw && showTarget && ((fold && (current || r.folded)) || (current && canExpand(b, target)))) {
            auto pt = QPoint(margin - 16, mark);
            auto data = BlockView::get(b);
            p.drawLine(pt - QPoint(4, 0), pt + QPoint(4, 0));
            if (fold ? r.folded : (!data || !data->open(target)))
                p.drawLine(pt - QPoint(0, 4), pt + QPoint(0, 4));
        }
        if (!raw && r.finish > i && !fold && r.folded) {
            p.drawText(QRect(20, y, 13, h), Qt::AlignCenter, "+");
        }
        if (auto view = BlockView::get(b); !raw && view) {
            int first = firstArgument(b), end = pastArguments(b);
            if (first > 0)
                p.drawText(QRect(27, fieldRect(b, first).top(), margin - 53, layout->argumentHeight),
                           Qt::AlignCenter, "▲");
            if (end < view->rows.size())
                p.drawText(QRect(27, fieldRect(b, end - 1).top(), margin - 53, layout->argumentHeight),
                           Qt::AlignCenter, "▼");
            auto code = b.text();
            for (int j = first; j < end; ++j) {
                const auto &item = view->rows.at(j);
                auto value = code.mid(item.begin, item.end - item.begin);
                if (valueLeft(b, item) + fontMetrics().horizontalAdvance(value) <= viewport()->width())
                    continue;
                auto center = fieldRect(b, j).center().y();
                p.save();
                p.setBrush(QColor("#000080"));
                p.setPen(Qt::NoPen);
                for (int x : {margin - 10, margin - 6})
                    p.drawPolygon(QPolygon({{x, center - 2}, {x + 3, center}, {x, center + 2}}));
                p.restore();
            }
        }
        if (marks.contains(i + 1)) {
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            const bool enabled = !inactive(b);
            p.setPen(enabled ? QColor("#781014") : QColor("#888888"));
            p.setBrush(enabled ? QColor("#d62a27") : QColor("#efefef"));
            p.drawEllipse(QPoint(9, y + h / 2), 6, 6);
            if (conditional.contains(i + 1)) {
                p.setBrush(Qt::white);
                p.drawEllipse(QPoint(9, y + h / 2), 3, 3);
            }
            p.restore();
        }
        if (i + 1 == executionLine) {
            p.save();
            p.setPen(QColor("#463000"));
            p.setBrush(QColor("#ffde24"));
            p.translate(1, y + h / 2);
            p.drawPolygon(QPolygon({{0, -3}, {8, -3}, {8, -7}, {16, 0}, {8, 7}, {8, 3}, {0, 3}}));
            p.restore();
        } else if (showTarget && i == c.blockNumber() && hasFocus() && !marks.contains(i + 1)) {
            if (extra)
                mark += r.subrow(columnAt(r, c)) * 2 * h;
            int ix = target >= 0 || !r.columns.isEmpty() ? 0 : r.ending ? 6 : r.finish > i ? 2 : 1;
            auto icon = art().strip(230, ix);
            if (icon.isNull())
                p.drawText(QRect(1, mark - 8, 17, 16), Qt::AlignCenter, "↓");
            else
                icon.paint(&p, QRect(2, mark - 7, 16, 14));
        }
    }
}

void Editor::Sheet::clickGutter(QPoint point) {
    auto b = blockAt(point.y());
    auto cursor = QTextCursor(b);
    int i = cursor.blockNumber();
    if (i < 0 || i >= rows.size())
        return;
    setFocus();
    if (point.x() < 19) {
        toggleBreakpoint(i + 1);
        return;
    }
    int part = fieldAtPoint(b, point.y());
    if (part >= 0 && point.x() >= 27 && point.x() < margin - 25 && fieldCount(b) > layout->capacity) {
        if (part == firstArgument(b) && scrollArguments(b, -qMax(1, layout->capacity - 1)))
            return;
        if (part == pastArguments(b) - 1 && scrollArguments(b, qMax(1, layout->capacity - 1)))
            return;
    }
    if (pending)
        finishLine(false);
    if (!b.isValid())
        return;
    i = b.blockNumber();
    if (i < 0 || i >= rows.size())
        return;
    if (!raw && point.x() >= margin - 25) {
        if (marginFold(rows[i], i)) {
            toggleFold(i);
            return;
        }
        toggleArguments(b, part);
        return;
    }
    if (!raw && point.x() < 34 && rows[i].finish > i) {
        toggleFold(i);
        return;
    }
    resetField();
    cursor.movePosition(QTextCursor::StartOfBlock);
    if (!cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor))
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    setTextCursor(cursor);
}

void Editor::Sheet::paintFlow(QPainter &p, QTextBlock block, const Row &r) {
    auto bounds = area(block);
    auto center = statementArea(block).center().y();
    p.save();
    if (r.disabled) {
        p.setPen(QColor("#008000"));
        p.drawText(bounds.left() + textLeft(block) - 12, center + fontMetrics().ascent() / 2, "'");
    }
    if (!settings().flowLines) {
        p.restore();
        return;
    }
    const QColor ink("#808080");
    QPen dash(ink, 1, Qt::CustomDashLine, Qt::FlatCap);
    dash.setDashPattern({3, 3});
    const int index = block.blockNumber(), left = bounds.left() + 4;
    const int top = bounds.top(), end = bounds.bottom() + 1;
    auto vertical = [&](int x, int from, int to) {
        if (to <= from)
            return;
        dash.setDashOffset((from % 6 + 6) % 6);
        p.setPen(dash);
        p.drawLine(x, from, x, to);
    };
    auto horizontal = [&](int x, int y, bool arrow, int length = 15) {
        dash.setDashOffset(0);
        p.setPen(dash);
        p.drawLine(x, y, x + length, y);
        if (arrow) {
            int tip = x + length + 1;
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawPolygon(QPolygon({{tip - 4, y - 4}, {tip - 4, y + 4}, {tip, y}}));
        }
    };
    auto down = [&](int x) {
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawPolygon(QPolygon({{x - 4, end - 4}, {x + 4, end - 4}, {x, end}}));
    };
    // The visible tail of a loop is an elbow, never a downward
    // arrow. Only a hidden conditional end supplies a downward exit.
    if (r.ending || (r.finish > index && EditLanguage::flow(r.tag))) {
        int x = left + branchStep * r.depth;
        if (r.ending)
            vertical(x, top, center);
        else if (!r.folded)
            vertical(x, center, end);
        horizontal(x, center, r.tag.endsWith("首"));
        if (r.lastBody == index && !r.folded)
            down(x);
    }
    int parent = r.ending ? rows[r.parent].parent : r.parent;
    for (int i = parent; i >= 0; i = rows[i].parent) {
        const auto &head = rows[i];
        const int x = left + branchStep * head.depth;
        const bool exit = head.lastBody == index;
        const bool joined = head.firstJoin >= 0 && index >= head.firstJoin;
        const bool fallback = head.otherwise >= 0 && index >= head.otherwise;
        const bool nextCase = r.branch && i == r.parent && r.tag == "判断";
        if (nextCase || head.otherwise == index) {
            // Separate entry to the next arm from the condition below.
            int y = center - ((nextCase || r.finish > index) ? 4 : 0);
            vertical(x, top, y);
            horizontal(x, y, true);
            if (nextCase) {
                horizontal(x, center + 5, false);
                vertical(x, center + 5, end);
            }
        } else if (!fallback) {
            vertical(x, top, end - (exit && !joined ? 4 : 0));
        }
        if (joined) {
            const int merge = x + 6;
            int y = center;
            if (r.join == i) {
                // Keep the end of an arm clear of nested loop tails,
                // expanded parameter rows and other flow connectors.
                if (r.ending || r.finish > index || r.branch || fieldCount(block))
                    y = end - 3;
                horizontal(merge, y, false, 9);
            }
            vertical(merge, head.firstJoin == index ? y : top, end - (exit ? 4 : 0));
        }
        if (exit)
            down(x + (joined ? 6 : 0));
    }
    if (r.folded) {
        p.setPen(QColor("#505050"));
        QTextCursor end(block);
        end.movePosition(QTextCursor::EndOfBlock);
        p.drawText(cursorRect(end).right() + 6, center + fontMetrics().ascent() / 2, "…");
    }
    p.restore();
}

void Editor::Sheet::paintTable(QPainter &p, QTextBlock b, const Row &r) {
    auto bounds = area(b);
    const auto captionColor =
        header(r.headerGap == 0 && b.blockNumber() > 0 ? rows[b.blockNumber() - 1].tag : r.tag);
    auto c = textCursor();
    p.fillRect(QRect(0, bounds.top(), viewport()->width(), bounds.height()), Qt::white);
    auto palette = QApplication::palette();
    for (int i = 0; i < r.columns.size(); ++i) {
        auto &col = r.columns[i];
        auto rect = cell(b, r, i);
        if (rect.left() > viewport()->width())
            continue;
        if (r.headerGap >= 0) {
            auto caption = rect.translated(0, -layout->rowHeight);
            p.setPen(QColor("#888888"));
            p.fillRect(caption, captionColor);
            if (r.headerGap > 0 && !r.subrow(i))
                p.drawLine(caption.topLeft(), caption.topRight());
            p.drawLine(caption.topLeft(), caption.bottomLeft());
            if (r.rightEdge(i))
                p.drawLine(caption.topRight(), caption.bottomRight());
            p.setPen(Qt::black);
            p.drawText(caption.adjusted(5, 0, -2, 0), Qt::AlignLeft | Qt::AlignVCenter, col.title);
        }
        int begin = b.position() + col.begin, end = b.position() + col.end;
        bool selected = c.hasSelection() && c.selectionStart() <= begin && c.selectionEnd() >= end &&
                        (c.selectionEnd() > begin || begin < end);
        bool focus = c.block() == b && columnAt(r, c) == i && hasFocus();
        auto color = selected ? palette.highlight().color() : QColor(Qt::white);
        p.fillRect(rect, color);
        p.setPen(QColor("#888888"));
        p.drawLine(rect.topLeft(), rect.bottomLeft());
        if (r.rightEdge(i))
            p.drawLine(rect.topRight(), rect.bottomRight());
        if (r.headerGap >= 0)
            p.drawLine(rect.topLeft(), rect.topRight());
        p.drawLine(rect.bottomLeft(), rect.bottomRight());
        QColor ink = Qt::black;
        if (col.title == "备 注")
            ink = QColor("#008000");
        else if (r.subrow(i))
            ink = QColor("#a00000");
        else if (i == 1 || (i == 0 && (r.dll() || r.tag == "数据类型")))
            ink = QColor("#0000ff");
        else if (i == 0 && (r.tag == "子程序" || r.tag == "类" || r.tag == "程序集"))
            ink = QColor("#000080");
        if (col.check) {
            if (!col.value.isEmpty()) {
                p.setPen(QPen(selected ? Qt::white : QColor("#800000"), 1.7));
                auto m = rect.center();
                p.drawPolyline(QPolygon({m + QPoint(-4, 0), m + QPoint(-1, 3), m + QPoint(5, -3)}));
            }
            continue;
        }
        if (col.longText) {
            p.setPen(selected ? Qt::white : ink);
            p.drawText(rect.adjusted(5, 0, -3, 0), Qt::AlignLeft | Qt::AlignVCenter, col.value);
            if (focus) {
                p.setPen(QPen(selected ? Qt::white : Qt::black, 1, Qt::DotLine));
                p.drawRect(rect.adjusted(2, 2, -2, -2));
            }
            continue;
        }
        int pad = 5;
        int start = qBound(0, c.selectionStart() - begin, col.value.size());
        int last = qBound(0, c.selectionEnd() - begin, col.value.size());
        int base = rect.top() + (rect.height() - fontMetrics().height()) / 2 + fontMetrics().ascent();
        p.setPen(selected ? Qt::white : ink);
        auto shown = col.value;
        if (focus && preediting)
            shown.insert(qBound(0, c.position() - begin, shown.size()), composing);
        p.save();
        p.setClipRect(rect.adjusted(1, 1, -1, -1));
        if (!selected)
            marksIn(shown, [&](int at, int length) {
                int x = rect.left() + pad + fontMetrics().horizontalAdvance(shown.left(at));
                int w = fontMetrics().horizontalAdvance(shown.mid(at, length));
                p.fillRect(x, base - fontMetrics().ascent(), w, fontMetrics().height(), QColor("#fff07a"));
            });
        p.drawText(rect.left() + pad, base, shown);
        p.restore();
        if (!selected && start < last) {
            int x = rect.left() + pad + fontMetrics().horizontalAdvance(col.value.left(start));
            int w = fontMetrics().horizontalAdvance(col.value.mid(start, last - start));
            p.fillRect(QRect(x, rect.top() + 1, w, rect.height() - 1), palette.highlight());
            p.setPen(Qt::white);
            p.drawText(x, base, col.value.mid(start, last - start));
        }
        if (focus && !c.hasSelection()) {
            int x = rect.left() + pad +
                    fontMetrics().horizontalAdvance(
                        col.value.left(qBound(0, c.position() - begin, col.value.size())));
            p.setPen(Qt::black);
            if (preediting) {
                p.drawLine(x, base + 2, x + fontMetrics().horizontalAdvance(composing), base + 2);
                x += fontMetrics().horizontalAdvance(composing.left(compositionCursor));
            }
            p.drawLine(x, rect.top() + 3, x, rect.bottom() - 2);
        }
    }
}

void Editor::Sheet::paintEvent(QPaintEvent *e) {
    QPlainTextEdit::paintEvent(e);
    if (raw)
        return;
    QPainter p(viewport());
    p.setFont(font());
    for (auto b = firstVisibleBlock(); b.isValid(); b = b.next()) {
        if (!b.isVisible())
            continue;
        auto y = area(b);
        if (y.top() > e->rect().bottom())
            break;
        if (y.bottom() < e->rect().top())
            continue;
        auto r = row(b.blockNumber());
        p.setOpacity(symbols && symbols->excluded(owner->file, b.blockNumber() + 1) ? 0.55 : 1.0);
        if (r)
            paintTable(p, b, *r);
        else if (b.blockNumber() < rows.size()) {
            paintFields(p, b);
            paintFlow(p, b, rows[b.blockNumber()]);
        }
    }
}
} // namespace e::ide
