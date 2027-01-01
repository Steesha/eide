#include "editbox.hpp"
#include <limits>

namespace e::rt {
namespace {
QString flag(bool value) {
    return value ? "真" : "假";
}
QString externalText(QString text) {
    return text.replace("\r\n", "\n").replace('\r', '\n').replace("\n", "\r\n");
}
int boundary(const QString &s, int position, bool end = false, bool allowCrLf = false) {
    position = qBound(0, position, s.size());
    if (position && position < s.size() &&
        ((!allowCrLf && s[position - 1] == '\r' && s[position] == '\n') ||
         (s[position - 1].isHighSurrogate() && s[position].isLowSurrogate())))
        position += end ? 1 : -1;
    return position;
}
// Win32 edit controls count UTF-16 positions, including two positions per
// CRLF. QTextDocument represents that newline as one paragraph separator.
struct BreakSelection {
    int first = -1, last = -1;
};
struct Selection {
    QLineEdit *line = nullptr;
    QPlainTextEdit *plain = nullptr;
    QTextEdit *rich = nullptr;
    QString value;
    int first = 0, last = 0;
    explicit Selection(QObject *object) {
        if (auto box = qobject_cast<QComboBox *>(object))
            object = box->lineEdit();
        if ((line = qobject_cast<QLineEdit *>(object))) {
            value = line->text();
            first = line->hasSelectedText() ? line->selectionStart() : line->cursorPosition();
            last = first + line->selectedText().size();
        } else {
            plain = qobject_cast<QPlainTextEdit *>(object);
            rich = qobject_cast<QTextEdit *>(object);
            if (!plain && !rich)
                return;
            auto text = plain ? plain->toPlainText() : rich->toPlainText();
            value = externalText(text);
            auto cursor = plain ? plain->textCursor() : rich->textCursor();
            first = cursor.selectionStart() + text.leftRef(cursor.selectionStart()).count('\n');
            last = cursor.selectionEnd() + text.leftRef(cursor.selectionEnd()).count('\n');
            if (auto requested = dynamic_cast<BreakSelection *>(plain);
                requested && requested->first >= 0) {
                first = requested->first;
                last = requested->last;
            }
        }
    }
    explicit operator bool() const { return line || plain || rich; }
    void select(int start, int length) const {
        int a = start < 0 ? value.size() : boundary(value, start, false, true);
        int b = length > 0 ? boundary(value, a + qMin(value.size() - a, length), true, true) : a;
        if (length == -1) {
            a = 0;
            b = value.size();
        }
        if (line) {
            if (a == b)
                line->setCursorPosition(a);
            else
                line->setSelection(a, b - a);
        } else {
            auto cursor = plain ? plain->textCursor() : rich->textCursor();
            int left = boundary(value, a), right = a == b ? left : boundary(value, b, true);
            cursor.setPosition(left - value.leftRef(left).count('\r'));
            cursor.setPosition(right - value.leftRef(right).count('\r'), QTextCursor::KeepAnchor);
            if (plain)
                plain->setTextCursor(cursor);
            else
                rich->setTextCursor(cursor);
            // The caret can be placed between CR and LF. Retain that exact
            // external offset until the user moves the native cursor.
            if (auto requested = dynamic_cast<BreakSelection *>(plain))
                *requested = left == a && right == b ? BreakSelection{} : BreakSelection{a, b};
        }
    }
    void replace(const QString &text) const {
        if (line) {
            line->insert(text);
        } else {
            auto cursor = plain ? plain->textCursor() : rich->textCursor();
            cursor.insertText(text);
            if (plain)
                plain->setTextCursor(cursor);
            else
                rich->setTextCursor(cursor);
        }
    }
};
struct Settings {
    QJsonObject config;
    EventHandler adjust, changed;
    int limit = 0;
    std::optional<bool> readOnly;
    template <class Change> void edit(QWidget *w, Change operation, bool notifyAlways = false) {
        // Call handlers only when text and caret are both final. If a handler
        // changes the selection itself, the caller must not move it back.
        if (!changed) {
            QScopedValueRollback<bool> guard(programmatic, true);
            operation();
            return;
        }
        auto old = notifyAlways ? QString() : Selection(w).value;
        {
            QScopedValueRollback<bool> guard(programmatic, true);
            operation();
        }
        if (changed && (notifyAlways || old != Selection(w).value))
            changed(nullptr);
    }
    bool programmatic = false;
    virtual ~Settings() = default;
    int number(const QString &key) const { return config.value(key).toInt(); }
    QString convert(QString value) const {
        auto mode = number("转换方式");
        return mode == 1 ? value.toLower() : mode == 2 ? value.toUpper() : value;
    }
    // Direct assignment can exceed the input limit. A replacement first
    // frees its selected range and can then insert only what still fits.
    QString insertion(QString text, int kept) const {
        text = convert(std::move(text));
        if (limit > 0 && text.size() > limit - kept)
            text.truncate(boundary(text, qMax(0, limit - kept)));
        return text;
    }
    bool permitted(const QString &value) const {
        if (limit > 0 && value.size() > limit)
            return false;
        auto mode = number("输入方式");
        if (mode < 3 || mode > 11 || value.isEmpty())
            return true;
        if (mode == 11) {
            static const QRegularExpression date("^[0-9年月日时分秒上午下午星期一二三四五六天 :/.-]*$");
            return date.match(value).hasMatch();
        }
        if (value == "-" || value == "+")
            return mode != 5;
        static const QRegularExpression decimal(
            "^[+-]?(?:[0-9]+(?:[.][0-9]*)?|[.][0-9]*)(?:[eE][+-]?[0-9]*)?$");
        static const QRegularExpression integer("^[+-]?[0-9]+$");
        if (mode == 4 || mode == 9 || mode == 10) {
            if (!decimal.match(value).hasMatch())
                return false;
            if (mode == 4 || value.endsWith('.') || value.endsWith('e', Qt::CaseInsensitive) ||
                value.endsWith('+') || value.endsWith('-'))
                return true;
            bool ok = false;
            if (mode == 9)
                value.toFloat(&ok);
            else
                value.toDouble(&ok);
            return ok;
        }
        if (!integer.match(value).hasMatch())
            return false;
        if (mode == 3)
            return true;
        bool ok = false;
        qlonglong n = value.toLongLong(&ok);
        if (!ok)
            return false;
        switch (mode) {
            case 5:
                return n >= 0 && n <= 255;
            case 6:
                return n >= -32768 && n <= 32767;
            case 7:
                return n >= std::numeric_limits<qint32>::min() && n <= std::numeric_limits<qint32>::max();
            default:
                return true;
        }
    }
};
class Validation final : public QValidator {
    const Settings *settings;

public:
    Validation(QObject *parent, const Settings *s) : QValidator(parent), settings(s) {}
    State validate(QString &input, int &pos) const override {
        if (settings->programmatic)
            return Acceptable;
        const auto converted = settings->convert(input);
        if (!settings->permitted(converted))
            return Invalid;
        if (input != converted) {
            pos = settings->convert(input.left(pos)).size();
            input = converted;
        }
        return Acceptable;
    }
};
class Line final : public QLineEdit, public Settings {
    QToolButton *up = nullptr, *down = nullptr;
    void layoutButtons() {
        int width = up && number("调节器方式") ? qMin(18, this->width() / 2) : 0;
        setTextMargins(0, 0, width, 0);
        if (!up)
            return;
        up->setVisible(width != 0);
        down->setVisible(width != 0);
        up->setGeometry(this->width() - width, 0, width, height() / 2);
        down->setGeometry(this->width() - width, height() / 2, width, height() - height() / 2);
    }
    void step(int change) {
        if (number("调节器方式") == 1) {
            auto a = qBound(-32767, number("调节器底限值"), 32767);
            auto b = qBound(-32767, number("调节器上限值"), 32767);
            int n = qBound(qMin(a, b), text().toInt(), qMax(a, b));
            auto next = qBound(qMin(a, b), n + (a > b ? -change : change), qMax(a, b));
            setText(QString::number(next));
        }
        if (number("调节器方式") == 2 && adjust) {
            QVariantList args{change};
            adjust(&args);
        }
    }

protected:
    void inputMethodEvent(QInputMethodEvent *event) override {
        if (limit > 0 && !isReadOnly() && !event->commitString().isEmpty()) {
            int kept = qMax(0, text().size() - selectedText().size() - qMax(0, event->replacementLength()));
            auto accepted = insertion(event->commitString(), kept);
            if (accepted.isEmpty()) {
                QInputMethodEvent reset;
                QLineEdit::inputMethodEvent(&reset);
                event->accept();
                return;
            }
            event->setCommitString(accepted, event->replacementStart(), event->replacementLength());
        }
        QLineEdit::inputMethodEvent(event);
    }
    void focusOutEvent(QFocusEvent *e) override {
        auto first = selectionStart(), last = selectionEnd(), caret = cursorPosition();
        QLineEdit::focusOutEvent(e);
        // QLineEdit clears the range on focus loss. E only changes whether
        // the highlight is painted, so a button may still edit the selection.
        if (first >= 0 && !hasSelectedText() && last <= text().size())
            setSelection(caret == first ? last : first, caret == first ? first - last : last - first);
    }
    void resizeEvent(QResizeEvent *e) override {
        QLineEdit::resizeEvent(e);
        if (up)
            layoutButtons();
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (number("调节器方式") && (e->key() == Qt::Key_Up || e->key() == Qt::Key_Down))
            return step(e->key() == Qt::Key_Up ? 1 : -1);
        // An overlong value assigned by the application must still be
        // editable down to the limit, one deletion at a time.
        if (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Delete)
            return edit(this, [&] { QLineEdit::keyPressEvent(e); });
        QLineEdit::keyPressEvent(e);
    }

public:
    explicit Line(QWidget *parent) : QLineEdit(parent) {
        setMaxLength(std::numeric_limits<int>::max());
        setValidator(new Validation(this, this));
    }
    void buttons() {
        if (number("调节器方式") && !up) {
            auto button = [this](int d) {
                auto b = new QToolButton(this);
                b->setFocusPolicy(Qt::NoFocus);
                b->setAutoRepeat(true);
                b->setArrowType(d == 1 ? Qt::UpArrow : Qt::DownArrow);
                connect(b, &QToolButton::clicked, this, [this, d] { step(d); });
                return b;
            };
            up = button(1);
            down = button(-1);
        }
        layoutButtons();
    }
};
// The length and input mode apply to keyboard, IME and paste operations.
// A direct assignment of 内容 is allowed even in read-only mode.
class Multi final : public QPlainTextEdit, public Settings, public BreakSelection {
    bool filtered() const { return limit > 0 || number("输入方式") >= 3 || number("转换方式"); }
    // Validate the proposed edit before giving it to Qt. Rolling an invalid
    // change back with undo() would also erase earlier, coalesced keystrokes.
    std::optional<QString> input(QString text, int offset = 0, int remove = 0) const {
        if (isReadOnly())
            return {};
        if (limit <= 0 && number("输入方式") < 3)
            return convert(std::move(text));
        auto cursor = textCursor();
        auto previous = toPlainText();
        int start = cursor.selectionStart();
        previous.remove(start, cursor.selectionEnd() - start);
        start = int(qBound<qint64>(0, qint64(start) + offset, previous.size()));
        previous.remove(start, qMax(0, remove));
        auto inserted = insertion(externalText(text), previous.size() + previous.count('\n'));
        if (inserted.isEmpty() && !text.isEmpty())
            return {};
        if (number("输入方式") >= 3 && !permitted(externalText(previous.insert(start, inserted))))
            return {};
        return inserted.replace("\r\n", "\n");
    }

protected:
    void keyPressEvent(QKeyEvent *event) override {
        const auto text = event->text();
        const auto modifiers =
            event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier);
        const bool newline = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
        if (!isReadOnly() && filtered() &&
            (newline || (!text.isEmpty() && text.front().unicode() >= 32 && text.front().unicode() != 127 &&
                         modifiers != Qt::ControlModifier && modifiers != Qt::MetaModifier))) {
            auto replacement = input(newline ? QString("\n") : text);
            if (!replacement) {
                event->accept();
                return;
            }
            if (!newline && text != *replacement) {
                QKeyEvent converted(event->type(), event->key(), event->modifiers(), *replacement,
                                    event->isAutoRepeat(), event->count());
                QPlainTextEdit::keyPressEvent(&converted);
                event->setAccepted(converted.isAccepted());
                return;
            }
        }
        QPlainTextEdit::keyPressEvent(event);
    }
    void inputMethodEvent(QInputMethodEvent *event) override {
        if (filtered() && !event->commitString().isEmpty()) {
            auto replacement =
                input(event->commitString(), event->replacementStart(), event->replacementLength());
            if (!replacement) {
                QInputMethodEvent reset;
                QScopedValueRollback<bool> guard(programmatic, true);
                QPlainTextEdit::inputMethodEvent(&reset);
                event->accept();
                return;
            }
            event->setCommitString(*replacement, event->replacementStart(), event->replacementLength());
        }
        // The document can signal textChanged for transient composition
        // text. Notify the application only when committed text changed.
        edit(this, [&] { QPlainTextEdit::inputMethodEvent(event); });
    }
    void insertFromMimeData(const QMimeData *source) override {
        if (!filtered())
            return QPlainTextEdit::insertFromMimeData(source);
        if (source && source->hasText())
            if (auto replacement = input(source->text()))
                insertPlainText(*replacement);
    }

public:
    explicit Multi(QWidget *parent) : QPlainTextEdit(parent) {
        setTabChangesFocus(true);
        auto clearOffset = [this] {
            first = last = -1;
        };
        connect(this, &QPlainTextEdit::textChanged, this, clearOffset);
        connect(this, &QPlainTextEdit::cursorPositionChanged, this, clearOffset);
        connect(this, &QPlainTextEdit::selectionChanged, this, clearOffset);
    }
};
const QJsonObject defaults{{"隐藏选择", true},     {"边框", 1},         {"文本颜色", 0},
                           {"背景颜色", 0xffffff}, {"最大允许长度", 0}, {"滚动条", 0},
                           {"对齐方式", 0},        {"输入方式", 0},     {"密码遮盖字符", "*"},
                           {"转换方式", 0},        {"调节器方式", 0},   {"调节器底限值", 0},
                           {"调节器上限值", 100}};
void configure(QWidget *widget, Settings *s) {
    auto mode = s->number("输入方式");
    auto border = s->number("边框");
    auto align = s->number("对齐方式");
    auto horizontal = align == 2 ? Qt::AlignRight : align == 1 ? Qt::AlignHCenter : Qt::AlignLeft;
    static const QStringList frames{"none",           "2px inset #ddd",  "2px outset #ddd",
                                    "1px inset #ddd", "2px groove #ddd", "1px solid black"};
    auto style = QString("border: %1;").arg(frames.value(border, frames[1]));
    auto mask = s->config["密码遮盖字符"].toString();
    if (auto line = dynamic_cast<Line *>(widget)) {
        line->setAlignment(horizontal | Qt::AlignVCenter);
        line->setReadOnly(s->readOnly.value_or(mode == 1));
        line->setEchoMode(mode == 2 ? QLineEdit::Password : QLineEdit::Normal);
        line->buttons();
        style = QString("QLineEdit { %1 lineedit-password-character: %2; }")
                    .arg(style)
                    .arg(mask.isEmpty() ? 42 : int(mask[0].unicode()));
    } else if (auto multi = dynamic_cast<Multi *>(widget)) {
        auto bars = s->number("滚动条");
        multi->setReadOnly(s->readOnly.value_or(mode == 1));
        multi->setHorizontalScrollBarPolicy(bars & 1 ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
        multi->setVerticalScrollBarPolicy(bars & 2 ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
        multi->setLineWrapMode(bars & 1 ? QPlainTextEdit::NoWrap : QPlainTextEdit::WidgetWidth);
        auto options = multi->document()->defaultTextOption();
        options.setAlignment(horizontal);
        multi->document()->setDefaultTextOption(options);
        style = "QPlainTextEdit { " + style + " }";
    }
    widget->setStyleSheet(style);
    auto colors = QApplication::palette(widget);
    auto apply = [&](QPalette::ColorRole role, int n) {
        if (n >= 0)
            colors.setColor(role, QColor(n & 255, (n >> 8) & 255, (n >> 16) & 255));
    };
    apply(QPalette::Text, s->number("文本颜色"));
    apply(QPalette::Base, s->number("背景颜色"));
    if (s->config["隐藏选择"].toBool()) {
        colors.setColor(QPalette::Inactive, QPalette::Highlight, colors.color(QPalette::Base));
        colors.setColor(QPalette::Inactive, QPalette::HighlightedText, colors.color(QPalette::Text));
    }
    widget->setPalette(colors);
}
void content(QWidget *widget, Settings *s, const QString &value) {
    s->edit(
        widget,
        [&] {
            if (auto line = dynamic_cast<Line *>(widget)) {
                line->setText(s->convert(value));
                line->setCursorPosition(0);
            } else if (auto multi = dynamic_cast<Multi *>(widget))
                multi->setPlainText(s->convert(value));
        },
        true);
}
void replaceText(QWidget *widget, Settings *s, const QString &value, bool append) {
    if (auto line = dynamic_cast<Line *>(widget)) {
        Selection sel(line);
        if (append) {
            sel.first = sel.last = sel.value.size();
            line->setCursorPosition(sel.last);
        }
        auto text = s->insertion(value, sel.value.size() - (sel.last - sel.first));
        if (text.isEmpty() && !value.isEmpty() && sel.first == sel.last)
            return;
        s->edit(
            line,
            [&] {
                line->setText(sel.value.replace(sel.first, sel.last - sel.first, text));
                line->setCursorPosition(sel.first + text.size());
                line->setModified(true);
            },
            true);
        return;
    }
    auto multi = dynamic_cast<Multi *>(widget);
    if (!multi)
        return;
    auto apply = [&](const QString &text) {
        s->edit(
            multi,
            [&] {
                auto cursor = multi->textCursor();
                if (text.isEmpty())
                    cursor.removeSelectedText();
                else
                    cursor.insertText(text);
                multi->setTextCursor(cursor);
                multi->document()->clearUndoRedoStacks();
                multi->document()->setModified(true);
            },
            true);
    };
    if (append)
        multi->moveCursor(QTextCursor::End);
    if (multi->textCursor().hasSelection()) {
        // The multiline control notifies once after deletion and once after
        // insertion. A handler may change the selection or replace the widget.
        QPointer<Multi> owner(multi);
        apply({});
        if (!owner || owner->signalsBlocked())
            return;
    }
    if (value.isEmpty())
        return;
    QString text;
    if (s->limit > 0) {
        Selection sel(multi);
        text = s->insertion(externalText(value), sel.value.size() - (sel.last - sel.first));
    } else
        text = s->convert(value);
    if (!text.isEmpty())
        apply(text);
}
// The Win32 line messages address displayed rows, including soft wraps.
// Qt counts one position per paragraph break, E counts both CR and LF.
int lineQuery(Multi *edit, int message, int index) {
    auto document = edit->document();
    if (edit->lineWrapMode() != QPlainTextEdit::NoWrap) {
        auto layout = static_cast<QPlainTextDocumentLayout *>(document->documentLayout());
        for (auto b = document->begin(); b.isValid(); b = b.next())
            layout->ensureBlockLayout(b);
    }
    if (message == 186)
        return document->lineCount();
    auto rowAt = [&](int position) {
        auto block = document->findBlock(position);
        if (!block.isValid())
            return document->lineCount() - 1;
        int row = block.firstLineNumber();
        if (block.lineCount() <= 1)
            return row;
        auto visual = block.layout()->lineForTextPosition(position - block.position());
        return row + (visual.isValid() ? visual.lineNumber() : block.lineCount() - 1);
    };
    struct Row {
        int first, length;
    };
    auto row = [&](int number) -> Row {
        auto b = document->findBlockByLineNumber(number);
        if (!b.isValid())
            return {-1, 0};
        auto start = b.position() + b.blockNumber();
        if (b.lineCount() <= 1)
            return {start, b.length() - 1};
        auto visual = b.layout()->lineAt(number - b.firstLineNumber());
        return {start + visual.textStart(), visual.textLength()};
    };
    auto cursor = edit->textCursor();
    if (message == 187)
        return row(index == -1 ? rowAt(cursor.position()) : index).first;
    if (message == 193 && index == -1 && cursor.hasSelection()) {
        auto first = row(rowAt(cursor.selectionStart()));
        auto last = row(rowAt(cursor.selectionEnd()));
        Selection selection(edit);
        return qBound(0, selection.first - first.first, first.length) +
               qBound(0, last.first + last.length - selection.last, last.length);
    }
    int pos = cursor.position();
    if (index != -1) {
        auto text = externalText(edit->toPlainText());
        auto at = boundary(text, index);
        pos = at - text.leftRef(at).count('\r');
    }
    int number = rowAt(pos);
    return message == 201 ? number : row(number).length;
}
} // namespace

QWidget *makeEditBox(const QJsonObject &settings, QWidget *parent) {
    bool many = settings["是否允许多行"].toBool(settings["多行"].toBool());
    QWidget *w = many ? static_cast<QWidget *>(new Multi(parent)) : new Line(parent);
    auto s = dynamic_cast<Settings *>(w);
    s->config = defaults;
    for (auto it = defaults.begin(); it != defaults.end(); ++it)
        if (settings.contains(it.key()))
            s->config[it.key()] = settings.value(it.key());
    s->limit = qMax(0, s->number("最大允许长度"));
    configure(w, s);
    content(w, s, settings["内容"].toString());
    Selection(w).select(settings["起始选择位置"].toInt(), settings["被选择字符数"].toInt());
    return w;
}
QWidget *changeEditMode(QWidget *old, bool multiline) {
    auto s = dynamic_cast<Settings *>(old);
    if (!s || multiline == bool(dynamic_cast<Multi *>(old)))
        return old;
    Selection before(old);
    auto c = s->config;
    c["是否允许多行"] = multiline;
    c["内容"] = before.value;
    c["起始选择位置"] = before.first;
    c["被选择字符数"] = before.last - before.first;
    auto w = makeEditBox(c, old->parentWidget());
    w->setGeometry(old->geometry());
    w->setObjectName(old->objectName());
    for (auto key : {"tag", "_ecc_font", "_ecc_source", "_ecc_column"})
        w->setProperty(key, old->property(key));
    w->setFont(old->font());
    w->setEnabled(!old->testAttribute(Qt::WA_ForceDisabled));
    QWidget::setTabOrder(old, w);
    if (auto parent = old->parentWidget()) {
        for (auto label : parent->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly))
            if (label->buddy() == old)
                label->setBuddy(w);
    }
    w->stackUnder(old);
    return w;
}
std::optional<QString> readEditBox(QObject *object, const QString &key) {
    if (auto s = dynamic_cast<Settings *>(object)) {
        if (key == "内容")
            return Selection(object).value;
        if (key == "是否允许多行")
            return flag(dynamic_cast<Multi *>(object));
        if (key == "隐藏选择")
            return flag(s->config[key].toBool());
        if (defaults.contains(key))
            return s->config[key].toVariant().toString();
    }
    if (auto box = qobject_cast<QComboBox *>(object); box && key == "最大文本长度") {
        auto edit = box->lineEdit();
        return QString::number(
            edit && edit->maxLength() != std::numeric_limits<int>::max() ? edit->maxLength() : 0);
    }
    if (key == "起始选择位置" || key == "被选择字符数" || key == "被选择文本") {
        Selection selection(object);
        if (!selection)
            return {};
        if (key == "起始选择位置")
            return QString::number(selection.first);
        if (key == "被选择字符数")
            return QString::number(selection.last - selection.first);
        return selection.value.mid(selection.first, selection.last - selection.first);
    }
    return {};
}
bool writeEditBox(QObject *object, const QString &key, const QString &value) {
    auto s = dynamic_cast<Settings *>(object);
    if (s) {
        auto w = qobject_cast<QWidget *>(object);
        if (key == "内容") {
            content(w, s, value);
            return true;
        }
        if (defaults.contains(key)) {
            if (key == "密码遮盖字符")
                s->config[key] = value.left(1);
            else if (key == "隐藏选择")
                s->config[key] = value == "真" || value.toInt() != 0;
            else {
                auto n = value.toInt();
                if (key == "最大允许长度")
                    s->limit = n = qMax(0, n);
                if (key == "输入方式")
                    s->readOnly.reset();
                s->config[key] = n;
            }
            if (key == "转换方式") {
                auto old = Selection(w);
                auto text = s->convert(old.value);
                if (old.value != text) {
                    QSignalBlocker quiet(w);
                    QScopedValueRollback<bool> guard(s->programmatic, true);
                    if (auto line = dynamic_cast<Line *>(w))
                        line->setText(text);
                    else if (auto multi = dynamic_cast<Multi *>(w))
                        multi->setPlainText(text);
                    Selection(w).select(old.first, old.last - old.first);
                }
            }
            configure(w, s);
            return true;
        }
    }
    if (auto box = qobject_cast<QComboBox *>(object); box && key == "最大文本长度") {
        if (auto edit = box->lineEdit())
            edit->setMaxLength(value.toInt() > 0 ? value.toInt() : std::numeric_limits<int>::max());
        return true;
    }
    if (key == "起始选择位置" || key == "被选择字符数" || key == "被选择文本") {
        Selection sel(object);
        if (!sel)
            return false;
        if (key == "起始选择位置")
            sel.select(value.toInt(), sel.last - sel.first);
        else if (key == "被选择字符数")
            sel.select(sel.first, value.toInt());
        else if (s)
            replaceText(qobject_cast<QWidget *>(object), s, value, false);
        else
            sel.replace(value);
        return true;
    }
    return false;
}
std::optional<int> editMessage(QWidget *widget, int message, int first, int second) {
    auto line = dynamic_cast<Line *>(widget);
    auto multi = dynamic_cast<Multi *>(widget);
    if (!line && !multi)
        return {};
    auto settings = dynamic_cast<Settings *>(widget);
    bool locked = line ? line->isReadOnly() : multi->isReadOnly();
    auto canRedo = [&] {
        return line ? line->isRedoAvailable() : multi->document()->isRedoAvailable();
    };
    auto canUndo = [&] {
        return canRedo() || (line ? line->isUndoAvailable() : multi->document()->isUndoAvailable());
    };
    switch (message) {
        case 176: { // EM_GETSEL: the packed integer is independent of pointers.
            Selection sel(widget);
            return sel.last > 65535 ? -1 : int(quint32(sel.last) << 16 | quint32(sel.first));
        }
        case 177: { // EM_SETSEL takes an end offset, not a character count.
            Selection sel(widget);
            if (first < 0) {
                if (line)
                    line->setCursorPosition(sel.last);
                else {
                    auto cursor = multi->textCursor();
                    cursor.clearSelection();
                    multi->setTextCursor(cursor);
                }
            } else {
                int start = qMin(first, sel.value.size());
                int end = second < 0 ? sel.value.size() : qMin(second, sel.value.size());
                sel.select(qMin(start, end), qAbs(start - end));
                if (multi && start > end) {
                    auto cursor = multi->textCursor();
                    int pos = cursor.selectionStart();
                    cursor.setPosition(cursor.selectionEnd());
                    cursor.setPosition(pos, QTextCursor::KeepAnchor);
                    multi->setTextCursor(cursor);
                }
            }
            return 1;
        }
        case 182: { // EM_LINESCROLL
            if (!multi)
                return 0;
            auto scroll = [](QScrollBar *bar, qint64 amount) {
                bar->setValue(int(qBound<qint64>(bar->minimum(), bar->value() + amount, bar->maximum())));
            };
            scroll(multi->verticalScrollBar(), second);
            scroll(multi->horizontalScrollBar(), qint64(first) * multi->fontMetrics().averageCharWidth());
            return 1;
        }
        case 183:
            if (!multi)
                return 0;
            multi->ensureCursorVisible();
            return 1;
        case 184:
            return line ? line->isModified() : multi->document()->isModified();
        case 185:
            if (line)
                line->setModified(first != 0);
            else
                multi->document()->setModified(first != 0);
            return 1;
        case 186:
        case 187:
        case 193:
        case 201: // GETLINECOUNT, LINEINDEX, LINELENGTH, LINEFROMCHAR
            if (multi)
                return lineQuery(multi, message, first);
            return message == 186 ? 1 : message == 193 ? line->text().size() : 0;
        case 197: // EM_SETLIMITTEXT changes the native limit, not the SDK property.
            settings->limit = qMax(0, first);
            return 1;
        case 198:
            return canUndo();
        case 199:
        case 772: {
            if (locked || !canUndo())
                return 0;
            // The original edit toggles its most recent edit on repeated UNDO.
            if (line) {
                if (canRedo())
                    line->redo();
                else
                    line->undo();
                line->setModified(true);
            } else {
                int before = multi->document()->characterCount();
                if (canRedo())
                    multi->redo();
                else
                    multi->undo();
                multi->document()->setModified(true);
                int restored = multi->document()->characterCount() - before;
                auto cursor = multi->textCursor();
                if (restored > 0 && !cursor.hasSelection() && cursor.position() >= restored) {
                    int end = cursor.position();
                    cursor.setPosition(end - restored);
                    cursor.setPosition(end, QTextCursor::KeepAnchor);
                    multi->setTextCursor(cursor);
                }
            }
            return 1;
        }
        case 205: { // EM_EMPTYUNDOBUFFER
            if (multi)
                multi->document()->clearUndoRedoStacks();
            else {
                QSignalBlocker quiet(line);
                QScopedValueRollback<bool> guard(settings->programmatic, true);
                Selection selected(line);
                bool modified = line->isModified();
                line->setText(selected.value);
                selected.select(selected.first, selected.last - selected.first);
                line->setModified(modified);
            }
            return 1;
        }
        case 206: // EM_GETFIRSTVISIBLELINE
            return multi ? multi->verticalScrollBar()->value()
                         : qMax(0, line->cursorPositionAt({0, line->height() / 2}));
        case 207: // EM_SETREADONLY
            settings->readOnly = first != 0;
            if (multi)
                multi->setReadOnly(first != 0);
            else
                line->setReadOnly(first != 0);
            return 1;
        case 213: // EM_GETLIMITTEXT
            return settings->limit ? settings->limit : multi ? -1 : std::numeric_limits<int>::max() - 1;
        case 768:
            if (!locked) {
                if (line)
                    line->cut();
                else
                    multi->cut();
            }
            return 0;
        case 769:
            if (line)
                line->copy();
            else
                multi->copy();
            return 0;
        case 770:
            if (!locked) {
                if (line)
                    line->paste();
                else
                    multi->paste();
            }
            return 0;
        case 771:
            if (!locked) {
                Selection selected(widget);
                if (selected.first != selected.last)
                    settings->edit(widget, [&] { selected.replace({}); });
            }
            return 0;
    }
    return {};
}
bool bindEditBox(QObject *object, const QString &event, EventHandler handler) {
    auto s = dynamic_cast<Settings *>(object);
    if (!s)
        return false;
    if (event == "调节钮被按下")
        s->adjust = std::move(handler);
    else if (event == "内容被改变") {
        s->changed = std::move(handler);
        auto emitChanged = [s] {
            if (!s->programmatic)
                s->changed(nullptr);
        };
        if (auto box = dynamic_cast<Line *>(object))
            QObject::connect(box, &QLineEdit::textChanged, box, emitChanged);
        if (auto box = dynamic_cast<Multi *>(object))
            QObject::connect(box, &QPlainTextEdit::textChanged, box, emitChanged);
    } else
        return false;
    return true;
}
bool appendEditBox(QObject *object, const QString &value) {
    if (auto s = dynamic_cast<Settings *>(object)) {
        replaceText(qobject_cast<QWidget *>(object), s, value, true);
        return true;
    }
    if (auto edit = qobject_cast<QTextEdit *>(object)) {
        auto c = edit->textCursor();
        c.movePosition(QTextCursor::End);
        c.insertText(value);
        edit->setTextCursor(c);
        return true;
    }
    return false;
}
} // namespace e::rt
