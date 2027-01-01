#include "richedit.hpp"
#include "richedit_rtf.hpp"

namespace e::rt {
namespace {
using rtf::Character;
using rtf::Paragraph;
using rtf::Document;
constexpr int explicitStyle = QTextFormat::UserProperty + 71;
constexpr int verticalOffset = explicitStyle + 1;
constexpr int protectedText = explicitStyle + 2;
constexpr int paragraphRecord = explicitStyle + 3;
const QStringList logical{"是否允许多行", "自动换行", "只读", "隐藏选择", "是否已更改"};

Character character(const QVariantList &fields, Character base) {
    if (fields.size() != 5)
        return base;
    auto name = fields[0].toString().left(128);
    if (!name.isEmpty())
        base.face = name;
    if (fields[1].toInt() > 0)
        base.size = qMin(1024, fields[1].toInt());
    base.offset = qBound(-1024, fields[2].toInt(), 1024);
    base.effects = fields[3].toInt() & 31;
    base.color = fields[4].toInt();
    return base;
}
Paragraph paragraph(const QVariantList &fields) {
    if (fields.size() != 5)
        return {};
    auto n = [&](int i) {
        return qBound(-32768, fields[i].toInt(), 32768);
    };
    return {fields[0].toBool(), n(1), n(2), n(3), qBound(1, n(4), 3)};
}
QTextCharFormat charFormat(const Character &c, bool custom = true) {
    QTextCharFormat format;
    format.setFontFamily(c.face);
    format.setFontPointSize(c.size);
    format.setFontWeight(c.effects & 1 ? QFont::Bold : QFont::Normal);
    format.setFontItalic(c.effects & 2);
    format.setFontUnderline(c.effects & 4);
    format.setFontStrikeOut(c.effects & 8);
    format.setVerticalAlignment(c.offset < 0   ? QTextCharFormat::AlignSubScript
                                : c.offset > 0 ? QTextCharFormat::AlignSuperScript
                                               : QTextCharFormat::AlignNormal);
    if (c.color != defaultColor)
        format.setForeground(rgbOf(c.color));
    format.setProperty(explicitStyle, custom);
    format.setProperty(verticalOffset, c.offset);
    format.setProperty(protectedText, bool(c.effects & 16));
    return format;
}
Character asCharacter(const QTextCharFormat &format, const Character &base) {
    if (!format.boolProperty(explicitStyle))
        return base;
    Character c = base;
    if (!format.fontFamily().isEmpty())
        c.face = format.fontFamily();
    if (format.fontPointSize() > 0)
        c.size = qBound(1, qRound(format.fontPointSize()), 1024);
    c.offset = format.intProperty(verticalOffset);
    c.effects = (format.fontWeight() >= QFont::DemiBold ? 1 : 0) | (format.fontItalic() ? 2 : 0) |
                (format.fontUnderline() ? 4 : 0) | (format.fontStrikeOut() ? 8 : 0) |
                (format.boolProperty(protectedText) ? 16 : 0);
    c.color = format.hasProperty(QTextFormat::ForegroundBrush) ? colorOf(format.foreground().color())
                                                               : defaultColor;
    return c;
}
void applyParagraph(QTextCursor &cursor, const Paragraph &p, int dpi) {
    QTextBlockFormat block;
    block.setAlignment(p.align == 2 ? Qt::AlignHCenter : p.align == 3 ? Qt::AlignRight : Qt::AlignLeft);
    auto scale = dpi / 72.;
    block.setLeftMargin((p.first + p.other) * scale);
    block.setTextIndent(-p.other * scale);
    block.setRightMargin(p.right * scale);
    block.setProperty(paragraphRecord, p.result());
    cursor.setBlockFormat(block);
    if (p.bullet) {
        QTextListFormat bullet;
        bullet.setIndent(1);
        bullet.setStyle(QTextListFormat::ListDisc);
        cursor.createList(bullet);
    }
}
int safePosition(const QString &s, int pos, bool right = false) {
    pos = qBound(0, pos, s.size());
    if (pos > 0 && pos < s.size() && s[pos - 1].isHighSurrogate() && s[pos].isLowSurrogate())
        pos += right ? 1 : -1;
    return pos;
}
QString external(QString text) {
    return rtf::normalized(text).replace("\n", "\r\n");
}
bool testing() {
    return QCoreApplication::arguments().contains("--ecc-test");
}

// The optional document chooser only accepts local RTF and text files.
// Decoding never invokes an installed shell extension or converter process.
struct Opened {
    QString path;
    Document doc;
};
std::optional<Opened> openFile(QWidget *parent, const Character &font) {
    if (!qobject_cast<QApplication *>(QCoreApplication::instance()) || testing())
        return {};
    auto path = QFileDialog::getOpenFileName(
        parent, "读入文档", QString(), "文本和 RTF 文档 (*.txt *.rtf);;纯文本 (*.txt);;RTF 文档 (*.rtf)");
    if (path.isEmpty() || QDir::fromNativeSeparators(path).startsWith("//"))
        return {};
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) || file.size() > rtf::maxBytes)
        return {};
    auto bytes = file.read(rtf::maxBytes + 1);
    if (bytes.size() > rtf::maxBytes || file.error() != QFileDevice::NoError)
        return {};
    if (bytes.startsWith("{\\rtf")) {
        auto doc = rtf::Parser(bytes, font).parse();
        if (!doc)
            return {};
        return Opened{path, std::move(*doc)};
    }
    QString text;
    if (auto codec = QTextCodec::codecForUtfText(bytes, nullptr))
        text = codec->toUnicode(bytes);
    else {
        text = QString::fromUtf8(bytes);
        if (text.toUtf8() != bytes)
            text = decode(bytes);
    }
    if (text.contains(QChar::Null) || text.count('\n') + text.count('\r') >= rtf::maxParagraphs)
        return {};
    return Opened{path, rtf::plainDocument(text, font)};
}

