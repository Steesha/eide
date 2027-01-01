#include "editor/sheet.hpp"
#include "native_source.hpp"

namespace e::ide {
using namespace table;

bool Editor::Sheet::inactive(const QTextBlock &b) const {
    return symbols && symbols->excluded(owner->file, b.blockNumber() + 1);
}

void Editor::Sheet::pasteValue(const Str &value) {
    QMimeData data;
    data.setText(value);
    insertFromMimeData(&data);
}

void Editor::Sheet::ensureImportVisible() {
    auto b = textCursor().block();
    if (auto r = row(b.blockNumber()); r && r->dll())
        ensureProjectedCaret(b);
}

void Editor::Sheet::historyStep(bool forward) {
    if (isReadOnly())
        return;
    pending = false;
    closePopup();
    QScopedValueRollback<bool> guard(restoring, true);
    if (forward)
        redo();
    else
        undo();
    if (field())
        ensureFieldVisible();
    else {
        resetField();
        ensureImportVisible();
    }
}

Editor::Sheet::Sheet(Editor *parent, CompletionIndex *index, const Str &text)
    : QPlainTextEdit(parent), owner(parent), symbols(index) {
    setObjectName("source");
    setLineWrapMode(NoWrap);
    viewport()->setCursor(Qt::ArrowCursor);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setFont(sourceFont());
    layout = new SheetLayout(document());
    layout->rows = &rows;
    layout->rowHeight = qMax(21, fontMetrics().height() + 3);
    layout->lineGap = settings().lineGap;
    layout->argumentHeight = qMax(16, fontMetrics().height() + 2);
    // The editor connects its own scrollbar adjustment when the
    // layout is installed. Take a snapshot before that slot runs.
    connect(layout, &QAbstractTextDocumentLayout::documentSizeChanged, this,
            [this] { topBeforeLayout = verticalScrollBar()->value(); });
    document()->setDocumentLayout(layout);
    connect(layout, &QAbstractTextDocumentLayout::documentSizeChanged, this,
            [this] { measurePage(topBeforeLayout); });
    setTabStopDistance(qMax(16, fontMetrics().horizontalAdvance("    ")));
    gutter = new Gutter(this);
    gutter->setObjectName("lineNumbers");
    gutter->paint = [this](QPainter &p) {
        paintSide(p);
    };
    gutter->press = [this](QPoint pos) {
        clickGutter(pos);
    };
    setViewportMargins(margin, 0, 0, 0);
    setPlainText(text);
    highlight = new Highlight(document(), symbols, owner->file);
    if (highlight->native) {
        raw = true;
        layout->raw = true;
        highlight->source = true;
        setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        setTabStopDistance(4 * fontMetrics().horizontalAdvance(' '));
    }
    highlight->rehighlight();
    popup = new QTreeWidget(this);
    popup->setObjectName("completion");
    popup->setHeaderHidden(true);
    popup->setRootIsDecorated(false);
    popup->setUniformRowHeights(true);
    popup->setColumnCount(1);
    popup->setIconSize({12, 12});
    popup->setFont(qApp->font());
    popup->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    popup->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tip = new QLabel(this);
    tip->setObjectName("signature");
    tip->setFont(qApp->font());
    tip->setTextFormat(Qt::PlainText);
    tip->setStyleSheet("background:#ffffde;color:#121212;border:1px solid #444;padding:3px;");
    for (auto w : {static_cast<QWidget *>(tip), static_cast<QWidget *>(popup)}) {
        w->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        w->setFocusPolicy(Qt::NoFocus);
        w->setAttribute(Qt::WA_ShowWithoutActivating);
        w->hide();
    }
    connect(popup, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem *item) { accept(popup->indexOfTopLevelItem(item), manual); });
    popup->setMouseTracking(true);
    connect(popup, &QTreeWidget::itemEntered, this, [this](QTreeWidgetItem *item) {
        // Showing the popup under a stationary pointer may itself emit
        // itemEntered. That must not turn a normal Enter into selection.
        if (QCursor::pos() != popupPointer)
            selectCandidate(popup->indexOfTopLevelItem(item));
    });
    delay.setInterval(20);
    delay.setSingleShot(true);
    connect(&delay, &QTimer::timeout, this, [this] {
        if (hasFocus())
            complete(false);
    });
    connect(this, &QPlainTextEdit::updateRequest, this, [this] { refreshGutter(); });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        columnBlock = -1;
        columnOverride = -1;
        if (!adjusting) {
            closePopup();
            if (activeField >= 0 && !field())
                resetField();
        }
        gutter->update();
        viewport()->update();
    });
    connect(document(), &QTextDocument::contentsChange, this, [this](int pos, int removed, int added) {
        if (adjusting || (!added && !removed))
            return;
        bool structural = document()->blockCount() != rows.size();
        auto first = document()->findBlock(qMax(0, pos - int(structural)));
        auto last = document()->findBlock(qMin(pos + added, document()->characterCount() - 1));
        lastEdit = QTextCursor(last);
        lastEdit.setPosition(qMin(pos + added, document()->characterCount() - 1));
        rebuild(first.blockNumber(), last.blockNumber() - first.blockNumber() + 1);
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        closePopup();
        if (importScroll) {
            importScroll = 0;
            viewport()->update();
            gutter->update();
        }
    });
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { closePopup(); });
    rebuild();
    go(1);
    document()->setModified(false);
}

void Editor::Sheet::refreshColors() {
    QScopedValueRollback<bool> guard(adjusting, true);
    expandCache.block = -1;
    layout->lineGap = settings().lineGap;
    updateCapacity();
    closePopup();
    projectRows();
    highlight->rehighlight();
    layout->requestUpdate();
    viewport()->update();
    gutter->update();
}

void Editor::Sheet::sourceMode(bool plain) {
    if (raw == plain || highlight->native)
        return;
    closePopup();
    auto c = textCursor();
    raw = plain;
    highlight->source = raw;
    layout->raw = raw;
    activeBlock = {};
    activeField = -1;
    {
        QSignalBlocker silent(this);
        QScopedValueRollback<bool> guard(adjusting, true);
        highlight->rehighlight();
    }
    rebuild();
    if (!c.block().isVisible() && !c.hasSelection())
        go(c.blockNumber() + 1);
    else
        setTextCursor(c);
    ensureCursorVisible();
    ensureImportVisible();
}
} // namespace e::ide
