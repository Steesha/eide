#pragma once
#include "classic.hpp"
#include "argument_rows.hpp"
#include "editor/view.hpp"

namespace e::ide {
// One QPlainTextEdit owns the document, input method and history. All
// projected cells and argument fields point into that same document.
class Editor::Sheet final : public QPlainTextEdit {
    using Row = table::Row;
    Editor *owner;
    CompletionIndex *symbols;
    Gutter *gutter;
    Highlight *highlight;
    QVector<Row> rows;
    // Anchors follow insertions and deletions. A selection may cover just
    // part of a structured block, so it has no corresponding closing tag.
    QVector<QPair<QTextCursor, QTextCursor>> selections;
    SheetLayout *layout;
    QTextBlock activeBlock;
    int activeField = -1, dragField = -1;
    struct Breakpoint {
        QTextCursor cursor;
        Str condition;
    };
    QVector<Breakpoint> stops;
    QVector<QTextCursor> bookmarks;
    QTextCursor lastEdit;
    Str highlighted;
    int executionLine = 0;
    QTreeWidget *popup;
    QPoint popupPointer;
    QLabel *tip;
    Suggestions choices;
    bool picking = false, manual = false;
    Str virtualSeparators;
    int margin = 86;
    int columnOverride = -1, columnBlock = -1, anchor = -1;
    bool adjusting = false, preediting = false, restoring = false, measuringPage = false;
    Str composing;
    int compositionCursor = 0;
    QTimer delay;
    int longest = 0, topBeforeLayout = 0, importScroll = 0;
    bool indexDirty = true;
    mutable struct {
        Str value;
        int block = -1;
        bool statement = false, possible = false;
    } expandCache;
    const Row *row(int i) const;
    QRect area(QTextBlock block) const;
    int fieldCount(QTextBlock block) const;
    int firstArgument(QTextBlock b) const;
    int pastArguments(QTextBlock b) const;
    bool scrollArguments(QTextBlock b, int lines);
    QRect statementArea(QTextBlock block) const;
    // QPlainTextEdit scrolls in whole blocks. A dock can leave less room
    // than a single DLL declaration, so pan just the top block in that case.
    int importOffset(QTextBlock b) const;
    bool scrollImport(QTextBlock b, int delta);
    QRect cell(QTextBlock block, const Row &r, int column) const;
    int columnAt(const Row &r, QTextCursor c) const;
    void measurePage(int previousTop = 0);
    void refreshGutter();
    const ArgumentRow *field() const;
    void resetField();
    const EditorSettings &settings() const;
    Str fieldLabel(const ArgumentRow &arg) const;
    int textLeft(QTextBlock b) const;
    QRect fieldRect(QTextBlock b, int i) const;
    int fieldLeft(QTextBlock b, const ArgumentRow &item) const;
    int valueLeft(QTextBlock b, const ArgumentRow &item) const;
    int fieldAtPoint(QTextBlock b, int y) const;
    QTextBlock blockAt(int y) const;
    int fieldHit(QTextBlock b, int i, int x) const;
    void showField(int i, int pos = -1, bool select = false);
    void ensureFieldVisible();
    void ensureProjectedCaret(QTextBlock block);
    bool canExpand(QTextBlock b, int i) const;
    void toggleArguments(QTextBlock b, int i);
    template <class F> void marksIn(const Str &text, F paint) const;
    void paintText(QPainter &p, const Str &value, int x, const QRect &rect, int begin = -1);
    void paintFields(QPainter &p, QTextBlock b);
    static bool marginFold(const Row &r, int i);
    void paintSide(QPainter &p);
    void clickGutter(QPoint point);
    void paintFlow(QPainter &p, QTextBlock block, const Row &r);
    void paintTable(QPainter &p, QTextBlock b, const Row &r);
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *event) override;
    void updateCapacity();
    void wheelEvent(QWheelEvent *event) override;
    void locate(int index, int column, int pos = -1, bool keep = false);
    int hit(QPoint pt, int &column, QTextBlock &block) const;
    void toggle(const Row &r, int i);
    // Resolve the glyph under the pointer, never a neighbouring word in whitespace.
    static int characterAt(const QTextLine &line, qreal x);
    int projectedCharacter(const Str &value, int x) const;
    void wordGesture(QPoint pt, bool mark);
    void highlightWord(const Str &word);
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    bool longTextCell() const;
    void editLongText(QTextBlock b);
    void mouseDoubleClickEvent(QMouseEvent *e) override;

    QRect caret() const;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void prepareColumn(const Str &input);
    void inputMethodEvent(QInputMethodEvent *e) override;
    void insertFromMimeData(const QMimeData *data) override;
    QMimeData *createMimeDataFromSelection() const override;
    void closePopup();
    void focusOutEvent(QFocusEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void alignLeft();
    void hideEvent(QHideEvent *e) override;
    void positionPopup(QWidget *widget, int y);
    void describe(int i);
    void accept(int index, bool withCall = false);
    void selectCandidate(int i);
    bool popupKey(QKeyEvent *e);
    void finishCell();
    bool tableKey(QKeyEvent *e);
    void indentSelection(bool outdent);
    bool pending = false;
    EditLanguage language(QTextBlock b) const { return {symbols, owner->file, b.blockNumber() + 1}; }
    void finishLine(bool newline, bool explicitRequest = false);
    void finishField(bool force = false);
    bool spliceField(int action);
    bool fieldKey(QKeyEvent *e);
    bool fieldNavigation(QKeyEvent *e);
    void contextMenuEvent(QContextMenuEvent *e) override;
    bool editingShortcut(QKeyEvent *e);
    void keyPressEvent(QKeyEvent *e) override;

    void selectionRanges();
    void updateVisibility();
    void reveal(int line);
    // Retain the projection for unchanged blocks. A line edit should never
    // re-tokenize a file containing thousands of complete method bodies.
    void rebuild(int start = 0, int count = -1);
    void projectRows();
    void index();

public:
    bool raw = false;
    bool inactive(const QTextBlock &b) const;
    void pasteValue(const Str &value);
    void submit() { finishLine(false); }
    void ensureImportVisible();
    void historyStep(bool forward);
    QSet<int> breakpoints() const;
    QMap<int, Str> breakpointConditions() const;
    void setBreakpointConditions(const QMap<int, Str> &conditions);
    QList<int> bookmarkLines() const;
    void setBookmarks(const QList<int> &lines);
    int displayedLine(int n) const;
    int displayedLineCount() const;
    void setBreakpoints(const QSet<int> &lines);
    bool executable(int number) const;
    void toggleBreakpoint(int number);
    void setExecutionLine(int number);
    Sheet(Editor *parent, CompletionIndex *index, const Str &text);
    void refreshColors();
    void sourceMode(bool plain);
    void restoreFolds(const QMap<int, int> &ranges);
    void toggleFold(int index = -1);
    void unfoldAll();
    void go(int line);
    void complete(bool force);
    void execute(Editor::Action action);
    Str word() const;
    Location location() const;
    void restoreArgument(int i);
    void goDisplayed(int line);
    void definition();
};
} // namespace e::ide
