#include "extra.hpp"
#include "editbox.hpp"
#include "images.hpp"
#include "../rt.hpp"

namespace e::rt {
namespace {
class Shape final:public QWidget {
    QJsonObject attrs;
    static QColor color(int value) {return QColor(value&255,(value>>8)&255,(value>>16)&255);}
public:
    explicit Shape(QJsonObject settings,QWidget *parent):QWidget(parent),attrs(std::move(settings)) {}
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        auto bg=attrs["背景颜色"].toInt(-1);
        if(bg>=0) painter.fillRect(rect(),color(bg));
        int w=qBound(1,attrs["线宽"].toInt(1),256);
        painter.setPen(QPen(color(attrs["线条颜色"].toInt()),w,Qt::PenStyle(qBound(1,attrs["线型"].toInt(1),5))));
        int fill=attrs["填充颜色"].toInt(-1);
        if(fill>=0) painter.setBrush(color(fill));
        auto r=rect().adjusted(w/2,w/2,-w/2,-w/2);
        switch(attrs["外形"].toInt()) {
        case 2:case 3:painter.drawEllipse(r);break;
        case 4:case 5:painter.drawRoundedRect(r,5,5);break;
        case 6:painter.drawLine(r.left(),r.center().y(),r.right(),r.center().y());break;
        case 7:painter.drawLine(r.center().x(),r.top(),r.center().x(),r.bottom());break;
        case 8:painter.drawLine(r.topLeft(),r.bottomRight());break;
        case 9:painter.drawLine(r.topRight(),r.bottomLeft());break;
        default:painter.drawRect(r);break;
        }
    }
};
class Status final:public QFrame {
    QHBoxLayout *layout;
public:
    QVector<QLabel*> fields;
    QVector<QPixmap> images;
    explicit Status(QWidget *parent):QFrame(parent),layout(new QHBoxLayout(this)) {
        layout->setSpacing(2);layout->setContentsMargins(1,1,1,1);
        layout->setSizeConstraint(QLayout::SetNoConstraint);
        layout->addStretch();
    }
    void style(QLabel *label,int style) {
        label->setProperty("type",style);
        label->setFrameStyle(style==1?int(QFrame::NoFrame):int(QFrame::Panel)|int(style==2?QFrame::Raised:QFrame::Sunken));
    }
    void setImage(QLabel *label,int index) {
        label->setProperty("icon",index);
        auto icon=label->findChild<QLabel*>("picture");
        auto image=images.value(index);
        label->setIndent(image.isNull()?0:image.width()+3);
        if(image.isNull()) {if(icon) icon->hide();return;}
        if(!icon) {
            icon=new QLabel(label);
            icon->setObjectName("picture");
            icon->setAttribute(Qt::WA_TransparentForMouseEvents);
        }
        icon->setPixmap(image);
        icon->setGeometry(2,1,image.width(),image.height());
        icon->show();
    }
    void add(const QString &value,int width,const QString &tip,int icon,int type) {
        auto label=new QLabel(value,this);
        label->setTextFormat(Qt::PlainText);
        label->setMargin(1);label->setToolTip(tip);
        setImage(label,icon);
        style(label,type);
        if(width>0) label->setFixedWidth(qMin(width,16384));
        layout->insertWidget(fields.size(),label,width>0?0:1);
        fields.append(label);
        label->show();
    }
    void remove(int index) {
        if(index>=0 && index<fields.size()) delete fields.takeAt(index);
    }
};
class Divider final:public QFrame {
    QPoint start;
    int original=0;
    bool vertical;
public:
    EventHandler moved=nullptr;
    explicit Divider(const QJsonObject &settings,QWidget *parent):QFrame(parent) {
        vertical=settings["方向"].toInt(settings["宽度"].toInt()<settings["高度"].toInt())!=0;
        setFrameStyle(int(QFrame::Panel)|int(QFrame::Raised));
        setCursor(vertical?Qt::SplitHCursor:Qt::SplitVCursor);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()!=Qt::LeftButton) return;
        start=e->globalPos();
        original=vertical?x():y();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if(!e->buttons().testFlag(Qt::LeftButton)) return;
        auto delta=e->globalPos()-start;
        if(vertical) move(qBound(0,original+delta.x(),qMax(0,parentWidget()->width()-width())),y());
        else move(x(),qBound(0,original+delta.y(),qMax(0,parentWidget()->height()-height())));
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton && moved) {
            QVariantList args{original,vertical?x():y()};
            moved(&args);
        }
    }
};
}
QWidget *makeExtraControl(const QString &kind,const QJsonObject &settings,QWidget *parent) {
    if(kind=="外形框") return new Shape(settings,parent);
    if(kind=="状态条") {
        auto result=new Status(parent);
        result->images=imageList(QByteArray::fromBase64(settings["图片组"].toString().toLatin1()));
        for(auto v:settings["栏目"].toArray()) {
            auto item=v.toObject();
            result->add(item["文本"].toString(),item["宽度"].toInt(),item["提示"].toString(),
                        item["图片"].toInt(-1),item["类型"].toInt());
        }
        return result;
    }
    if(kind=="超级按钮") {
        auto button=new QPushButton(settings["标题"].toString(),parent);
        button->setCheckable(settings["选择框方式"].toBool());
        button->setFlat(!settings["绘制边框"].toBool(true));
        return button;
    }
    if(kind=="透明标签") {
        auto label=new QLabel(settings["标题"].toString(),parent);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        return label;
    }
    if(kind=="分隔条") return new Divider(settings,parent);
    if(kind=="编辑框") return makeEditBox(settings,parent);
    if(kind=="IP编辑框") {
        auto edit=new QLineEdit(settings["地址"].toString(),parent);
        edit->setProperty("ip",true);
        auto part=QString("(?:25[0-5]|2[0-4][0-9]|1?[0-9]{1,2})");
        edit->setValidator(new QRegularExpressionValidator(QRegularExpression("(?:"+part+"\\.){3}"+part),edit));
        return edit;
    }
    if(kind=="超级编辑框") {
        auto edit=new QTextEdit(parent);
        edit->setPlainText(settings["内容"].toString());
        edit->setReadOnly(settings["只读"].toBool());
        edit->setLineWrapMode(settings["自动换行"].toBool(true)?QTextEdit::WidgetWidth:QTextEdit::NoWrap);
        return edit;
    }
    return nullptr;
}
std::optional<QString> readExtraControl(QObject *obj,const QString &key) {
    if(auto value=readEditBox(obj,key)) return value;
    if(auto edit=qobject_cast<QLineEdit*>(obj);edit && key=="地址") return edit->text();
    if(auto edit=qobject_cast<QTextEdit*>(obj)) {
        if(key=="内容") return edit->toPlainText();
        if(key=="只读") return QString(edit->isReadOnly()?"真":"假");
        if(key=="是否已更改") return QString(edit->document()->isModified()?"真":"假");
        if(key=="自动换行") return QString(edit->lineWrapMode()==QTextEdit::NoWrap?"假":"真");
    }
    if(auto status=dynamic_cast<Status*>(obj);status && key.startsWith("栏目")) {
        if(auto field=status->fields.value(key.mid(2).toInt())) return field->text();
        return QString{};
    }
    return {};
}
bool writeExtraControl(QObject *obj,const QString &key,const QString &value) {
    bool yes=value=="真" || value.toInt();
    if(writeEditBox(obj,key,value)) return true;
    if(auto box=qobject_cast<QLineEdit*>(obj);box && key=="地址") {box->setText(value);return true;}
    if(auto edit=qobject_cast<QTextEdit*>(obj)) {
        if(key=="内容") edit->setPlainText(value);
        else if(key=="只读") edit->setReadOnly(yes);
        else if(key=="是否已更改") edit->document()->setModified(yes);
        else if(key=="自动换行") edit->setLineWrapMode(yes?QTextEdit::WidgetWidth:QTextEdit::NoWrap);
        else return false;
        return true;
    }
    return false;
}
bool bindExtraControl(QObject *obj,const QString &key,EventHandler handler) {
    if(bindEditBox(obj,key,handler)) return true;
    auto f=[handler]{handler(nullptr);};
    if(auto edit=qobject_cast<QTextEdit*>(obj)) {
        if(key=="内容被改变") {QObject::connect(edit,&QTextEdit::textChanged,f);return true;}
        if(key=="选择区被改变") {QObject::connect(edit,&QTextEdit::selectionChanged,f);return true;}
    }
    if(auto ip=qobject_cast<QLineEdit*>(obj);ip && key=="地址被改变") {
        QObject::connect(ip,&QLineEdit::textChanged,f);return true;
    }
    if(auto divider=dynamic_cast<Divider*>(obj);divider && key=="被拖动") {divider->moved=handler;return true;}
    return false;
}
QString statusCommand(QObject *obj,int op,int index,const QString &value,int width,const QString &tip,int icon,int style) {
    auto status=dynamic_cast<Status*>(obj);
    if(!status) error("此命令需要状态条");
    auto &fields=status->fields;
    switch(op) {
    case 19:while(!fields.isEmpty()) status->remove(fields.size()-1);return {};
    case 20:status->add(value,width,tip,icon,style);return QString::number(fields.size()-1);
    case 21:status->remove(index);return {};
    case 22:return QString::number(fields.size());
    }
    auto item=fields.value(index);
    if(!item) return {};
    switch(op) {
    case 23:return item->text();
    case 24:return item->toolTip();
    case 25:case 30:return QString::number(item->width());
    case 26:return item->property("type").toString();
    case 27:return item->property("icon").toString();
    case 28:return QString::number(item->x());
    case 29:return QString::number(item->y());
    case 31:return QString::number(item->height());
    case 32:item->setText(value);break;
    case 33:item->setToolTip(value);break;
    case 34:item->setFixedWidth(qBound(0,value.toInt(),16384));break;
    case 35:status->style(item,value.toInt());break;
    case 36:status->setImage(item,value.toInt());break;
    }
    return {};
}
} // namespace e::rt
