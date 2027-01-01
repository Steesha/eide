#pragma once
#include "syntax.hpp"
#include "completion.hpp"
#include "hierarchy.hpp"
#include <QtWidgets>

namespace e::ide {
class Art {
    QMap<int, QPixmap> ide, core;
    QMap<Str, QPixmap> extensions;
    static QMap<int, QPixmap> bitmapTable(const Str &path);

public:
    Art();
    QIcon strip(int id, int ix, int width = 16) const;
    QIcon completion(const Symbol &symbol) const;
    QIcon widget(const Str &name) const;
};
const Art &art();
Str display(const Str &path);
QFont sourceFont();
void classicStyle(QApplication &app);
bool longTextDialog(QWidget *parent, Str &name, Str &value, bool readOnly = false);
class Editor : public QWidget {
    class Sheet;
    Sheet *sheet;
    Str file;

public:
    Editor(const Str &file, const Str &text, CompletionIndex *index = nullptr);
    enum Action {
        InsertLine,
        DeleteLine,
        CompileLine,
        InsertUnit,
        InsertLocal,
        InsertParameter,
        InsertGlobal,
        InsertMember,
        Mask,
        Unmask,
        ExpandParameters,
        InsertCase,
        PreviousMethod,
        NextMethod,
        PreviousRelative,
        NextRelative,
        SwitchBookmark,
        NextBookmark,
        PreviousBookmark,
        LastEdit,
        HighlightWord
    };

private:
    void editRows(Action action, const Str &wrap = {}, bool convert = false);

public:
    void execute(Action action);
    void wrap(const Str &tag, bool convert = false);
    void goDisplayed(int line);
    void selectRange(int start, int length);
    struct Location {
        QTextCursor cursor;
        int offset, argument;
        int position() const { return cursor.isNull() ? offset : cursor.position(); }
    };
    Location location() const;
    void restore(const Location &where);
    Str currentWord() const;
    QWidget *currentWidget() const;
    int currentIndex() const;
    void complete();
    void restoreFolds(const QMap<int, int> &ranges);
    void toggleFold();
    void unfoldAll();
    void toggleBreakpoint();
    int executableLine() const;
    QList<int> bookmarkLines() const;
    void setBookmarks(const QList<int> &lines);
    QMap<int, Str> breakpointConditions() const;
    void setBreakpointConditions(const QMap<int, Str> &conditions);
    void setBreakpoints(const QSet<int> &lines);
    QSet<int> breakpoints() const;
    void setExecutionLine(int line);
    int displayedLine(int line = 0) const;
    int displayedLineCount() const;
    std::function<void()> breakpointsChanged;
    void refreshColors();
    void definition();
    std::function<void(const Symbol &)> navigate;
    std::function<void()> beforeNavigate, goBack, showForm;
    std::function<void(const Str &)> copied;
    void pasteText(const Str &text);
    std::function<void(const Str &)> describe;
    void showSource(bool on);
    Str source() const;
    void commit();
    void insertText(const Str &s);
    void appendText(const Str &s);
    void go(int line);
    Str currentUnit() const;
    void selectMethod(const Str &name, const Library::Signature &prototype = {}, const Str &unit = {},
                      const Str &modifiers = {});
    void undo();
    void redo();
    void transfer(int operation);
    bool search(const Str &text);
    QPlainTextEdit *textEdit() const;
};
class Designer : public QAbstractScrollArea {
    Json form;
    Hierarchy hierarchy{List{}};
    int current = -1;
    QSet<int> selection;
    QPoint start, offset;
    QRect geometry;
    int dragging = -1;
    Str addType;
    QVector<Json> past, future;
    Json before;
    struct Preview {
        QPixmap picture;
        QRect page;
        QVector<QRect> headers;
    };
    mutable QCache<Str, Preview> previews{16 * 1024};
    Preview previewImage(Json) const;
    int contentTop = 26;
    QWidget *previewControl(Json, QWidget *) const;
    void drawControl(QPainter &, const Json &, const QRect &) const;
    void drawHandles(QPainter &, const QRect &) const;
    QRect frame() const;
    QRect rectFor(int index) const;
    QRect clipFor(int index) const;
    void attach(Json &control, QRect bounds) const;
    int hit(QPoint p) const;
    int handleAt(QPoint pos) const;
    void beginEdit();
    void endEdit();
    void setSelected(Json ctrl);
    void refresh();
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void resizeEvent(QResizeEvent *) override;

public:
    explicit Designer(Json f);
    Json data() const { return form; }
    int selectedIndex() const { return current; }
    Json selected() const;
    void select(int i);
    void setPropertyValue(const Str &name, const QJsonValue &value);
    void setTool(const Str &type);
    void add(const Str &type, QRect r);
    void editCollection(const Str &key);
    std::function<Bytes(const Str &)> resource;
    void paste(Json control);
    void removeSelected();
    void undo();
    void redo();
    void align(int action);
    void preview();
    void raiseSelection();
    std::function<void()> selectionChanged, changed, toolDone;
    std::function<void(Str)> editEvent;
};
} // namespace e::ide
