#include "codeedit.hpp"
#include "drawing.hpp"
#include "../rt.hpp"
#include <QtEndian>
#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace e::rt {
namespace {
constexpr int foldBase = 1024, foldWhite = 4096, foldHeader = 8192, foldMask = 4095;
constexpr int styleDefault = 32, styleNumbers = 33, styleMatch = 34, styleError = 35, styleGuide = 37;
constexpr int findWhole = 2, findCase = 4, findRegex = 0x200000;
const QStringList fields{"只读模式",           "滚动条",         "空白区域填充模式", "空白区域前景颜色",
                         "空白区域背景颜色",   "光标类型",       "行结束标志",       "显示行结束标志",
                         "选择文本前景色",     "选择文本背景色", "光标颜色",         "光标所在行颜色模式",
                         "光标所在行背景颜色", "光标闪烁间隔",   "光标宽度",         "编码",
                         "显示缩进向导",       "自动换行"};
constexpr bool logical(int field) {
    return field == 0 || field == 7 || field == 11 || field == 16 || field == 17;
}
QString lineBreak(int mode) {
    return mode == 1 ? "\r" : mode == 2 ? "\n" : "\r\n";
}
QString normalized(QString source) {
    return source.replace("\r\n", "\n")
        .replace('\r', '\n')
        .replace(QChar::ParagraphSeparator, '\n')
        .replace(QChar::LineSeparator, '\n');
}
int firstNonSpace(const QString &s) {
    int i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
        ++i;
    return i;
}

// Qt cursors use UTF-16 with one paragraph separator. The original control's
// public positions count ANSI bytes (also when its 编码 property is 1). Keep
// original line endings so CRLF, LF and CR can coexist in one document.
struct Positions {
    QString raw, plain;
    QByteArray bytes;
    QVector<int> qtBytes, qtSource, characterBytes;
    Positions() { assign({}); }
    void assign(QString source) {
        raw = std::move(source);
        plain = normalized(raw);
        bytes = ansi(raw);
        qtBytes.clear();
        qtSource.clear();
        characterBytes.clear();
        qtBytes.reserve(plain.size() + 1);
        qtSource.reserve(plain.size() + 1);
        characterBytes.reserve(raw.size() + 1);
        int offset = 0;
        for (int i = 0; i < raw.size(); ++i) {
            qtBytes.append(offset);
            qtSource.append(i);
            characterBytes.append(offset);
            if (raw[i] == '\r' && i + 1 < raw.size() && raw[i + 1] == '\n') {
                ++i;
                characterBytes.append(++offset);
            } else if (raw.at(i).isHighSurrogate() && i + 1 < raw.size() &&
                       raw.at(i + 1).isLowSurrogate()) {
                qtBytes.append(offset);
                qtSource.append(i);
                ++i;
            }
            int count = 1;
            if (offset < bytes.size() && quint8(bytes.at(offset)) >= 0x81 && offset + 1 < bytes.size()) {
                auto next = quint8(bytes.at(offset + 1));
                count = next >= '0' && next <= '9' ? 4 : 2;
            }
            offset = qMin(bytes.size(), offset + count);
        }
        qtBytes.append(bytes.size());
        qtSource.append(raw.size());
        characterBytes.append(bytes.size());
    }
    int size() const { return bytes.size(); }
    int byte(int qt) const { return qtBytes.at(qBound(0, qt, plain.size())); }
    int source(int qt) const { return qtSource.at(qBound(0, qt, plain.size())); }
    int qt(int pos) const {
        pos = qBound(0, pos, size());
        auto it = std::lower_bound(qtBytes.constBegin(), qtBytes.constEnd(), pos);
        while (it != qtBytes.constBegin() && (*it > pos || it[-1] == *it))
            --it;
        return int(it - qtBytes.constBegin());
    }
    int character(int pos) const {
        if (pos < 0 || pos > size())
            return 0;
        return int(std::upper_bound(characterBytes.constBegin(), characterBytes.constEnd(), pos) -
                   characterBytes.constBegin() - 1);
    }
    QString range(int a, int b) const {
        a = qBound(0, a, size());
        b = b < 0 ? size() : qMin(b, size());
        if (b <= a)
            return {};
        // Truncated multi-byte characters are shown as '?' by the SDK.
        auto first = std::lower_bound(characterBytes.constBegin(), characterBytes.constEnd(), a);
        auto end = std::upper_bound(characterBytes.constBegin(), characterBytes.constEnd(), b) - 1;
        if (*first > *end)
            return "?";
        return (*first > a ? QString("?") : QString()) + decode(bytes.mid(*first, *end - *first)) +
               (*end < b ? "?" : "");
    }
};

struct LineInfo final : QTextBlockUserData {
    int level = foldBase, state = 0;
    bool expanded = true, hidden = false, hasState = false;
    QMap<int, int> markers; // stable integer handle -> mark number
};
LineInfo *info(QTextBlock block, bool create = false) {
    if (!block.isValid())
        return nullptr;
    auto data = dynamic_cast<LineInfo *>(block.userData());
    if (!data && create) {
        data = new LineInfo;
        block.setUserData(data);
    }
    return data;
}
int level(QTextBlock block) {
    auto i = info(block);
    return i ? i->level : foldBase;
}
bool expanded(QTextBlock block) {
    auto i = info(block);
    return !i || i->expanded;
}
quint32 markers(QTextBlock block) {
    quint32 result = 0;
    if (auto i = info(block))
        for (auto n : i->markers)
            result |= quint32(1) << n;
    return result;
}
struct Margin {
    int type = 0, width = 0;
    quint32 mask = 0;
    bool mouse = false;
};
struct Mark {
    int style = 0, fg = 0, bg = 0xffffff;
    QPixmap icon;
};
struct Indicator {
    int style = 0, color = 0;
};
struct Style {
    QTextCharFormat format;
    int charset = 0;
    bool eol = false;
};
class CodeEdit;
class Highlight;
// SDK "document pointers" are process-local IDs. The registry owns neither
// windows nor their addresses. Each attached view and each explicit reference
// keep the document alive independently, including between tab switches.
class CodeDocument final : public QTextDocument {
    static QHash<int, CodeDocument *> &documents() {
        static QHash<int, CodeDocument *> live;
        return live;
    }
    int extra = 0;
    void sync(int position, int removed, int added);
    int retireIfUnused();
    explicit CodeDocument(int number, bool owned);

public:
    const int id;
    Positions index;
    QByteArray styled, manual, lexical;
    QString pending;
    QHash<QString, QString> properties;
    QMap<int, QSet<QString>> keywords;
    int lexer = 0, styleBits = 5, styledEnd = 0, stylePos = 0, styleMask = 255, lastHandle = 0;
    QList<CodeEdit *> views;
    Highlight *highlighter = nullptr;
    ~CodeDocument() override { documents().remove(id); }
    static CodeDocument *create(bool owned);
    static CodeDocument *find(int id) { return documents().value(id); }
    static int reference(int id, bool add);
    void detach(CodeEdit *view);
    void activate(CodeEdit *view);
};
// Qt stores all line breaks as paragraph separators. Keep the spelling of a
// multi-line replacement in the same undo block, so undo from a second view
// restores byte positions even when the original mixed CR, LF and CRLF.
class LineEndings final : public QAbstractUndoItem {
    QString &pending;
    QString before, after;

public:
    LineEndings(QString &pending, QString before, QString after)
        : pending(pending), before(std::move(before)), after(std::move(after)) {}
    void undo() override { pending = before; }
    void redo() override { pending = after; }
};
class Highlight final : public QSyntaxHighlighter {
    CodeDocument *source;
    void highlightBlock(const QString &text) override;

public:
    explicit Highlight(CodeDocument *doc) : QSyntaxHighlighter(doc), source(doc) {}
};
class CodeEdit final : public QPlainTextEdit {
    friend class Highlight;
    friend class CodeDocument;
    QPointer<CodeDocument> doc;
    QMetaObject::Connection modification;
    std::array<int, 18> options{
        {0, 0, 0, 0, 0xffffff, 0, 0, 0, 0xffffff, 0x800000, 0, 0, 0xffffff, 500, 1, 0, 0, 0}};
    std::array<Margin, 3> margins;
    std::array<Mark, 32> marks;
    std::array<Style, 256> styles;
    std::array<Indicator, 3> indicators;
    QMap<int, int> switches{{90, 8},  {92, 1},  {94, 0},  {96, 1},  {98, 0},  {106, 0},
                            {140, 1}, {143, 0}, {145, 0}, {147, 1}, {149, 5}, {151, 0}};
    QTimer blink;
    QWidget *gutter;
    QLabel *tip;
    QListWidget *popup;
    QString tipText, stopChars, fillChars;
    QChar separator = ' ';
    int searchAt = 0, leftPadding = 1, rightPadding = 1, foldFlags = 0;
    int foldColor = 0xdedede, foldLight = 0xf6f6f6;
    int underline = 0, underlineColor = 0;
    int callAt = -1, callStart = 0, callEnd = 0, callBack = 0xe1ffff, callFore = 0x808080,
        callHighlight = 0x800000;
    int autoAt = -1, autoPrefix = 0, listType = 0;
    bool userList = false, context = true, caretOn = true, painting = false, completing = false;
    quint64 listRevision = 0;
    QVector<QPair<int, int>> braceHighlights;
    bool notify(const QString &event, QVariantList args = {});
    void switchDocument(CodeDocument *next);
    bool writable();
    int position() const { return doc->index.byte(textCursor().position()); }
    int selectionStart() const { return doc->index.byte(textCursor().selectionStart()); }
    int selectionEnd() const { return doc->index.byte(textCursor().selectionEnd()); }
    void select(int start, int end);
    void replaceRange(int start, int end, QString text, bool move = true);
    QTextBlock block(int row) const { return document()->findBlockByNumber(row); }
    int startOf(QTextBlock line) const { return line.isValid() ? doc->index.byte(line.position()) : -1; }
    int endOf(QTextBlock line) const {
        return line.isValid() ? doc->index.byte(line.position() + line.length() - 1) : -1;
    }
    int nextOf(QTextBlock line) const {
        return line.next().isValid() ? startOf(line.next()) : doc->index.size();
    }
    int column(int byte) const;
    int indentWidth() const { return switches[94] ? switches[94] : switches[90]; }
    void indent(QTextBlock line, int width);
    int matching(int start) const;
    QPair<int, int> findRange(int flags, int start, int end, const QString &query) const;
    int styleAt(int byte) const;
    void paintStyles(int at, int length, const QByteArray &values, int mask);
    void resetStyle();
    void recolor();
    void updateSelection();
    void setupVisuals();
    void paintGutter(QPaintEvent *ev);
    void paintMarker(QPainter &p, QRect area, int number);
    void clickMargin(QMouseEvent *event);
    void foldLines();
    int foldParent(int line) const;
    int lastChild(int line, int number) const;
    void reveal(int line);
    void positionPopup(QWidget *widget, int at);
    void showList(int prefix, const QString &list, std::optional<int> type = {});
    void pickPrefix(const QString &prefix);
    void updatePrefix();
    void complete();
    void cancel();
    void showTip();
    void dismissTip();
    void textInput(const QString &text);
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void inputMethodEvent(QInputMethodEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void focusOutEvent(QFocusEvent *) override;
    void focusInEvent(QFocusEvent *) override;
    bool eventFilter(QObject *obj, QEvent *event) override;

public:
    QHash<QString, EventHandler> events;
    CodeEdit(const QJsonObject &settings, QWidget *parent);
    ~CodeEdit() override;
    std::optional<QString> read(const QString &key) const;
    bool write(const QString &key, const QString &value);
    std::optional<QVariant> command(int op, const QVariantList &args);
};

CodeDocument::CodeDocument(int number, bool owned) : QTextDocument(qApp), extra(owned ? 1 : 0), id(number) {
    setDocumentLayout(new QPlainTextDocumentLayout(this));
    connect(this, &QTextDocument::contentsChange, this, &CodeDocument::sync);
    highlighter = new Highlight(this);
}
CodeDocument *CodeDocument::create(bool owned) {
    // Never recycle a stale number. Bound detached documents which might
    // otherwise accumulate if a caller forgets to release them.
    static int serial = 0;
    if (serial == INT_MAX || (owned && documents().size() >= 8192))
        return nullptr;
    auto doc = new CodeDocument(++serial, owned);
    documents().insert(doc->id, doc);
    return doc;
}
int CodeDocument::retireIfUnused() {
    int count = extra + views.size();
    if (!count) {
        documents().remove(id);
        // A save-point handler may detach the last view while the document
        // is still emitting a Qt signal. The ID expires immediately.
        deleteLater();
    }
    return count;
}
int CodeDocument::reference(int id, bool add) {
    auto doc = find(id);
    if (!doc)
        return 0;
    if (add) {
        if (doc->extra >= INT_MAX - doc->views.size())
            return 0;
        ++doc->extra;
    } else if (doc->extra) {
        --doc->extra;
    }
    return doc->retireIfUnused();
}
void CodeDocument::activate(CodeEdit *view) {
    if (!views.isEmpty() && views.last() == view)
        return;
    views.removeOne(view);
    views.append(view);
}
void CodeDocument::detach(CodeEdit *view) {
    views.removeOne(view);
    retireIfUnused();
}
CodeEdit::~CodeEdit() {
    disconnect(modification);
    if (doc)
        doc->detach(this);
}
void CodeEdit::switchDocument(CodeDocument *next) {
    if (!next || doc == next)
        return;
    QSignalBlocker guard(this);
    cancel();
    dismissTip();
    braceHighlights.clear();
    searchAt = 0;
    disconnect(modification);
    if (doc)
        doc->detach(this);
    doc = next;
    doc->activate(this);
    setDocument(next);
    modification = connect(next, &QTextDocument::modificationChanged, this,
                           [this](bool modified) { notify(modified ? "保存点结束" : "保存点开始"); });
    updateSelection();
    doc->highlighter->rehighlight();
    gutter->update();
}

CodeEdit::CodeEdit(const QJsonObject &settings, QWidget *parent) : QPlainTextEdit(parent) {
    auto raw = QByteArray::fromBase64(settings["原属性"].toString().toLatin1());
    if (raw.size() >= 76 && qFromLittleEndian<qint32>(raw.constData()) == 1)
        for (int i = 0; i < 18; ++i)
            options[i] = qFromLittleEndian<qint32>(raw.constData() + 4 + i * 4);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setCursorWidth(0);
    gutter = new QWidget(this);
    gutter->installEventFilter(this);
    popup = new QListWidget(this);
    popup->setWindowFlags(Qt::ToolTip);
    popup->setFocusPolicy(Qt::NoFocus);
    popup->setAttribute(Qt::WA_ShowWithoutActivating);
    popup->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(popup, &QListWidget::itemClicked, this, [this](QListWidgetItem *) { complete(); });
    tip = new QLabel(this, Qt::ToolTip);
    tip->setAttribute(Qt::WA_ShowWithoutActivating);
    tip->setMargin(4);
    tip->setFrameStyle(QFrame::Box);
    tip->setTextFormat(Qt::RichText);
    tip->installEventFilter(this);
    margins[1].mask = 0x1ffffff;
    margins[2].mask = 0xfe000000;
    for (int i = 25; i < 32; ++i)
        marks[i].style = (i == 30 || i == 25) ? 12 : (i == 31 || i == 26) ? 14 : 9;
    resetStyle();
    styles[styleNumbers].format.setForeground(QColor(89, 89, 89));
    styles[styleNumbers].format.setBackground(QColor(236, 236, 236));
    styles[styleMatch].format.setForeground(Qt::blue);
    styles[styleError].format.setForeground(Qt::red);
    styles[styleGuide].format.setForeground(QColor(190, 190, 190));
    switchDocument(CodeDocument::create(false));
    connect(this, &QPlainTextEdit::updateRequest, gutter, [this](QRect, int) { gutter->update(); });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        caretOn = true;
        updateSelection();
        if (autoAt >= 0)
            updatePrefix();
        notify("更新界面");
    });
    connect(this, &QPlainTextEdit::selectionChanged, this, [this] { notify("更新界面"); });
    connect(&blink, &QTimer::timeout, this, [this] {
        caretOn = !caretOn;
        viewport()->update(cursorRect().adjusted(-2, -2, 5, 2));
    });
    for (auto it = settings.constBegin(); it != settings.constEnd(); ++it)
        if (fields.contains(it.key()))
            write(it.key(), it.value().toVariant().toString());
    setupVisuals();
}
bool CodeEdit::notify(const QString &event, QVariantList args) {
    auto handler = events.value(event);
    if (!handler)
        return true;
    QPointer<CodeEdit> self(this);
    handler(&args);
    return bool(self);
}
std::optional<QString> CodeEdit::read(const QString &key) const {
    int id = fields.indexOf(key);
    if (id < 0)
        return std::nullopt;
    if (logical(id))
        return options[id] ? "真" : "假";
    return QString::number(options[id]);
}
bool CodeEdit::write(const QString &key, const QString &value) {
    int id = fields.indexOf(key);
    if (id < 0)
        return false;
    int v = value.toInt();
    if (logical(id))
        v = v != 0 || value == "真" || value.compare("true", Qt::CaseInsensitive) == 0;
    if (id == 1 || id == 14)
        v = qBound(0, v, 3);
    if (id == 2 || id == 6)
        v = qBound(0, v, 2);
    if (id == 5 || id == 15)
        v = v != 0;
    if (id == 13)
        v = qMax(0, v);
    options[id] = v;
    setupVisuals();
    return true;
}
void CodeEdit::resetStyle() {
    styles[styleDefault] = {};
    auto &f = styles[styleDefault].format;
    f.setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    f.setForeground(Qt::black);
    f.setBackground(Qt::white);
}
void CodeEdit::setupVisuals() {
    setReadOnly(options[0] != 0);
    setHorizontalScrollBarPolicy(options[1] & 1 ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(options[1] & 2 ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    viewport()->setCursor(options[5] ? Qt::BusyCursor : Qt::IBeamCursor);
    setLineWrapMode(options[17] ? WidgetWidth : NoWrap);
    auto &def = styles[styleDefault].format;
    setFont(def.font());
    setTabStopDistance(switches[90] * QFontMetricsF(font()).horizontalAdvance(' '));
    auto colors = palette();
    colors.setBrush(QPalette::Base, def.background());
    colors.setBrush(QPalette::Text, def.foreground());
    colors.setColor(QPalette::HighlightedText, rgbOf(options[8]));
    colors.setColor(QPalette::Highlight, rgbOf(options[9]));
    setPalette(colors);
    int side = leftPadding;
    for (const auto &m : margins)
        side += m.width;
    setViewportMargins(side, 0, rightPadding, 0);
    gutter->setGeometry(contentsRect().x(), contentsRect().y(), side, contentsRect().height());
    if (options[13] > 0 && hasFocus())
        blink.start(qMax(50, options[13]));
    else
        blink.stop();
    caretOn = true;
    updateSelection();
    viewport()->update();
    gutter->update();
}

void CodeDocument::sync(int at, int removed, int added) {
    if (!removed && !added)
        return;
    auto plain = toPlainText();
    if (plain == index.plain && pending.isNull())
        return;
    at = qBound(0, at, qMin(index.plain.size(), plain.size()));
    removed = qBound(0, removed, index.plain.size() - at);
    added = qBound(0, added, plain.size() - at);
    auto inserted = plain.mid(at, added);
    auto mode = views.isEmpty() ? 0 : views.last()->options[6];
    auto supplied = std::exchange(pending, QString{});
    auto raw = !supplied.isNull() && normalized(supplied) == inserted
                   ? supplied
                   : QString(inserted).replace("\n", lineBreak(mode));
    int left = index.source(at), right = index.source(at + removed);
    int start = index.byte(at), count = index.byte(at + removed) - start;
    auto source = index.raw;
    source.replace(left, right - left, raw);
    if (normalized(source) != plain) {
        source = QString(plain).replace("\n", lineBreak(mode));
        start = 0;
        count = index.size();
    }
    int before = index.size();
    index.assign(std::move(source));
    auto size = index.size() - before + count;
    if (size < 0 || size > index.size()) {
        start = 0;
        count = before;
        size = index.size();
    }
    QByteArray blanks(size, 0);
    for (auto bytes : {&styled, &manual, &lexical})
        bytes->replace(start, count, blanks);
    stylePos = qMin(stylePos, index.size());
    styledEnd = qMin(styledEnd, start);
    for (auto view : views) {
        view->searchAt = qMin(view->searchAt, index.size());
        view->braceHighlights.clear();
    }
}
bool CodeEdit::writable() {
    if (!isReadOnly())
        return true;
    notify("错误写操作");
    return false;
}
void CodeEdit::select(int start, int end) {
    auto c = textCursor();
    c.setPosition(doc->index.qt(start));
    c.setPosition(doc->index.qt(end < 0 ? doc->index.size() : end), QTextCursor::KeepAnchor);
    setTextCursor(c);
    ensureCursorVisible();
}
void CodeEdit::replaceRange(int start, int end, QString text, bool move) {
    if (!writable())
        return;
    QPointer<CodeEdit> self(this);
    auto target = doc;
    target->activate(this);
    auto c = textCursor();
    c.setPosition(doc->index.qt(start));
    c.setPosition(doc->index.qt(end), QTextCursor::KeepAnchor);
    auto inserted = normalized(text);
    LineEndings *endings = nullptr;
    if (target->isUndoRedoEnabled() &&
        (inserted.contains('\n') ||
         target->index.plain.midRef(c.selectionStart(), c.selectionEnd() - c.selectionStart())
             .contains('\n'))) {
        auto begin = target->index.source(c.selectionStart());
        auto old = target->index.raw.mid(begin, target->index.source(c.selectionEnd()) - begin);
        endings = new LineEndings(target->pending, std::move(old), text);
    }
    target->pending = text;
    c.beginEditBlock();
    if (text.isEmpty())
        c.removeSelectedText();
    else
        c.insertText(inserted);
    if (endings)
        target->appendUndoItem(endings);
    c.endEditBlock();
    if (target)
        target->pending.clear();
    if (move && self && target && self->doc == target)
        setTextCursor(c);
}
int CodeEdit::column(int pos) const {
    int end = qBound(0, pos, doc->index.size());
    int at = startOf(document()->findBlock(doc->index.qt(end)));
    int width = 0, tab = switches[90];
    for (int i = qMax(0, at); i < end; ++i) {
        char ch = doc->index.bytes[i];
        if (ch == '\n' || ch == '\r')
            break;
        if (ch == '\t')
            width += tab - width % tab;
        else
            ++width;
    }
    return width;
}
void CodeEdit::indent(QTextBlock line, int width) {
    if (!line.isValid())
        return;
    width = qBound(0, width, 65536);
    auto at = firstNonSpace(line.text());
    auto tabs = switches[92] ? width / switches[90] : 0;
    replaceRange(startOf(line), doc->index.byte(line.position() + at),
                 QString(tabs, '\t') + QString(width - tabs * switches[90], ' '), false);
}
int CodeEdit::matching(int start) const {
    auto pairs = QString("()[]{}<>（）【】〔〕｛｝");
    if (start < 0 || start >= doc->index.size())
        return -1;
    auto at = doc->index.qt(start);
    int k = pairs.indexOf(doc->index.plain.at(at));
    if (k < 0)
        return -1;
    auto from = pairs[k], to = pairs[k ^ 1];
    int step = k % 2 ? -1 : 1, depth = 1;
    int style = styleAt(start);
    for (int i = at + step; i >= 0 && i < doc->index.plain.size(); i += step) {
        auto ch = doc->index.plain.at(i);
        if ((ch != from && ch != to) || styleAt(doc->index.byte(i)) != style)
            continue;
        if (ch == from)
            ++depth;
        if (ch == to && !--depth)
            return doc->index.byte(i);
    }
    return -1;
}
QPair<int, int> CodeEdit::findRange(int flags, int start, int end, const QString &query) const {
    if (query.isEmpty())
        return {-1, -1};
    start = qBound(0, start, doc->index.size());
    end = end < 0 ? doc->index.size() : qMin(end, doc->index.size());
    bool reverse = start > end;
    int first = doc->index.qt(qMin(start, end)), last = doc->index.qt(qMax(start, end));
    auto pattern = normalized(query);
    if (!(flags & findRegex))
        pattern = QRegularExpression::escape(pattern);
    if (flags & findWhole)
        pattern = "(?<!\\w)(?:" + pattern + ")(?!\\w)";
    QRegularExpression regex(pattern, QRegularExpression::UseUnicodePropertiesOption);
    if (!(flags & findCase))
        regex.setPatternOptions(regex.patternOptions() | QRegularExpression::CaseInsensitiveOption);
    if (!regex.isValid())
        return {-1, -1};
    QPair<int, int> result{-1, -1};
    auto matches = regex.globalMatch(doc->index.plain, first);
    while (matches.hasNext()) {
        auto match = matches.next();
        if (match.capturedEnd() > last)
            break;
        result = {doc->index.byte(match.capturedStart()), doc->index.byte(match.capturedEnd())};
        if (!reverse)
            break;
    }
    return result;
}
int CodeEdit::styleAt(int byte) const {
    if (byte < 0 || byte >= doc->index.size())
        return 0;
    int mask = quint8(doc->manual.at(byte));
    return (quint8(doc->lexical.at(byte)) & ~mask) | (quint8(doc->styled.at(byte)) & mask);
}
void CodeEdit::paintStyles(int at, int length, const QByteArray &values, int mask) {
    if (at < 0 || at >= doc->index.size() || length <= 0 || values.isEmpty())
        return;
    int end = at + qMin(doc->index.size() - at, length);
    for (int i = at; i < end; ++i) {
        int value = quint8(values.at(values.size() == 1 ? 0 : i - at));
        doc->styled[i] = char((quint8(doc->styled[i]) & ~mask) | (value & mask));
        doc->manual[i] = char(quint8(doc->manual[i]) | mask);
    }
    doc->stylePos = end;
    doc->styledEnd = qMax(doc->styledEnd, end);
    auto last = doc->index.qt(end);
    for (auto b = document()->findBlock(doc->index.qt(at)); b.isValid() && b.position() <= last;
         b = b.next())
        doc->highlighter->rehighlightBlock(b);
}
void CodeEdit::updateSelection() {
    QList<QTextEdit::ExtraSelection> selections;
    if (options[11]) {
        QTextEdit::ExtraSelection line;
        line.cursor = textCursor();
        line.cursor.clearSelection();
        line.format.setBackground(rgbOf(options[12]));
        line.format.setProperty(QTextFormat::FullWidthSelection, true);
        selections.append(line);
    }
    for (auto item : braceHighlights) {
        if (item.first < 0 || item.first >= doc->index.size())
            continue;
        QTextEdit::ExtraSelection brace;
        brace.cursor = textCursor();
        brace.cursor.setPosition(doc->index.qt(item.first));
        brace.cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        brace.format = styles[item.second].format;
        selections << brace;
    }
    setExtraSelections(selections);
}
void CodeEdit::recolor() {
    doc->activate(this);
    doc->highlighter->rehighlight();
    if (doc->lexer > 1)
        doc->styledEnd = doc->index.size();
    updateSelection();
    gutter->update();
}

// The classic lexer style numbers differ between languages. Keep the lexer's
// bytes separate from explicit styling so a repaint never erases indicators.
struct LexStyle {
    int line = 2, comment = 1, number = 4, string = 6, character = 7, keyword = 5, op = 10, name = 11,
        pre = 9;
    QString prefix = "//";
};
LexStyle language(int lexer) {
    switch (lexer) {
        case 2:
            return {1, 12, 2, 3, 4, 5, 10, 11, 0, "#"};
        case 6:
        case 22:
        case 25:
        case 48:
        case 62:
            return {2, 1, 4, 6, 7, 5, 10, 11, 9, "#"};
        case 7:
        case 15:
        case 55:
            return {2, 1, 4, 6, 7, 5, 10, 11, 9, "--"};
        case 8:
        case 28:
        case 51:
            return {1, 1, 2, 4, 4, 3, 6, 7, 5, "'"};
        case 11:
            return {1, 1, 2, 2, 2, 5, 4, 2, 3, "#"};
        case 12:
            return {1, 1, 6, 6, 6, 2, 7, 6, 3, "REM "};
        case 21:
            return {1, 1, 2, 6, 6, 3, 10, 9, 0, ";"};
        case 29:
            return {82, 82, 83, 85, 85, 84, 86, 86, 0, "'"};
        case 30:
        case 69:
            return {125, 124, 122, 119, 120, 121, 127, 118, 0, "//"};
        case 32:
            return {1, 1, 3, 8, 5, 4, 6, 6, 0, "%"};
        case 34:
            return {1, 11, 2, 3, 11, 6, 4, 5, 9, ";"};
        case 36:
            return {1, 1, 2, 3, 4, 8, 6, 7, 11, "!"};
        case 38:
            return {9, 9, 8, 13, 14, 15, 5, 6, 12, ""};
        case 68:
            return {13, 14, 3, 4, 5, 2, 11, 1, 0, "--"};
        default:
            return {};
    }
}

void Highlight::highlightBlock(const QString &text) {
    if (source->views.isEmpty())
        return;
    auto &e = *source->views.last();
    const auto &idx = source->index;
    auto base = currentBlock().position();
    if (base < 0 || base + text.size() > idx.plain.size())
        return;
    int lexer = source->lexer;
    auto token = language(lexer);
    int state = qMax(0, previousBlockState());
    setCurrentBlockState(0);
    auto set = [&](int a, int b, int style) {
        auto start = idx.byte(base + a), end = idx.byte(base + b);
        if (end > start && end <= source->lexical.size())
            std::fill(source->lexical.begin() + start, source->lexical.begin() + end, char(style));
    };
    set(0, text.size(), 0);
    int first = firstNonSpace(text);
    bool xml = lexer == 4 || lexer == 5;
    bool insensitive = lexer == 7 || lexer == 8 || lexer == 12 || lexer == 34 || lexer == 36 || lexer == 55;
    for (int i = 0; lexer > 1 && i < text.size();) {
        if (state == 1 || state == 2 || state == 3) {
            auto end = state == 1   ? (xml ? QString("-->") : QString("*/"))
                       : state == 2 ? QString("'''")
                                    : QString("\"\"\"");
            auto j = text.indexOf(end, i);
            int next = j < 0 ? text.size() : j + end.size();
            set(i, next, state == 1 ? (xml ? 9 : token.comment) : state == 2 ? 6 : 7);
            if (j < 0) {
                setCurrentBlockState(state);
                break;
            }
            i = next;
            state = 0;
            continue;
        }
        auto ch = text[i];
        if (ch.isSpace()) {
            ++i;
            continue;
        }
        if (lexer == 16) {
            set(0, text.size(), ch == '+' ? 6 : ch == '-' ? 5 : ch == '@' ? 4 : ch == ' ' ? 0 : 1);
            break;
        }
        if (xml && text.midRef(i, 4) == "<!--") {
            set(i, i + 4, 9);
            state = 1;
            i += 4;
            continue;
        }
        if (!xml && !token.prefix.isEmpty() && text.midRef(i, token.prefix.size()) == token.prefix) {
            set(i, text.size(), token.line);
            break;
        }
        if (!xml && text.midRef(i, 2) == "/*") {
            set(i, i + 2, token.comment);
            i += 2;
            state = 1;
            continue;
        }
        if (lexer == 3 && i == first && ch == '#') {
            set(i, text.size(), token.pre);
            break;
        }
        if (xml && (ch == '<' || ch == '>')) {
            state = ch == '<' ? 4 : 0;
            set(i, i + 1, 1);
            ++i;
            if (i < text.size() && text[i] == '/') {
                set(i, i + 1, 1);
                ++i;
            }
            if (state == 4) {
                auto start = i;
                while (i < text.size() && (text[i].isLetterOrNumber() || QString(":-_").contains(text[i])))
                    ++i;
                set(start, i, 1);
            }
            continue;
        }
        if (xml && !state) {
            ++i;
            continue;
        }
        auto start = i++;
        if (ch == '"' || ch == '\'') {
            if (lexer == 2 && text.midRef(start, 3) == QString(3, ch)) {
                state = ch == '\'' ? 2 : 3;
                i = start + 3;
                set(start, i, state == 2 ? 6 : 7);
                continue;
            }
            while (i < text.size()) {
                auto c = text[i++];
                if (c == '\\' && i < text.size())
                    ++i;
                else if (c == ch)
                    break;
            }
            set(start, i, ch == '"' ? token.string : token.character);
        } else if (ch.isDigit()) {
            while (i < text.size() && (text[i].isLetterOrNumber() || text[i] == '.' || text[i] == '_'))
                ++i;
            set(start, i, xml ? 5 : token.number);
        } else if (ch.isLetter() || ch == '_') {
            while (i < text.size() && (text[i].isLetterOrNumber() || text[i] == '_'))
                ++i;
            auto word = text.mid(start, i - start);
            int style = xml ? 3 : token.name;
            for (auto it = source->keywords.cbegin(); it != source->keywords.cend(); ++it)
                if (it->contains(word) || (insensitive && it->contains(word.toLower()))) {
                    style = it.key() == 0 ? token.keyword : lexer == 15 ? 12 + it.key() : 16;
                    break;
                }
            set(start, i, style);
        } else
            set(start, i, xml ? 8 : token.op);
    }
    if (state)
        setCurrentBlockState(state);
    auto mask = (1 << source->styleBits) - 1;
    for (int i = 0; i < text.size();) {
        auto style = e.styleAt(idx.byte(base + i));
        int start = i++;
        while (i < text.size() && e.styleAt(idx.byte(base + i)) == style)
            ++i;
        auto f = e.styles[style & mask].format;
        for (int n = 0; n < 3; ++n)
            if ((style & ~mask) & (32 << n)) {
                auto ind = e.indicators[n];
                if (ind.style == 5)
                    continue;
                f.setUnderlineColor(rgbOf(ind.color));
                if (ind.style == 4)
                    f.setFontStrikeOut(true);
                else if (ind.style == 6)
                    f.setTextOutline(QPen(rgbOf(ind.color), .5));
                else
                    f.setUnderlineStyle(ind.style == 1   ? QTextCharFormat::WaveUnderline
                                        : ind.style == 2 ? QTextCharFormat::DotLine
                                        : ind.style == 3 ? QTextCharFormat::DashUnderline
                                                         : QTextCharFormat::SingleUnderline);
            }
        if (e.styles[style & mask].eol)
            f.setProperty(QTextFormat::FullWidthSelection, true);
        setFormat(start, i - start, f);
    }
}

void CodeEdit::paintMarker(QPainter &p, QRect area, int number) {
    const auto &m = marks[number];
    auto type = m.style;
    auto center = area.center();
    int r = qMax(1, qMin(area.width(), area.height()) / 2 - 2);
    QRect box(center.x() - r, center.y() - r, 2 * r, 2 * r);
    p.save();
    p.setClipRect(area, Qt::IntersectClip);
    p.setPen(rgbOf(m.fg));
    p.setBrush(rgbOf(m.bg));
    auto h = [&] {
        p.drawLine(center.x() - r + 1, center.y(), center.x() + r - 1, center.y());
    };
    auto v = [&] {
        p.drawLine(center.x(), center.y() - r + 1, center.x(), center.y() + r - 1);
    };
    if (!m.icon.isNull())
        p.drawPixmap(box, m.icon);
    else if (type == 0)
        p.drawEllipse(box);
    else if (type == 1)
        p.drawRoundedRect(box, 2, 2);
    else if (type == 2 || type == 4 || type == 6) {
        p.translate(center);
        if (type == 6)
            p.rotate(90);
        p.drawPolygon(QVector<QPoint>{{-r, -r}, {r, 0}, {-r, r}});
    } else if (type == 3)
        p.drawRect(box);
    else if (type == 7 || type == 8) {
        h();
        if (type == 8)
            v();
    } else if (type == 9 || type == 10 || type == 11 || type == 16 || type == 17) {
        p.drawLine(center.x(), area.top(), center.x(),
                   type == 10 || type == 16 ? center.y() : area.bottom());
        if (type != 9)
            p.drawLine(center.x(), center.y(), area.right(), center.y());
    } else if (type >= 12 && type <= 21) {
        if (type % 2)
            p.drawLine(center.x(), area.top(), center.x(), area.bottom());
        if (type >= 18)
            p.drawEllipse(box);
        else
            p.drawRect(box);
        h();
        if (type == 12 || type == 13 || type == 18 || type == 19)
            v();
    } else if (type == 22)
        p.fillRect(area, rgbOf(m.bg));
    else if (type == 23)
        for (int i = -1; i <= 1; ++i)
            p.drawEllipse(center + QPoint(i * r / 2, 0), 1, 1);
    p.restore();
}
void CodeEdit::paintGutter(QPaintEvent *ev) {
    QPainter p(gutter);
    auto style = styles[styleNumbers].format;
    p.fillRect(ev->rect(),
               style.background().style() == Qt::NoBrush ? palette().window() : style.background());
    p.setFont(style.font().resolve(font()));
    p.setPen(style.foreground().style() == Qt::NoBrush ? palette().text().color()
                                                       : style.foreground().color());
    for (auto b = firstVisibleBlock(); b.isValid(); b = b.next()) {
        if (!b.isVisible())
            continue;
        int top = qRound(blockBoundingGeometry(b).translated(contentOffset()).top());
        if (top > ev->rect().bottom())
            break;
        auto h = qMax(fontMetrics().height(), qRound(blockBoundingRect(b).height()));
        if (top + h < ev->rect().top())
            continue;
        int left = 0;
        auto bits = markers(b);
        if (level(b) & foldHeader)
            bits |= quint32(1) << (expanded(b) ? 31 : 30);
        else if ((level(b) & foldMask) > foldBase)
            bits |= quint32(1) << 29;
        for (auto &m : margins) {
            if (!m.width)
                continue;
            QRect area(left, top, m.width, h);
            auto first = area;
            first.setHeight(fontMetrics().height());
            if (m.type == 1)
                p.drawText(first.adjusted(0, 0, -3, 0), Qt::AlignRight | Qt::AlignVCenter,
                           QString::number(b.blockNumber() + 1));
            else {
                if (m.mask & 0xfe000000u) {
                    p.fillRect(area, rgbOf(foldColor));
                    p.fillRect(area.adjusted(0, 0, 1 - m.width, 0), rgbOf(foldLight));
                }
                for (int i = 0; i < 32; ++i)
                    if (bits & m.mask & (quint32(1) << i))
                        paintMarker(p, first, i);
            }
            left += m.width;
        }
    }
}
void CodeEdit::clickMargin(QMouseEvent *ev) {
    int x = ev->pos().x();
    auto b = cursorForPosition({0, ev->pos().y()}).block();
    for (int i = 0; i < 3; ++i) {
        auto m = margins[i];
        if (x >= m.width) {
            x -= m.width;
            continue;
        }
        auto mods = ev->modifiers();
        int keys = (mods & Qt::ControlModifier ? 1 : 0) | (mods & Qt::ShiftModifier ? 2 : 0) |
                   (mods & Qt::AltModifier ? 4 : 0);
        if (m.mouse && events.contains("旁注栏被单击"))
            notify("旁注栏被单击", {keys, startOf(b), i});
        else if ((m.mask & 0xfe000000u) && (level(b) & foldHeader)) {
            info(b, true)->expanded = !expanded(b);
            foldLines();
        }
        break;
    }
}
bool CodeEdit::eventFilter(QObject *obj, QEvent *ev) {
    if (obj == gutter) {
        if (ev->type() == QEvent::Paint) {
            paintGutter(static_cast<QPaintEvent *>(ev));
            return true;
        }
        if (ev->type() == QEvent::MouseButtonPress) {
            clickMargin(static_cast<QMouseEvent *>(ev));
            return true;
        }
    }
    if (obj == tip && ev->type() == QEvent::MouseButtonPress) {
        auto mouse = static_cast<QMouseEvent *>(ev);
        int area =
            mouse->x() <= tip->fontMetrics().height() ? (mouse->y() <= tip->height() / 2 ? 1 : 2) : 0;
        notify("提示块被单击", {area});
        return true;
    }
    return QPlainTextEdit::eventFilter(obj, ev);
}
void CodeEdit::resizeEvent(QResizeEvent *ev) {
    QPlainTextEdit::resizeEvent(ev);
    gutter->setGeometry(contentsRect().x(), contentsRect().y(), gutter->width(), contentsRect().height());
}
void CodeEdit::paintEvent(QPaintEvent *ev) {
    QPlainTextEdit::paintEvent(ev);
    if (painting)
        return;
    painting = true;
    QPainter p(viewport());
    auto space = QFontMetricsF(font()).horizontalAdvance(' ');
    for (auto block = firstVisibleBlock(); block.isValid(); block = block.next()) {
        if (!block.isVisible())
            continue;
        auto origin = blockBoundingGeometry(block).translated(contentOffset()).topLeft();
        if (origin.y() > ev->rect().bottom())
            break;
        auto h = blockBoundingRect(block).height();
        if (origin.y() + h < ev->rect().top())
            continue;
        int bottom = qRound(origin.y() + h) - 1;
        if (underline || ((level(block) & foldHeader) && !expanded(block) && foldFlags)) {
            p.setPen(rgbOf(underlineColor));
            p.drawLine(0, bottom, viewport()->width(), bottom);
        }
        auto flags = markers(block);
        for (int n = 0; flags && n < 32; ++n)
            if (marks[n].style == 22 && (flags & (quint32(1) << n))) {
                auto color = rgbOf(marks[n].bg);
                color.setAlpha(100);
                p.fillRect(QRectF(0, origin.y(), viewport()->width(), h), color);
            }
        if (!options[2] && !options[7] && !options[16])
            continue;
        auto text = block.text();
        auto indent = firstNonSpace(text);
        if (options[16]) {
            auto col = column(doc->index.byte(block.position() + indent));
            int width = indentWidth();
            auto offset = origin.x() + document()->documentMargin();
            for (qint64 j = width; j <= col; j += width) {
                double x = offset + space * j;
                if (x > viewport()->width())
                    break;
                auto style = j == switches[106] ? styleMatch : styleGuide;
                p.setPen(QPen(styles[style].format.foreground(), 1, Qt::DotLine));
                p.drawLine(QPointF(x, origin.y()), QPointF(x, bottom));
            }
        }
        auto layout = block.layout();
        for (int i = 0; i < layout->lineCount(); ++i) {
            auto row = layout->lineAt(i);
            if (!row.isValid())
                continue;
            auto end = row.textStart() + row.textLength();
            if (options[2])
                for (int j = row.textStart(); j < end && j < text.size(); ++j) {
                    if (options[2] == 2 && j < indent)
                        continue;
                    if (text[j] != ' ' && text[j] != '\t')
                        continue;
                    auto left = origin.x() + row.cursorToX(j), right = origin.x() + row.cursorToX(j + 1);
                    double y = origin.y() + row.y();
                    if (right < 0 || left >= viewport()->width())
                        continue;
                    if (!textCursor().hasSelection() ||
                        block.position() + j < textCursor().selectionStart() ||
                        block.position() + j >= textCursor().selectionEnd())
                        p.fillRect(QRectF(left, y, right - left, row.height()), rgbOf(options[4]));
                    p.setPen(rgbOf(options[3]));
                    auto mid = y + row.height() / 2;
                    if (text[j] == ' ')
                        p.drawPoint(QPointF((left + right) / 2, mid));
                    else {
                        p.drawLine(QPointF(left + 2, mid), QPointF(right - 2, mid));
                        p.drawLine(QPointF(right - 5, mid - 3), QPointF(right - 2, mid));
                        p.drawLine(QPointF(right - 5, mid + 3), QPointF(right - 2, mid));
                    }
                }
            if (options[7] && block.next().isValid() && i + 1 == layout->lineCount()) {
                auto eol = doc->index.range(endOf(block), nextOf(block));
                p.setPen(rgbOf(options[3]));
                p.drawText(QPointF(origin.x() + row.cursorToX(end), origin.y() + row.y() + row.ascent()),
                           eol == "\r\n" ? "CRLF"
                           : eol == "\r" ? "CR"
                                         : "LF");
            }
        }
    }
    if (hasFocus() && caretOn && options[14] > 0) {
        auto rect = cursorRect();
        rect.setWidth(qMin(3, options[14]));
        p.fillRect(rect, rgbOf(options[10]));
    }
    p.end();
    if (notify("显示完成"))
        painting = false;
}

void CodeEdit::foldLines() {
    QVector<int> collapsed;
    for (auto b = document()->begin(); b.isValid(); b = b.next()) {
        auto state = info(b);
        int value = level(b), depth = value & foldMask;
        while (!collapsed.isEmpty() && depth <= collapsed.back() && !(value & foldWhite))
            collapsed.removeLast();
        bool visible = collapsed.isEmpty() && (!state || !state->hidden);
        if (visible != b.isVisible()) {
            b.setVisible(visible);
            b.setLineCount(visible ? qMax(1, b.layout()->lineCount()) : 0);
        }
        if ((value & foldHeader) && !expanded(b))
            collapsed << depth;
    }
    document()->markContentsDirty(0, document()->characterCount());
    viewport()->update();
    gutter->update();
}
int CodeEdit::foldParent(int line) const {
    auto b = block(line);
    if (!b.isValid())
        return -1;
    int expected = level(b) & foldMask;
    for (b = b.previous(); b.isValid(); b = b.previous()) {
        auto v = level(b);
        if ((v & foldHeader) && (v & foldMask) < expected)
            return b.blockNumber();
    }
    return -1;
}
int CodeEdit::lastChild(int line, int number) const {
    auto b = block(line);
    if (!b.isValid())
        return -1;
    auto base = (number < 0 ? level(b) : number) & foldMask;
    for (b = b.next(); b.isValid(); b = b.next()) {
        auto current = level(b);
        if ((current & foldMask) <= base && !(current & foldWhite))
            break;
        line = b.blockNumber();
    }
    return line;
}
void CodeEdit::reveal(int line) {
    auto b = block(line);
    if (!b.isValid())
        return;
    if (auto i = info(b))
        i->hidden = false;
    for (int p = foldParent(line); p >= 0; p = foldParent(p))
        info(block(p), true)->expanded = true;
    foldLines();
    auto cursor = QTextCursor(b);
    auto rect = cursorRect(cursor);
    if (rect.bottom() > viewport()->height() || rect.top() < 0)
        verticalScrollBar()->setValue(qMax(0, b.firstLineNumber() - 1));
}

void CodeEdit::positionPopup(QWidget *widget, int at) {
    auto cursor = textCursor();
    cursor.setPosition(doc->index.qt(at));
    auto box = cursorRect(cursor);
    auto point = viewport()->mapToGlobal(box.bottomLeft() + QPoint(0, 2));
    auto screen = QGuiApplication::screenAt(point);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        auto area = screen->availableGeometry();
        if (point.y() + widget->height() > area.bottom())
            point.ry() -= widget->height() + box.height() + 4;
        point.setX(qMax(area.left(), qMin(point.x(), area.right() - widget->width() + 1)));
        point.setY(qMax(area.top(), point.y()));
    }
    widget->move(point);
    widget->show();
}
void CodeEdit::showList(int prefix, const QString &list, std::optional<int> type) {
    cancel();
    auto entries = list.split(separator, Qt::SkipEmptyParts);
    if (entries.isEmpty())
        return;
    autoAt = position();
    autoPrefix = qMax(0, autoAt - qMax(0, prefix));
    userList = type.has_value();
    listType = type.value_or(0);
    popup->setFont(font());
    popup->addItems(entries);
    popup->setCurrentRow(0);
    if (!userList && switches[143] && popup->count() == 1) {
        complete();
        return;
    }
    auto metrics = popup->fontMetrics();
    int maxWidth = switches[151] > 0 ? switches[151] * qMax(1, metrics.averageCharWidth()) : 1200;
    int width = qBound(48, qMin(maxWidth + 24, popup->sizeHintForColumn(0) + 24), 1200);
    int rows = qMin(switches[149] > 0 ? switches[149] : popup->count(), popup->count());
    popup->resize(width, qBound(20, qMin(100, rows) * qMax(1, popup->sizeHintForRow(0)) + 4, 900));
    updatePrefix();
    if (autoAt >= 0)
        positionPopup(popup, autoPrefix);
}
void CodeEdit::pickPrefix(const QString &prefix) {
    if (autoAt < 0)
        return;
    auto sensitivity = switches[145] ? Qt::CaseInsensitive : Qt::CaseSensitive;
    for (int i = 0; i < popup->count(); ++i)
        if (popup->item(i)->text().startsWith(prefix, sensitivity)) {
            popup->setCurrentRow(i);
            popup->scrollToItem(popup->item(i));
            return;
        }
    if (switches[147])
        cancel();
    else
        popup->setCurrentRow(-1);
}
void CodeEdit::updatePrefix() {
    if (autoAt < 0)
        return;
    auto pos = position();
    if (pos < autoPrefix || (pos < autoAt && switches[140])) {
        cancel();
        return;
    }
    pickPrefix(doc->index.range(autoPrefix, pos));
}
void CodeEdit::complete() {
    if (autoAt < 0 || completing)
        return;
    auto item = popup->currentItem();
    if (!item) {
        cancel();
        return;
    }
    auto choice = item->text();
    int start = autoPrefix;
    if (userList) {
        cancel();
        notify("用户列表被选择", {listType, choice});
        return;
    }
    // The selection event runs *before* insertion. Its handler can cancel the
    // selection or replace this list with new candidates.
    auto revision = listRevision;
    completing = true;
    if (!notify("自动完成项被选择", {start, choice}))
        return;
    completing = false;
    if (revision != listRevision)
        return;
    cancel();
    replaceRange(start, position(), choice);
}
void CodeEdit::cancel() {
    ++listRevision;
    autoAt = -1;
    popup->hide();
    popup->clear();
}
void CodeEdit::showTip() {
    if (callAt < 0)
        return;
    auto color = [](int n) {
        return rgbOf(n).name();
    };
    auto escaped = [](QString s) {
        return s.toHtmlEscaped().replace("\r\n", "\n").replace('\n', "<br>").replace(' ', "&nbsp;");
    };
    Positions sample;
    sample.assign(tipText);
    int a = qBound(0, callStart, sample.size()), b = qBound(a, callEnd, sample.size());
    auto html = escaped(sample.range(0, a)) + "<strong style='color:" + color(callHighlight) + "'>" +
                escaped(sample.range(a, b)) + "</strong>" + escaped(sample.range(b, -1));
    tip->setStyleSheet("QLabel{color:" + color(callFore) + ";background:" + color(callBack) +
                       ";border:1px solid #777;}");
    tip->setFont(font());
    tip->setText(html);
    tip->adjustSize();
    positionPopup(tip, callAt);
}
void CodeEdit::dismissTip() {
    tip->hide();
    callAt = -1;
}
void CodeEdit::focusOutEvent(QFocusEvent *ev) {
    blink.stop();
    if (ev->reason() != Qt::PopupFocusReason) {
        cancel();
        dismissTip();
    }
    QPlainTextEdit::focusOutEvent(ev);
}
void CodeEdit::focusInEvent(QFocusEvent *ev) {
    if (doc)
        doc->activate(this);
    QPlainTextEdit::focusInEvent(ev);
    caretOn = true;
    if (options[13] > 0)
        blink.start(qMax(50, options[13]));
}
void CodeEdit::textInput(const QString &text) {
    for (int i = 0; i < text.size();) {
        int length =
            (text[i].isHighSurrogate() && i + 1 < text.size() && text[i + 1].isLowSurrogate()) ? 2 : 1;
        if (!notify("处理新字符", {text.mid(i, length)}))
            return;
        i += length;
    }
}
void CodeEdit::keyPressEvent(QKeyEvent *ev) {
    int key = ev->key();
    auto value = ev->text();
    QPointer<CodeEdit> self(this);
    if (autoAt >= 0) {
        if (key == Qt::Key_Escape) {
            cancel();
            return;
        }
        if (key == Qt::Key_Tab || key == Qt::Key_Return || key == Qt::Key_Enter) {
            complete();
            return;
        }
        if (key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
            int step = (key == Qt::Key_PageUp || key == Qt::Key_PageDown) ? qMax(1, switches[149]) : 1;
            if (key == Qt::Key_PageUp || key == Qt::Key_Up)
                step = -step;
            popup->setCurrentRow(qBound(0, popup->currentRow() + step, popup->count() - 1));
            return;
        }
        if (!value.isEmpty() && fillChars.contains(value.at(0)))
            complete();
        else if (!value.isEmpty() && stopChars.contains(value.at(0)))
            cancel();
        if (!self)
            return;
    }
    if (callAt >= 0 && key == Qt::Key_Escape) {
        dismissTip();
        return;
    }
    bool input = !value.isEmpty() && !ev->modifiers().testFlag(Qt::ControlModifier) &&
                 !ev->modifiers().testFlag(Qt::MetaModifier);
    if (isReadOnly() && (input || key == Qt::Key_Backspace || key == Qt::Key_Delete ||
                         ev->matches(QKeySequence::Cut) || ev->matches(QKeySequence::Paste))) {
        notify("错误写操作");
        return;
    }
    auto c = textCursor();
    auto b = c.block();
    if (!isReadOnly() && (key == Qt::Key_Tab || key == Qt::Key_Backtab)) {
        auto width = indentWidth();
        int col = column(position());
        if (key == Qt::Key_Backtab ||
            (switches[96] && (c.hasSelection() || c.positionInBlock() <= firstNonSpace(b.text())))) {
            auto start = document()->findBlock(c.selectionStart()),
                 end = document()->findBlock(c.selectionEnd());
            if (c.hasSelection() && c.selectionEnd() == end.position())
                end = end.previous();
            c.beginEditBlock();
            // The edit block commits the byte index only once. Editing from
            // the last line keeps the earlier offsets valid until then.
            for (auto line = end; line.isValid() && line.blockNumber() >= start.blockNumber();
                 line = line.previous()) {
                auto n = column(doc->index.byte(line.position() + firstNonSpace(line.text())));
                indent(line, n + (key == Qt::Key_Backtab ? -width : width));
            }
            c.endEditBlock();
            return;
        }
        auto tab = switches[90];
        auto insert = switches[92] ? QString("\t") : QString(tab - col % tab, ' ');
        replaceRange(selectionStart(), selectionEnd(), insert);
        if (self)
            textInput(insert);
        return;
    }
    if (!isReadOnly() && key == Qt::Key_Backspace && switches[98] && !c.hasSelection() &&
        c.positionInBlock() > 0 && c.positionInBlock() <= firstNonSpace(b.text())) {
        int col = column(position());
        indent(b, (col - 1) / indentWidth() * indentWidth());
        return;
    }
    auto rev = document()->revision();
    QPlainTextEdit::keyPressEvent(ev);
    if (self && input && document()->revision() != rev && key != Qt::Key_Backspace && key != Qt::Key_Delete)
        textInput(key == Qt::Key_Return || key == Qt::Key_Enter ? lineBreak(options[6]) : value);
}
void CodeEdit::inputMethodEvent(QInputMethodEvent *ev) {
    auto text = ev->commitString();
    if (isReadOnly() && !text.isEmpty()) {
        notify("错误写操作");
        return;
    }
    QPointer<CodeEdit> self(this);
    QPlainTextEdit::inputMethodEvent(ev);
    if (self && !text.isEmpty())
        textInput(text);
}
void CodeEdit::contextMenuEvent(QContextMenuEvent *ev) {
    if (context)
        QPlainTextEdit::contextMenuEvent(ev);
    else
        ev->accept();
}

std::optional<QVariant> CodeEdit::command(int op, const QVariantList &args) {
    if (!doc || thread() != QThread::currentThread())
        return std::nullopt;
    auto n = [&](int i, int fallback = 0) {
        return args.value(i).isValid() ? args[i].toInt() : fallback;
    };
    auto str = [&](int i) {
        return args.value(i).toString();
    };
    auto out = [&](int i, int value) {
        if (auto ptr = static_cast<i32 *>(args.value(i).value<void *>()))
            *ptr = value;
    };
    int a = n(0), b = n(1);
    auto row = block(a);
    auto value = [&](int i, int length) {
        auto s = str(i);
        if (length < 0)
            return s;
        Positions p;
        p.assign(s);
        return p.range(0, length);
    };
    switch (op) {
        case 0:
            return doc->index.range(0, a);
        case 1:
            replaceRange(0, doc->index.size(), str(0));
            if (!isReadOnly())
                select(0, 0);
            break;
        case 2:
            return row.isValid() ? doc->index.range(startOf(row), nextOf(row)) : QString{};
        case 3:
            replaceRange(selectionStart(), selectionEnd(), str(0));
            break;
        case 4:
            return doc->index.range(a, b);
        case 5: {
            a = qBound(0, a, doc->index.size());
            b = b < 0 ? doc->index.size() : qBound(a, b, doc->index.size());
            if (b - a > INT_MAX / 2)
                return QByteArray{};
            QByteArray bytes(2 * (b - a), Qt::Uninitialized);
            for (int i = a; i < b; ++i) {
                bytes[2 * (i - a)] = doc->index.bytes[i];
                bytes[2 * (i - a) + 1] = char(styleAt(i));
            }
            return bytes;
        }
        case 6:
            document()->setModified(false);
            break;
        case 7:
            replaceRange(position(), position(), value(0, n(1, -1)));
            break;
        case 8: {
            if (!writable())
                break;
            auto input = args.value(0).toByteArray();
            int length = n(1, -1);
            if (length >= 0)
                input.truncate(length);
            QByteArray raw, style;
            for (int i = 1; i < input.size(); i += 2) {
                raw += input[i - 1];
                style += input[i];
            }
            int pos = position();
            replaceRange(pos, pos, decode(raw));
            paintStyles(pos, style.size(), style, 255);
            break;
        }
        case 9: {
            auto c = textCursor();
            int x = c.anchor(), y = c.position();
            replaceRange(doc->index.size(), doc->index.size(), value(0, n(1, -1)), false);
            c.setPosition(x);
            c.setPosition(y, QTextCursor::KeepAnchor);
            setTextCursor(c);
            break;
        }
        case 10:
            if (a == -1)
                a = position();
            replaceRange(a, a, str(1), false);
            break;
        case 11:
            replaceRange(0, doc->index.size(), {});
            break;
        case 12:
            doc->styled.fill(0);
            doc->lexical.fill(0);
            doc->manual.fill(0);
            doc->styledEnd = doc->stylePos = 0;
            for (auto line = document()->begin(); line.isValid(); line = line.next())
                if (auto data = info(line)) {
                    data->level = foldBase;
                    data->expanded = true;
                }
            foldLines();
            recolor();
            break;
        case 13:
            return a >= 0 && a < doc->index.size() ? doc->index.range(a, a + 1) : QString{};
        case 14:
            return styleAt(a);
        case 15:
            doc->styleBits = qBound(1, a, 8);
            recolor();
            break;
        case 16:
            return doc->styleBits;
        case 17: {
            auto result = findRange(a, b, n(2), str(3));
            if (result.first < 0)
                return false;
            out(4, result.first);
            out(5, result.second);
            return true;
        }
        case 18:
            searchAt = selectionStart();
            return true;
        case 19:
        case 20: {
            auto result = findRange(a, searchAt, op == 19 ? doc->index.size() : 0, str(1));
            if (result.first >= 0) {
                select(result.first, result.second);
                searchAt = op == 19 ? result.second : result.first;
            }
            return result.first;
        }
        case 21:
        case 22:
            if (textCursor().hasSelection() && (op == 22 || writable())) {
                auto start = selectionStart(), end = selectionEnd();
                QApplication::clipboard()->setText(doc->index.range(start, end));
                if (op == 21)
                    replaceRange(start, end, {});
            }
            break;
        case 23:
            if (writable())
                paste();
            break;
        case 24:
            if (writable()) {
                auto c = textCursor();
                if (c.hasSelection())
                    c.removeSelectedText();
                else
                    c.deleteChar();
            }
            break;
        case 25:
            return canPaste() && !isReadOnly();
        case 26:
            QApplication::clipboard()->setText(doc->index.range(a, b));
            break;
        case 27:
            QApplication::clipboard()->setText(str(0));
            break;
        case 28:
            if (writable())
                undo();
            break;
        case 29:
            if (writable())
                redo();
            break;
        case 30:
            return document()->isUndoAvailable();
        case 31:
            return document()->isRedoAvailable();
        case 32:
            document()->clearUndoRedoStacks();
            break;
        case 33:
            setUndoRedoEnabled(a != 0);
            break;
        case 34:
            return isUndoRedoEnabled();
        case 35:
            return doc->index.size();
        case 36:
            return blockCount();
        case 37:
            return firstVisibleBlock().blockNumber();
        case 38:
            return viewport()->height() / qMax(1, fontMetrics().lineSpacing());
        case 39:
            return document()->isModified();
        case 40:
            select(a, b);
            break;
        case 41:
            select(qMax(0, a), qMax(0, a));
            break;
        case 42:
            if (row.isValid()) {
                reveal(a);
                select(startOf(row), startOf(row));
            }
            break;
        case 43:
            return position();
        case 44:
            out(0, selectionStart());
            out(1, selectionEnd());
            break;
        case 45:
            selectAll();
            break;
        case 46:
            return document()->findBlock(doc->index.qt(a)).blockNumber();
        case 47:
            return startOf(a < 0 ? textCursor().block() : row);
        case 48:
            return endOf(row);
        case 49:
            return row.isValid() ? nextOf(row) - startOf(row) : 0;
        case 50: {
            auto scroll = [](QScrollBar *bar, qint64 delta) {
                bar->setValue(int(qBound<qint64>(bar->minimum(), bar->value() + delta, bar->maximum())));
            };
            scroll(horizontalScrollBar(), qint64(a) * fontMetrics().horizontalAdvance(' '));
            scroll(verticalScrollBar(), b);
            return 1;
        }
        case 51:
            if (a >= 0 && a < 3) {
                auto c = textCursor();
                int x = c.anchor(), y = c.position();
                replaceRange(0, doc->index.size(), QString(doc->index.plain).replace("\n", lineBreak(a)),
                             false);
                c.setPosition(x);
                c.setPosition(y, QTextCursor::KeepAnchor);
                setTextCursor(c);
            }
            break;
        case 52:
        case 53:
        case 54:
        case 55:
        case 56:
        case 57:
        case 58:
        case 59: {
            if (a < 0 || a >= 3)
                return 0;
            auto &m = margins[a];
            if (op == 53)
                return m.type;
            if (op == 55)
                return m.width;
            if (op == 57)
                return qint32(m.mask);
            if (op == 59)
                return m.mouse;
            if (op == 52)
                m.type = b;
            if (op == 54)
                m.width = qBound(0, b, 4096);
            if (op == 56)
                m.mask = quint32(b);
            if (op == 58)
                m.mouse = b != 0;
            setupVisuals();
            break;
        }
        case 60:
            leftPadding = qBound(0, a, 4096);
            setupVisuals();
            break;
        case 61:
            return leftPadding;
        case 62:
            rightPadding = qBound(0, a, 4096);
            setupVisuals();
            break;
        case 63:
            return rightPadding;
        case 64:
            foldColor = a ? b : 0xdedede;
            gutter->update();
            break;
        case 65:
            foldLight = a ? b : 0xf6f6f6;
            gutter->update();
            break;
        case 66:
            resetStyle();
            setupVisuals();
            recolor();
            break;
        case 67:
            styles.fill(styles[styleDefault]);
            setupVisuals();
            recolor();
            break;
        case 68:
        case 69:
        case 70:
        case 71:
        case 72:
        case 73:
        case 74:
        case 75:
        case 76: {
            if (a < 0 || a > 255)
                break;
            auto &f = styles[a].format;
            if (op == 68 && !str(1).isEmpty())
                f.setFontFamily(str(1));
            if (op == 69 && b > 0 && b <= 512)
                f.setFontPointSize(b);
            if (op == 70)
                f.setFontWeight(b ? QFont::Bold : QFont::Normal);
            if (op == 71)
                f.setFontItalic(b != 0);
            if (op == 72)
                f.setFontUnderline(b != 0);
            if (op == 73)
                f.setForeground(rgbOf(b));
            if (op == 74)
                f.setBackground(rgbOf(b));
            if (op == 75)
                styles[a].eol = b != 0;
            if (op == 76)
                styles[a].charset = b;
            if (a == styleDefault)
                setupVisuals();
            recolor();
            break;
        }
        case 77:
            return column(a);
        case 78:
            return QFontMetrics(styles[qBound(0, a, 255)].format.font().resolve(font()))
                .horizontalAdvance(str(1));
        case 79:
            return row.isValid() ? qRound(blockBoundingRect(row).height()) : fontMetrics().height();
        case 80:
            doc->lexer = qMax(0, a);
            recolor();
            break;
        case 81:
            return doc->lexer;
        case 82:
            if (a >= 0 && a < 256) {
                auto words = str(1).split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                auto &list = doc->keywords[a];
                list.clear();
                for (auto &word : words) {
                    list.insert(word);
                    if (doc->lexer == 7 || doc->lexer == 8 || doc->lexer == 12 || doc->lexer == 34 ||
                        doc->lexer == 36 || doc->lexer == 55)
                        list.insert(word.toLower());
                }
                recolor();
            }
            break;
        case 83:
            return doc->styledEnd;
        case 84:
            doc->stylePos = qBound(0, a, doc->index.size());
            doc->styleMask = b & 255;
            break;
        case 85:
            paintStyles(doc->stylePos, a, QByteArray(1, char(b)), doc->styleMask);
            break;
        case 86: {
            auto bytes = args.value(1).toByteArray();
            paintStyles(doc->stylePos, qMin(a, bytes.size()), bytes, doc->styleMask);
            break;
        }
        case 87:
            if (auto data = info(row, true)) {
                data->state = b;
                data->hasState = true;
            }
            break;
        case 88:
            return info(row) ? info(row)->state : 0;
        case 89:
            for (auto line = document()->lastBlock(); line.isValid(); line = line.previous())
                if (auto data = info(line); data && data->hasState)
                    return line.blockNumber() + 1;
            return 0;
        case 90:
        case 92:
        case 94:
        case 96:
        case 98:
        case 106:
        case 140:
        case 143:
        case 145:
        case 147:
        case 149:
        case 151:
            if (op == 90)
                switches[op] = qBound(1, a, 256);
            else if (op == 94 || op == 106 || op == 149 || op == 151)
                switches[op] = qBound(0, a, 4096);
            else
                switches[op] = a != 0;
            if (op == 90 || op == 94 || op == 106)
                setupVisuals();
            break;
        case 91:
        case 93:
        case 95:
        case 97:
        case 99:
        case 107:
        case 141:
        case 144:
        case 146:
        case 148:
        case 150:
        case 152:
            return switches[op - 1];
        case 100:
            indent(row, b);
            break;
        case 101:
        case 102: {
            if (!row.isValid())
                return op == 101 ? 0 : -1;
            int pos = doc->index.byte(row.position() + firstNonSpace(row.text()));
            return op == 101 ? column(pos) : pos;
        }
        case 103:
            braceHighlights = {{a, styleMatch}, {b, styleMatch}};
            updateSelection();
            break;
        case 104:
            braceHighlights = {{a, styleError}};
            updateSelection();
            break;
        case 105:
            return matching(a);

        case 108:
        case 109:
        case 110:
        case 111:
            if (a >= 0 && a < 32) {
                auto &m = marks[a];
                if (op == 108) {
                    m.style = b;
                    m.icon = {};
                }
                if (op == 109)
                    m.icon = QPixmap::fromImage(decodeImage(args.value(1).toByteArray()));
                if (op == 110)
                    m.fg = b;
                if (op == 111)
                    m.bg = b;
                gutter->update();
                viewport()->update();
            }
            break;
        case 112: {
            if (b < 0 || b >= 32 || !row.isValid() || doc->lastHandle == INT_MAX)
                return -1;
            auto tag = ++doc->lastHandle;
            info(row, true)->markers[tag] = b;
            gutter->update();
            viewport()->update();
            return tag;
        }
        case 113:
        case 114:
        case 119:
            for (auto line = op == 113 ? row : document()->begin(); line.isValid(); line = line.next()) {
                if (auto data = info(line)) {
                    auto &entries = data->markers;
                    int mask = op == 113 ? b : a;
                    for (auto it = entries.begin(); it != entries.end();) {
                        if (op == 119 ? it.key() == a : mask == -1 || it.value() == mask)
                            it = entries.erase(it);
                        else
                            ++it;
                    }
                }
                if (op == 113)
                    break;
            }
            gutter->update();
            viewport()->update();
            break;
        case 115:
            return qint32(markers(row));
        case 116:
        case 117:
            for (auto line = row; line.isValid(); line = op == 116 ? line.next() : line.previous())
                if (markers(line) & quint32(b))
                    return line.blockNumber();
            return -1;
        case 118:
            for (auto line = document()->begin(); line.isValid(); line = line.next())
                if (auto data = info(line); data && data->markers.contains(a))
                    return line.blockNumber();
            return -1;
        case 120:
        case 121:
        case 122:
        case 123:
            if (a < 0 || a >= 3)
                return 0;
            if (op == 121)
                return indicators[a].style;
            if (op == 123)
                return indicators[a].color;
            if (op == 120)
                indicators[a].style = qBound(0, b, 6);
            if (op == 122)
                indicators[a].color = b;
            recolor();
            break;
        case 124:
            context = a != 0;
            break;
        case 125:
            return doc->id;
        case 126:
            switchDocument(a ? CodeDocument::find(a) : CodeDocument::create(false));
            break;
        case 127: {
            auto owned = CodeDocument::create(true);
            return owned ? owned->id : 0;
        }
        case 128:
            return CodeDocument::reference(a, true);
        case 129:
            return CodeDocument::reference(a, false);
        case 130:
            showList(a, str(1));
            break;
        case 131:
            cancel();
            break;
        case 132:
            return autoAt >= 0;
        case 133:
            return autoAt;
        case 134:
            complete();
            break;
        case 135:
            stopChars = str(0);
            break;
        case 136:
            separator = str(0).isEmpty() ? QChar(' ') : str(0).at(0);
            break;
        case 137:
            return int(quint8(separator.toLatin1()));
        case 138:
            pickPrefix(str(0));
            break;
        case 139:
            return autoAt >= 0 ? popup->currentRow() : -1;
        case 142:
            fillChars = str(0);
            break;
        case 153:
            showList(0, str(1), a);
            break;
        case 154:
            callAt = qBound(0, a, doc->index.size());
            tipText = str(1);
            callStart = callEnd = 0;
            showTip();
            break;
        case 155:
            dismissTip();
            break;
        case 156:
            return callAt >= 0;
        case 157:
            return callAt;
        case 158:
            callStart = a;
            callEnd = b;
            showTip();
            break;
        case 159:
            callBack = a;
            showTip();
            break;
        case 160:
            callFore = a;
            showTip();
            break;
        case 161:
            callHighlight = a;
            showTip();
            break;
        case 162: {
            if (!row.isValid())
                return -1;
            int visible = 0;
            for (auto line = document()->begin(); line.isValid() && line != row; line = line.next())
                if (line.isVisible())
                    visible += qMax(1, line.lineCount());
            return visible;
        }
        case 163:
            if (a < 0)
                return -1;
            for (auto line = document()->begin(); line.isValid(); line = line.next())
                if (line.isVisible()) {
                    a -= qMax(1, line.lineCount());
                    if (a < 0)
                        return line.blockNumber();
                }
            return -1;
        case 164:
        case 165:
            for (auto line = row; line.isValid() && line.blockNumber() <= b; line = line.next())
                if (line.blockNumber() > 0)
                    info(line, true)->hidden = op == 165;
            foldLines();
            break;
        case 166:
            return row.isValid() && row.isVisible();
        case 167:
            if (auto data = info(row, true)) {
                data->level = b;
                gutter->update();
            }
            break;
        case 168:
            return level(row);
        case 169:
            foldFlags = a;
            viewport()->update();
            break;
        case 170:
            return lastChild(a, b);
        case 171:
            return foldParent(a);
        case 172:
            if (auto data = info(row, true)) {
                data->expanded = b != 0;
                foldLines();
            }
            break;
        case 173:
            return expanded(row);
        case 174:
            reveal(a);
            break;
        case 175: {
            auto start = qBound(0, a, doc->index.size()),
                 end = b < 0 ? doc->index.size() : qBound(start, b, doc->index.size());
            auto from = document()->findBlock(doc->index.qt(start));
            auto to = document()->findBlock(doc->index.qt(end));
            for (auto line = from; line.isValid() && line.blockNumber() <= to.blockNumber();
                 line = line.next())
                doc->highlighter->rehighlightBlock(line);
            doc->styledEnd = qMax(doc->styledEnd, end);
            if (doc->properties.value("fold") == "1") {
                int next = 0;
                for (auto line = document()->lastBlock(); line.isValid(); line = line.previous()) {
                    auto text = line.text();
                    auto spaces = firstNonSpace(text);
                    auto data = info(line, true);
                    if (spaces == text.size()) {
                        data->level = foldBase | foldWhite;
                        continue;
                    }
                    int depth = qMin(foldMask - foldBase,
                                     column(doc->index.byte(line.position() + spaces)) / indentWidth());
                    data->level = (foldBase + depth) | (depth < next ? foldHeader : 0);
                    next = depth;
                }
                foldLines();
            }
            break;
        }
        case 176:
            doc->properties[str(0)] = str(1);
            break;
        case 177:
            return doc->properties.value(str(0));
        case 178:
            if (auto data = info(row); data && (data->level & foldHeader)) {
                data->expanded = !data->expanded;
                foldLines();
            }
            return QString();
        case 180:
            return doc->index.characterBytes.value(a, 0);
        case 181:
            return doc->index.character(a);
        case 182: {
            // Original Windows component interprets the input byte sequence with
            // CP1252. E.g. GBK 81 40 (丂) yields 3, 81 84 (亜) yields 5.
            auto wide = QTextCodec::codecForName("Windows-1252")->toUnicode(ansi(str(0)));
            wide.replace(QChar::ReplacementCharacter, QChar(0x81));
            return wide.toUtf8().size();
        }
        case 183:
            underline = a == 1;
            underlineColor = b;
            viewport()->update();
            break;
        default:
            return std::nullopt;
    }
    return QVariant();
}
} // namespace
QWidget *makeCodeEdit(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "代码编辑框" ? new CodeEdit(settings, parent) : nullptr;
}
bool bindCodeEdit(QObject *object, const QString &event, EventHandler handler) {
    static const QSet<QString> supported{"更新界面",     "处理新字符",      "保存点开始", "保存点结束",
                                         "错误写操作",   "旁注栏被单击",    "显示完成",   "用户列表被选择",
                                         "提示块被单击", "自动完成项被选择"};
    auto editor = dynamic_cast<CodeEdit *>(object);
    if (!editor || !supported.contains(event))
        return false;
    editor->events[event] = std::move(handler);
    return true;
}
std::optional<QString> readCodeEdit(QObject *object, const QString &key) {
    if (auto editor = dynamic_cast<CodeEdit *>(object))
        return editor->read(key);
    return std::nullopt;
}
bool writeCodeEdit(QObject *object, const QString &key, const QString &value) {
    auto editor = dynamic_cast<CodeEdit *>(object);
    return editor && editor->write(key, value);
}
std::optional<QVariant> codeeditCommand(QObject *object, int op, const QVariantList &args) {
    if (auto editor = dynamic_cast<CodeEdit *>(object))
        return editor->command(op, args);
    return std::nullopt;
}
} // namespace e::rt
