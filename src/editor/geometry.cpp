#include "editor/sheet.hpp"

namespace e::ide {
using namespace table;

const Row *Editor::Sheet::row(int i) const {
    return !raw && i >= 0 && i < rows.size() && !rows[i].columns.isEmpty() ? &rows[i] : nullptr;
}

QRect Editor::Sheet::area(QTextBlock block) const {
    auto r = blockBoundingGeometry(block).translated(contentOffset()).toAlignedRect();
    return {int(contentOffset().x()), r.top(), viewport()->width() + horizontalScrollBar()->value(),
            r.height()};
}

int Editor::Sheet::fieldCount(QTextBlock block) const {
    auto data = BlockView::get(block);
    return raw || !data ? 0 : data->rows.size();
}

int Editor::Sheet::firstArgument(QTextBlock b) const {
    auto view = BlockView::get(b);
    return !view ? 0 : qBound(0, view->top, qMax(0, fieldCount(b) - layout->capacity));
}

int Editor::Sheet::pastArguments(QTextBlock b) const {
    return qMin(fieldCount(b), firstArgument(b) + layout->capacity);
}

bool Editor::Sheet::scrollArguments(QTextBlock b, int lines) {
    if (fieldCount(b) <= layout->capacity)
        return false;
    auto view = BlockView::get(b);
    int from = firstArgument(b);
    auto top = qBound(0, from + lines, fieldCount(b) - layout->capacity);
    if (top == from)
        return false;
    view->top = top;
    closePopup();
    viewport()->update();
    gutter->update();
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    return true;
}

QRect Editor::Sheet::statementArea(QTextBlock block) const {
    auto r = area(block);
    r.setHeight(r.height() - qMin(layout->capacity, fieldCount(block)) * layout->argumentHeight);
    return r;
}

int Editor::Sheet::importOffset(QTextBlock b) const {
    return importScroll && b.firstLineNumber() == verticalScrollBar()->value() ? importScroll : 0;
}

bool Editor::Sheet::scrollImport(QTextBlock b, int delta) {
    auto r = row(b.blockNumber());
    if (!r || !r->dll() || b.firstLineNumber() != verticalScrollBar()->value())
        return false;
    const int overflow = qMax(0, area(b).bottom() + 1 - viewport()->height());
    const int offset = qBound(0, importScroll + delta, overflow);
    if (offset == importScroll)
        return false;
    importScroll = offset;
    closePopup();
    viewport()->update();
    gutter->update();
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    return true;
}

QRect Editor::Sheet::cell(QTextBlock block, const Row &r, int column) const {
    auto bounds = area(block);
    int x = bounds.left();
    const int sub = r.subrow(column);
    if (!sub)
        for (int i = 0; i < column; ++i)
            x += r.columns[i].width;
    int top = bounds.bottom() - (1 + 2 * (r.extraRows() - sub)) * layout->rowHeight + 1;
    if (r.dll())
        top -= importOffset(block);
    return {x, top, r.columns[column].width, layout->rowHeight};
}

int Editor::Sheet::columnAt(const Row &r, QTextCursor c) const {
    if (columnBlock == c.blockNumber() && columnOverride >= 0 && columnOverride < r.columns.size())
        return columnOverride;
    // A DLL signature's display order differs from the source order.
    int nearest = -1;
    for (int i = 0; i < r.columns.size(); ++i) {
        const auto &col = r.columns[i];
        if (c.positionInBlock() <= col.end + int(col.quoted) &&
            (nearest < 0 || col.field < r.columns[nearest].field))
            nearest = i;
    }
    return nearest < 0 ? r.firstRowSize() - 1 : nearest;
}

void Editor::Sheet::measurePage(int previousTop) {
    if (raw || measuringPage || !isVisible() || viewport()->height() <= 0 ||
        rows.size() != document()->blockCount())
        return;
    QScopedValueRollback<bool> guard(measuringPage, true);
    // With NoWrap each visible block is one scroll step, even when it
    // includes a table header or extra argument rows. Qt can count the
    // text line of a partially fitting block as a full step. Fit whole
    // blocks from the end so scrolling to maximum shows the entire tail.
    auto doc = document();
    int count = doc->lineCount(), page = 0;
    qreal space = viewport()->height();
    while (page < count) {
        const int line = count - page - 1;
        auto block = doc->findBlockByLineNumber(line);
        if (!block.isValid())
            break;
        space -= layout->blockBoundingRect(block).height();
        if (!line)
            space -= doc->documentMargin();
        if (space < 0 && page)
            break;
        ++page;
    }
    auto bar = verticalScrollBar();
    // Qt may already have clipped the thumb to its shorter range while
    // measuring a newly visible block. Keep a real shrink (e.g. folding)
    // bounded by the new range, but do not lose a line on every relayout.
    const bool clipped = previousTop > bar->maximum();
    bar->setPageStep(qMax(1, page));
    bar->setRange(0, qMax(0, count - page));
    if (clipped)
        bar->setValue(previousTop);
}

void Editor::Sheet::refreshGutter() {
    gutter->setGeometry(contentsRect().left(), contentsRect().top(), margin, viewport()->height());
    gutter->update();
    if (!raw) {
        auto bar = horizontalScrollBar();
        if (longest > viewport()->width())
            bar->setMaximum(qMax(bar->maximum(), longest - viewport()->width()));
    }
}

void Editor::Sheet::resizeEvent(QResizeEvent *event) {
    const int previousTop = verticalScrollBar()->value();
    QPlainTextEdit::resizeEvent(event);
    updateCapacity();
    measurePage(previousTop);
    importScroll = 0;
    const auto b = textCursor().block();
    if (auto r = row(b.blockNumber()); r && r->dll() && b.firstLineNumber() == verticalScrollBar()->value())
        ensureProjectedCaret(b);
    refreshGutter();
}

void Editor::Sheet::updateCapacity() {
    // Qt scrolls a QPlainTextEdit one source block at a time. Page very
    // large argument trees inside the block so the last item stays editable.
    int visible = qMax(
        1, (viewport()->height() - qMax(minLineHeight, fontMetrics().height()) - layout->lineGap - 10) /
               layout->argumentHeight);
    if (layout->capacity == visible)
        return;
    layout->capacity = visible;
    layout->projectionChanged();
    if (field())
        ensureFieldVisible();
}

void Editor::Sheet::wheelEvent(QWheelEvent *event) {
    if (!raw && event->modifiers() == Qt::NoModifier && event->angleDelta().y() != 0) {
        auto point = event->position().toPoint();
        auto block = blockAt(point.y());
        auto dy = event->angleDelta().y();
        int step = qAbs(dy) < 120 ? 1 : QApplication::wheelScrollLines();
        if (scrollImport(block, dy > 0 ? -2 * layout->rowHeight : 2 * layout->rowHeight)) {
            event->accept();
            return;
        }
        if (fieldAtPoint(block, point.y()) >= 0 && scrollArguments(block, dy > 0 ? -step : step)) {
            event->accept();
            return;
        }
    }
    QPlainTextEdit::wheelEvent(event);
}
} // namespace e::ide