class RichEdit final : public QTextEdit {
    QMap<QString, int> props{{"内容格式", 0},     {"边框", 1},        {"背景颜色", defaultColor},
                             {"是否允许多行", 1}, {"自动换行", 1},    {"只读", 0},
                             {"隐藏选择", 1},     {"最大允许长度", 0}};
    Character defaults;
    QString previous;
    int oldStart = 0, oldLength = 0;
    // RichEdit's select-all range includes a final, non-printing paragraph
    // mark. Qt's cursor cannot move beyond that position.
    bool finalMark = false, changing = false;
    struct Line {
        int start, size;
    };
    QVector<Line> lines() const {
        QVector<Line> out;
        document()->documentLayout()->documentSize();
        for (auto block = document()->begin(); block.isValid(); block = block.next()) {
            auto layout = block.layout();
            if (!layout || !layout->lineCount())
                out.append(Line{block.position(), block.length() - 1});
            else
                for (int i = 0; i < layout->lineCount(); ++i) {
                    auto line = layout->lineAt(i);
                    out.append(Line{block.position() + line.textStart(), line.textLength()});
                }
        }
        return out;
    }
    static int lineAt(const QVector<Line> &lines, int pos) {
        auto it = std::upper_bound(lines.constBegin(), lines.constEnd(), pos,
                                   [](int p, const Line &line) { return p < line.start; });
        return qMax(0, int(it - lines.constBegin()) - 1);
    }
    int selectedLength() const {
        auto cursor = textCursor();
        return cursor.selectionEnd() - cursor.selectionStart() + (finalMark ? 1 : 0);
    }
    std::optional<Document> parseInput(const QString &value) const {
        if (value.size() > rtf::maxBytes)
            return {};
        if (props.value("内容格式") && value.startsWith("{\\rtf"))
            return rtf::Parser(ansi(value), defaults).parse();
        if (value.count('\n') + value.count('\r') >= rtf::maxParagraphs)
            return {};
        return rtf::plainDocument(value, defaults);
    }
    void announce() {
        if (changing)
            return;
        auto s = toPlainText();
        int start = textCursor().selectionStart(), len = selectedLength();
        bool changed = s != previous, selection = start != oldStart || len != oldLength;
        previous = std::move(s);
        oldStart = start;
        oldLength = len;
        QPointer<RichEdit> guard(this);
        if (changed && onChange) {
            auto fn = onChange;
            fn(nullptr);
        }
        if (guard && selection && oldStart == start && oldLength == len && onSelect) {
            auto fn = onSelect;
            fn(nullptr);
        }
    }
    template <class Op> void edit(Op operation) {
        {
            QScopedValueRollback<bool> lock(changing, true);
            finalMark = false;
            operation();
        }
        announce();
    }
    void select(int start, int length) {
        auto s = toPlainText();
        int a = start < 0 ? s.size() : safePosition(s, start);
        int b = safePosition(s, a + qBound(0, length, s.size() - a), true);
        if (length == -1) {
            a = 0;
            b = s.size();
        }
        edit([&] {
            auto cursor = textCursor();
            cursor.setPosition(a);
            cursor.setPosition(b, QTextCursor::KeepAnchor);
            setTextCursor(cursor);
            finalMark = length == -1;
        });
    }
    Character selectedFont() const {
        auto cursor = textCursor();
        int pos = cursor.selectionStart();
        if (cursor.hasSelection()) {
            cursor.setPosition(pos);
            cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        }
        return asCharacter(cursor.charFormat(), defaults);
    }
    Paragraph selectedParagraph() const {
        auto block = document()->findBlock(textCursor().selectionStart());
        return paragraph(block.blockFormat().property(paragraphRecord).toList());
    }
    // Only unmanaged, plain text runs track changes to the default format.
    void setDefaults(const Character &next) {
        auto cursor = textCursor();
        auto format = charFormat(next, false);
        QVector<QPair<int, int>> ranges;
        for (auto b = document()->begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                auto part = it.fragment();
                if (!part.charFormat().boolProperty(explicitStyle))
                    ranges.append({part.position(), part.position() + part.length()});
            }
        defaults = next;
        auto run = cursor;
        run.beginEditBlock();
        for (auto range : ranges) {
            run.setPosition(range.first);
            run.setPosition(range.second, QTextCursor::KeepAnchor);
            run.setCharFormat(format);
        }
        run.endEditBlock();
        if (!cursor.hasSelection() && !cursor.charFormat().boolProperty(explicitStyle))
            setCurrentCharFormat(format);
    }
    Document extract(bool selection) const {
        int lo = selection ? textCursor().selectionStart() : 0;
        int hi = selection ? textCursor().selectionEnd() : document()->characterCount() - 1;
        Document doc;
        doc.blocks.clear();
        for (auto block = document()->findBlock(lo); block.isValid() && block.position() <= hi;
             block = block.next()) {
            rtf::Block b;
            b.paragraph = paragraph(block.blockFormat().property(paragraphRecord).toList());
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                auto part = it.fragment();
                int begin = qMax(lo, part.position()), end = qMin(hi, part.position() + part.length());
                if (end > begin)
                    b.runs.append({asCharacter(part.charFormat(), defaults),
                                   part.text().mid(begin - part.position(), end - begin)});
            }
            doc.blocks.append(std::move(b));
        }
        return doc;
    }
    QString content(bool selected) const {
        if (props.value("内容格式"))
            return QString::fromLatin1(rtf::encode(extract(selected), defaults));
        return external(selected ? textCursor().selectedText() : toPlainText());
    }
    int available(bool replacingAll = false) const {
        int n = props.value("最大允许长度");
        if (!n)
            n = rtf::maxBytes;
        if (!replacingAll)
            n -= document()->characterCount() - 1 - textCursor().selectionEnd() +
                 textCursor().selectionStart();
        return qMax(0, n);
    }
    void insert(const Document &doc, bool replaceAll, bool rich) {
        edit([&] {
            int remaining = available(replaceAll);
            if (replaceAll) {
                document()->setUndoRedoEnabled(false);
                clear();
                setCurrentCharFormat(charFormat(defaults, false));
            }
            auto cursor = textCursor();
            auto style = cursor.charFormat();
            cursor.beginEditBlock();
            cursor.removeSelectedText();
            bool first = true;
            for (const auto &block : doc.blocks) {
                if (!remaining)
                    break;
                if (!first) {
                    if (!props.value("是否允许多行"))
                        break;
                    cursor.insertBlock();
                    --remaining;
                }
                first = false;
                if (rich)
                    applyParagraph(cursor, block.paragraph, logicalDpiX());
                for (auto &run : block.runs) {
                    if (!remaining)
                        break;
                    int n = safePosition(run.text, qMin(remaining, run.text.size()));
                    cursor.insertText(run.text.left(n), rich ? charFormat(run.font) : style);
                    remaining -= n;
                }
            }
            cursor.endEditBlock();
            if (replaceAll) {
                cursor.setPosition(0);
                document()->setUndoRedoEnabled(true);
            }
            setTextCursor(cursor);
            document()->setModified(true);
        });
    }

    bool protectedRange(QTextCursor cursor) const {
        if (!cursor.hasSelection())
            return cursor.charFormat().boolProperty(protectedText);
        int lo = cursor.selectionStart(), hi = cursor.selectionEnd();
        for (auto b = document()->findBlock(lo); b.isValid() && b.position() < hi; b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it) {
                auto f = it.fragment();
                if (f.position() < hi && f.position() + f.length() > lo &&
                    f.charFormat().boolProperty(protectedText))
                    return true;
            }
        return false;
    }
    bool writable() const { return !isReadOnly() && !protectedRange(textCursor()); }
    void removeSelection() {
        if (!writable() || !textCursor().hasSelection())
            return;
        edit([&] {
            auto cursor = textCursor();
            cursor.removeSelectedText();
            setTextCursor(cursor);
        });
    }
    static QMimeData *testClipboard(QMimeData *data = nullptr) {
        static std::unique_ptr<QMimeData> contents;
        if (data)
            contents.reset(data);
        return contents.get();
    }
    const QMimeData *clipboard() const {
        return testing() ? testClipboard() : QApplication::clipboard()->mimeData();
    }
    void copySelection(bool cut) {
        if (!textCursor().hasSelection() || (cut && !writable()))
            return;
        auto data = createMimeDataFromSelection();
        if (testing())
            testClipboard(data);
        else
            QApplication::clipboard()->setMimeData(data);
        if (cut)
            removeSelection();
    }
    void configure() {
        setReadOnly(props.value("只读"));
        setLineWrapMode(props.value("自动换行") ? QTextEdit::WidgetWidth : QTextEdit::NoWrap);
        int edge = props.value("边框");
        static const int styles[]{QFrame::NoFrame,
                                  QFrame::StyledPanel | QFrame::Sunken,
                                  QFrame::Panel | QFrame::Raised,
                                  QFrame::Panel | QFrame::Sunken,
                                  QFrame::Box | QFrame::Raised,
                                  QFrame::Box | QFrame::Plain};
        setFrameStyle(styles[edge]);
        auto pal = QApplication::palette(this);
        int bg = props.value("背景颜色");
        if (bg != defaultColor)
            pal.setColor(QPalette::Base, rgbOf(bg));
        if (props.value("隐藏选择")) {
            pal.setColor(QPalette::Inactive, QPalette::Highlight, pal.color(QPalette::Base));
            pal.setColor(QPalette::Inactive, QPalette::HighlightedText, pal.color(QPalette::Text));
        }
        setPalette(pal);
    }
    void setting(const QString &key, const QString &s) {
        int n = s.toInt();
        if (logical.contains(key))
            n = n || s == "真" || s == "true";
        if (key == "内容格式")
            n = qBound(0, n, 1);
        if (key == "边框")
            n = qBound(0, n, 5);
        if (key == "最大允许长度")
            n = qBound(0, n, rtf::maxBytes);
        props[key] = n;
    }
    int findText(int start, bool sensitive, bool whole, const QString &value) const {
        auto text = toPlainText();
        auto needle = rtf::normalized(value);
        if (needle.isEmpty())
            return -1;
        auto word = [](QChar c) {
            return c.isLetterOrNumber() || c == '_';
        };
        int from = qMax(0, start);
        while (from <= text.size()) {
            int i = text.indexOf(needle, from, sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
            if (i < 0)
                break;
            int end = i + needle.size();
            if (!whole || ((!i || !word(text[i - 1])) && (end == text.size() || !word(text[end]))))
                return i;
            from = i + 1;
        }
        return -1;
    }

protected:
    QMimeData *createMimeDataFromSelection() const override {
        auto data = new QMimeData;
        data->setText(textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n'));
        auto rich = rtf::encode(extract(true), defaults);
        if (!rich.isEmpty())
            data->setData("text/rtf", rich);
        return data;
    }
    bool canInsertFromMimeData(const QMimeData *data) const override {
        return data && writable() && (data->hasFormat("text/rtf") || data->hasFormat("text/plain"));
    }
    void insertFromMimeData(const QMimeData *data) override {
        if (!canInsertFromMimeData(data))
            return;
        if (data->hasFormat("text/rtf")) {
            auto doc = rtf::Parser(data->data("text/rtf"), defaults).parse();
            if (doc)
                return insert(*doc, false, true);
        }
        if (data->hasFormat("text/plain")) {
            auto s = data->text();
            if (s.size() <= rtf::maxBytes && s.count('\n') + s.count('\r') < rtf::maxParagraphs)
                insert(rtf::plainDocument(s, defaults), false, false);
        }
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (event->matches(QKeySequence::Copy))
            return copySelection(false);
        if (event->matches(QKeySequence::Cut))
            return copySelection(true);
        if (event->matches(QKeySequence::Paste))
            return insertFromMimeData(clipboard());
        if (event->matches(QKeySequence::SelectAll))
            return select(0, -1);
        bool newline = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
        if (newline && !props.value("是否允许多行"))
            return;
        if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
            auto cursor = textCursor();
            if (!cursor.hasSelection()) {
                bool back = event->key() == Qt::Key_Backspace;
                bool word = event->modifiers() & Qt::ControlModifier;
                auto move = back ? (word ? QTextCursor::PreviousWord : QTextCursor::PreviousCharacter)
                                 : (word ? QTextCursor::NextWord : QTextCursor::NextCharacter);
                cursor.movePosition(move, QTextCursor::KeepAnchor);
            }
            if (protectedRange(cursor))
                return;
        } else if (newline || (!event->text().isEmpty() && event->text()[0].isPrint())) {
            if (!writable() || qMax(1, event->text().size()) > available())
                return;
        }
        finalMark = false;
        QTextEdit::keyPressEvent(event);
    }
    void inputMethodEvent(QInputMethodEvent *event) override {
        if (!event->commitString().isEmpty() && (!writable() || event->commitString().size() > available()))
            return event->ignore();
        QTextEdit::inputMethodEvent(event);
    }

public:
    EventHandler onChange, onSelect;
    RichEdit(const QJsonObject &settings, QWidget *parent) : QTextEdit(parent) {
        setAcceptRichText(false);
        for (auto it = settings.constBegin(); it != settings.constEnd(); ++it)
            if (props.contains(it.key()))
                setting(it.key(), it.value().toVariant().toString());
        configure();
        auto initial = settings.value("内容").toString();
        if (auto doc = parseInput(initial))
            insert(*doc, true, props.value("内容格式") && initial.startsWith("{\\rtf"));
        select(settings.value("起始选择位置").toInt(), settings.value("被选择字符数").toInt());
        document()->setModified(settings.value("是否已更改").toBool());
        auto observe = [this] {
            if (!changing) {
                finalMark = false;
                announce();
            }
        };
        connect(this, &QTextEdit::textChanged, this, observe);
        connect(this, &QTextEdit::selectionChanged, this, observe);
        connect(this, &QTextEdit::cursorPositionChanged, this, observe);
    }
    std::optional<QString> read(const QString &key) const {
        if (key == "内容")
            return content(false);
        if (key == "被选择文本")
            return content(true);
        if (key == "起始选择位置")
            return QString::number(textCursor().selectionStart());
        if (key == "被选择字符数")
            return QString::number(selectedLength());
        if (key == "是否已更改")
            return document()->isModified() ? "真" : "假";
        if (logical.contains(key))
            return props.value(key) ? "真" : "假";
        if (props.contains(key))
            return QString::number(props.value(key));
        return std::nullopt;
    }
    bool write(const QString &key, const QString &value) {
        if (key == "内容" || key == "被选择文本") {
            if (auto doc = parseInput(value))
                insert(*doc, key == "内容", props.value("内容格式") && value.startsWith("{\\rtf"));
        } else if (key == "起始选择位置")
            select(value.toInt(), selectedLength());
        else if (key == "被选择字符数")
            select(textCursor().selectionStart(), value.toInt());
        else if (key == "是否已更改")
            document()->setModified(value.toInt() != 0 || value == "真" || value == "true");
        else if (props.contains(key)) {
            setting(key, value);
            configure();
        } else
            return false;
        return true;
    }
    std::optional<QVariant> command(int op, const QVariantList &args) {
        auto num = [&](int i, int fallback = 0) {
            auto v = args.value(i);
            return v.isValid() ? v.toInt() : fallback;
        };
        switch (op) {
            // The ANSI command counts GBK bytes and CRLF; EM_* indexes count
            // UTF-16 positions, with one character per paragraph separator.
            case 0:
                return ansi(external(toPlainText())).size();
            case 1:
                return lines().size();
            case 2: {
                auto table = lines();
                int i = num(0);
                if (i < 0 || i >= table.size())
                    return QString();
                return toPlainText().mid(table[i].start, table[i].size);
            }
            case 3:
                return lineAt(lines(), cursorForPosition(QPoint(0, 0)).position());
            case 4: {
                auto table = lines();
                int i = num(0, -1);
                if (i == -1)
                    i = lineAt(table, textCursor().selectionStart());
                return i >= 0 && i < table.size() ? table[i].start : -1;
            }
            case 5: {
                int pos = num(0, -1);
                return lineAt(lines(), pos == -1 ? textCursor().selectionStart() : pos);
            }
            case 6: {
                auto table = lines();
                if (table.isEmpty())
                    break;
                int top = lineAt(table, cursorForPosition(QPoint()).position());
                int next = int(qBound<qint64>(0, qint64(top) + num(0), table.size() - 1));
                QTextCursor cursor(document());
                cursor.setPosition(table[next].start);
                auto bar = verticalScrollBar();
                bar->setValue(bar->value() + cursorRect(cursor).top());
                break;
            }
            case 7:
                return defaults.result();
            case 8:
                edit([&] { setDefaults(character(args.value(0).toList(), defaults)); });
                break;
            case 9:
                return selectedFont().result();
            case 10:
                edit(
                    [&] { setCurrentCharFormat(charFormat(character(args.value(0).toList(), defaults))); });
                break;
            case 11:
                return selectedParagraph().result();
            case 12:
                edit([&] {
                    auto cursor = textCursor();
                    cursor.beginEditBlock();
                    applyParagraph(cursor, paragraph(args.value(0).toList()), logicalDpiX());
                    cursor.endEditBlock();
                });
                break;
            case 13:
                edit([&] { undo(); });
                break;
            case 14:
                return document()->isUndoAvailable();
            case 15:
                document()->clearUndoRedoStacks();
                break;
            case 16:
                return findText(num(0), num(1, 1), num(2), args.value(3).toString());
            case 17:
                copySelection(false);
                break;
            case 18:
                copySelection(true);
                break;
            case 19:
                removeSelection();
                break;
            case 20:
                insertFromMimeData(clipboard());
                break;
            case 21:
                return canInsertFromMimeData(clipboard());
            case 22: {
                auto file = openFile(this, defaults);
                if (!file)
                    return QString();
                insert(file->doc, true, true);
                return file->path;
            }
            default:
                return std::nullopt;
        }
        return QVariant{};
    }
};
} // namespace

