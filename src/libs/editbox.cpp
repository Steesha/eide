#include "editbox.hpp"
#include <limits>

namespace e::rt {
namespace {
QString flag(bool value) {return value?"真":"假";}
QString externalText(QString text) {
    return text.replace("\r\n","\n").replace('\r','\n').replace("\n","\r\n");
}
int boundary(const QString &s,int position,bool end=false) {
    position=qBound(0,position,s.size());
    if(position && position<s.size() &&
       ((s[position-1]=='\r' && s[position]=='\n') ||
        (s[position-1].isHighSurrogate() && s[position].isLowSurrogate())))
        position+=end?1:-1;
    return position;
}
// Win32 edit controls count UTF-16 positions, including two positions per
// CRLF. QTextDocument represents that newline as one paragraph separator.
struct Selection {
    QLineEdit *line=nullptr;
    QPlainTextEdit *plain=nullptr;
    QTextEdit *rich=nullptr;
    QString value;
    int first=0,last=0;
    explicit Selection(QObject *object) {
        if(auto box=qobject_cast<QComboBox*>(object)) object=box->lineEdit();
        if((line=qobject_cast<QLineEdit*>(object))) {
            value=line->text();
            first=line->hasSelectedText()?line->selectionStart():line->cursorPosition();
            last=first+line->selectedText().size();
        } else {
            plain=qobject_cast<QPlainTextEdit*>(object);
            rich=qobject_cast<QTextEdit*>(object);
            if(!plain && !rich) return;
            auto text=plain?plain->toPlainText():rich->toPlainText();
            value=externalText(text);
            auto cursor=plain?plain->textCursor():rich->textCursor();
            first=cursor.selectionStart()+text.leftRef(cursor.selectionStart()).count('\n');
            last=cursor.selectionEnd()+text.leftRef(cursor.selectionEnd()).count('\n');
        }
    }
    explicit operator bool() const {return line || plain || rich;}
    void select(int start,int length) const {
        int a=start<0?value.size():boundary(value,start);
        int b=length>0?boundary(value,a+qMin(value.size()-a,length),true):a;
        if(length==-1) {a=0;b=value.size();}
        if(line) {
            if(a==b) line->setCursorPosition(a);
            else line->setSelection(a,b-a);
        } else {
            auto cursor=plain?plain->textCursor():rich->textCursor();
            cursor.setPosition(a-value.leftRef(a).count('\r'));
            cursor.setPosition(b-value.leftRef(b).count('\r'),QTextCursor::KeepAnchor);
            if(plain) plain->setTextCursor(cursor);
            else rich->setTextCursor(cursor);
        }
    }
    void replace(const QString &text) const {
        if(line) {
            line->insert(text);
        } else {
            auto cursor=plain?plain->textCursor():rich->textCursor();
            cursor.insertText(text);
            if(plain) plain->setTextCursor(cursor);
            else rich->setTextCursor(cursor);
        }
    }
};
struct Settings {
    QJsonObject config;
    EventHandler adjust,changed;
    template<class Change>
    void edit(QWidget *w,Change operation) {
        // Call handlers only when text and caret are both final. If a handler
        // changes the selection itself, the caller must not move it back.
        if(!changed) {
            QScopedValueRollback<bool> guard(programmatic,true);
            operation();
            return;
        }
        auto old=Selection(w).value;
        {
            QScopedValueRollback<bool> guard(programmatic,true);
            operation();
        }
        if(changed && old!=Selection(w).value) changed(nullptr);
    }
    bool programmatic=false;
    virtual ~Settings()=default;
    int number(const QString &key) const {return config.value(key).toInt();}
    QString convert(QString value) const {
        auto mode=number("转换方式");
        return mode==1?value.toLower():mode==2?value.toUpper():value;
    }
    bool permitted(const QString &value) const {
        int count=number("最大允许长度");
        if(count>0 && value.size()>count) return false;
        auto mode=number("输入方式");
        if(mode<3 || mode>11 || value.isEmpty()) return true;
        if(mode==11) {
            static const QRegularExpression date("^[0-9年月日时分秒上午下午星期一二三四五六天 :/.-]*$");
            return date.match(value).hasMatch();
        }
        if(value=="-" || value=="+") return mode!=5;
        static const QRegularExpression decimal("^[+-]?(?:[0-9]+(?:[.][0-9]*)?|[.][0-9]*)(?:[eE][+-]?[0-9]*)?$");
        static const QRegularExpression integer("^[+-]?[0-9]+$");
        if(mode==4 || mode==9 || mode==10) return decimal.match(value).hasMatch();
        if(!integer.match(value).hasMatch()) return false;
        if(mode==3) return true;
        bool ok=false;
        qlonglong n=value.toLongLong(&ok);
        if(!ok) return false;
        switch(mode) {
        case 5:return n>=0 && n<=255;
        case 6:return n>=-32768 && n<=32767;
        case 7:return n>=std::numeric_limits<qint32>::min() && n<=std::numeric_limits<qint32>::max();
        default:return true;
        }
    }
};
class Validation final:public QValidator {
    const Settings *settings;
public:
    Validation(QObject *parent,const Settings *s):QValidator(parent),settings(s) {}
    State validate(QString &input,int &pos) const override {
        if(settings->programmatic) return Acceptable;
        const auto converted=settings->convert(input);
        if(!settings->permitted(converted)) return Invalid;
        if(input!=converted) {
            pos=settings->convert(input.left(pos)).size();
            input=converted;
        }
        return Acceptable;
    }
};
class Line final:public QLineEdit,public Settings {
    QToolButton *up=nullptr,*down=nullptr;
    void layoutButtons() {
        int width=up && number("调节器方式")?qMin(18,this->width()/2):0;
        setTextMargins(0,0,width,0);
        if(!up) return;
        up->setVisible(width!=0);down->setVisible(width!=0);
        up->setGeometry(this->width()-width,0,width,height()/2);
        down->setGeometry(this->width()-width,height()/2,width,height()-height()/2);
    }
    void step(int change) {
        if(number("调节器方式")==1) {
            auto a=number("调节器底限值"),b=number("调节器上限值");
            int n=qBound(qMin(a,b),text().toInt(),qMax(a,b));
            auto next=qBound(qMin(a,b),n+(a>b?-change:change),qMax(a,b));
            setText(QString::number(next));
        }
        if(adjust) {
            QVariantList args{change};
            adjust(&args);
        }
    }
protected:
    void resizeEvent(QResizeEvent *e) override {
        QLineEdit::resizeEvent(e);
        if(up) layoutButtons();
    }
    void keyPressEvent(QKeyEvent *e) override {
        if(number("调节器方式") && (e->key()==Qt::Key_Up || e->key()==Qt::Key_Down))
            return step(e->key()==Qt::Key_Up?1:-1);
        QLineEdit::keyPressEvent(e);
    }
public:
    explicit Line(QWidget *parent):QLineEdit(parent) {
        setMaxLength(std::numeric_limits<int>::max());
        setValidator(new Validation(this,this));
    }
    void buttons() {
        if(number("调节器方式") && !up) {
            auto button=[this](int d) {
                auto b=new QToolButton(this);
                b->setFocusPolicy(Qt::NoFocus);
                b->setAutoRepeat(true);
                b->setArrowType(d==1?Qt::UpArrow:Qt::DownArrow);
                connect(b,&QToolButton::clicked,this,[this,d]{step(d);});
                return b;
            };
            up=button(1);down=button(-1);
        }
        layoutButtons();
    }
};
// The length and input mode apply to keyboard, IME and paste operations.
// A direct assignment of 内容 is allowed even in read-only mode.
class Multi final:public QPlainTextEdit,public Settings {
public:
    explicit Multi(QWidget *parent):QPlainTextEdit(parent) {
        setTabChangesFocus(true);
        connect(this,&QPlainTextEdit::textChanged,this,[this]{
            if(programmatic) return;
            if(number("最大允许长度")<=0 && number("输入方式")<3 && !number("转换方式")) return;
            auto before=toPlainText(),after=convert(before);
            QSignalBlocker quiet(this);
            QScopedValueRollback<bool> guard(programmatic,true);
            if(!permitted(externalText(after))) {if(document()->isUndoAvailable()) undo();return;}
            if(before==after) return;
            int position=textCursor().position();
            auto c=textCursor();
            c.joinPreviousEditBlock();
            c.select(QTextCursor::Document);
            c.insertText(after);
            c.endEditBlock();
            c.setPosition(qMin(position,after.size()));
            setTextCursor(c);
        });
    }
};
const QJsonObject defaults{{"隐藏选择",true},{"边框",1},{"文本颜色",0},{"背景颜色",0xffffff},
    {"最大允许长度",0},{"滚动条",0},{"对齐方式",0},{"输入方式",0},{"密码遮盖字符","*"},
    {"转换方式",0},{"调节器方式",0},{"调节器底限值",0},{"调节器上限值",100}};
void configure(QWidget *widget,Settings *s) {
    auto mode=s->number("输入方式");
    auto border=s->number("边框");
    auto align=s->number("对齐方式");
    auto horizontal=align==2?Qt::AlignRight:align==1?Qt::AlignHCenter:Qt::AlignLeft;
    static const QStringList frames{"none","2px inset #ddd","2px outset #ddd",
                                    "1px inset #ddd","2px groove #ddd","1px solid black"};
    auto style=QString("border: %1;").arg(frames.value(border,frames[1]));
    auto mask=s->config["密码遮盖字符"].toString();
    if(auto line=dynamic_cast<Line*>(widget)) {
        line->setAlignment(horizontal|Qt::AlignVCenter);
        line->setReadOnly(mode==1);
        line->setEchoMode(mode==2?QLineEdit::Password:QLineEdit::Normal);
        line->buttons();
        style=QString("QLineEdit { %1 lineedit-password-character: %2; }").arg(style).arg(
            mask.isEmpty()?42:int(mask[0].unicode()));
    } else if(auto multi=dynamic_cast<Multi*>(widget)) {
        auto bars=s->number("滚动条");
        multi->setReadOnly(mode==1);
        multi->setHorizontalScrollBarPolicy(bars&1?Qt::ScrollBarAlwaysOn:Qt::ScrollBarAlwaysOff);
        multi->setVerticalScrollBarPolicy(bars&2?Qt::ScrollBarAlwaysOn:Qt::ScrollBarAlwaysOff);
        multi->setLineWrapMode(bars&1?QPlainTextEdit::NoWrap:QPlainTextEdit::WidgetWidth);
        auto options=multi->document()->defaultTextOption();
        options.setAlignment(horizontal);
        multi->document()->setDefaultTextOption(options);
        style="QPlainTextEdit { "+style+" }";
    }
    widget->setStyleSheet(style);
    auto colors=QApplication::palette(widget);
    auto apply=[&](QPalette::ColorRole role,int n) {
        if(n>=0) colors.setColor(role,QColor(n&255,(n>>8)&255,(n>>16)&255));
    };
    apply(QPalette::Text,s->number("文本颜色"));
    apply(QPalette::Base,s->number("背景颜色"));
    if(s->config["隐藏选择"].toBool()) {
        colors.setColor(QPalette::Inactive,QPalette::Highlight,colors.color(QPalette::Base));
        colors.setColor(QPalette::Inactive,QPalette::HighlightedText,colors.color(QPalette::Text));
    }
    widget->setPalette(colors);
}
void content(QWidget *widget,Settings *s,const QString &value) {
    s->edit(widget,[&]{
        if(auto line=dynamic_cast<Line*>(widget)) {
            line->setText(s->convert(value));
            line->setCursorPosition(0);
        } else if(auto multi=dynamic_cast<Multi*>(widget)) multi->setPlainText(s->convert(value));
    });
}
} // namespace

QWidget *makeEditBox(const QJsonObject &settings,QWidget *parent) {
    bool many=settings["是否允许多行"].toBool(settings["多行"].toBool());
    QWidget *w=many?static_cast<QWidget*>(new Multi(parent)):new Line(parent);
    auto s=dynamic_cast<Settings*>(w);
    s->config=defaults;
    for(auto it=defaults.begin();it!=defaults.end();++it)
        if(settings.contains(it.key())) s->config[it.key()]=settings.value(it.key());
    for(auto key:{"调节器底限值","调节器上限值"}) s->config[key]=qBound(-32767,s->number(key),32767);
    configure(w,s);
    content(w,s,settings["内容"].toString());
    Selection(w).select(settings["起始选择位置"].toInt(),settings["被选择字符数"].toInt());
    return w;
}
QWidget *changeEditMode(QWidget *old,bool multiline) {
    auto s=dynamic_cast<Settings*>(old);
    if(!s || multiline==bool(dynamic_cast<Multi*>(old))) return old;
    Selection before(old);
    auto c=s->config;
    c["是否允许多行"]=multiline;
    c["内容"]=before.value;
    c["起始选择位置"]=before.first;
    c["被选择字符数"]=before.last-before.first;
    auto w=makeEditBox(c,old->parentWidget());
    w->setGeometry(old->geometry());
    w->setObjectName(old->objectName());
    w->setProperty("tag",old->property("tag"));
    w->setProperty("_ecc_font",old->property("_ecc_font"));
    w->setFont(old->font());
    w->setEnabled(!old->testAttribute(Qt::WA_ForceDisabled));
    w->stackUnder(old);
    return w;
}
std::optional<QString> readEditBox(QObject *object,const QString &key) {
    if(auto s=dynamic_cast<Settings*>(object)) {
        if(key=="内容") return Selection(object).value;
        if(key=="是否允许多行") return flag(dynamic_cast<Multi*>(object));
        if(key=="隐藏选择") return flag(s->config[key].toBool());
        if(defaults.contains(key)) return s->config[key].toVariant().toString();
    }
    if(auto box=qobject_cast<QComboBox*>(object);box && key=="最大文本长度") {
        auto edit=box->lineEdit();
        return QString::number(edit && edit->maxLength()!=std::numeric_limits<int>::max()?edit->maxLength():0);
    }
    if(key=="起始选择位置" || key=="被选择字符数" || key=="被选择文本") {
        Selection selection(object);
        if(!selection) return {};
        if(key=="起始选择位置") return QString::number(selection.first);
        if(key=="被选择字符数") return QString::number(selection.last-selection.first);
        return selection.value.mid(selection.first,selection.last-selection.first);
    }
    return {};
}
bool writeEditBox(QObject *object,const QString &key,const QString &value) {
    auto s=dynamic_cast<Settings*>(object);
    if(s) {
        auto w=qobject_cast<QWidget*>(object);
        if(key=="内容") {content(w,s,value);return true;}
        if(defaults.contains(key)) {
            if(key=="密码遮盖字符") s->config[key]=value.left(1);
            else if(key=="隐藏选择") s->config[key]=value=="真" || value.toInt()!=0;
            else {
                auto n=value.toInt();
                if(key=="调节器底限值" || key=="调节器上限值") n=qBound(-32767,n,32767);
                if(key=="最大允许长度") n=qMax(0,n);
                s->config[key]=n;
            }
            configure(w,s);
            return true;
        }
    }
    if(auto box=qobject_cast<QComboBox*>(object);box && key=="最大文本长度") {
        if(auto edit=box->lineEdit()) edit->setMaxLength(value.toInt()>0?value.toInt():std::numeric_limits<int>::max());
        return true;
    }
    if(key=="起始选择位置" || key=="被选择字符数" || key=="被选择文本") {
        Selection sel(object);
        if(!sel) return false;
        if(key=="起始选择位置") sel.select(value.toInt(),sel.last-sel.first);
        else if(key=="被选择字符数") sel.select(sel.first,value.toInt());
        else if(s) s->edit(qobject_cast<QWidget*>(object),[&]{sel.replace(s->convert(value));});
        else sel.replace(value);
        return true;
    }
    return false;
}
std::optional<int> editMessage(QWidget *widget,int message,int first,int second) {
    auto line=dynamic_cast<Line*>(widget);
    auto multi=dynamic_cast<Multi*>(widget);
    if(!line && !multi) return {};
    bool locked=line?line->isReadOnly():multi->isReadOnly();
    auto canUndo=[&]{return line?line->isUndoAvailable():multi->document()->isUndoAvailable();};
    switch(message) {
    case 177:{ // EM_SETSEL takes an end offset, not a character count.
        Selection sel(widget);
        if(first<0) {
            if(line) line->setCursorPosition(sel.last);
            else {
                auto cursor=multi->textCursor();
                cursor.clearSelection();
                multi->setTextCursor(cursor);
            }
        } else {
            int start=qMin(first,sel.value.size());
            int end=second<0?sel.value.size():qMin(second,sel.value.size());
            sel.select(qMin(start,end),qAbs(start-end));
            if(multi && start>end) {
                auto cursor=multi->textCursor();
                int pos=cursor.selectionStart();
                cursor.setPosition(cursor.selectionEnd());
                cursor.setPosition(pos,QTextCursor::KeepAnchor);
                multi->setTextCursor(cursor);
            }
        }
        return 1;
    }
    case 183:if(multi) multi->ensureCursorVisible();return 1;
    case 184:return line?line->isModified():multi->document()->isModified();
    case 185:
        if(line) line->setModified(first!=0);
        else multi->document()->setModified(first!=0);
        return 1;
    case 198:return canUndo();
    case 199:case 772:
        if(locked || !canUndo()) return 0;
        if(line) line->undo();else multi->undo();
        return 1;
    case 768:
        if(!locked) {if(line) line->cut();else multi->cut();}
        return 0;
    case 769:if(line) line->copy();else multi->copy();return 0;
    case 770:
        if(!locked) {if(line) line->paste();else multi->paste();}
        return 0;
    case 771:
        if(!locked) {
            Selection selected(widget);
            if(selected.first!=selected.last) selected.replace({});
        }
        return 0;
    }
    return {};
}
bool bindEditBox(QObject *object,const QString &event,EventHandler handler) {
    auto s=dynamic_cast<Settings*>(object);
    if(!s) return false;
    if(event=="调节钮被按下") s->adjust=std::move(handler);
    else if(event=="内容被改变") {
        s->changed=std::move(handler);
        auto emitChanged=[s]{if(!s->programmatic) s->changed(nullptr);};
        if(auto box=dynamic_cast<Line*>(object)) QObject::connect(box,&QLineEdit::textChanged,box,emitChanged);
        if(auto box=dynamic_cast<Multi*>(object)) QObject::connect(box,&QPlainTextEdit::textChanged,box,emitChanged);
    } else return false;
    return true;
}
bool appendEditBox(QObject *object,const QString &value) {
    if(auto s=dynamic_cast<Settings*>(object)) {
        s->edit(qobject_cast<QWidget*>(object),[&]{
            if(auto line=dynamic_cast<Line*>(object)) {
                line->setCursorPosition(line->text().size());
                line->insert(s->convert(value));
            } else if(auto multi=dynamic_cast<Multi*>(object)) {
                auto cursor=multi->textCursor();
                cursor.movePosition(QTextCursor::End);
                cursor.insertText(s->convert(value));
                multi->setTextCursor(cursor);
            }
        });
        return true;
    }
    if(auto edit=qobject_cast<QTextEdit*>(object)) {
        auto c=edit->textCursor();
        c.movePosition(QTextCursor::End);
        c.insertText(value);
        edit->setTextCursor(c);
        return true;
    }
    return false;
}
} // namespace e::rt
