#include "picture.hpp"
#include "drawing.hpp"
#include "../rt.hpp"
#include <memory>

namespace e::rt {
namespace {
void border(QFrame *widget,int style) {
    widget->setFrameShape(style==0?QFrame::NoFrame:style==5?QFrame::Box:QFrame::Panel);
    widget->setFrameShadow(style==2?QFrame::Raised:style==5?QFrame::Plain:QFrame::Sunken);
    widget->setLineWidth(style==0?0:(style==1 || style==2)?2:1);
}
class Label final:public QLabel {
    QImage image;
    void align() {
        int x=attrs["横向对齐方式"].toInt(),y=attrs["纵向对齐方式"].toInt();
        setAlignment((x==1?Qt::AlignHCenter:x==2?Qt::AlignRight:Qt::AlignLeft)|
                     (y==1?Qt::AlignVCenter:y==2?Qt::AlignBottom:Qt::AlignTop));
    }
public:
    QJsonObject attrs;
    QByteArray raw;
    explicit Label(const QJsonObject &c,QWidget *parent):QLabel(c["标题"].toString(),parent),attrs(c) {
        setTextFormat(Qt::PlainText);
        setWordWrap(c["是否自动折行"].toBool(true));
        load(QByteArray::fromBase64(c["底图"].toString().toLatin1()));
        style();
    }
    void load(QByteArray data) {
        raw=std::move(data);
        image=decodeImage(raw);
        update();
    }
    void style() {
        auto p=palette();
        p.setColor(QPalette::WindowText,rgbOf(attrs["文本颜色"].toInt(0)));
        setPalette(p);
        align();
        auto edge=attrs["边框"].toInt();
        border(this,edge>=0 && edge<=6?edge:0);
        update();
    }
protected:
    void paintEvent(QPaintEvent *e) override {
        if(attrs["效果"].toInt()!=4) {
            QPainter p(this);
            auto bg=attrs["背景颜色"].toInt(defaultColor);
            if(bg>=0) p.fillRect(rect(),rgbOf(bg));
            auto d=attrs["渐变背景方式"].toInt();
            if(!image.isNull()) {
                switch(attrs["底图方式"].toInt(1)) {
                case 1:p.fillRect(rect(),QBrush(image));break;
                case 2:p.drawImage(rect().center()-image.rect().center(),image);break;
                default:p.drawImage(0,0,image);
                }
            } else if(d>=1 && d<=8) {
                auto a=rect().topLeft(),b=rect().bottomRight();
                switch((d-1)%4) {
                case 0:b.setX(a.x());break;
                case 1:b.setY(a.y());break;
                case 3:a.setX(b.x());b.setX(0);break;
                }
                if(d>4) std::swap(a,b);
                QLinearGradient fill(a,b);
                for(int i=0;i<3;++i) fill.setColorAt(i*.5,rgbOf(attrs["渐变背景颜色"+QString::number(i+1)].toInt()));
                p.fillRect(rect(),fill);
            }
        }
        QLabel::paintEvent(e);
    }
};
bool labelField(const QString &key) {
    static const QStringList names=QString("效果 边框 文本颜色 背景颜色 底图方式 渐变背景方式 渐变背景颜色1 渐变背景颜色2 渐变背景颜色3 横向对齐方式 纵向对齐方式").split(' ');
    return names.contains(key);
}
class Picture final:public QFrame {
    QBuffer buffer;
    std::unique_ptr<QMovie> movie;
    QImage first;
    bool preview;
public:
    int mode=0,bg=defaultColor,edge=0;
    bool playing=true;
    Picture(const QJsonObject &c,QWidget *parent,bool testing):QFrame(parent),preview(testing) {
        mode=c["显示方式"].toInt();
        edge=c["边框"].toInt();
        bg=c["背景颜色"].toInt(defaultColor);
        playing=c["播放动画"].toBool(true);
        border(this,edge);
        load(QByteArray::fromBase64(c["图片"].toString().toLatin1()));
    }
    QByteArray data() const {return buffer.data();}
    void control() {
        if(movie && playing && !preview) movie->start();
        else if(movie) movie->setPaused(true);
    }
    void load(const QByteArray &data) {
        movie.reset();
        buffer.close();
        buffer.setData(data);
        first=decodeImage(data);
        if(!first.isNull() && data.startsWith("GIF8") && buffer.open(QIODevice::ReadOnly)) {
            movie=std::make_unique<QMovie>(&buffer,"gif");
            connect(movie.get(),&QMovie::frameChanged,this,[this]{update();});
            control();
        }
        update();
    }
protected:
    void paintEvent(QPaintEvent *e) override {
        QFrame::paintEvent(e);
        QPainter p(this);
        const auto area=contentsRect();
        p.setClipRect(area);
        if(bg>=0) p.fillRect(area,rgbOf(bg));
        auto image=movie && movie->currentFrameNumber()>=0?movie->currentImage():first;
        if(image.isNull()) return;
        if(mode==1) p.drawImage(area,image);
        else if(mode==2) p.drawImage(area.center()-image.rect().center(),image);
        else p.drawImage(area.topLeft(),image);
    }
};
class Link final:public QAbstractButton {
    bool visited=false,hot=false,preview;
public:
    QJsonObject props;
    Link(QJsonObject c,QWidget *parent,bool testing):QAbstractButton(parent),preview(testing),props(std::move(c)) {
        setText(props["标题"].toString());
        setCursor(Qt::PointingHandCursor);
        auto fontData=QByteArray::fromHex(props["字体数据"].toString().toLatin1());
        setProperty("_ecc_font",fontData);
        setFont(logFont(fontData,font()));
        connect(this,&QAbstractButton::clicked,this,[this]{visit();});
    }
    void visit() {
        auto value=props["类型值"].toInt(1)==0?"mailto:"+props["电子信箱地址"].toString():
                    props["Internet地址"].toString().trimmed();
        if(!value.isEmpty() && !value.contains(':')) value="http://"+value;
        QUrl url(value);
        if(!url.isValid() || !(url.scheme()=="http" || url.scheme()=="https" || url.scheme()=="mailto")) return;
        if(!preview && !QDesktopServices::openUrl(url)) return;
        visited=true;
        update();
    }
protected:
    void enterEvent(QEvent *e) override {hot=true;update();QAbstractButton::enterEvent(e);}
    void leaveEvent(QEvent *e) override {hot=false;update();QAbstractButton::leaveEvent(e);}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        auto bg=props["背景颜色"].toInt(defaultColor);
        if(bg>=0) p.fillRect(rect(),rgbOf(bg));
        auto style=props["边框"].toInt();
        if(style) {
            if(style==5) p.drawRect(rect().adjusted(0,0,-1,-1));
            else qDrawShadePanel(&p,rect(),palette(),style!=2,style>=3?1:2);
        }
        auto ink=hot?props["热点颜色"].toInt(0xff9933):visited?props["访问后的颜色"].toInt(128):props["文本颜色"].toInt(0xff0000);
        p.setPen(isEnabled()?rgbOf(ink):palette().color(QPalette::Disabled,QPalette::Text));
        auto f=font();
        f.setUnderline(true);
        p.setFont(f);
        p.drawText(rect().adjusted(style?2:0,0,0,0),Qt::AlignLeft|Qt::AlignVCenter|Qt::TextWordWrap,text());
    }
};
bool linkField(const QString &name) {
    return name=="类型" || name=="文本颜色" || name=="热点颜色" || name=="访问后的颜色" ||
           name=="背景颜色" || name=="边框" || name=="电子信箱地址" || name=="Internet地址";
}
bool buttonPicture(const QString &name) {
    return name=="图片" || name=="正常图片" || name=="点燃图片" || name=="按下图片" || name=="禁止图片";
}
class Graphic final:public QAbstractButton {
public:
    QHash<QString,QImage> variants;
    int transparent;
    explicit Graphic(const QJsonObject &c,QWidget *parent):QAbstractButton(parent) {
        transparent=c["透明颜色"].toInt(defaultColor);
        setCheckable(c["类型值"].toInt()==1);
        setAttribute(Qt::WA_Hover);
        for(const auto &key:{"正常图片","点燃图片","按下图片","禁止图片"})
            setPictureData(this,key,QByteArray::fromBase64(c[key].toString().toLatin1()));
    }
    void rebuild(const QString &name,QByteArray value) {
        auto image=decodeImage(value);
        if(!image.isNull() && transparent>=0) {
            image=image.convertToFormat(QImage::Format_ARGB32);
            auto key=rgbOf(transparent).rgb()&0xffffff;
            for(int y=0;y<image.height();++y) {
                auto row=reinterpret_cast<QRgb*>(image.scanLine(y));
                for(int x=0;x<image.width();++x) if((row[x]&0xffffff)==key) row[x]=0;
            }
        }
        variants[name]=image;
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        QString state=!isEnabled()?"禁止图片":(isDown() || isChecked())?"按下图片":underMouse()?"点燃图片":"正常图片";
        auto image=variants.value(state);
        if(image.isNull()) image=variants.value("正常图片");
        p.drawImage(rect().center()-image.rect().center(),image);
    }
};
}
QWidget *makePicture(const QString &kind,const QJsonObject &c,QWidget *parent,bool preview) {
    if(kind=="标签") return new Label(c,parent);
    if(kind=="图片框") return new Picture(c,parent,preview);
    if(kind=="超级链接框") return new Link(c,parent,preview);
    if(kind=="图形按钮") return new Graphic(c,parent);
    return nullptr;
}
std::optional<QString> pictureProperty(QObject *obj,const QString &name) {
    if(auto label=dynamic_cast<Label*>(obj)) {
        if(name=="是否自动折行") return label->wordWrap()?"真":"假";
        if(labelField(name)) return QString::number(label->attrs[name].toInt());
    }
    if(auto pic=dynamic_cast<Picture*>(obj)) {
        if(name=="显示方式") return QString::number(pic->mode);
        if(name=="播放动画") return pic->playing?"真":"假";
        if(name=="背景颜色") return QString::number(pic->bg);
        if(name=="边框") return QString::number(pic->edge);
    }
    if(auto link=dynamic_cast<Link*>(obj);link && linkField(name)) {
        auto field=link->props[name=="类型"?"类型值":name].toVariant();
        return field.isValid()?field.toString():name.endsWith("地址")?QString{}:QString("0");
    }
    if(auto graphic=dynamic_cast<Graphic*>(obj)) {
        if(name=="透明颜色") return QString::number(graphic->transparent);
        if(name=="类型") return QString::number(graphic->isCheckable());
    }
    return {};
}
bool setPictureProperty(QObject *obj,const QString &name,const QString &value) {
    if(auto label=dynamic_cast<Label*>(obj)) {
        if(name=="是否自动折行") label->setWordWrap(value=="真" || value.toInt());
        else if(labelField(name)) {label->attrs[name]=value.toInt();label->style();}
        else return false;
        return true;
    }
    if(auto pic=dynamic_cast<Picture*>(obj)) {
        if(name=="显示方式") pic->mode=value.toInt();
        else if(name=="播放动画") {pic->playing=value=="真" || value.toInt();pic->control();}
        else if(name=="背景颜色") pic->bg=value.toInt();
        else if(name=="边框") {pic->edge=value.toInt();border(pic,pic->edge);}
        else return false;
        pic->update();
        return true;
    }
    if(auto link=dynamic_cast<Link*>(obj);link && linkField(name)) {
        link->props[name=="类型"?"类型值":name]=name.endsWith("地址")?QJsonValue(value):QJsonValue(value.toInt());
        link->update();
        return true;
    }
    if(auto graphic=dynamic_cast<Graphic*>(obj)) {
        if(name=="透明颜色") {
            graphic->transparent=value.toInt();
            for(auto &key:graphic->variants.keys()) graphic->rebuild(key,graphic->property(key.toUtf8().constData()).toByteArray());
        } else if(name=="类型") graphic->setCheckable(value.toInt()!=0);
        else return false;
        return true;
    }
    return false;
}
std::optional<QByteArray> pictureData(QObject *obj,const QString &name) {
    if(auto label=dynamic_cast<Label*>(obj);label && name=="底图") return label->raw;
    if(auto pic=dynamic_cast<Picture*>(obj);pic && name=="图片") return pic->data();
    if(qobject_cast<QAbstractButton*>(obj) && buttonPicture(name)) return obj->property(name.toUtf8().constData()).toByteArray();
    return {};
}
bool setPictureData(QObject *obj,const QString &name,const QByteArray &value) {
    if(auto label=dynamic_cast<Label*>(obj);label && name=="底图") {label->load(value);return true;}
    if(auto pic=dynamic_cast<Picture*>(obj);pic && name=="图片") {pic->load(value);return true;}
    if(auto button=qobject_cast<QAbstractButton*>(obj);button && buttonPicture(name)) {
        button->setProperty(name.toUtf8().constData(),value);
        if(auto graphic=dynamic_cast<Graphic*>(button)) graphic->rebuild(name,value);
        else {
            auto image=decodeImage(value);
            button->setIcon(QPixmap::fromImage(image));
            if(!image.isNull()) button->setIconSize(image.size());
        }
        return true;
    }
    return false;
}
void visitLink(QObject *object) {
    if(auto link=dynamic_cast<Link*>(object)) link->visit();
}
} // namespace e::rt
