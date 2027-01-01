#include "classic.hpp"
#include "native_source.hpp"
#include "edit_language.hpp"
#include "argument_rows.hpp"
#include <QTextBlock>

namespace e::ide {
namespace {
const QMap<Str, QStringList> columnNames{
    {"程序集", {"程序集名", "基类", "公开", "备 注"}},
    {"类变量", {"类变量名", "类 型", "静态", "数 组", "备 注"}},
    {"类", {"类 名", "基类", "公开", "终结", "备 注"}},
    {"子程序", {"子程序名", "返回值类型", "公开", "易包", "备 注"}},
    {"程序集变量", {"程序集变量名", "类 型", "静态", "数 组", "备 注"}},
    {"全局变量", {"全局变量名", "类 型", "公开", "数 组", "备 注"}},
    {"局部变量", {"局部变量名", "类 型", "静态", "数 组", "备 注"}},
    {"参数", {"参数名", "类 型", "参考", "可空", "数组", "备 注"}},
    {"DLL命令", {"Dll命令名", "返回值类型", "公开", "备 注", "库文件名：", "在库中对应命令名："}},
    {"外部命令", {"外部命令名", "返回值类型", "动态库文件名", "入口名", "平台", "公开", "备 注"}},
    {"数据类型", {"数据类型名", "公开", "备 注"}},
    {"成员", {"成员名", "类 型", "传址", "数组", "备 注"}},
    {"常量", {"常量名", "常量值", "公开", "备 注"}},
    {"图片", {"图片名", "资源文件", "公开", "备 注"}},
    {"声音", {"声音名", "资源文件", "公开", "备 注"}}};
QColor header(const Str &tag) {
    if (tag == "子程序" || tag == "参数" || tag == "DLL命令" || tag == "数据类型" || tag == "成员")
        return QColor("#e6eee4");
    if (tag == "局部变量" || tag == "程序集变量")
        return QColor("#dbe5ef");
    return QColor("#eaeaea");
}
const QStringList classMethodTitles{"子程序名", "返回值类型", "公开", "易包", "重写", "终结", "备 注"};
bool conditionalStart(const Str &tag) {
    return tag == "#if" || tag == "#ifdef" || tag == "#ifndef";
}
bool conditionalBranch(const Str &tag) {
    return tag == "#else" || tag == "#elif";
}
bool hasFlags(const Str &tag) {
    return tag == "类" || tag == "子程序" || tag == "参数";
}
Str flagName(const Str &s) {
    if (s == "覆盖" || s.compare("override", Qt::CaseInsensitive) == 0)
        return "重写";
    if (s == "密封" || s.compare("final", Qt::CaseInsensitive) == 0)
        return "终结";
    if (s == "传址")
        return "参考";
    return s;
}
QStringList flags(const Line &line) {
    static const QRegularExpression delimiter("[\\s|、]+");
    return line.fields.value(2).split(delimiter, Qt::SkipEmptyParts);
}
QStringList cells(const Line &l, const QStringList &titles) {
    auto fields = l.fields;
    while (fields.size() < titles.size())
        fields.append(Str{});
    if (hasFlags(l.directive)) {
        auto attrs = flags(l);
        for (int i = 2; i < titles.size() - 1; ++i) {
            fields[i].clear();
            for (auto &attr : attrs)
                if (flagName(attr) == titles[i])
                    fields[i] = attr;
        }
        fields[titles.size() - 1] = l.fields.value(3);
    }
    return fields;
}
Str toggleFlag(const Line &line, const Str &title, int column) {
    auto values = line.fields;
    if (hasFlags(line.directive)) {
        while (values.size() < 3)
            values.append(Str{});
        auto attrs = flags(line);
        auto it = std::find_if(attrs.begin(), attrs.end(),
                               [&](const Str &attr) { return flagName(attr) == title; });
        if (it == attrs.end())
            attrs << title;
        else
            attrs.erase(it);
        values[2] = attrs.join(' ');
    } else {
        while (values.size() <= column)
            values.append(Str{});
        values[column] = values[column].isEmpty() ? title : Str{};
    }
    return declaration(line.longText ? "长文本" : line.directive, values) +
           (line.comment.isEmpty() ? "" : "  ' " + line.comment);
}
struct Part {
    int start, n;
    QColor color;
};
QVector<Part> colors(const Str &s, const CompletionIndex *symbols) {
    using K = TokenKind;
    auto tokens = Lexer(s).all();
    QVector<Part> result;
    K previous = K::End;
    for (int i = 0; i < tokens.size(); ++i) {
        auto &t = tokens[i];
        QColor color;
        switch (t.kind) {
            case K::LeftParen:
            case K::RightParen:
            case K::Comma:
            case K::LeftBracket:
            case K::RightBracket:
            case K::Operator:
            case K::Boolean:
                color = QColor("#000080");
                break;
            case K::Directive:
                color = QColor("#0000ff");
                break;
            case K::Text:
            case K::Date:
                color = QColor("#008080");
                break;
            case K::Comment:
                color = QColor("#008000");
                break;
            case K::Preprocessor:
            case K::Hash:
            case K::Ampersand:
                color = QColor("#ad0093");
                break;
            case K::Invalid:
                color = QColor("#cc0000");
                break;
            case K::Number:
                color = QColor("#800000");
                break;
            case K::Identifier: {
                int j = i + 1;
                while (j < tokens.size() && tokens[j].kind == K::Space)
                    ++j;
                if (previous == K::Hash || previous == K::Ampersand)
                    color = QColor("#ad0093");
                else if ((j < tokens.size() && tokens[j].kind == K::LeftParen) ||
                         (symbols && previous == K::End && symbols->isCommand(t.spelling)))
                    color = QStringList{"返回", "到循环尾", "跳出循环", "结束"}.contains(t.spelling)
                                ? QColor("#0000ff")
                                : QColor("#800000");
                break;
            }
            default:
                break;
        }
        if (color.isValid())
            result.append({t.offset, t.length, color});
        if (!t.trivia())
            previous = t.kind;
    }
    return result;
}
QVector<QTextLayout::FormatRange> formatsFor(const Str &text, const CompletionIndex *symbols) {
    QVector<QTextLayout::FormatRange> formats;
    for (const auto &part : colors(text, symbols)) {
        QTextCharFormat fmt;
        fmt.setForeground(part.color);
        formats.append({part.start, part.n, fmt});
    }
    return formats;
}
// The table is a projection of real document blocks. There is a single
// cursor, selection, undo history and input method for the entire program.
struct Column {
    Str title, value;
    int field = 0, begin = 0, end = 0, naturalWidth = 0, width = 0;
    bool check = false, missing = false, longText = false, quoted = false;
};
struct Row {
    Str tag;
    QVector<Column> columns;
    int number = 0, depth = 0, finish = -1, leading = 0;
    int headerGap = -1; // -1 for data only, 0 for an attached parameter or member header.
    bool hidden = false, branch = false, ending = false, folded = false, plainEnd = false, marker = false,
         disabled = false;
    // Branches share their opener's rail. A conditional with alternatives
    // has a second rail joining the arms, while a loop closes on its own row.
    int parent = -1, firstJoin = -1, join = -1, otherwise = -1, lastBody = -1;
    // One DLL source block has three numbered data rows. Its last two
    // visual cells span the entire signature, each below its own caption.
    bool dll() const { return tag == "DLL命令" && columns.size() == 6; }
    int extraRows() const { return dll() ? 2 : 0; }
    int firstRowSize() const { return dll() ? 4 : columns.size(); }
    int subrow(int col) const { return dll() ? qMax(0, col - 3) : 0; }
    bool rightEdge(int col) const { return col >= firstRowSize() - 1; }
};
bool declarationRow(const Str &text, Line &l) {
    if (!text.trimmed().startsWith('.') && !text.trimmed().startsWith("．"))
        return false;
    try {
        l = splitLine(text, 1, {});
    } catch (const Error &) {
        return false;
    }
    return columnNames.contains(l.directive);
}
bool hasParameters(const Str &tag) {
    return tag == "子程序" || tag == "DLL命令" || tag == "外部命令";
}
Str childTable(const Str &tag) {
    if (hasParameters(tag))
        return "参数";
    if (tag == "数据类型")
        return "成员";
    return {};
}
bool sameTable(const Str &a, const Str &b) {
    return a == b && childTable(a).isEmpty() && a != "程序集" && a != "类";
}
// The shorter header's notes cell spans the remaining columns of the
// longer one. A long library or entry name widens only the notes area.
int fitDeclaration(Row &r) {
    int width = 0;
    for (int i = 0; i < r.firstRowSize(); ++i)
        width += r.columns[i].width;
    if (r.dll()) {
        const int span = qMax(width, qMax(r.columns[4].naturalWidth, r.columns[5].naturalWidth));
        r.columns[3].width += span - width;
        r.columns[4].width = r.columns[5].width = span;
        return span;
    }
    return width;
}
void joinSignature(Row &declaration, Row &details) {
    auto &a = declaration.columns;
    auto &b = details.columns;
    const int notes = declaration.firstRowSize() - 1, other = details.firstRowSize() - 1;
    for (int i = 0; i < qMin(notes, other); ++i)
        a[i].width = b[i].width = qMax(a[i].width, b[i].width);
    // Refit a spanning library name after the shared columns have grown.
    if (declaration.dll())
        a[notes].width = a[notes].naturalWidth;
    int delta = fitDeclaration(declaration) - fitDeclaration(details);
    if (delta > 0)
        b[other].width += delta;
    if (delta < 0) {
        a[notes].width -= delta;
        if (declaration.dll())
            fitDeclaration(declaration);
    }
}
Row tableRow(const Line &l, const Str &text, const QFontMetrics &metrics, bool classMethod = false) {
    Row row;
    row.tag = l.directive;
    auto titles = classMethod ? classMethodTitles : columnNames.value(row.tag);
    auto values = cells(l, titles);
    if (row.tag == "程序集" && values[1].isEmpty() && values[2].isEmpty())
        titles = QStringList{values[0].contains("窗口") ? "窗口程序集名" : "程序集名", "保  留", "保 留",
                             "备 注"};
    if (row.tag == "局部变量")
        titles[0] = "变量名";
    int end = text.size(), begin = 0;
    QVector<QPair<int, int>> fields;
    auto append = [&](int stop) {
        while (begin < stop && text.at(begin).isSpace())
            ++begin;
        while (stop > begin && text.at(stop - 1).isSpace())
            --stop;
        fields.append({begin, stop});
    };
    for (auto &t : l.tokens) {
        if (t.kind == TokenKind::Directive)
            begin = t.column - 1 + t.length;
        if (t.kind == TokenKind::Comma && fields.size() + 1 < l.fields.size()) {
            append(t.column - 1);
            begin = t.column - 1 + t.length;
        }
        if (t.kind == TokenKind::Comment) {
            end = t.column - 1;
            break;
        }
    }
    append(end);
    for (int i = 0; i < titles.size(); ++i) {
        int slot = i;
        if (row.tag == "DLL命令") {
            static constexpr int fieldsInView[] = {0, 1, 4, 5, 2, 3};
            slot = fieldsInView[i];
        } else if (hasFlags(row.tag) && i >= 2)
            slot = i == titles.size() - 1 ? 3 : 2;
        Column col;
        col.field = slot;
        col.title = titles[i];
        col.value = values.value(row.tag == "DLL命令" ? slot : i);
        if (row.tag == "常量" && i == 1) {
            // Also recognize projects imported before .长文本 was emitted.
            const auto &v = col.value;
            col.longText = (l.longText && v.isEmpty()) ||
                           ((v.startsWith('"') || v.startsWith("“")) &&
                            (l.longText || v.size() > 256 ||
                             (v.startsWith('"') && (v.contains("\\n") || v.contains("\\r")))));
            if (col.longText && !v.isEmpty()) {
                try {
                    unquote(v);
                } catch (const Error &) {
                    col.longText = false;
                }
            }
            if (col.longText)
                col.value = "〈双击编辑长文本〉";
        }
        // Parameters use an array flag, members store editable dimensions.
        const bool dimensions = row.tag == "成员" && i == 3;
        col.check = !dimensions &&
                    QStringList{"公开", "易包", "参考", "可空", "静态", "数组", "重写", "终结"}.contains(
                        flagName(col.title));
        col.missing = slot >= fields.size();
        auto span = fields.value(slot, {end, end});
        col.begin = span.first;
        col.end = span.second;
        if ((row.tag == "DLL命令" && i >= 4) || dimensions || col.title == "备 注") {
            const auto &v = col.value;
            if (v.size() >= 2 &&
                ((v.startsWith('"') && v.endsWith('"')) || (v.startsWith("“") && v.endsWith("”")))) {
                // Leave delimiters in the source buffer, outside the cell.
                ++col.begin;
                --col.end;
                col.value = v.mid(1, v.size() - 2);
                col.quoted = true;
            }
        }
        int width = qMax(metrics.horizontalAdvance(col.title), metrics.horizontalAdvance(col.value)) + 12;
        if (i == titles.size() - 1 && row.tag == "子程序")
            width = qMax(78, width);
        if (row.tag == "程序集" && i == 1)
            width = qMax(54, width);
        col.naturalWidth = qMax(36, width);
        row.columns.append(col);
    }
    return row;
}
class Highlight final : public QSyntaxHighlighter {
    const CompletionIndex *symbols;

public:
    bool source = false;
    Str file;
    bool native = false;
    Highlight(QTextDocument *d, const CompletionIndex *index, const Str &path)
        : QSyntaxHighlighter(d), symbols(index), file(path), native(nativeSourceFile(path)) {}
    void highlightBlock(const Str &text) override {
        if (native) {
            // Keep C++ whitespace, punctuation and string literals untouched.
            static const QRegularExpression parts(
                R"cpp((//.*|/\*)|("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')|(\b(?:auto|bool|break|case|char|class|const|constexpr|continue|default|double|else|enum|explicit|extern|false|float|for|if|inline|int|namespace|new|nullptr|return|static|struct|switch|template|true|using|void|while|i32|i64)\b)|(\be_[a-zA-Z_0-9]+)|(\b(?:0x[\da-fA-F]+|\d+)\b)|(#\w+))cpp");
            int pos = 0;
            bool comment = previousBlockState() == 1;
            setCurrentBlockState(0);
            while (pos < text.size() || comment) {
                if (comment) {
                    auto end = text.indexOf("*/", pos);
                    setFormat(pos, (end < 0 ? text.size() : end + 2) - pos, QColor("#008000"));
                    if (end < 0) {
                        setCurrentBlockState(1);
                        break;
                    }
                    pos = end + 2;
                    comment = false;
                    continue;
                }
                const auto token = parts.match(text, pos);
                if (!token.hasMatch())
                    break;
                pos = token.capturedEnd();
                if (token.captured(1) == "/*")
                    comment = true;
                auto color = token.capturedStart(1) >= 0                                  ? "#008000"
                             : token.capturedStart(2) >= 0                                ? "#008080"
                             : token.capturedStart(4) >= 0 || token.capturedStart(5) >= 0 ? "#990000"
                                                                                          : "#0000cc";
                setFormat(token.capturedStart(), token.capturedLength(), QColor(color));
            }
            return;
        }
        Line l;
        if (!source && declarationRow(text, l)) {
            setFormat(0, text.size(), Qt::transparent);
            setCurrentBlockState(int(qHash(l.directive) & 0x7fffffff));
        } else {
            if (symbols && symbols->excluded(file, currentBlock().blockNumber() + 1))
                setFormat(0, text.size(), QColor("#939393"));
            else
                for (auto &p : formatsFor(text, symbols))
                    setFormat(p.start, p.length, p.format);
            if (!source) {
                int indent = 0;
                while (indent < text.size() && text.at(indent).isSpace())
                    ++indent;
                if (text.midRef(indent, 4) == ".禁用 ") {
                    int start = indent;
                    indent += 4;
                    while (indent < text.size() && text.at(indent).isSpace())
                        ++indent;
                    setFormat(start, indent - start, Qt::transparent);
                    setFormat(indent, text.size() - indent, QColor("#008000"));
                }
                auto token = Lexer(text.mid(indent)).next();
                if (token.kind == TokenKind::Directive && token.spelling.size() > 1 &&
                    EditLanguage::flow(token.spelling.mid(1))) {
                    QTextCharFormat gap;
                    gap.setForeground(Qt::transparent);
                    setFormat(indent, 1, gap);
                    if (token.spelling == ".判断开始") {
                        gap.setFontPointSize(1);
                        setFormat(indent + 3, 2, gap);
                    }
                }
            }
            setCurrentBlockState(0);
        }
    }
};
constexpr int branchStep = 22;
constexpr int minLineHeight = 14;
class SheetLayout final : public QPlainTextDocumentLayout {
public:
    using QPlainTextDocumentLayout::QPlainTextDocumentLayout;
    const QVector<Row> *rows = nullptr;
    int rowHeight = 21, argumentHeight = 18, lineGap = 4, capacity = INT_MAX;
    int tableWidth = 0;
    bool raw = false;
    QSizeF documentSize() const override {
        auto size = QPlainTextDocumentLayout::documentSize();
        if (!raw && tableWidth)
            size.setWidth(tableWidth);
        return size;
    }
    void projectionChanged() {
        // Folding alters the document's visible line count. Expanding a call
        // alters the height of one line. Neither edits the text, so notify
        // QPlainTextEdit to recompute its range and page step before repaint.
        Q_EMIT documentSizeChanged(documentSize());
        requestUpdate();
    }
    // Let Qt keep doing hit testing, bidirectional text, input method layout
    // and selection. Only the leading position and the block height differ.
    QRectF blockBoundingRect(const QTextBlock &b) const override {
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
            x += branchStep * (r.depth + int(flow)) + int(r.disabled) * 12 -
                 (line.cursorToX(first) - start.x());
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
} // namespace
bool longTextDialog(QWidget *parent, Str &name, Str &value, bool readOnly) {
    QDialog dialog(parent);
    const bool create = name.isEmpty() && !readOnly;
    dialog.setObjectName("longTextDialog");
    dialog.setWindowTitle(create ? "新长文本常量" : (readOnly ? "查看长文本常量" : "编辑长文本常量"));
    dialog.resize(QSize(620, 414).boundedTo(parent->screen()->availableSize() - QSize(40, 60)));
    auto layout = new QVBoxLayout(&dialog);
    auto fields = new QFormLayout;
    auto title = new QLineEdit(name);
    title->setObjectName("constantName");
    title->setReadOnly(!create);
    fields->addRow("常量名(&N)", title);
    layout->addLayout(fields);
    auto edit = new QPlainTextEdit;
    edit->setObjectName("constantValue");
    edit->setFont(sourceFont());
    edit->setReadOnly(readOnly);
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    edit->setPlainText(value);
    const auto raw = [&] {
        return edit->document()->toRawText().replace(QChar::ParagraphSeparator, '\n');
    };
    const auto before = raw();
    layout->addWidget(edit);
    auto buttons = new QDialogButtonBox(readOnly ? QDialogButtonBox::Close
                                                 : QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    if (!readOnly) {
        auto ok = buttons->button(QDialogButtonBox::Ok);
        ok->setText("确定(&O)");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消(&C)");
        if (create) {
            auto validator =
                new QRegularExpressionValidator(QRegularExpression("[\\p{L}_][\\p{L}\\p{N}_]*"), title);
            title->setValidator(validator);
            ok->setEnabled(false);
            QObject::connect(title, &QLineEdit::textChanged, ok,
                             [=] { ok->setEnabled(title->hasAcceptableInput()); });
        }
        QObject::connect(new QShortcut(QKeySequence("Ctrl+Return"), &dialog), &QShortcut::activated, ok,
                         &QPushButton::click);
    } else
        buttons->button(QDialogButtonBox::Close)->setText("关闭(&C)");
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (create)
        title->setFocus();
    else
        edit->setFocus();
    if (dialog.exec() != QDialog::Accepted || readOnly)
        return false;
    name = title->text();
    auto after = raw();
    if (before == after)
        return create;
    // Qt normalizes paragraph separators. Keep the original convention and
    // use CRLF for new multi-line values, as the Windows editor does.
    const Str newline = value.contains("\r\n") ? "\r\n"
                        : value.contains('\n') ? "\n"
                        : value.contains('\r') ? "\r"
                                               : "\r\n";
    value = after.replace("\n", newline);
    return true;
}

class Editor::Sheet final : public QPlainTextEdit {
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
    const Row *row(int i) const {
        return !raw && i >= 0 && i < rows.size() && !rows[i].columns.isEmpty() ? &rows[i] : nullptr;
    }
    QRect area(QTextBlock block) const {
        auto r = blockBoundingGeometry(block).translated(contentOffset()).toAlignedRect();
        return {int(contentOffset().x()), r.top(), viewport()->width() + horizontalScrollBar()->value(),
                r.height()};
    }
    int fieldCount(QTextBlock block) const {
        auto data = BlockView::get(block);
        return raw || !data ? 0 : data->rows.size();
    }
    int firstArgument(QTextBlock b) const {
        auto view = BlockView::get(b);
        return !view ? 0 : qBound(0, view->top, qMax(0, fieldCount(b) - layout->capacity));
    }
    int pastArguments(QTextBlock b) const {
        return qMin(fieldCount(b), firstArgument(b) + layout->capacity);
    }
    bool scrollArguments(QTextBlock b, int lines) {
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
    QRect statementArea(QTextBlock block) const {
        auto r = area(block);
        r.setHeight(r.height() - qMin(layout->capacity, fieldCount(block)) * layout->argumentHeight);
        return r;
    }
    // QPlainTextEdit scrolls in whole blocks. A dock can leave less room
    // than a single DLL declaration, so pan just the top block in that case.
    int importOffset(QTextBlock b) const {
        return importScroll && b.firstLineNumber() == verticalScrollBar()->value() ? importScroll : 0;
    }
    bool scrollImport(QTextBlock b, int delta) {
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
    QRect cell(QTextBlock block, const Row &r, int column) const {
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
    int columnAt(const Row &r, QTextCursor c) const {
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
    void measurePage(int previousTop = 0) {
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
    void refreshGutter() {
        gutter->setGeometry(contentsRect().left(), contentsRect().top(), margin, viewport()->height());
        gutter->update();
        if (!raw) {
            auto bar = horizontalScrollBar();
            if (longest > viewport()->width())
                bar->setMaximum(qMax(bar->maximum(), longest - viewport()->width()));
        }
    }
    const ArgumentRow *field() const {
        if (raw || activeField < 0 || !activeBlock.isValid() || textCursor().block() != activeBlock)
            return nullptr;
        auto view = BlockView::get(activeBlock);
        if (!view || activeField >= view->rows.size())
            return nullptr;
        const auto &s = view->rows.at(activeField);
        auto c = textCursor();
        if (c.selectionStart() < activeBlock.position() + s.begin ||
            c.selectionEnd() > activeBlock.position() + s.end)
            return nullptr;
        return &s;
    }
    void resetField() {
        activeBlock = {};
        activeField = dragField = -1;
    }
    const EditorSettings &settings() const {
        static const EditorSettings fallback;
        return symbols ? symbols->settings : fallback;
    }
    Str fieldLabel(const ArgumentRow &arg) const {
        return settings().argumentNames ? "※" + arg.name + "：" : Str{};
    }
    int textLeft(QTextBlock b) const {
        if (!b.isValid() || !b.layout()->lineCount())
            return 4;
        auto &r = rows.at(b.blockNumber());
        return qRound(b.layout()->lineAt(0).cursorToX(
            qMin(b.length() - 1, r.leading + int(EditLanguage::flow(r.tag)))));
    }
    QRect fieldRect(QTextBlock b, int i) const {
        auto rect = statementArea(b);
        return {rect.left(), rect.bottom() + 1 + (i - firstArgument(b)) * layout->argumentHeight,
                rect.width(), layout->argumentHeight};
    }
    int fieldLeft(QTextBlock b, const ArgumentRow &item) const {
        return int(contentOffset().x()) + textLeft(b) + branchStep * item.depth + 22;
    }
    int valueLeft(QTextBlock b, const ArgumentRow &item) const {
        return fieldLeft(b, item) + fontMetrics().horizontalAdvance(fieldLabel(item)) + 5;
    }
    int fieldAtPoint(QTextBlock b, int y) const {
        if (!fieldCount(b))
            return -1;
        int offset = y - statementArea(b).bottom() - 1;
        int i = firstArgument(b) + offset / layout->argumentHeight;
        return offset < 0 || i >= pastArguments(b) ? -1 : i;
    }
    QTextBlock blockAt(int y) const {
        for (auto b = firstVisibleBlock(); b.isValid(); b = b.next()) {
            if (!b.isVisible())
                continue;
            auto bounds = area(b);
            if (bounds.top() > y)
                break;
            if (y <= bounds.bottom())
                return b;
        }
        return cursorForPosition({0, y}).block();
    }
    int fieldHit(QTextBlock b, int i, int x) const {
        auto &arg = BlockView::get(b)->rows.at(i);
        auto value = b.text().mid(arg.begin, arg.end - arg.begin);
        QTextLayout text(value, font());
        text.setFormats(formatsFor(value, symbols));
        text.beginLayout();
        auto line = text.createLine();
        line.setLineWidth(1e7);
        text.endLayout();
        return arg.begin + line.xToCursor(x - valueLeft(b, arg));
    }
    void showField(int i, int pos = -1, bool select = false) {
        auto b = textCursor().block();
        if (i < 0 || i >= fieldCount(b)) {
            resetField();
            return;
        }
        auto &item = BlockView::get(b)->rows.at(i);
        activeField = i;
        activeBlock = b;
        auto c = textCursor();
        c.setPosition(b.position() + qBound(item.begin, pos, item.end),
                      select ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
        setTextCursor(c);
        if (owner->describe)
            owner->describe(item.hint);
        ensureFieldVisible();
        viewport()->update();
        gutter->update();
        QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    }
    void ensureFieldVisible() {
        auto arg = field();
        if (!arg)
            return;
        int top = firstArgument(activeBlock);
        if (activeField < top)
            scrollArguments(activeBlock, activeField - top);
        else if (activeField >= pastArguments(activeBlock))
            scrollArguments(activeBlock, activeField - pastArguments(activeBlock) + 1);
        ensureProjectedCaret(activeBlock);
    }
    void ensureProjectedCaret(QTextBlock block) {
        auto scroll = verticalScrollBar();
        for (int k = 0; k < document()->blockCount() && scroll->value() < block.firstLineNumber() &&
                        caret().bottom() >= viewport()->height();
             ++k) {
            auto y = scroll->value();
            scroll->setValue(y + 1);
            if (scroll->value() == y)
                break;
        }
        auto r = caret();
        if (auto declaration = row(block.blockNumber()); declaration && declaration->dll()) {
            int below = r.bottom() + 1 - viewport()->height();
            int above = r.top() - qBound(0, viewport()->height() - r.height(), layout->rowHeight);
            scrollImport(block, below > 0 ? below : qMin(0, above));
        }
        auto bar = horizontalScrollBar();
        if (r.left() < 0)
            bar->setValue(bar->value() + r.left() - 4);
        if (r.right() >= viewport()->width()) {
            int goal = bar->value() + r.right() - viewport()->width() + 12;
            bar->setMaximum(qMax(goal, bar->maximum()));
            bar->setValue(goal);
        }
    }
    bool canExpand(QTextBlock b, int i) const {
        if (raw || !b.isValid() || !symbols || row(b.blockNumber()))
            return false;
        auto data = BlockView::get(b);
        if (data && data->open(i))
            return true;
        auto code = b.text();
        if (i >= 0) {
            if (!data || i >= data->rows.size())
                return false;
            auto &s = data->rows.at(i);
            code = code.mid(s.begin, s.end - s.begin);
        }
        if (expandCache.block != b.blockNumber() || expandCache.statement != (i < 0) ||
            expandCache.value != code) {
            expandCache = {code, b.blockNumber(), i < 0, !language(b).arguments(code, i < 0).isEmpty()};
        }
        return expandCache.possible;
    }
    void toggleArguments(QTextBlock b, int i) {
        if (raw || !b.isValid() || row(b.blockNumber()))
            return;
        index();
        auto &data = BlockView::ensure(b);
        if (data.open(i))
            data.collapse(i);
        else if (!data.expand(i, b.text(), language(b)))
            return;
        resetField();
        closePopup();
        layout->projectionChanged();
        auto c = QTextCursor(b);
        c.setPosition(b.position() + (i < 0 ? leading(b.text()) : data.rows.at(i).begin));
        setTextCursor(c);
        if (i >= 0)
            showField(i);
        refreshGutter();
        viewport()->update();
    }
    template <class F> void marksIn(const Str &text, F paint) const {
        if (highlighted.isEmpty())
            return;
        int at = 0;
        while ((at = text.indexOf(highlighted, at, Qt::CaseInsensitive)) >= 0) {
            paint(at, highlighted.size());
            at += highlighted.size();
        }
    }
    void paintText(QPainter &p, const Str &value, int x, const QRect &rect, int begin = -1) {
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
    void paintFields(QPainter &p, QTextBlock b) {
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
                p.drawPolygon(QPolygon({QPoint(x - 18, r.top() + 2), QPoint(x - 10, r.top() + 2),
                                        QPoint(x - 14, r.top() - 2)}));
                p.restore();
            }
            p.setPen(Qt::black);
            p.drawText(x, base, fieldLabel(item));
            paintText(p, source.mid(item.begin, item.end - item.begin), valueLeft(b, item), r,
                      i == active ? b.position() + item.begin : -1);
        }
        p.restore();
    }
    static bool marginFold(const Row &r, int i) {
        return r.finish > i && (r.tag.isEmpty() || !r.columns.isEmpty() || conditionalStart(r.tag) ||
                                !lifecycleName(r.tag).isEmpty());
    }
    void paintSide(QPainter &p) {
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
            if (!raw && showTarget &&
                ((fold && (current || r.folded)) || (current && canExpand(b, target)))) {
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
    void clickGutter(QPoint point) {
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
    void paintFlow(QPainter &p, QTextBlock block, const Row &r) {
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
    void paintTable(QPainter &p, QTextBlock b, const Row &r) {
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
                    p.fillRect(x, base - fontMetrics().ascent(), w, fontMetrics().height(),
                               QColor("#fff07a"));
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
    void paintEvent(QPaintEvent *e) override {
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
    void resizeEvent(QResizeEvent *event) override {
        const int previousTop = verticalScrollBar()->value();
        QPlainTextEdit::resizeEvent(event);
        updateCapacity();
        measurePage(previousTop);
        importScroll = 0;
        const auto b = textCursor().block();
        if (auto r = row(b.blockNumber());
            r && r->dll() && b.firstLineNumber() == verticalScrollBar()->value())
            ensureProjectedCaret(b);
        refreshGutter();
    }
    void updateCapacity() {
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
    void wheelEvent(QWheelEvent *event) override {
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
    void locate(int index, int column, int pos = -1, bool keep = false) {
        resetField();
        auto r = row(index);
        auto b = document()->findBlockByNumber(index);
        if (!r || !b.isValid())
            return;
        column = qBound(0, column, r->columns.size() - 1);
        auto &col = r->columns[column];
        auto cursor = textCursor();
        cursor.setPosition(b.position() + (col.longText ? col.begin
                                           : pos < 0    ? col.end
                                                        : qBound(col.begin, pos, col.end)),
                           keep ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
        setTextCursor(cursor);
        columnBlock = index;
        columnOverride = column;
        ensureCursorVisible();
        ensureProjectedCaret(b);
        gutter->update();
        viewport()->update();
        QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle);
    }
    int hit(QPoint pt, int &column, QTextBlock &block) const {
        auto c = cursorForPosition(pt);
        block = raw ? c.block() : blockAt(pt.y());
        auto r = row(block.blockNumber());
        column = -1;
        if (!r)
            return c.position();
        const int band = r->dll()
                             ? qBound(0,
                                      (pt.y() + importOffset(block) - area(block).top() - r->headerGap) /
                                          (2 * layout->rowHeight),
                                      2)
                             : 0;
        for (int i = 0; i < r->columns.size(); ++i) {
            if (r->subrow(i) != band)
                continue;
            auto rect = cell(block, *r, i);
            if (pt.x() > rect.right() && !r->rightEdge(i))
                continue;
            column = i;
            auto &col = r->columns[i];
            if (col.longText)
                return block.position() + col.begin;
            int x = pt.x() - rect.left() - 5;
            int pos = 0, last = 0;
            for (; pos < col.value.size(); ++pos) {
                int width = fontMetrics().horizontalAdvance(col.value.left(pos + 1));
                if (x < (last + width) / 2)
                    break;
                last = width;
            }
            return block.position() + qMin(col.end, col.begin + pos);
        }
        return c.position();
    }
    void toggle(const Row &r, int i) {
        if (isReadOnly())
            return;
        auto cursor = textCursor();
        auto l = splitLine(cursor.block().text(), 1, owner->file);
        auto updated = toggleFlag(l, flagName(r.columns[i].title), r.columns[i].field);
        cursor.setPosition(cursor.block().position());
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        cursor.insertText(updated);
        locate(cursor.blockNumber(), i);
    }
    // Resolve the glyph under the pointer, never a neighbouring word in whitespace.
    static int characterAt(const QTextLine &line, qreal x) {
        if (x < line.x() || x >= line.x() + line.horizontalAdvance())
            return -1;
        return line.xToCursor(x, QTextLine::CursorOnCharacter);
    }
    int projectedCharacter(const Str &value, int x) const {
        if (x < 0 || value.isEmpty())
            return -1;
        QTextLayout layout(value, font());
        layout.beginLayout();
        auto line = layout.createLine();
        line.setLineWidth(1e7);
        layout.endLayout();
        return characterAt(line, x);
    }
    void wordGesture(QPoint pt, bool mark) {
        closePopup();
        anchor = dragField = -1;
        auto b = blockAt(pt.y());
        if (!b.isValid() || !area(b).contains(pt))
            return;
        int part = fieldAtPoint(b, pt.y());
        int pos = -1;
        auto text = b.text();
        if (part >= 0) {
            auto &arg = BlockView::get(b)->rows.at(part);
            auto offset =
                projectedCharacter(text.mid(arg.begin, arg.end - arg.begin), pt.x() - valueLeft(b, arg));
            if (offset >= 0)
                pos = arg.begin + offset;
        } else if (auto r = row(b.blockNumber())) {
            for (int i = 0; i < r->columns.size(); ++i) {
                auto rect = cell(b, *r, i);
                if (!rect.contains(pt))
                    continue;
                auto &col = r->columns[i];
                if (col.check || col.title == "备 注")
                    return;
                auto offset = projectedCharacter(col.value, pt.x() - rect.left() - 5);
                if (offset >= 0)
                    pos = col.begin + offset;
                break;
            }
        } else if (b.layout()->lineCount()) {
            pos = characterAt(b.layout()->lineAt(0), pt.x() - contentOffset().x());
        }
        if (pos < 0)
            return;
        if (highlight->native && !mark) {
            QTextCursor cursor(b);
            cursor.setPosition(b.position() + pos);
            setTextCursor(cursor);
            definition();
            return;
        }
        for (const auto &token : Lexer(text).all()) {
            if (pos < token.offset || pos >= token.offset + token.length)
                continue;
            if (token.kind != TokenKind::Identifier && token.kind != TokenKind::Boolean &&
                token.kind != TokenKind::Directive)
                return;
            resetField();
            QTextCursor cursor(b);
            cursor.setPosition(b.position() + pos);
            setTextCursor(cursor);
            if (part >= 0)
                showField(part, pos);
            if (mark)
                highlightWord(token.spelling);
            else
                definition();
            return;
        }
    }
    void highlightWord(const Str &word) {
        highlighted = highlighted == word ? Str{} : word;
        setExecutionLine(executionLine);
        viewport()->update();
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton && (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
            wordGesture(e->pos(), false);
            return;
        }
        closePopup();
        auto under = blockAt(e->y());
        int part = fieldAtPoint(under, e->y());
        // Shift+left is the first half of a jump gesture. Place the caret
        // here, so neither a single click nor a slow double click selects
        // everything back to the old caret. Keyboard selection is unchanged.
        if (field() && (under != activeBlock || part != activeField))
            finishField();
        if (part >= 0 && part < fieldCount(under) && e->button() == Qt::LeftButton) {
            int pos = fieldHit(under, part, e->x());
            if (under != textCursor().block()) {
                finishLine(false);
                setTextCursor(QTextCursor(under));
            }
            showField(part, pos);
            dragField = part;
            e->accept();
            return;
        }
        resetField();
        int col;
        QTextBlock b;
        int pos = hit(e->pos(), col, b);
        if (pending && b != textCursor().block()) {
            finishLine(false);
            pos = hit(e->pos(), col, b);
        }
        anchor = -1;
        if (e->button() != Qt::LeftButton || col < 0) {
            if (e->button() == Qt::LeftButton && (e->modifiers() & Qt::ShiftModifier)) {
                QMouseEvent click(e->type(), e->localPos(), e->windowPos(), e->screenPos(), e->button(),
                                  e->buttons(), e->modifiers() & ~Qt::ShiftModifier, e->source());
                QPlainTextEdit::mousePressEvent(&click);
                e->setAccepted(click.isAccepted());
            } else
                QPlainTextEdit::mousePressEvent(e);
            if (e->button() == Qt::LeftButton)
                anchor = textCursor().anchor();
            return;
        }
        locate(b.blockNumber(), col, pos - b.position(), false);
        anchor = textCursor().anchor();
        auto r = row(b.blockNumber());
        if (r && !(e->modifiers() & Qt::ShiftModifier) && r->columns[col].check &&
            e->y() >= cell(b, *r, col).top()) {
            toggle(*r, col);
            anchor = -1;
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (dragField >= 0 && field() && (e->buttons() & Qt::LeftButton)) {
            showField(dragField, fieldHit(activeBlock, dragField, e->x()), true);
            return;
        }
        if (anchor < 0 || !(e->buttons() & Qt::LeftButton))
            return QPlainTextEdit::mouseMoveEvent(e);
        int col;
        QTextBlock b;
        int pos = hit(e->pos(), col, b);
        QTextCursor c(document());
        c.setPosition(anchor);
        c.setPosition(pos, QTextCursor::KeepAnchor);
        setTextCursor(c);
        ensureCursorVisible();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (dragField >= 0) {
            dragField = -1;
            return;
        }
        anchor = -1;
        QPlainTextEdit::mouseReleaseEvent(e);
    }
    bool longTextCell() const {
        const auto c = textCursor();
        auto r = row(c.blockNumber());
        return r && !c.hasSelection() && r->columns[columnAt(*r, c)].longText;
    }
    void editLongText(QTextBlock b) {
        auto line = splitLine(b.text(), b.blockNumber() + 1, owner->file);
        auto name = line.name(), literal = line.fields.value(1);
        auto value = literal.isEmpty() ? Str{} : unquote(literal);
        closePopup();
        anchor = -1;
        if (!longTextDialog(this, name, value, isReadOnly()))
            return;
        auto span = row(b.blockNumber())->columns[1];
        QTextCursor c(b);
        c.beginEditBlock();
        c.setPosition(b.position() + span.begin);
        c.setPosition(b.position() + span.end, QTextCursor::KeepAnchor);
        c.insertText((span.missing ? ", " : "") + quote(value));
        c.endEditBlock();
        pending = false;
        locate(b.blockNumber(), 1);
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) {
            if (e->modifiers() & Qt::ShiftModifier) {
                wordGesture(e->pos(), false);
                return;
            }
            if (e->modifiers() & Qt::AltModifier) {
                wordGesture(e->pos(), true);
                return;
            }
            if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))
                return;
        }
        if (auto item = field()) {
            showField(activeField, item->begin);
            showField(activeField, item->end, true);
            return;
        }
        int col;
        QTextBlock b;
        hit(e->pos(), col, b);
        if (col < 0)
            return QPlainTextEdit::mouseDoubleClickEvent(e);
        auto span = row(b.blockNumber())->columns[col];
        if (span.longText && e->button() == Qt::LeftButton) {
            if (cell(b, *row(b.blockNumber()), col).contains(e->pos()))
                editLongText(b);
            return;
        }
        QTextCursor c(b);
        c.setPosition(b.position() + span.begin);
        c.setPosition(b.position() + span.end, QTextCursor::KeepAnchor);
        setTextCursor(c);
    }

    QRect caret() const {
        auto c = textCursor();
        if (auto s = field()) {
            auto box = fieldRect(activeBlock, activeField);
            int len = qBound(0, c.positionInBlock() - s->begin, s->end - s->begin);
            int x = valueLeft(activeBlock, *s) +
                    fontMetrics().horizontalAdvance(activeBlock.text().mid(s->begin, len));
            if (preediting)
                x += fontMetrics().horizontalAdvance(composing.left(compositionCursor));
            return {x, box.top(), 2, box.height()};
        }
        auto r = row(c.blockNumber());
        if (!r)
            return cursorRect();
        auto ix = columnAt(*r, c);
        auto rect = cell(c.block(), *r, ix);
        auto &col = r->columns[ix];
        int x = fontMetrics().horizontalAdvance(
            col.value.left(qBound(0, c.positionInBlock() - col.begin, col.value.size())));
        if (preediting)
            x += fontMetrics().horizontalAdvance(composing.left(compositionCursor));
        return {rect.left() + 5 + x, rect.top(), 2, rect.height()};
    }
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override {
        if (query == Qt::ImCursorRectangle && (field() || row(textCursor().blockNumber())))
            return caret().translated(viewport()->pos());
        return QPlainTextEdit::inputMethodQuery(query);
    }
    void prepareColumn(const Str &input) {
        auto cursor = textCursor();
        if (auto item = field()) {
            if (!item->prefix.isEmpty()) {
                cursor.insertText(item->prefix);
                setTextCursor(cursor);
            }
            return;
        }
        auto r = row(cursor.blockNumber());
        if (!r || cursor.hasSelection())
            return;
        auto col = columnAt(*r, cursor);
        auto cell = r->columns[col];
        if (cell.check)
            return;
        int realColumn = cell.field;
        bool quoteImport = r->subrow(col) && !cell.quoted && cell.value.isEmpty() &&
                           !input.startsWith('"') && !input.startsWith("“") && !input.contains('\n');
        auto line = splitLine(cursor.block().text(), 1, {});
        if (cell.missing) {
            int add = realColumn - line.fields.size() + 1;
            cursor.setPosition(cursor.block().position() + cell.end);
            cursor.insertText(Str(", ").repeated(add));
        } else if (cursor.positionInBlock() < cell.begin || cursor.positionInBlock() > cell.end)
            cursor.setPosition(cursor.block().position() + cell.begin);
        if (realColumn == 0 && cursor.positionInBlock() > 0 &&
            cursor.block().text().left(cursor.positionInBlock()).endsWith(line.directive) &&
            cell.value.isEmpty())
            cursor.insertText(" ");
        if (quoteImport) {
            cursor.insertText("“”");
            cursor.movePosition(QTextCursor::PreviousCharacter);
        }
        setTextCursor(cursor);
    }
    void inputMethodEvent(QInputMethodEvent *e) override {
        if (isReadOnly() || longTextCell()) {
            e->ignore();
            return;
        }
        composing = e->preeditString();
        compositionCursor = composing.size();
        for (auto &a : e->attributes())
            if (a.type == QInputMethodEvent::Cursor)
                compositionCursor = a.start;
        preediting = !composing.isEmpty();
        auto transaction = textCursor();
        bool edit = !e->commitString().isEmpty() && (field() || row(transaction.blockNumber())) &&
                    !transaction.hasSelection();
        if (edit) {
            transaction.beginEditBlock();
            prepareColumn(e->commitString());
        }
        QPlainTextEdit::inputMethodEvent(e);
        if (edit)
            transaction.endEditBlock();
        if (field()) {
            viewport()->update();
            ensureFieldVisible();
        } else
            ensureImportVisible();
        if (preediting)
            closePopup();
        else if (!e->commitString().isEmpty()) {
            pending = true;
            delay.start();
        }
    }
    void insertFromMimeData(const QMimeData *data) override {
        if (isReadOnly() || longTextCell())
            return;
        auto transaction = textCursor();
        bool inArgument = field() != nullptr;
        bool inCell = (inArgument || row(transaction.blockNumber())) && !transaction.hasSelection();
        if (inCell) {
            transaction.beginEditBlock();
            prepareColumn(data->text());
        }
        if (inArgument && data->hasText()) {
            auto value = data->text();
            insertPlainText(value.replace(QRegularExpression("[\\n\\r\\x{2028}\\x{2029}]+"), " "));
        } else
            QPlainTextEdit::insertFromMimeData(data);
        if (inCell)
            transaction.endEditBlock();
        ensureImportVisible();
        pending = data->hasText() && (inArgument || !data->text().contains('\n'));
    }
    QMimeData *createMimeDataFromSelection() const override {
        auto value = QPlainTextEdit::createMimeDataFromSelection();
        if (owner->copied && value && value->hasText())
            owner->copied(value->text());
        return value;
    }
    void closePopup() {
        delay.stop();
        popup->hide();
        tip->hide();
        picking = manual = false;
    }
    void focusOutEvent(QFocusEvent *e) override {
        closePopup();
        QPlainTextEdit::focusOutEvent(e);
    }
    void showEvent(QShowEvent *e) override {
        QPlainTextEdit::showEvent(e);
        measurePage();
        // The sheet positions its first cell before the tab has a usable
        // viewport. Qt can keep that temporary offset when the tab opens.
        if (!e->spontaneous())
            alignLeft();
    }
    void alignLeft() {
        if (!raw)
            horizontalScrollBar()->setValue(horizontalScrollBar()->minimum());
    }
    void hideEvent(QHideEvent *e) override {
        closePopup();
        QPlainTextEdit::hideEvent(e);
    }
    void positionPopup(QWidget *widget, int y) {
        auto cursor = caret();
        QPoint pos = viewport()->mapToGlobal(cursor.bottomLeft() + QPoint(0, 2 + y));
        auto screen = QGuiApplication::screenAt(pos);
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        auto bounds = screen->availableGeometry();
        pos.setX(qMax(bounds.left(), qMin(pos.x(), bounds.right() - widget->width())));
        if (pos.y() + widget->height() > bounds.bottom())
            pos.setY(
                qMax(bounds.top(), viewport()->mapToGlobal(cursor.topLeft()).y() - widget->height() - 2));
        widget->move(pos);
        widget->show();
    }
    void describe(int i) {
        if (i < 0 || i >= choices.entries.size())
            return;
        auto &entry = choices.entries[i];
        if (owner->describe)
            owner->describe(entry.description());
    }
    void accept(int index, bool withCall = false) {
        if (isReadOnly())
            return;
        if (index < 0 || index >= choices.entries.size())
            return;
        auto entry = choices.entries[index];
        closePopup();
        QTextCursor c = textCursor();
        int start = c.block().position();
        c.setPosition(start + choices.start);
        c.setPosition(start + choices.end, QTextCursor::KeepAnchor);
        auto right = c.block().text().mid(choices.end).trimmed();
        auto value = virtualSeparators + entry.name;
        int back = 0;
        if (withCall && entry.callable && !right.startsWith('(') && !right.startsWith("（")) {
            value += " ()";
            if (!entry.args.isEmpty() || entry.variadic || entry.category == "流程控制")
                back = 1;
        } else if (entry.category == "预处理指令" && right.isEmpty() && entry.help != "#else" &&
                   entry.help != "#endif")
            value += " ";
        else if (choices.directive && !entry.callable && entry.category == "声明" && right.isEmpty())
            value += " ";
        c.beginEditBlock();
        c.insertText(value);
        c.endEditBlock();
        pending = true;
        if (back)
            c.movePosition(QTextCursor::PreviousCharacter);
        setTextCursor(c);
        if (back)
            complete(false);
    }
    void selectCandidate(int i) {
        auto item = popup->topLevelItem(qBound(0, i, popup->topLevelItemCount() - 1));
        if (!item)
            return;
        if (!picking) {
            picking = true;
            popup->setStyleSheet("QTreeWidget {background:white; border:1px solid #666; padding:1px;}"
                                 "QTreeWidget::item {height:15px;}"
                                 "QTreeWidget::item:selected {color:white; background:#0078d7;}");
        }
        popup->setCurrentItem(item);
        popup->scrollToItem(item);
        describe(popup->indexOfTopLevelItem(item));
    }
    bool popupKey(QKeyEvent *e) {
        // A fast typist may press the selection key before the queued
        // completion refresh. Resolve the current token, never the old list.
        if (delay.isActive() && !raw &&
            !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier))) {
            switch (e->key()) {
                case Qt::Key_Space:
                case Qt::Key_Tab:
                case Qt::Key_Up:
                case Qt::Key_Down:
                case Qt::Key_PageUp:
                case Qt::Key_PageDown:
                    complete(false);
                    break;
            }
        }
        if (e->key() == Qt::Key_Escape && (popup->isVisible() || tip->isVisible())) {
            closePopup();
            return true;
        }
        if (!popup->isVisible())
            return false;
        int i = popup->indexOfTopLevelItem(popup->currentItem());
        switch (e->key()) {
            case Qt::Key_Tab:
                if (manual || picking || raw)
                    accept(i, manual || raw);
                else
                    selectCandidate(i);
                return true;
            case Qt::Key_Space:
                if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))
                    return false;
                accept(i);
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                if (e->modifiers() & Qt::ShiftModifier)
                    return false;
                if (!manual && !picking && !raw)
                    return false;
                accept(i, manual || raw);
                return true;
            case Qt::Key_Up:
                --i;
                break;
            case Qt::Key_Down:
                ++i;
                break;
            case Qt::Key_PageUp:
                i -= 8;
                break;
            case Qt::Key_PageDown:
                i += 8;
                break;
            default:
                return false;
        }
        i = qBound(0, i, popup->topLevelItemCount() - 1);
        selectCandidate(i);
        return true;
    }
    void finishCell() {
        auto c = textCursor();
        auto r = row(c.blockNumber());
        if (!r || c.hasSelection() || !symbols || columnAt(*r, c) != 1)
            return;
        auto s = r->columns.at(1);
        if (s.longText || s.value.isEmpty())
            return;
        index();
        auto resolved = symbols->resolve(owner->file, c.blockNumber() + 1, c.block().text(), s.end);
        if (!resolved || (resolved->category != "数据类型" && resolved->category != "类") ||
            resolved->name == s.value)
            return;
        int base = c.block().position();
        c.setPosition(base + s.begin);
        c.setPosition(base + s.end, QTextCursor::KeepAnchor);
        c.insertText(resolved->name);
        setTextCursor(c);
    }
    bool tableKey(QKeyEvent *e) {
        auto c = textCursor();
        auto r = row(c.blockNumber());
        if (!r || c.hasSelection())
            return false;
        int key = e->key();
        auto col = columnAt(*r, c);
        auto &s = r->columns[col];
        bool shift = e->modifiers() & Qt::ShiftModifier;
        if (s.longText) {
            if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
                editLongText(c.block());
                return true;
            }
            if (key == Qt::Key_Backspace || key == Qt::Key_Delete || key == Qt::Key_Home ||
                key == Qt::Key_End || (!e->text().isEmpty() && e->text()[0].isPrint()))
                return true;
        }
        if (s.check && key == Qt::Key_Space) {
            toggle(*r, col);
            return true;
        }
        if (key == Qt::Key_Tab || key == Qt::Key_Backtab ||
            (key == Qt::Key_Right && !shift && (s.longText || c.positionInBlock() >= s.end)) ||
            (key == Qt::Key_Left && !shift && c.positionInBlock() <= s.begin)) {
            auto next = (key == Qt::Key_Backtab || key == Qt::Key_Left || shift) ? col - 1 : col + 1;
            bool dll = r->dll();
            int count = r->columns.size();
            finishCell();
            if (next >= 0 && next < count) {
                locate(c.blockNumber(), next, key == Qt::Key_Right ? 0 : -1);
                return true;
            }
            if (!c.movePosition(next < 0 ? QTextCursor::PreviousBlock : QTextCursor::NextBlock))
                return true;
            if (auto dest = row(c.blockNumber()); dest && (dll || dest->dll())) {
                locate(c.blockNumber(), next < 0 ? dest->columns.size() - 1 : 0, next < 0 ? -1 : 0);
                return true;
            }
            if (next < 0)
                c.movePosition(QTextCursor::EndOfBlock);
            setTextCursor(c);
            return true;
        }
        if (key == Qt::Key_Home || key == Qt::Key_End) {
            locate(c.blockNumber(), col, key == Qt::Key_Home ? s.begin : s.end, shift);
            return true;
        }
        if (key == Qt::Key_Up || key == Qt::Key_Down) {
            const bool down = key == Qt::Key_Down;
            const int part = r->subrow(col);
            bool dll = r->dll();
            if (!shift)
                finishCell();
            if (dll && (down ? part < 2 : part > 0)) {
                const int band = part + (down ? 1 : -1);
                locate(c.blockNumber(), band ? band + 3 : 0, -1, shift);
                return true;
            }
            auto move = down ? QTextCursor::NextBlock : QTextCursor::PreviousBlock;
            if (!c.movePosition(move, shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor))
                return true;
            if (auto dest = row(c.blockNumber())) {
                if (part)
                    col = 0;
                if (dest->dll())
                    col = down ? qMin(col, dest->firstRowSize() - 1) : dest->columns.size() - 1;
                locate(c.blockNumber(), col, -1, shift);
            } else
                setTextCursor(c);
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            Str next = childTable(r->tag);
            const bool appendParameter = r->dll() && r->subrow(col) != 2;
            if (next.isEmpty())
                next = r->tag;
            if (next == "程序集")
                next = "程序集变量";
            else if (next == "类")
                next = "类变量";
            c.beginEditBlock();
            finishCell();
            if (!shift) {
                if (appendParameter)
                    while (c.blockNumber() + 1 < rows.size() && rows[c.blockNumber() + 1].tag == "参数")
                        c.setPosition(c.block().next().position());
                c.movePosition(QTextCursor::EndOfBlock);
                c.insertText("\n." + next + " ");
            }
            c.endEditBlock();
            if (!shift) {
                if (!c.block().isVisible())
                    reveal(c.blockNumber());
                locate(c.blockNumber(), 0);
            }
            pending = false;
            return true;
        }
        if (key == Qt::Key_Backspace && c.positionInBlock() <= s.begin) {
            if (col > 0)
                locate(c.blockNumber(), col - 1);
            else if (s.value.isEmpty()) {
                c.select(QTextCursor::BlockUnderCursor);
                c.removeSelectedText();
                setTextCursor(c);
            }
            return true;
        }
        if (key == Qt::Key_Delete && c.positionInBlock() >= s.end)
            return true;
        if (s.check && !e->text().isEmpty() && e->text()[0].isPrint())
            return true;
        return false;
    }
    void indentSelection(bool outdent) {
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
    bool pending = false;
    EditLanguage language(QTextBlock b) const { return {symbols, owner->file, b.blockNumber() + 1}; }
    static int leading(const Str &line) {
        int n = 0;
        while (n < line.size() && line[n].isSpace())
            ++n;
        return n;
    }
    void finishLine(bool newline, bool explicitRequest = false) {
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
    void finishField(bool force = false) {
        if (isReadOnly())
            return;
        auto item = field();
        if (!item || preediting || (!force && !pending))
            return;
        pending = false;
        auto b = activeBlock;
        auto value = b.text().mid(item->begin, item->end - item->begin);
        if (value.trimmed().isEmpty())
            return;
        index();
        auto updated = language(b).format(value, true, item->precedence);
        if (!updated.error.isEmpty()) {
            if (owner->describe)
                owner->describe(item->hint + "\n" + updated.error);
            return;
        }
        if (updated.text == value)
            return;
        QTextCursor c(b);
        c.setPosition(b.position() + item->begin);
        c.setPosition(b.position() + item->end, QTextCursor::KeepAnchor);
        c.beginEditBlock();
        c.insertText(updated.text);
        c.endEditBlock();
        setTextCursor(c);
    }
    bool spliceField(int action) {
        if (!field() || isReadOnly())
            return false;
        finishField();
        auto block = activeBlock;
        auto view = BlockView::get(block);
        BlockView::Edit edit;
        if (!view || !view->splice(activeField, action, edit))
            return false;
        resetField();
        auto c = QTextCursor(block);
        c.setPosition(block.position() + edit.begin);
        c.setPosition(block.position() + edit.end, QTextCursor::KeepAnchor);
        c.beginEditBlock();
        if (edit.insert.isEmpty())
            c.removeSelectedText();
        else
            c.insertText(edit.insert);
        c.endEditBlock();
        layout->projectionChanged();
        setTextCursor(c);
        showField(edit.select);
        return true;
    }
    bool fieldKey(QKeyEvent *e) {
        auto c = textCursor();
        auto b = c.block();
        bool shift = e->modifiers() & Qt::ShiftModifier;
        auto item = field();
        int key = e->key();
        if (!item) {
            if (!shift && !c.hasSelection() && key == Qt::Key_Down && fieldCount(b)) {
                showField(0);
                return true;
            }
            if (!shift && !c.hasSelection() && key == Qt::Key_Up) {
                auto prev = b.previous();
                while (prev.isValid() && !prev.isVisible())
                    prev = prev.previous();
                if (prev.isValid() && fieldCount(prev)) {
                    finishLine(false);
                    setTextCursor(QTextCursor(prev));
                    showField(fieldCount(prev) - 1);
                    return true;
                }
            }
            return false;
        }
        int position = c.positionInBlock();
        if (key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
            int n = qMax(1, layout->capacity - 1);
            int target = activeField + (key == Qt::Key_PageUp ? -n : n);
            finishField();
            showField(qBound(0, target, fieldCount(b) - 1));
            return true;
        }
        if (key == Qt::Key_Home || key == Qt::Key_End) {
            showField(activeField, key == Qt::Key_Home ? item->begin : item->end, shift);
            return true;
        }
        if (key == Qt::Key_Escape) {
            finishField();
            resetField();
            setTextCursor(QTextCursor(b));
            viewport()->update();
            gutter->update();
            return true;
        }
        if (!c.hasSelection() && ((key == Qt::Key_Backspace && position <= item->begin) ||
                                  (key == Qt::Key_Delete && position >= item->end)))
            return true;
        bool left = key == Qt::Key_Left && !c.hasSelection() && position <= item->begin;
        bool right = key == Qt::Key_Right && !c.hasSelection() && position >= item->end;
        if (shift && (left || right))
            return true;
        bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
        if (left || right || enter || key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_Down ||
            key == Qt::Key_Up) {
            if (enter && !shift && item->last && !item->separator.isEmpty() && spliceField(1))
                return true;
            bool previous =
                left || key == Qt::Key_Backtab || key == Qt::Key_Up || (key == Qt::Key_Tab && shift);
            int next = activeField + (previous ? -1 : 1);
            finishField(enter);
            if (enter && shift)
                return true;
            if (next >= 0 && next < fieldCount(b)) {
                showField(next, left ? INT_MAX : -1);
            } else {
                auto target = b;
                if (next >= 0) {
                    target = b.next();
                    while (target.isValid() && !target.isVisible())
                        target = target.next();
                }
                resetField();
                if (target.isValid())
                    setTextCursor(QTextCursor(target));
                else {
                    auto pos = QTextCursor(b);
                    pos.movePosition(QTextCursor::EndOfBlock);
                    setTextCursor(pos);
                    if (enter)
                        finishLine(true, true);
                }
                viewport()->update();
                gutter->update();
            }
            return true;
        }
        return false;
    }
    bool fieldNavigation(QKeyEvent *e) {
        auto item = field();
        if (!item)
            return false;
        auto c = textCursor();
        bool previous =
            e->matches(QKeySequence::MoveToPreviousWord) || e->matches(QKeySequence::SelectPreviousWord);
        bool next = e->matches(QKeySequence::MoveToNextWord) || e->matches(QKeySequence::SelectNextWord);
        bool drop = e->matches(QKeySequence::DeleteEndOfWord);
        bool extend = e->modifiers() & Qt::ShiftModifier;
        bool left = e->key() == Qt::Key_Left;
        bool right = e->key() == Qt::Key_Right;
        if (e->matches(QKeySequence::SelectAll)) {
            showField(activeField, item->begin);
            showField(activeField, item->end, true);
            return true;
        }
        // Word movement and extending a selection must stop at the boundaries
        // of this argument, even when the parent expression is on one line.
        if (!previous && !next && !drop && !((left || right) && extend))
            return false;
        if (drop && !c.hasSelection()) {
            auto end = activeBlock.position() + item->end;
            if (c.position() >= end)
                return true;
            auto start = c.position();
            c.movePosition(QTextCursor::NextWord);
            int stop = qBound(start, c.position(), end);
            c.setPosition(start);
            c.setPosition(stop, QTextCursor::KeepAnchor);
        }
        if (drop) {
            if (!isReadOnly()) {
                c.removeSelectedText();
                setTextCursor(c);
                pending = true;
            }
            return true;
        }
        if (previous || next)
            c.movePosition(previous ? QTextCursor::PreviousWord : QTextCursor::NextWord);
        else
            c.movePosition(left ? QTextCursor::Left : QTextCursor::Right);
        showField(activeField, c.position() - activeBlock.position(), extend);
        return true;
    }
    void contextMenuEvent(QContextMenuEvent *e) override {
        closePopup();
        QMenu menu(this);
        auto item = [&](const Str &text, auto cb) {
            auto action = menu.addAction(text);
            connect(action, &QAction::triggered, this, cb);
            return action;
        };
        auto command = [&](const Str &name, Editor::Action action) {
            auto result = item(name, [this, action] { execute(action); });
            if (isReadOnly() && action != ExpandParameters && action != HighlightWord)
                result->setEnabled(false);
            return result;
        };
        command("新子程序\tCtrl+N", InsertUnit);
        menu.addSeparator();
        item("撤销\tCtrl+Z", [this] { owner->undo(); })->setEnabled(document()->isUndoAvailable());
        item("重做\tCtrl+Y", [this] { owner->redo(); })->setEnabled(document()->isRedoAvailable());
        item("复制\tCtrl+C", [this] { copy(); })->setEnabled(textCursor().hasSelection());
        item("剪切\tCtrl+X", [this] { cut(); })->setEnabled(!isReadOnly() && textCursor().hasSelection());
        item("粘贴\tCtrl+V", [this] { paste(); })->setEnabled(canPaste() && !isReadOnly());
        item("全选\tCtrl+A", [this] { selectAll(); });
        menu.addSeparator();
        command("删除行\tF10", DeleteLine);
        command("插入新行\tIns", InsertLine);
        command("编译当前行\tShift+Enter", CompileLine);
        command("展开或收起参数\tAlt+Enter", ExpandParameters);
        command("插入局部变量\tCtrl+L", InsertLocal);
        menu.addSeparator();
        for (bool convert : {false, true}) {
            auto flow = menu.addMenu(convert ? "转换为" : "加到当前块首尾");
            flow->setEnabled(!isReadOnly());
            for (Str tag :
                 {"如果", "如果真", "判断开始", "判断循环首", "循环判断首", "计次循环首", "变量循环首"}) {
                if (tag == "判断循环首")
                    flow->addSeparator();
                auto act = flow->addAction(tag == "判断开始" ? "判断" : tag);
                connect(act, &QAction::triggered, this,
                        [this, tag, convert] { owner->wrap(tag, convert); });
            }
        }
        command("插入判断分支", InsertCase);
        menu.addSeparator();
        auto move = menu.addMenu("相对光标移动");
        auto relative = [&](const Str &text, Editor::Action act) {
            connect(move->addAction(text), &QAction::triggered, this, [this, act] { execute(act); });
        };
        relative("到上相关位置\tCtrl+Shift+↑", PreviousRelative);
        relative("到下相关位置\tCtrl+Shift+↓", NextRelative);
        relative("到上一组件\tCtrl+Alt+↑", PreviousMethod);
        relative("到下一组件\tCtrl+Alt+↓", NextMethod);
        item("跳转到定义处\tCtrl+B / Ctrl+单击 / Shift+双击", [this] { definition(); });
        item("跳回先前位置\tCtrl+J", [this] {
            if (owner->goBack)
                owner->goBack();
        });
        item("到对应窗口\tCtrl+U", [this] {
            if (owner->showForm)
                owner->showForm();
        });
        menu.addSeparator();
        item("收缩或展开当前段", [this] { toggleFold(); });
        item("展开所有子程序", [this] { unfoldAll(); });
        command("屏蔽\tCtrl+K", Mask);
        command("解除屏蔽\tCtrl+M", Unmask);
        command(settings().classicShortcuts ? "高亮标记待寻找单词\tCtrl+Q / Alt+双击"
                                            : "高亮标记待寻找单词\tAlt+双击",
                HighlightWord);
        menu.exec(e->globalPos());
    }
    bool editingShortcut(QKeyEvent *e) {
        bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
        bool shift = e->modifiers() & Qt::ShiftModifier;
        bool alt = e->modifiers() & Qt::AltModifier;
        int k = e->key();
        if (!ctrl && !shift && !alt && k == Qt::Key_Insert) {
            execute(InsertLine);
            return true;
        }
        if (!ctrl && !alt && !shift && k == Qt::Key_F10) {
            execute(DeleteLine);
            return true;
        }
        if (alt && !ctrl && (k == Qt::Key_Return || k == Qt::Key_Enter)) {
            execute(ExpandParameters);
            return true;
        }
        if (!ctrl)
            return false;
        if ((shift || alt) && (k == Qt::Key_Up || k == Qt::Key_Down)) {
            execute(alt ? (k == Qt::Key_Up ? PreviousMethod : NextMethod)
                        : (k == Qt::Key_Up ? PreviousRelative : NextRelative));
            return true;
        }
        if (alt || shift)
            return false;
        switch (k) {
            case Qt::Key_K:
                execute(Mask);
                return true;
            case Qt::Key_M:
                execute(Unmask);
                return true;
            case Qt::Key_B:
                definition();
                return true;
            case Qt::Key_J:
                if (owner->goBack)
                    owner->goBack();
                return true;
            case Qt::Key_U:
                if (owner->showForm)
                    owner->showForm();
                return true;
            case Qt::Key_N:
                execute(InsertUnit);
                return true;
            case Qt::Key_L:
                execute(InsertLocal);
                return true;
            case Qt::Key_G:
                execute(InsertGlobal);
                return true;
            case Qt::Key_Q:
                execute(HighlightWord);
                return true;
            case Qt::Key_Backspace:
                execute(LastEdit);
                return true;
            default:
                return false;
        }
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (editingShortcut(e))
            return;
        if (isReadOnly()) {
            if (e->key() == Qt::Key_F12) {
                definition();
                return;
            }
            if (field() && fieldNavigation(e))
                return;
            return QPlainTextEdit::keyPressEvent(e);
        }
        if (popupKey(e))
            return;
        bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier);
        if (ctrl && e->key() == Qt::Key_Space) {
            complete(true);
            return;
        }
        if (e->key() == Qt::Key_F12) {
            definition();
            return;
        }
        closePopup();
        if (!ctrl && fieldKey(e))
            return;
        if (field() && fieldNavigation(e))
            return;
        if (e->matches(QKeySequence::Undo) || e->matches(QKeySequence::Redo)) {
            historyStep(e->matches(QKeySequence::Redo));
            return;
        }
        if ((e->key() == Qt::Key_Up || e->key() == Qt::Key_Down || e->key() == Qt::Key_PageUp ||
             e->key() == Qt::Key_PageDown) &&
            !(e->modifiers() & Qt::ShiftModifier))
            finishLine(false);
        if (!ctrl && tableKey(e))
            return;
        auto c = textCursor();
        if (!raw && !ctrl && !field() && !row(c.blockNumber())) {
            int initial = leading(c.block().text());
            if (e->key() == Qt::Key_Home && initial && c.positionInBlock() != initial) {
                c.setPosition(c.block().position() + initial, (e->modifiers() & Qt::ShiftModifier)
                                                                  ? QTextCursor::KeepAnchor
                                                                  : QTextCursor::MoveAnchor);
                setTextCursor(c);
                return;
            }
            if (!c.hasSelection() &&
                ((e->key() == Qt::Key_Backspace && c.atBlockStart() && c.block().previous().isValid() &&
                  !c.block().previous().isVisible()) ||
                 (e->key() == Qt::Key_Delete && c.atBlockEnd() && c.block().next().isValid() &&
                  !c.block().next().isVisible())))
                return;
        }
        if (!ctrl && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !c.hasSelection()) {
            finishLine(!(e->modifiers() & Qt::ShiftModifier), true);
            return;
        }
        if (e->key() == Qt::Key_Tab || e->key() == Qt::Key_Backtab) {
            bool back = e->key() == Qt::Key_Backtab || (e->modifiers() & Qt::ShiftModifier);
            if (c.hasSelection())
                indentSelection(back);
            else if (back) {
                int count = 0;
                while (count < 4 && c.positionInBlock() > count &&
                       c.block().text().at(c.positionInBlock() - count - 1) == ' ')
                    ++count;
                c.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor, count);
                c.removeSelectedText();
            } else
                c.insertText(Str(4 - c.positionInBlock() % 4, ' '));
            return;
        }
        auto input = e->text();
        if (!ctrl && !c.hasSelection() && !input.isEmpty() && Str(")）]］}｝”").contains(input) &&
            c.block().text().mid(c.positionInBlock(), 1) == input) {
            c.movePosition(QTextCursor::Right);
            setTextCursor(c);
            return;
        }
        bool edit = !ctrl && (field() || row(c.blockNumber())) && !c.hasSelection() && !input.isEmpty() &&
                    input.front().isPrint();
        if (edit) {
            c.beginEditBlock();
            prepareColumn(input);
        }
        QPlainTextEdit::keyPressEvent(e);
        if (edit)
            c.endEditBlock();
        if (field())
            ensureFieldVisible();
        else
            ensureImportVisible();
        if (!ctrl && (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Delete ||
                      (!input.isEmpty() && input.front().isPrint()))) {
            pending = true;
            delay.start();
        }
    }

    void foldRanges() {
        QVector<int> stack;
        struct Conditional {
            int start;
            QVector<int> enclosing;
        };
        QVector<Conditional> groups;
        int activeMethod = -1, activeUnit = -1, skippedMethod = -1, skippedUnit = -1;
        auto close = [&](int &index, int end) {
            if (index >= 0)
                rows[index].finish = end;
            index = -1;
        };
        for (int i = 0; i < rows.size(); ++i) {
            auto &r = rows[i];
            r.finish = r.parent = -1;
            r.ending = r.branch = false;
            auto &tag = r.tag;
            if (!groups.isEmpty() && (conditionalBranch(tag) || tag == "#endif")) {
                const auto &group = groups.last();
                // Each alternative starts at the same indentation. An
                // unfinished statement in an inactive arm cannot move the
                // guides of the active one, or hide a sibling directive.
                for (auto ptr : {&activeMethod, &activeUnit, &skippedMethod, &skippedUnit})
                    if (*ptr > group.start)
                        close(*ptr, i - 1);
                stack = group.enclosing;
                if (tag == "#endif")
                    rows[groups.takeLast().start].finish = i;
            }
            bool startUnit = tag == "程序集" || tag == "类";
            bool methodStart = hasParameters(tag) || !lifecycleName(tag).isEmpty() || tag == "数据类型";
            if (startUnit || methodStart) {
                // A disabled declaration can fold its own body, but cannot
                // close a surrounding live class or method.
                bool skipped = symbols && symbols->excluded(owner->file, i + 1);
                int &method = skipped ? skippedMethod : activeMethod;
                int &unit = skipped ? skippedUnit : activeUnit;
                auto before = [&](int start) {
                    for (const auto &group : groups)
                        if (group.start > start)
                            return group.start - 1;
                    return i - 1;
                };
                close(method, before(method));
                if (startUnit) {
                    close(unit, before(unit));
                    unit = i;
                }
                if (methodStart)
                    method = i;
                stack.clear();
            }
            if (r.hidden)
                continue;
            bool tail = tag.endsWith("结束") || tag.endsWith("循环尾") || tag == "循环判断尾";
            if (!stack.isEmpty())
                r.parent = stack.last();
            r.branch = tag == "否则" || tag == "判断" || tag == "默认";
            if (tail && !stack.isEmpty() && EditLanguage::closing(rows[stack.last()].tag) == tag) {
                r.ending = true;
                rows[stack.takeLast()].finish = i;
            }
            r.depth = qMax(0, stack.size() - int(r.branch)) +
                      qMax(0, groups.size() - int(conditionalBranch(tag)));
            if (conditionalStart(tag))
                groups.append(Conditional{i, stack});
            if (!EditLanguage::closing(tag).isEmpty())
                stack.append(i);
        }
        for (auto ptr : {&activeMethod, &activeUnit, &skippedMethod, &skippedUnit})
            close(*ptr, rows.size() - 1);
        selectionRanges();
    }
    void selectionRanges() {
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
    void updateVisibility() {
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
    void reveal(int line) {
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
    // Retain the projection for unchanged blocks. A line edit should never
    // re-tokenize a file containing thousands of complete method bodies.
    void rebuild(int start = 0, int count = -1) {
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
                if (!view->update(b == activeBlock ? activeField : -1, line, restoring) &&
                    b == activeBlock) {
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
    void projectRows() {
        auto doc = document();
        bool conditional = symbols && symbols->conditional(owner->file);
        longest = 0;
        int number = 0;
        bool onlyTables = true;
        bool activeClass = false, branchClass = false;
        QVector<bool> enclosingClasses;
        for (int i = 0; i < rows.size();) {
            auto &r = rows[i];
            r.hidden = !r.disabled && (r.tag == "版本" || (r.tag == "支持库" && !conditional)) &&
                       i + 1 < rows.size();
            if (conditionalStart(r.tag))
                enclosingClasses << branchClass;
            if (!enclosingClasses.isEmpty()) {
                if (conditionalBranch(r.tag))
                    branchClass = enclosingClasses.last();
                if (r.tag == "#endif") {
                    branchClass = enclosingClasses.takeLast();
                    if (enclosingClasses.isEmpty())
                        branchClass = activeClass;
                }
            }
            if (r.tag == "类" || r.tag == "程序集") {
                branchClass = r.tag == "类";
                if (!conditional || !symbols->excluded(owner->file, i + 1))
                    activeClass = branchClass;
            }
            if (r.tag == "子程序" && !r.columns.isEmpty()) {
                bool useClass =
                    conditional && symbols->excluded(owner->file, i + 1) ? branchClass : activeClass;
                if (useClass != (r.columns.size() == classMethodTitles.size())) {
                    auto text = doc->findBlockByNumber(i).text();
                    auto l = splitLine(text, i + 1, owner->file);
                    r = tableRow(l, text, fontMetrics(), useClass);
                    r.leading = leading(text);
                    if (columnBlock == i)
                        columnBlock = columnOverride = -1;
                }
            }
            if (r.hidden || r.marker) {
                r.number = 0;
                ++i;
                continue;
            }
            r.number = ++number;
            number += r.extraRows();
            if (r.columns.isEmpty()) {
                if (onlyTables && doc->findBlockByNumber(i).length() > 1)
                    onlyTables = false;
                ++i;
                continue;
            }
            const bool attached =
                i > 0 && !rows[i - 1].columns.isEmpty() && childTable(rows[i - 1].tag) == r.tag;
            r.headerGap = attached                                                ? 0
                          : (r.tag == "子程序" || r.dll() || r.tag == "数据类型") ? 8
                          : r.tag == "局部变量"                                   ? 4
                                                                                  : 6;
            int j = i + 1;
            while (j < rows.size() && !rows[j].columns.isEmpty() && sameTable(r.tag, rows[j].tag))
                ++j;
            if (r.tag == "参数") {
                const bool dll = attached && rows[i - 1].dll();
                // Original DLL imports use 传址 and 数组. Keep the ECC
                // optional column visible when a declaration actually uses it.
                bool optional = !dll;
                for (int k = i; k < j && !optional; ++k)
                    optional = rows[k].columns.size() == 6 && !rows[k].columns[3].value.isEmpty();
                for (int k = i; k < j; ++k) {
                    auto &cols = rows[k].columns;
                    if (optional != (cols.size() == 6)) {
                        if (optional) {
                            const auto text = doc->findBlockByNumber(k).text();
                            cols =
                                tableRow(splitLine(text, k + 1, owner->file), text, fontMetrics()).columns;
                        } else
                            cols.removeAt(3);
                        if (columnBlock == k)
                            columnBlock = columnOverride = -1;
                    }
                    cols[2].title = dll ? "传址" : "参考";
                }
            }
            // Start from unshared measurements so shortening any cell can
            // shrink the entire signature again, even on an incremental edit.
            for (auto &col : r.columns)
                col.width = col.naturalWidth;
            for (int n = i + 1; n < j; ++n) {
                auto &next = rows[n];
                next.number = ++number;
                next.headerGap = -1;
                for (int k = 0; k < r.columns.size(); ++k)
                    r.columns[k].width = qMax(r.columns[k].width, next.columns[k].naturalWidth);
            }
            if (attached)
                joinSignature(rows[i - 1], r);
            longest = qMax(longest, 8 + fitDeclaration(r));
            for (int l = i + 1; l < j; ++l)
                for (int k = 0; k < r.columns.size(); ++k)
                    rows[l].columns[k].width = r.columns[k].width;
            i = j;
        }
        // Escaped long values can span hundreds of thousands of characters
        // in source mode. Table pages scroll by their rendered columns.
        layout->tableWidth = onlyTables ? longest : 0;
        foldRanges();
        updateVisibility();
        refreshGutter();
        viewport()->update();
    }
    void index() {
        if (!highlight->native && symbols && indexDirty) {
            indexDirty = false;
            if (symbols->update(owner->file, toPlainText())) {
                QScopedValueRollback<bool> guard(adjusting, true);
                highlight->rehighlight();
                viewport()->update();
            }
            expandCache.block = -1;
        }
    }

public:
    bool raw = false;
    bool inactive(const QTextBlock &b) const {
        return symbols && symbols->excluded(owner->file, b.blockNumber() + 1);
    }
    void pasteValue(const Str &value) {
        QMimeData data;
        data.setText(value);
        insertFromMimeData(&data);
    }
    void submit() { finishLine(false); }
    void ensureImportVisible() {
        auto b = textCursor().block();
        if (auto r = row(b.blockNumber()); r && r->dll())
            ensureProjectedCaret(b);
    }
    void historyStep(bool forward) {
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
    QSet<int> breakpoints() const {
        QSet<int> result;
        for (auto &mark : stops)
            if (!mark.cursor.isNull())
                result.insert(mark.cursor.blockNumber() + 1);
        return result;
    }
    QMap<int, Str> breakpointConditions() const {
        QMap<int, Str> result;
        for (auto &mark : stops)
            if (!mark.condition.isEmpty() && !mark.cursor.isNull())
                result[mark.cursor.blockNumber() + 1] = mark.condition;
        return result;
    }
    void setBreakpointConditions(const QMap<int, Str> &conditions) {
        for (auto &mark : stops)
            mark.condition = conditions.value(mark.cursor.blockNumber() + 1);
        gutter->update();
    }
    QList<int> bookmarkLines() const {
        QList<int> result;
        for (auto &cursor : bookmarks)
            if (!cursor.isNull())
                result << cursor.blockNumber() + 1;
        std::sort(result.begin(), result.end());
        result.erase(std::unique(result.begin(), result.end()), result.end());
        return result;
    }
    void setBookmarks(const QList<int> &lines) {
        bookmarks.clear();
        for (int n : lines) {
            auto block = document()->findBlockByNumber(n - 1);
            if (block.isValid())
                bookmarks.append(QTextCursor(block));
        }
        gutter->update();
    }
    int displayedLine(int n) const {
        if (n == 0) {
            const auto c = textCursor();
            const auto r = row(c.blockNumber());
            if (r && r->dll())
                return r->number + r->subrow(columnAt(*r, c));
            n = c.blockNumber() + 1;
        }
        return !raw && n > 0 && n <= rows.size() && rows[n - 1].number > 0 ? rows[n - 1].number : n;
    }
    int displayedLineCount() const {
        if (raw)
            return document()->blockCount();
        for (auto it = rows.crbegin(); it != rows.crend(); ++it)
            if (it->number > 0)
                return it->number + it->extraRows();
        return 1;
    }
    void setBreakpoints(const QSet<int> &lines) {
        auto conditions = breakpointConditions();
        stops.clear();
        for (int n : lines) {
            auto block = document()->findBlockByNumber(n - 1);
            if (block.isValid())
                stops.append(Breakpoint{QTextCursor(block), conditions.value(n)});
        }
        gutter->update();
    }
    bool executable(int number) const {
        if (isReadOnly())
            return false;
        auto block = document()->findBlockByNumber(number - 1);
        if (!block.isValid() || inactive(block))
            return false;
        try {
            auto line = splitLine(block.text(), number, owner->file);
            if (line.directive == "作用域" || line.directive == "作用域结束")
                return false;
            if (line.text.isEmpty() || Lexer(line.text).next().kind == TokenKind::Preprocessor)
                return false;
            return line.directive.isEmpty() || EditLanguage::flow(line.directive);
        } catch (const Error &) {
            return false;
        }
    }
    void toggleBreakpoint(int number) {
        auto marks = breakpoints();
        if (!marks.remove(number)) {
            if (!executable(number)) {
                if (owner->describe)
                    owner->describe("请在可执行语句上设置断点。");
                return;
            }
            marks.insert(number);
        }
        setBreakpoints(marks);
        if (owner->breakpointsChanged)
            owner->breakpointsChanged();
    }
    void setExecutionLine(int number) {
        executionLine = number;
        QList<QTextEdit::ExtraSelection> lines;
        if (number > 0) {
            auto block = document()->findBlockByNumber(number - 1);
            if (block.isValid()) {
                QTextEdit::ExtraSelection line;
                line.format.setBackground(QColor("#fff3b6"));
                line.format.setProperty(QTextFormat::FullWidthSelection, true);
                line.cursor = QTextCursor(block);
                lines.append(line);
            }
        }
        if (!highlighted.isEmpty()) {
            QTextCursor found(document());
            for (int n = 0; n < 5000; ++n) {
                found = document()->find(highlighted, found);
                if (found.isNull())
                    break;
                QTextEdit::ExtraSelection item;
                item.cursor = found;
                item.format.setBackground(QColor("#fff07a"));
                lines.append(item);
            }
        }
        setExtraSelections(lines);
        gutter->update();
    }
    Sheet(Editor *parent, CompletionIndex *index, const Str &text)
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
    void refreshColors() {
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
    void sourceMode(bool plain) {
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
    void restoreFolds(const QMap<int, int> &ranges) {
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
    void toggleFold(int index = -1) {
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
    void unfoldAll() {
        for (auto b = document()->firstBlock(); b.isValid(); b = b.next())
            if (auto data = BlockView::get(b))
                data->folded = false;
        updateVisibility();
        ensureCursorVisible();
        refreshGutter();
        viewport()->update();
    }
    void go(int line) {
        resetField();
        reveal(line - 1);
        auto b = document()->findBlockByNumber(qBound(0, line - 1, document()->blockCount() - 1));
        while (b.isValid() && !b.isVisible())
            b = b.next();
        if (!b.isValid())
            return;
        if (row(b.blockNumber()))
            locate(b.blockNumber(), 0, 0);
        else
            setTextCursor(QTextCursor(b));
        ensureCursorVisible();
        // Navigation within the same tab does not produce a show event.
        alignLeft();
    }
    void complete(bool force) {
        closePopup();
        if (isReadOnly() || !symbols || preediting || textCursor().hasSelection() ||
            (!force && !settings().automatic))
            return;
        index();
        auto c = textCursor();
        auto text = c.block().text();
        auto cursor = c.positionInBlock();
        virtualSeparators.clear();
        if (auto r = row(c.blockNumber())) {
            auto column = columnAt(*r, c);
            const auto &cell = r->columns.at(column);
            if (cell.check)
                return;
            if (cell.missing) {
                auto l = splitLine(text, 1, owner->file);
                int count = cell.field - l.fields.size() + 1;
                virtualSeparators = Str(", ").repeated(qMax(0, count));
                text.insert(cell.end, virtualSeparators);
                cursor = cell.end + virtualSeparators.size();
            }
        }
        if (auto arg = field()) {
            auto value = text.mid(arg->begin, arg->end - arg->begin);
            choices = symbols->lookup(owner->file, c.blockNumber() + 1, value, cursor - arg->begin, force);
            choices.start += arg->begin;
            choices.end += arg->begin;
            virtualSeparators = arg->prefix;
            if (choices.signature.isEmpty() && owner->describe)
                owner->describe(arg->hint);
        } else
            choices = symbols->lookup(owner->file, c.blockNumber() + 1, text, cursor, force);
        if (!field() && !virtualSeparators.isEmpty()) {
            choices.start -= virtualSeparators.size();
            choices.end -= virtualSeparators.size();
        }
        if (choices.entries.isEmpty() && choices.signature.isEmpty())
            return;
        if (!choices.signature.isEmpty()) {
            tip->setText(choices.signature);
            tip->setWordWrap(false);
            tip->adjustSize();
            if (tip->width() > 600) {
                tip->setWordWrap(true);
                tip->resize(560, tip->heightForWidth(560));
            }
            positionPopup(tip, 0);
            if (owner->describe)
                owner->describe(choices.signature +
                                (choices.parameterHelp.isEmpty() ? Str{} : "\n" + choices.parameterHelp));
        }
        if (!choices.entries.isEmpty()) {
            popup->setUpdatesEnabled(false);
            popup->clear();
            manual = force;
            popup->setStyleSheet("QTreeWidget {background:white; border:1px solid #666; padding:1px;}"
                                 "QTreeWidget::item {height:15px;}"
                                 "QTreeWidget::item:selected {color:black; background:#efefef;}");
            int width = 222;
            for (auto &entry : choices.entries) {
                auto item = new QTreeWidgetItem(popup, {entry.name});
                item->setIcon(0, art().completion(entry));
                width = qMax(width, fontMetrics().horizontalAdvance(entry.name) + 46);
            }
            popup->resize(qMin(420, width), 15 * 11 + 4);
            popup->setCurrentItem(popup->topLevelItem(0));
            popup->scrollToTop();
            popup->setUpdatesEnabled(true);
            if (force)
                selectCandidate(0);
            popupPointer = QCursor::pos();
            positionPopup(popup, tip->isVisible() ? tip->height() : 0);
            describe(0);
        }
    }
    void execute(Editor::Action action) {
        auto c = textCursor();
        auto b = c.block();
        closePopup();
        if (action == CompileLine) {
            finishLine(false, true);
            return;
        }
        if (action == ExpandParameters) {
            finishLine(false);
            if (row(b.blockNumber()))
                toggleFold();
            else
                toggleArguments(b, field() ? activeField : -1);
            return;
        }
        if (action == SwitchBookmark) {
            for (int i = 0; i < bookmarks.size(); ++i)
                if (bookmarks[i].block() == b) {
                    bookmarks.remove(i);
                    gutter->update();
                    return;
                }
            bookmarks.append(QTextCursor(b));
            gutter->update();
            return;
        }
        if (action == HighlightWord) {
            highlightWord(owner->currentWord());
            return;
        }
        if (action == LastEdit) {
            if (!lastEdit.isNull()) {
                go(lastEdit.blockNumber() + 1);
                setTextCursor(lastEdit);
                ensureCursorVisible();
            }
            return;
        }
        if (action == NextBookmark || action == PreviousBookmark || action == NextMethod ||
            action == PreviousMethod || action == NextRelative || action == PreviousRelative) {
            int direction =
                action == NextBookmark || action == NextMethod || action == NextRelative ? 1 : -1;
            int at = b.blockNumber();
            for (int step = 1; step <= rows.size(); ++step) {
                int i = (at + direction * step + rows.size()) % rows.size();
                const auto &r = rows[i];
                bool hit = false;
                if (action == NextBookmark || action == PreviousBookmark) {
                    for (auto &mark : bookmarks)
                        if (mark.blockNumber() == i) {
                            hit = true;
                            break;
                        }
                } else if (action == NextMethod || action == PreviousMethod)
                    hit = r.tag == "子程序" || !lifecycleName(r.tag).isEmpty();
                else {
                    int depth = rows[at].depth;
                    if (!rows[at].ending && !rows[at].branch && rows[at].finish < 0)
                        --depth;
                    hit = EditLanguage::flow(r.tag) && r.depth == depth;
                    if (r.tag == "子程序" || !lifecycleName(r.tag).isEmpty() || r.depth < depth)
                        break;
                }
                if (hit) {
                    if (owner->beforeNavigate)
                        owner->beforeNavigate();
                    go(i + 1);
                    return;
                }
            }
            return;
        }
        if (isReadOnly())
            return;
        if (action == DeleteLine) {
            if (auto r = row(b.blockNumber()); r && r->dll()) {
                int col = columnAt(*r, c);
                const auto &span = r->columns[col];
                if (r->subrow(col) &&
                    (!c.hasSelection() || (c.selectionStart() >= b.position() + span.begin &&
                                           c.selectionEnd() <= b.position() + span.end))) {
                    c.setPosition(b.position() + span.begin);
                    c.setPosition(b.position() + span.end, QTextCursor::KeepAnchor);
                    c.removeSelectedText();
                    locate(b.blockNumber(), col);
                    return;
                }
            }
        }
        if (action == InsertLine && field()) {
            spliceField(-1);
            return;
        }
        if (action == DeleteLine && field()) {
            if (!field()->separator.isEmpty() && spliceField(0))
                return;
            if (!field())
                return;
            auto value = *field();
            c.setPosition(b.position() + value.begin);
            c.setPosition(b.position() + value.end, QTextCursor::KeepAnchor);
            c.removeSelectedText();
            setTextCursor(c);
            pending = true;
            return;
        }
        if (action != DeleteLine)
            finishLine(false);
        pending = false;
        resetField();
        owner->editRows(action);
    }
    Str word() const {
        auto c = textCursor();
        if (c.hasSelection())
            return c.selectedText();
        for (const auto &t : Lexer(c.block().text()).all()) {
            if (t.offset <= c.positionInBlock() && t.offset + t.length >= c.positionInBlock() &&
                (t.kind == TokenKind::Identifier || t.kind == TokenKind::Boolean ||
                 t.kind == TokenKind::Directive))
                return t.spelling;
        }
        return {};
    }
    Location location() const {
        auto c = textCursor();
        c.clearSelection();
        return {c, c.position(), field() ? activeField : -1};
    }
    void restoreArgument(int i) {
        auto c = textCursor();
        if (i < 0 || i >= fieldCount(c.block()))
            return;
        auto &item = BlockView::get(c.block())->rows.at(i);
        if (c.positionInBlock() >= item.begin && c.positionInBlock() <= item.end)
            showField(i, c.positionInBlock());
    }
    void goDisplayed(int line) {
        if (!raw)
            for (int i = 0; i < rows.size(); ++i) {
                const int part = line - rows[i].number;
                if (rows[i].number <= 0 || part < 0 || part > rows[i].extraRows())
                    continue;
                go(i + 1);
                if (part)
                    locate(i, part + 3, 0);
                return;
            }
        go(line);
    }
    void definition() {
        if (highlight->native) {
            auto cursor = textCursor();
            if (cursor.block().previous().userState() == 1)
                return;
            auto target = nativeReference(owner->file, cursor.block().text(), cursor.positionInBlock());
            if (target.file.isEmpty() || !owner->navigate ||
                (target.file == owner->file && target.line == cursor.blockNumber() + 1))
                return;
            Symbol s;
            s.name = s.nativeName = target.symbol;
            s.file = target.file;
            s.line = target.line;
            s.category = "原生实现";
            owner->navigate(s);
            return;
        }
        closePopup();
        index();
        if (!symbols)
            return;
        auto c = textCursor();
        auto found = symbols->lookup(owner->file, c.blockNumber() + 1, c.block().text(),
                                     c.positionInBlock(), true, true);
        if (found.entries.isEmpty())
            return;
        auto first = found.entries.first();
        if (owner->describe)
            owner->describe(first.description());
        if (owner->navigate && (!first.library.isEmpty() ||
                                (isReadOnly() && !first.file.isEmpty() && first.file != owner->file))) {
            // Validate SDK entries and other files in a source library before
            // recording a visit, including private declarations in the library.
            owner->navigate(first);
            return;
        }
        if (!first.file.isEmpty() && owner->beforeNavigate)
            owner->beforeNavigate();
        if (first.file == owner->file)
            go(first.line);
        else if ((first.imported || !first.file.isEmpty()) && owner->navigate)
            owner->navigate(first);
    }
};
Editor::Editor(const Str &path, const Str &text, CompletionIndex *index) : file(path) {
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    sheet = new Sheet(this, index, text);
    layout->addWidget(sheet);
    setFocusProxy(sheet);
}
QWidget *Editor::currentWidget() const {
    return sheet;
}
QPlainTextEdit *Editor::textEdit() const {
    return sheet;
}
int Editor::currentIndex() const {
    return sheet->raw ? 1 : 0;
}
void Editor::showSource(bool plain) {
    commit();
    sheet->sourceMode(plain);
    sheet->setFocus();
}
Str Editor::source() const {
    return sheet->toPlainText();
}
void Editor::commit() {
    if (sheet->hasFocus())
        QGuiApplication::inputMethod()->commit();
    sheet->submit();
}
void Editor::go(int line) {
    commit();
    sheet->go(line);
}
void Editor::insertText(const Str &s) {
    if (sheet->isReadOnly())
        return;
    commit();
    auto c = sheet->textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::EndOfBlock);
    if (!c.block().text().trimmed().isEmpty())
        c.insertBlock();
    c.insertText(s);
    c.endEditBlock();
    sheet->setTextCursor(c);
    sheet->ensureCursorVisible();
}
void Editor::appendText(const Str &s) {
    if (sheet->isReadOnly())
        return;
    sheet->moveCursor(QTextCursor::End);
    insertText(s);
}
Str Editor::currentUnit() const {
    for (auto b = sheet->textCursor().block(); b.isValid(); b = b.previous()) {
        if (sheet->inactive(b))
            continue;
        Line l;
        if (declarationRow(b.text(), l) && (l.directive == "程序集" || l.directive == "类"))
            return l.name();
    }
    return {};
}
void Editor::selectMethod(const Str &name, const Library::Signature &prototype, const Str &unit,
                          const Str &modifiers) {
    if (sheet->isReadOnly())
        return;
    commit();
    auto target = unit.isEmpty() ? currentUnit() : unit;
    bool inside = false;
    QTextBlock next;
    // Stop at the end of this unit's branch. A nested condition introducing
    // the next unit belongs to it, not to the method being inserted.
    QVector<QTextBlock> nested;
    for (auto b = sheet->document()->firstBlock(); b.isValid(); b = b.next()) {
        auto text = b.text().trimmed();
        if (inside && (text.startsWith('#') || text.startsWith("＃"))) {
            auto head = Lexer(text).next();
            if (head.kind == TokenKind::Preprocessor) {
                auto directive = head.spelling;
                if (conditionalStart(directive))
                    nested << b;
                else if (conditionalBranch(directive) || directive == "#endif") {
                    if (nested.isEmpty()) {
                        next = b;
                        break;
                    }
                    if (directive == "#endif")
                        nested.removeLast();
                }
                continue;
            }
        }
        if (sheet->inactive(b))
            continue;
        Line l;
        if (!declarationRow(text, l))
            continue;
        if (l.directive == "程序集" || l.directive == "类") {
            if (inside) {
                next = nested.isEmpty() ? b : nested.first();
                break;
            }
            inside = target.isEmpty() || l.name().compare(target, Qt::CaseInsensitive) == 0;
        }
        if (inside && l.directive == "子程序" && l.name().compare(name, Qt::CaseInsensitive) == 0) {
            go(b.blockNumber() + 1);
            return;
        }
    }
    require(inside, target.isEmpty() ? "请先选择程序集或类" : "找不到程序集或类 " + target);
    auto declaration = e::declaration("子程序", {name, prototype.result, modifiers});
    for (const auto &arg : prototype.args)
        declaration += "\n.参数 " + arg;
    auto last = next.isValid() ? next.previous() : sheet->document()->lastBlock();
    QTextCursor c(last);
    c.beginEditBlock();
    c.movePosition(QTextCursor::EndOfBlock);
    if (!last.text().trimmed().isEmpty())
        c.insertBlock();
    c.insertText(declaration);
    c.insertBlock();
    c.endEditBlock();
    sheet->go(c.blockNumber() + 1);
}
void Editor::undo() {
    sheet->historyStep(false);
}
void Editor::redo() {
    sheet->historyStep(true);
}
void Editor::transfer(int op) {
    commit();
    if (!op)
        sheet->cut();
    else if (op == 1)
        sheet->copy();
    else
        sheet->paste();
}
void Editor::complete() {
    sheet->complete(true);
}
void Editor::pasteText(const Str &text) {
    if (!sheet->isReadOnly())
        sheet->pasteValue(text);
}
void Editor::refreshColors() {
    sheet->refreshColors();
}
void Editor::restoreFolds(const QMap<int, int> &ranges) {
    sheet->restoreFolds(ranges);
}
void Editor::toggleFold() {
    sheet->toggleFold();
}
void Editor::toggleBreakpoint() {
    sheet->toggleBreakpoint(sheet->textCursor().blockNumber() + 1);
}
void Editor::setBreakpoints(const QSet<int> &lines) {
    sheet->setBreakpoints(lines);
}
int Editor::executableLine() const {
    int n = sheet->textCursor().blockNumber() + 1;
    return sheet->executable(n) ? n : 0;
}
QMap<int, Str> Editor::breakpointConditions() const {
    return sheet->breakpointConditions();
}
void Editor::setBreakpointConditions(const QMap<int, Str> &conditions) {
    sheet->setBreakpointConditions(conditions);
}
QList<int> Editor::bookmarkLines() const {
    return sheet->bookmarkLines();
}
void Editor::setBookmarks(const QList<int> &lines) {
    sheet->setBookmarks(lines);
}
QSet<int> Editor::breakpoints() const {
    return sheet->breakpoints();
}
void Editor::setExecutionLine(int line) {
    sheet->setExecutionLine(line);
}
int Editor::displayedLine(int line) const {
    return sheet->displayedLine(line);
}
int Editor::displayedLineCount() const {
    return sheet->displayedLineCount();
}
void Editor::unfoldAll() {
    sheet->unfoldAll();
}
void Editor::definition() {
    sheet->definition();
}
void Editor::execute(Action action) {
    sheet->execute(action);
}
void Editor::goDisplayed(int line) {
    commit();
    sheet->goDisplayed(line);
}
Str Editor::currentWord() const {
    return sheet->word();
}
Editor::Location Editor::location() const {
    return sheet->location();
}
void Editor::restore(const Location &where) {
    selectRange(where.position(), 0);
    sheet->restoreArgument(where.argument);
}
void Editor::selectRange(int start, int length) {
    auto doc = sheet->document();
    start = qBound(0, start, doc->characterCount() - 1);
    auto c = QTextCursor(doc);
    c.setPosition(start);
    sheet->go(c.blockNumber() + 1);
    // Metadata and structural end markers are only visible in source mode.
    if (!c.block().isVisible())
        sheet->sourceMode(true);
    c.setPosition(qBound(start, start + length, doc->characterCount() - 1), QTextCursor::KeepAnchor);
    sheet->setTextCursor(c);
    sheet->ensureCursorVisible();
    sheet->ensureImportVisible();
}
bool Editor::search(const Str &text) {
    auto doc = sheet->document();
    auto cursor = doc->find(text, sheet->textCursor().selectionEnd());
    if (cursor.isNull())
        cursor = doc->find(text);
    if (cursor.isNull())
        return false;
    sheet->go(cursor.blockNumber() + 1);
    sheet->setTextCursor(cursor);
    sheet->ensureCursorVisible();
    sheet->ensureImportVisible();
    return true;
}
} // namespace e::ide
