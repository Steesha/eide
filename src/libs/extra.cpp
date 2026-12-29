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
    if(kind=="透明标签") {
        auto label=new QLabel(settings["标题"].toString(),parent);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        return label;
    }
    if(kind=="编辑框") return makeEditBox(settings,parent);
    return nullptr;
}
std::optional<QString> readExtraControl(QObject *obj,const QString &key) {
    if(auto value=readEditBox(obj,key)) return value;
    if(auto status=dynamic_cast<Status*>(obj);status && key.startsWith("栏目")) {
        if(auto field=status->fields.value(key.mid(2).toInt())) return field->text();
        return QString{};
    }
    return {};
}
bool writeExtraControl(QObject *obj,const QString &key,const QString &value) {
    return writeEditBox(obj,key,value);
}
bool bindExtraControl(QObject *obj,const QString &key,EventHandler handler) {
    return bindEditBox(obj,key,handler);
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