QWidget *makeRichEdit(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "超级编辑框" ? new RichEdit(settings, parent) : nullptr;
}
bool bindRichEdit(QObject *obj, const QString &event, EventHandler handler) {
    auto edit = dynamic_cast<RichEdit *>(obj);
    if (!edit)
        return false;
    if (event == "内容被改变")
        edit->onChange = std::move(handler);
    else if (event == "选择区被改变")
        edit->onSelect = std::move(handler);
    else
        return false;
    return true;
}
std::optional<QString> readRichEdit(QObject *obj, const QString &key) {
    auto edit = dynamic_cast<RichEdit *>(obj);
    return edit ? edit->read(key) : std::nullopt;
}
bool writeRichEdit(QObject *obj, const QString &key, const QString &value) {
    auto edit = dynamic_cast<RichEdit *>(obj);
    return edit && edit->write(key, value);
}
std::optional<QVariant> richEditCommand(QObject *obj, int op, const QVariantList &args) {
    auto edit = dynamic_cast<RichEdit *>(obj);
    return edit ? edit->command(op, args) : std::nullopt;
}

extern "C" Object *e_rich_convert(Object **out) {
    if (!out)
        return text("");
    auto file = openFile(nullptr, {});
    if (!file)
        return text("");
    auto result = rtf::encode(file->doc, {});
    if (result.isEmpty())
        return text("");
    replace(out, QString::fromLatin1(result));
    return text(file->path);
}
extern "C" Object *e_rich_plain(Object *source) {
    auto doc = rtf::Parser(ansiBytes(source), {}).parse();
    return text(doc ? doc->plain() : QString());
}
} // namespace e::rt
