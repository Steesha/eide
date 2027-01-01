#include "editor/view.hpp"
#include "argument_rows.hpp"

namespace e::ide {
QSizeF SheetLayout::documentSize() const {
    auto size = QPlainTextDocumentLayout::documentSize();
    if (!raw && tableWidth)
        size.setWidth(tableWidth);
    return size;
}
void SheetLayout::projectionChanged() {
    // Folding alters the document's visible line count. Expanding a call
    // alters the height of one line. Neither edits the text, so notify
    // QPlainTextEdit to recompute its range and page step before repaint.
    Q_EMIT documentSizeChanged(documentSize());
    requestUpdate();
}
// Let Qt keep doing hit testing, bidirectional text, input method layout
// and selection. Only the leading position and the block height differ.
QRectF SheetLayout::blockBoundingRect(const QTextBlock &b) const {
    auto bounds = QPlainTextDocumentLayout::blockBoundingRect(b);
    if (!b.isVisible() || raw || !rows || b.blockNumber() < 0 || b.blockNumber() >= rows->size())
        return bounds;
    auto &r = rows->at(b.blockNumber());
    if (!b.layout()->lineCount())
        return bounds;
    auto line = b.layout()->lineAt(0);
    auto start = line.position();
    qreal x = document()->documentMargin();
    if (!r.columns.isEmpty()) {
        // Keep Qt's text cursor in the data row regardless of font
        // metrics, including when a parameter header shares a border.
        int above = r.headerGap < 0 ? 0 : rowHeight + r.headerGap;
        QPointF pos(x, above + qFloor((rowHeight - line.height()) / 2));
        if (start != pos)
            line.setPosition(pos);
        bounds.setHeight(above + (1 + 2 * r.extraRows()) * rowHeight);
        return bounds;
    }
    auto flow = EditLanguage::flow(r.tag);
    if (r.depth || flow || r.disabled) {
        auto first = qMin(b.length() - 1, r.leading + int(flow));
        x +=
            branchStep * (r.depth + int(flow)) + int(r.disabled) * 12 - (line.cursorToX(first) - start.x());
    }
    auto height = qMax<qreal>(minLineHeight, line.height()) + lineGap;
    QPointF pos(x, qFloor((height - line.height()) / 2));
    if (start != pos)
        line.setPosition(pos);
    bounds.setWidth(bounds.width() + qMax(0., x - document()->documentMargin()));
    auto view = BlockView::get(b);
    bounds.setHeight(height + (view ? qMin(capacity, view->rows.size()) * argumentHeight : 0));
    return bounds;
}
} // namespace e::ide
