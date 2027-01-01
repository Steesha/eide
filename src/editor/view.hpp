#pragma once
#include "editor/rows.hpp"
#include <QtWidgets>

namespace e::ide {
QVector<QTextLayout::FormatRange> formatsFor(const Str &text, const CompletionIndex *symbols);

class Highlight final : public QSyntaxHighlighter {
    const CompletionIndex *symbols;

public:
    bool source = false;
    Str file;
    bool native = false;
    Highlight(QTextDocument *document, const CompletionIndex *index, const Str &path);
    void highlightBlock(const Str &text) override;
};

constexpr int branchStep = 22;
constexpr int minLineHeight = 14;
class SheetLayout final : public QPlainTextDocumentLayout {
public:
    using QPlainTextDocumentLayout::QPlainTextDocumentLayout;
    const QVector<table::Row> *rows = nullptr;
    int rowHeight = 21, argumentHeight = 18, lineGap = 4, capacity = INT_MAX;
    int tableWidth = 0;
    bool raw = false;
    QSizeF documentSize() const override;
    void projectionChanged();
    QRectF blockBoundingRect(const QTextBlock &block) const override;
};

class Gutter final : public QWidget {
public:
    std::function<void(QPainter &)> paint;
    std::function<void(QPoint)> press;
    void mousePressEvent(QMouseEvent *e) override {
        if (press && e->button() == Qt::LeftButton)
            press(e->pos());
    }
    using QWidget::QWidget;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        if (paint)
            paint(p);
    }
};
} // namespace e::ide
