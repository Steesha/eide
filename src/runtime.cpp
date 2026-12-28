// Runtime calls have a stable C ABI. No Qt types are exposed in generated IR.
#include <QtWidgets>
#include "hierarchy.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <random>
#include <vector>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <fcntl.h>
#include <io.h>
#endif

#include "rt.hpp"
#include "libs/dates.hpp"
#include "libs/datecontrols.hpp"
#include "libs/extra.hpp"
#include "libs/lists.hpp"
#include "libs/items.hpp"
#include "libs/pinyin.hpp"
using namespace e::rt;
namespace {
Object *copyObject(Object *o);
struct Array: Object {
    union Slot {
        i64 value;
        Object *object;
        Slot():value(0){}
    };
    std::vector<Slot> data;
    std::vector<i32> dims;
    Object *(*make)()=nullptr;
    bool managed;
    explicit Array(bool owns):managed(owns){}
    void clear(int start) {
        if(managed) for(size_t i=start;i<data.size();++i) release(data[i].object);
    }
    ~Array() override {clear(0);}
    void resize(bool preserve,int count,const i32 *sizes) {
        if(count<1 || count>32) error("数组维数超出范围");
        i64 length=1;
        for(int i=0;i<count;++i) {
            if(sizes[i]<0 || (length*=sizes[i])>32000000) error("数组成员数超出范围");
        }
        if(!preserve) {clear(0);data.clear();}
        else if(length<i64(data.size())) clear(int(length));
        auto previous=data.size();
        data.resize(size_t(length));
        if(make) for(size_t i=previous;i<data.size();++i) data[i].object=make();
        dims.assign(sizes,sizes+count);
    }
};
struct Record: Object {
    using Destructor=void(*)(Record*);
    std::vector<Array::Slot> fields;
    std::vector<char> kinds;
    void **vtable;
    int methods;
    Destructor destroy;
    Record(int count,const char *types,void **table,int n,Destructor drop)
        :fields(count),kinds(types,types+count),vtable(table),methods(n),destroy(drop){}
    ~Record() override {
        if(destroy) destroy(this);
        for(auto i=fields.size();i>0;--i) if(kinds[i-1]) release(fields[i-1].object);
    }
};
Object *copyObject(Object *o) {
    if(auto blob=dynamic_cast<Text*>(o)) return new Text(blob->data);
    if(auto a=dynamic_cast<Array*>(o)) {
        auto result=new Array(a->managed);
        result->data=a->data;
        result->dims=a->dims;
        result->make=a->make;
        if(result->managed) for(auto &s:result->data) s.object=copyObject(s.object);
        return result;
    }
    auto r=dynamic_cast<Record*>(o);
    if(!r || r->destroy) return retain(o);
    auto result=new Record(int(r->fields.size()),r->kinds.data(),nullptr,0,nullptr);
    result->fields=r->fields;
    for(size_t i=0;i<result->fields.size();++i) {
        auto &value=result->fields[i].object;
        if(r->kinds[i]==1) value=copyObject(value);
        else if(r->kinds[i]==2) retain(value);
    }
    return result;
}
QColor color(int value) {return QColor(value&255,(value>>8)&255,(value>>16)&255);}
int colorValue(QColor c) {return c.red()+(c.green()<<8)+(c.blue()<<16);}
class Canvas final : public QPlainTextEdit {
public:
    explicit Canvas(QWidget *parent):QPlainTextEdit(parent) {
        setReadOnly(true);setFrameShape(QFrame::NoFrame);
    }
    QImage pixels;
    int brush=0xffffff,pen=0,penWidth=1,fg=0,bg=0xffffff,textBg=-1;
    QString transcript;
    void prepare() {
        if(qint64(width())*height()>32000000) error("画板过大");
        if(pixels.size()==size()) return;
        QImage image(size(),QImage::Format_RGB32);
        image.fill(color(bg));
        if(!pixels.isNull()) QPainter(&image).drawImage(0,0,pixels);
        pixels=image;
    }
    void paintEvent(QPaintEvent *event) override {
        if(pixels.isNull()) return QPlainTextEdit::paintEvent(event);
        QPainter p(viewport());
        p.drawImage(0,0,pixels);
    }
};
class ColorButton final : public QPushButton {
public:
    explicit ColorButton(QWidget *parent):QPushButton(parent) {
        QObject::connect(this,&QAbstractButton::clicked,this,[this]{
            auto choice=QColorDialog::getColor(color(value),this);
            if(choice.isValid()) set(colorValue(choice));
        });
        set(0);
    }
    int value=-1;
    std::function<void()> changed;
    void set(int n) {
        if(n==value) return;
        value=n;
        setStyleSheet("background-color: "+color(value).name());
        if(changed) changed();
    }
};
struct Interface {
    std::unique_ptr<QApplication> app;
    QMap<QString,QWidget*> forms;
    QMap<QString,QObject*> items;
    QString start;
    QStringList options;
    QVector<QPair<QString,std::function<void()>>> loaded;
    QMap<QObject*,Events*> events;
    void finish() {
        for(auto filter:events) delete filter;
        events.clear();
        qDeleteAll(forms);
        forms.clear();
        items.clear();
        app.reset();
    }
    QObject *get(const QString &name) {
        auto *object=items.value(name);
        if(!object) error("未知组件 "+name);
        return object;
    }
    QString read(const QString &name,const QString &key);
    void write(const QString &name,const QString &key,const QString &s);
};
Interface ui;
QStringList arguments;
QFileInfo program;
QElapsedTimer uptime;
QString Interface::read(const QString &name,const QString &key) {
    auto obj=get(name);
    if(auto date=readDateControl(obj,key)) return *date;
    if(auto extra=readExtraControl(obj,key)) return *extra;
    if(auto items=readItems(obj,key)) return *items;
    if(auto list=readList(obj,key)) return *list;
    if(auto c=dynamic_cast<ColorButton*>(obj);c && key=="颜色") return QString::number(c->value);
    if(auto c=dynamic_cast<Canvas*>(obj)) {
        if(key=="刷子颜色") return QString::number(c->brush);
        if(key=="画笔颜色") return QString::number(c->pen);
        if(key=="画笔粗细") return QString::number(c->penWidth);
        if(key=="画板宽度") return QString::number(c->width());
        if(key=="画板高度") return QString::number(c->height());
        if(key=="文本颜色") return QString::number(c->fg);
        if(key=="画板背景色") return QString::number(c->bg);
        if(key=="文本背景颜色") return QString::number(c->textBg);
        if(key=="内容" && !c->pixels.isNull()) return c->transcript;
    }
    if(auto tabs=qobject_cast<QTabWidget*>(obj);tabs && key=="现行子夹") return QString::number(tabs->currentIndex());
    if(auto t=qobject_cast<QTimer*>(obj)) {
        if(key=="时钟周期") return QString::number(t->isActive()?t->interval():0);
        error("时钟不支持属性 "+key);
    }
    auto w=qobject_cast<QWidget*>(obj);
    if(key=="左边") return QString::number(w->x());
    if(key=="顶边") return QString::number(w->y());
    if(key=="宽度") return QString::number(w->width());
    if(key=="高度") return QString::number(w->height());
    if(key=="可视") return w->isHidden()?"假":"真";
    if(key=="禁止") return w->isEnabled()?"假":"真";
    if(key=="标记") return w->property("tag").toString();
    if(key=="选中" && qobject_cast<QAbstractButton*>(w)) return qobject_cast<QAbstractButton*>(w)->isChecked()?"真":"假";
    if(key=="位置") {
        if(auto x=qobject_cast<QAbstractSlider*>(w)) return QString::number(x->value());
        if(auto x=qobject_cast<QProgressBar*>(w)) return QString::number(x->value());
    }
    if(key=="标题" || key=="内容") {
        if(w->isWindow()) return w->windowTitle();
        if(auto x=qobject_cast<QLabel*>(w)) return x->text();
        if(auto x=qobject_cast<QAbstractButton*>(w)) return x->text();
        if(auto x=qobject_cast<QPlainTextEdit*>(w)) return x->toPlainText();
        if(auto x=qobject_cast<QLineEdit*>(w)) return x->text();
        if(auto x=qobject_cast<QComboBox*>(w)) return x->currentText();
        if(auto x=qobject_cast<QGroupBox*>(w)) return x->title();
    }
    error("组件属性不可读 "+name+"."+key);
}
void Interface::write(const QString &name,const QString &key,const QString &s) {
    auto obj=get(name);
    if(writeDateControl(obj,key,s)) return;
    if(writeExtraControl(obj,key,s)) return;
    if(writeItems(obj,key,s)) return;
    if(writeList(obj,key,s)) return;
    if(auto c=dynamic_cast<ColorButton*>(obj);c && key=="颜色") return c->set(s.toInt());
    if(auto c=dynamic_cast<Canvas*>(obj)) {
        if(key=="刷子颜色") {c->brush=s.toInt();return;}
        if(key=="画笔颜色") {c->pen=s.toInt();return;}
        if(key=="画笔粗细") {c->penWidth=qBound(0,s.toInt(),1000);return;}
        if(key=="文本颜色") {c->fg=s.toInt();c->setStyleSheet("color:"+color(c->fg).name());return;}
        if(key=="画板背景色") {c->bg=s.toInt();return;}
        if(key=="文本背景颜色") {c->textBg=s.toInt();return;}
    }
    if(auto tabs=qobject_cast<QTabWidget*>(obj);tabs && key=="现行子夹") return tabs->setCurrentIndex(s.toInt());
    if(auto t=qobject_cast<QTimer*>(obj)) {
        if(key=="时钟周期") {
            if(s.toInt()>0) t->start(s.toInt());else t->stop();
            return;
        }
        error("时钟不支持属性 "+key);
    }
    auto w=qobject_cast<QWidget*>(obj);
    bool yes=s=="真" || s.toInt()!=0;
    if(key=="左边") return w->move(s.toInt(),w->y());
    if(key=="顶边") return w->move(w->x(),s.toInt());
    if(key=="宽度") return w->resize(s.toInt(),w->height());
    if(key=="高度") return w->resize(w->width(),s.toInt());
    if(key=="可视") return w->setVisible(yes);
    if(key=="禁止") return w->setDisabled(yes);
    if(key=="标记") {w->setProperty("tag",s);return;}
    if(key=="选中") if(auto x=qobject_cast<QAbstractButton*>(w)) return x->setChecked(yes);
    if(key=="位置") {
        if(auto x=qobject_cast<QAbstractSlider*>(w)) return x->setValue(s.toInt());
        if(auto x=qobject_cast<QProgressBar*>(w)) return x->setValue(s.toInt());
    }
    if(key=="标题" || key=="内容") {
        if(w->isWindow()) return w->setWindowTitle(s);
        if(auto x=qobject_cast<QLabel*>(w)) return x->setText(s);
        if(auto x=qobject_cast<QAbstractButton*>(w)) return x->setText(s);
        if(auto x=qobject_cast<QPlainTextEdit*>(w)) return x->setPlainText(s);
        if(auto x=qobject_cast<QLineEdit*>(w)) return x->setText(s);
        if(auto x=qobject_cast<QComboBox*>(w)) return x->setEditText(s);
        if(auto x=qobject_cast<QGroupBox*>(w)) return x->setTitle(s);
    }
    error("组件属性不可写 "+name+"."+key);
}
} // namespace

extern "C" {
void e_start(i32 argc,char **argv) {
#ifdef Q_OS_WIN
    _setmode(_fileno(stdout),_O_BINARY);
#endif
    uptime.start();
    if(argc) program=QFileInfo(QString::fromLocal8Bit(argv[0]));
    for(int i=1;i<argc;++i) arguments.append(QString::fromLocal8Bit(argv[i]));
}
QFunctionPointer e_native_symbol(const char *library,const char *symbol) {
    static QMap<QPair<QByteArray,QByteArray>,QFunctionPointer> resolved;
    auto key=qMakePair(QByteArray(library),QByteArray(symbol));
    if(resolved.contains(key)) return resolved.value(key);
    auto filename=QString::fromUtf8(library);
    QLibrary lib(filename);
    lib.setLoadHints(QLibrary::PreventUnloadHint);
    auto fn=lib.resolve(symbol);
    if(!fn) error("无法解析外部命令 "+filename+" · "+QString::fromUtf8(symbol)+"  "+lib.errorString());
    resolved.insert(key,fn);
    return fn;
}
const char *e_native_bytes(const Object *value) {
    return value?static_cast<const Text*>(value)->data.constData():"";
}
Object *e_native_string(const char *value,i32 ansiText) {
    if(!value) return new Text({});
    return ansiText?text(decode(value)):text(value);
}
Object *e_arguments() {
    auto a=new Array(true);
    a->dims.push_back(arguments.size());
    a->data.resize(arguments.size());
    for(int i=0;i<arguments.size();++i) a->data[i].object=text(arguments[i]);
    return a;
}
Object *e_directory(i32 kind) {
    if(kind==65) return text(QDir::toNativeSeparators(program.absolutePath()));
    if(kind==66) return text(program.fileName());
    return text(QDir::toNativeSeparators(QDir::currentPath()));
}
Object *e_env(Object *name) {return text(qEnvironmentVariable(bytes(name).constData()));}
i32 e_setenv(Object *name,Object *value) {
    auto k=bytes(name);
    if(k.isEmpty() || k.contains('=') || k.contains('\0')) return 0;
    return qputenv(k.constData(),str(value).toLocal8Bit());
}
i32 e_ticks() {return i32(uptime.elapsed());}
void e_pump() {if(ui.app) QApplication::processEvents();}
void e_delay(i32 n) {if(n>0) QThread::msleep(n);}
i32 e_run_command(Object *command,i32 wait,i32 display) {
    auto args=QProcess::splitCommand(str(command));
    if(args.isEmpty()) return 0;
    auto name=args.takeFirst();
    QProcess child;
    child.setProgram(name);
    child.setArguments(args);
    child.setProcessChannelMode(QProcess::ForwardedChannels);
#ifdef Q_OS_WIN
    if(display) child.setCreateProcessArgumentsModifier([display](QProcess::CreateProcessArguments *p) {
        p->startupInfo->dwFlags|=1;
        p->startupInfo->wShowWindow=WORD(display);
    });
#else
    Q_UNUSED(display)
#endif
    if(!wait) return child.startDetached();
    child.start();
    return child.waitForStarted() && child.waitForFinished(-1);
}
Object *e_file_read(Object *path) {
    QFile f(QDir::fromNativeSeparators(str(path).replace('\\','/')));
    if(!f.open(QIODevice::ReadOnly) || f.size()>512*1024*1024) return new Text({});
    return new Text(f.readAll());
}
i32 e_file_write(Object *path,Object *data) {
    QSaveFile f(str(path).replace('\\','/'));
    auto content=bytes(data);
    return f.open(QIODevice::WriteOnly) && f.write(content)==content.size() && f.commit();
}
Object *e_retain(Object *o) {return retain(o);}
Object *e_copy(Object *o) {return copyObject(o);}
Object *e_record(i32 count,const char *kinds,void **table,i32 methods,Record::Destructor destroy) {
    return new Record(count,kinds,table,methods,destroy);
}
void *e_field(Record *r,i32 index) {
    if(!r || index<0 || index>=int(r->fields.size())) error("无效的成员引用");
    return &r->fields[index];
}
void *e_virtual(Record *r,i32 index) {
    if(!r || index<0 || index>=r->methods) error("无效的对象方法");
    return r->vtable[index];
}
void e_release(Object *o) {release(o);}
void e_store(Object **dst,Object *src) {
    retain(src);
    release(*dst);
    *dst=src;
}
Object *e_literal(const char *ptr,i32 size) {return new Text(QByteArray(ptr,size));}
Object *e_cat(Object *a,Object *b) {return new Text(bytes(a)+bytes(b));}
Object *e_int_text(i64 n) {return text(QString::number(qlonglong(n)));}
Object *e_real_text(double d) {return text(QString::number(d,'g',15));}
Object *e_bool_text(i32 b) {return text(b?"真":"假");}
i32 e_binary_cmp(Object *a,Object *b) {return bytes(a).compare(bytes(b));}
i32 e_cmp(Object *a,Object *b) {return ansi(str(a)).compare(ansi(str(b)));}
i32 e_similar(Object *a,Object *b) {return bytes(a).startsWith(bytes(b));}
double e_to_number(Object *a) {
    auto b=bytes(a).trimmed();
    return std::strtod(b.constData(),nullptr);
}
i64 e_integer(double x) {
    if(!std::isfinite(x) || x>=9223372036854775808.0 || x< -9223372036854775808.0)
        error("整数转换超出范围");
    return i64(x);
}
i64 e_divide(i64 a,i64 b,i32 mod) {
    if(!b) error("除数不能为零");
    if(a==std::numeric_limits<i64>::min() && b==-1) return mod?0:a;
    return mod?a%b:a/b;
}
double e_math(i32 op,double x,double y) {
    switch(op) {
        case 22:return (x>0)-(x<0);
        case 23:return std::abs(x);
        case 24:return std::floor(x);
        case 25:return std::trunc(x);
        case 26:{auto scale=std::pow(10.0,std::clamp(y,-300.,300.));return std::round(x*scale)/scale;}
        case 27:return std::pow(x,y);
        case 28:return std::sqrt(x);
        case 29:return std::sin(x);
        case 30:return std::cos(x);
        case 31:return std::tan(x);
        case 32:return std::atan(x);
        case 33:return std::log(x);
        case 34:return std::exp(x);
        default:error("未知数学命令");
    }
}
static std::mt19937 rng{std::random_device{}()};
void e_seed(i32 n) {rng.seed(n);}
i32 e_finite(double x) {return std::isfinite(x);}
i32 e_rand(i32 low,i32 high) {
    if(low>high) std::swap(low,high);
    return std::uniform_int_distribution<i32>(low,high)(rng);
}
void e_print(Object *value,i32 end) {
    auto b=bytes(value);
    std::fwrite(b.data(),1,size_t(b.size()),stdout);
    if(end) std::fputc('\n',stdout);
    std::fflush(stdout);
}
i32 e_len(Object *s,i32 binary) {return binary?bytes(s).size():ansi(str(s)).size();}
Object *e_slice(Object *s,i32 pos,i32 length,i32 op) {
    auto x=ansi(str(s));
    if(op==78) pos=qMax(1,x.size()-length+1);
    if(length<=0 || pos<=0) return text("");
    return text(decode(x.mid(pos-1,length)));
}
Object *e_string(i32 op,Object *s,i32 count) {
    auto x=str(s);
    switch(op) {
    case 80: return text(decode(QByteArray(1,char(count))));
    case 84: return text(x.toUpper());
    case 85: return text(x.toLower());
    case 86:case 87:
        for(auto &c:x) {
            int code=c.unicode();
            if(op==86 && code>=33 && code<=126) c=QChar(code+0xfee0);
            else if(op==86 && code==32) c=QChar(0x3000);
            else if(op==87 && code>=0xff01 && code<=0xff5e) c=QChar(code-0xfee0);
            else if(op==87 && code==0x3000) c=' ';
        }
        return text(x);
    case 91: while(x.startsWith(' ')) x.remove(0,1);return text(x);
    case 92: while(x.endsWith(' ')) x.chop(1);return text(x);
    case 93: return text(x.trimmed());
    case 94: return text(x.remove(' '));
    case 97:case 98:
        if(op==97) x=" ";
        if(qint64(x.size())*count>100000000) error("重复文本过长");
        return text(x.repeated(qMax(0,count)));
    case 102: return new Text(ansi(x));
    case 90: return text(decode(bytes(s)));
    default:error("未知文本命令");
    }
}
i32 e_code(Object *s,i32 pos) {
    auto data=ansi(str(s));
    return pos<1 || pos>data.size()?0:uchar(data[pos-1]);
}
i32 e_compare(Object *s,Object *t,i32 insensitive) {
    return insensitive?ansi(str(s).toUpper()).compare(ansi(str(t).toUpper())):e_cmp(s,t);
}
Object *e_splice(Object *s,i32 pos,i32 n,Object *replacement) {
    auto data=ansi(str(s));
    if(pos>0 && pos<=data.size()+1) data.replace(pos-1,qMax(0,n),ansi(str(replacement)));
    return text(decode(data));
}
i32 e_find(Object *s,Object *sub,i32 pos,i32 reverse,i32 insensitive) {
    auto a=ansi(str(s)),b=ansi(str(sub));
    if(insensitive) {a=a.toLower();b=b.toLower();}
    int index=reverse?a.lastIndexOf(b,pos>0?pos-1:-1):a.indexOf(b,qMax(pos,1)-1);
    return index<0?-1:index+1;
}
Object *e_replace(Object *s,Object *from,Object *to,i32 pos,i32 count,i32 insensitive) {
    auto a=ansi(str(s)),b=ansi(str(from)),c=ansi(str(to));
    int start=qMax(0,pos-1);
    if(!b.isEmpty()) while(count!=0) {
        auto index=insensitive?a.toLower().indexOf(b.toLower(),start):a.indexOf(b,start);
        if(index<0) break;
        a.replace(index,b.size(),c);
        start=index+c.size();
        if(count>0) --count;
    }
    return text(decode(a));
}
Object *e_array(i32 managed,i32 count,i32 *dims,Object *(*make)()) {
    auto a=new Array(managed);
    a->make=make;
    a->resize(false,count,dims);
    return a;
}
Object *e_array_bytes(Object *object,i32 width,i32 boolean) {
    auto a=static_cast<Array*>(object);
    if(!a) return nullptr;
    QByteArray result;
    result.reserve(int(a->data.size())*width);
    for(auto &slot:a->data) {
        quint64 bits=0;
        std::memcpy(&bits,&slot,sizeof(bits));
        if(boolean) bits&=1;
        result.append(reinterpret_cast<const char*>(&bits),width);
    }
    return new Text(std::move(result));
}
Object *e_pronunciations(Object *s) {
    auto values=e::pinyin::readings(str(s));
    auto list=new Array(true);
    list->dims.push_back(values.size());list->data.resize(values.size());
    for(int i=0;i<values.size();++i) list->data[i].object=text(values.at(i));
    return list;
}
i32 e_pronunciation_count(Object *s) {return e::pinyin::readings(str(s)).size();}
Object *e_pinyin(Object *s,i32 index,i32 part) {
    return index<1?nullptr:text(e::pinyin::readings(str(s),part).value(index-1));
}
i32 e_sound_compare(Object *a,Object *b,i32 southern,i32 option,i32 input) {
    if(input) return e::pinyin::inputMatches(str(a),str(b),southern,option);
    return e::pinyin::sameSound(str(a),str(b),southern,option);
}
Object *e_split_bytes(Object *s,Object *sep,i32 limit) {
    auto input=bytes(s);
    auto part=sep?bytes(sep):QByteArray(1,0);
    auto list=new Array(true);
    if(!input.isEmpty()) {
        int start=0;
        while(limit<=0 || int(list->data.size())<limit) {
            if(list->data.size()>=32000000) error("分割字节集的成员过多");
            int end=part.isEmpty()?-1:input.indexOf(part,start);
            list->data.emplace_back();
            list->data.back().object=new Text(input.mid(start,end<0?-1:end-start));
            if(end<0) break;
            start=end+part.size();
        }
    }
    list->dims.push_back(int(list->data.size()));
    return list;
}
void e_resize(Object *o,i32 preserve,i32 count,i32 *dims) {
    if(!o) error("没有数组");
    static_cast<Array*>(o)->resize(preserve,count,dims);
}
i32 e_count(Object *o,i32 dim) {
    if(!o) return 0;
    auto a=static_cast<Array*>(o);
    if(dim==0) return i32(a->data.size());
    if(dim<1 || dim>int(a->dims.size())) error("数组维度越界");
    return a->dims[dim-1];
}
void *e_slot(Object *o,i32 count,i32 *indices) {
    if(!o) error("没有数组");
    auto a=static_cast<Array*>(o);
    if(count==1 && indices[0]>=1 && indices[0]<=int(a->data.size())) return &a->data[indices[0]-1];
    if(count!=int(a->dims.size())) error("数组维数不匹配");
    size_t pos=0;
    for(int i=0;i<count;++i) {
        int index=indices[i];
        if(index<1 || index>a->dims[i]) error(QString("数组下标 %1 越界，有效范围 1 到 %2").arg(index).arg(a->dims[i]));
        pos=pos*a->dims[i]+(index-1);
    }
    return &a->data[pos];
}
void *e_insert(Object *o,i32 pos) {
    auto a=static_cast<Array*>(o);
    if(!a || a->dims.size()!=1) error("加入成员需要一维数组");
    if(pos==0) pos=int(a->data.size())+1;
    if(pos<1 || pos>int(a->data.size())+1) error("插入位置越界");
    a->data.insert(a->data.begin()+pos-1,Array::Slot{});
    ++a->dims[0];
    return &a->data[pos-1];
}
void e_remove(Object *o,i32 pos,i32 count) {
    auto a=static_cast<Array*>(o);
    if(!a || a->dims.size()!=1 || pos<1 || pos>int(a->data.size())+1) error("删除位置越界");
    int first=pos-1;
    int n=std::clamp<int>(count,0,int(a->data.size())-first);
    if(a->managed) for(int i=0;i<n;++i) release(a->data[first+i].object);
    a->data.erase(a->data.begin()+first,a->data.begin()+first+n);
    a->dims[0]-=n;
}
void e_sort(Object *o,i32 kind,i32 asc) {
    auto a=static_cast<Array*>(o);
    if(!a) error("没有数组");
    std::sort(a->data.begin(),a->data.end(),[&](Array::Slot p,Array::Slot q) {
        if(!asc) std::swap(p,q);
        if(a->managed) return e_cmp(p.object,q.object)<0;
        if(kind==1) return i32(p.value)<i32(q.value);
        if(kind==2) return p.value<q.value;
        double x,y;
        std::memcpy(&x,&p.value,8);std::memcpy(&y,&q.value,8);
        return x<y;
    });
}
Object *e_split(Object *s,Object *sep,i32 limit) {
    auto a=new Array(true);
    auto values=str(s).split(str(sep));
    if(limit>0) values=values.mid(0,limit);
    a->data.resize(values.size());
    a->dims.push_back(values.size());
    for(int i=0;i<values.size();++i) a->data[i].object=text(values[i]);
    return a;
}
void e_exit(i32 code) {std::exit(code);}

void e_ui_init(i32 argc,char **argv,const char *forms) {
    static int count=argc;
    ui.app=std::make_unique<QApplication>(count,argv);
    std::atexit([]{ui.finish();});
    ui.options=ui.app->arguments().mid(1);
    for(auto item:QJsonDocument::fromJson(forms).array()) {
        auto f=item.toObject();
        auto window=f["名称"].toString();
        auto w=new QWidget;
        w->setObjectName(window);
        w->setWindowTitle(f["标题"].toString());
        w->resize(qBound(1,f["宽度"].toInt(),16384),qBound(1,f["高度"].toInt()-26,16384));
        ui.forms[window]=w;
        ui.items[window]=w;
        if(ui.start.isEmpty() || window=="_启动窗口") ui.start=window;
        auto entries=f["组件"].toArray();
        e::Hierarchy hierarchy(entries);
        for(int i:hierarchy.order) {
            auto v=entries.at(i);
            auto c=v.toObject();
            auto kind=c["类型"].toString();
            auto title=c["标题"].toString();
            auto name=window+"."+c["名称"].toString();
            QWidget *parent=w;
            QPoint shift;
            auto node=hierarchy.nodes[i];
            if(node.parent>=0) {
                auto other=entries.at(node.parent).toObject();
                auto target=ui.get(window+"."+other["名称"].toString());
                if(auto box=qobject_cast<QWidget*>(target)) parent=box;
                if(auto tabs=qobject_cast<QTabWidget*>(target)) {
                    if(auto page=tabs->widget(node.page)) {
                        parent=page;
                        shift={2,tabs->tabBar()->sizeHint().height()};
                    }
                }
            }
            QWidget *control=nullptr;
            if(kind=="按钮" || kind=="图形按钮") {
                auto button=new QPushButton(title,w);
                QPixmap pic;
                if(pic.loadFromData(QByteArray::fromBase64(c["图像"].toString().toLatin1()))) {
                    button->setIcon(pic);
                    button->setIconSize(pic.size());
                    if(kind=="图形按钮") button->setFlat(true);
                }
                control=button;
            } else if(kind=="选择夹" || kind=="高级选择夹") {
                auto tabs=new QTabWidget(w);
                for(auto label:c["页标题"].toArray()) tabs->addTab(new QWidget(tabs),label.toString());
                int count=1;
                for(auto child:c["子组件编号"].toArray()) if(child.toDouble()==0) ++count;
                while(tabs->count()<count) tabs->addTab(new QWidget(tabs),"子夹"+QString::number(tabs->count()+1));
                tabs->setCurrentIndex(c["现行子夹"].toInt());
                control=tabs;
            }
            else if(kind=="标签") {
                auto label=new QLabel(title,w);
                label->setTextFormat(Qt::PlainText);
                label->setWordWrap(true);
                control=label;
            } else if(kind=="编辑框" && !c["是否允许多行"].toBool(c["多行"].toBool())) {
                auto edit=new QLineEdit(c["内容"].toString(),w);
                if(c["最大允许长度"].toInt()>0) edit->setMaxLength(c["最大允许长度"].toInt());
                control=edit;
            }
            else if(kind=="选择框") control=new QCheckBox(title,w);
            else if(kind=="单选框") control=new QRadioButton(title,w);
            else if(kind=="分组框") control=new QGroupBox(title,w);
            else if(kind=="进度条") control=new QProgressBar(w);
            else if(kind=="滑块条") control=new QSlider(Qt::Horizontal,w);
            else if(kind=="横向滚动条" || kind=="纵向滚动条")
                control=new QScrollBar(kind=="横向滚动条"?Qt::Horizontal:Qt::Vertical,w);
            else if(kind=="画板") control=new Canvas(w);
            else if(kind=="颜色选择器") {
                auto button=new ColorButton(w);
                button->set(c["颜色"].toInt());
                control=button;
            } else if(kind=="编辑框") control=new QPlainTextEdit(c["内容"].toString(),w);
            else if(kind=="图片框") {
                auto label=new QLabel(w);
                QPixmap pixmap;
                pixmap.loadFromData(QByteArray::fromBase64(c["图像"].toString().toLatin1()));
                label->setPixmap(pixmap);control=label;
            } else if(kind=="时钟") {
                auto timer=new QTimer(w);
                timer->setObjectName(c["名称"].toString());
                if(c["时钟周期"].toInt()>0) timer->start(c["时钟周期"].toInt());
                ui.items[name]=timer;
                continue;
            } else control=makeDateControl(kind,c,w);
            if(!control) control=makeExtraControl(kind,c,w);
            if(!control) control=makeListControl(kind,c,w);
            if(!control) control=makeItems(kind,c,w);
            if(!control) error("未知组件类型 "+kind);
            if(parent!=w) control->setParent(parent);
            control->setObjectName(c["名称"].toString());
            control->setGeometry(c["左边"].toInt()-shift.x(),c["顶边"].toInt()-shift.y(),
                                 qBound(1,c["宽度"].toInt(),16384),qBound(1,c["高度"].toInt(),16384));
            control->setProperty("tag",c["标记"].toString());
            if(auto canvas=dynamic_cast<Canvas*>(control)) {
                canvas->brush=c["刷子颜色"].toInt(0xffffff);
                canvas->bg=c["画板背景色"].toInt(0xffffff);
                canvas->fg=c["文本颜色"].toInt(0);
                canvas->pen=c["画笔颜色"].toInt(0);
            }
            control->setHidden(!c["可视"].toBool(true));
            control->setDisabled(c["禁止"].toBool(false));
            if(auto b=qobject_cast<QAbstractButton*>(control)) b->setChecked(c["选中"].toBool(false));
            ui.items[name]=control;
        }
    }
}
Object *e_get_bytes(const char *target,const char *key) {
    return new Text(readItemBytes(ui.get(QString::fromUtf8(target)),QString::fromUtf8(key)));
}
void e_put_bytes(const char *target,const char *key,Object *value) {
    writeItemBytes(ui.get(QString::fromUtf8(target)),QString::fromUtf8(key),bytes(value));
}
Object *e_get(const char *name,const char *key) {
    return text(ui.read(QString::fromUtf8(name),QString::fromUtf8(key)));
}
void e_put(const char *name,const char *key,Object *value) {
    ui.write(QString::fromUtf8(name),QString::fromUtf8(key),str(value));
}
void e_bind(const char *target,const char *event,EventHandler handler) {
    auto func=[handler]{handler(nullptr);};
    auto name=QString::fromUtf8(target),evt=QString::fromUtf8(event);
    auto obj=ui.get(name);
    if(bindDateControl(obj,evt,handler)) return;
    if(bindExtraControl(obj,evt,handler)) return;
    if(bindListControl(obj,evt,handler)) return;
    if(bindItems(obj,evt,handler)) return;
    if(auto button=dynamic_cast<ColorButton*>(obj);button && evt=="颜色被改变") {button->changed=func;return;}
    if(evt=="创建完毕") {ui.loaded.append({name,func});return;}
    if(evt=="将被销毁" && !qobject_cast<QWidget*>(obj)) {QObject::connect(ui.app.get(),&QCoreApplication::aboutToQuit,func);return;}
    if(evt=="周期事件") {
        if(auto x=qobject_cast<QTimer*>(obj)) {QObject::connect(x,&QTimer::timeout,func);return;}
    }
    if(auto b=qobject_cast<QAbstractButton*>(obj)) {
        if(evt=="被单击") {QObject::connect(b,&QAbstractButton::clicked,func);return;}
        if(evt=="选中状态被改变") {QObject::connect(b,&QAbstractButton::toggled,func);return;}
    }
    if(evt=="内容被改变") {
        if(auto e=qobject_cast<QLineEdit*>(obj)) {QObject::connect(e,&QLineEdit::textChanged,func);return;}
        if(auto e=qobject_cast<QPlainTextEdit*>(obj)) {QObject::connect(e,&QPlainTextEdit::textChanged,func);return;}
        if(auto e=qobject_cast<QComboBox*>(obj)) {QObject::connect(e,&QComboBox::editTextChanged,func);return;}
    }
    if(evt=="位置被改变") {
        if(auto x=qobject_cast<QAbstractSlider*>(obj)) {QObject::connect(x,&QAbstractSlider::valueChanged,func);return;}
    }
    if(evt=="子夹被改变") {
        if(auto x=qobject_cast<QTabWidget*>(obj)) {QObject::connect(x,&QTabWidget::currentChanged,func);return;}
    }
    static const QStringList events=QString("鼠标左键被按下 鼠标左键被放开 被双击 鼠标右键被按下 鼠标右键被放开 鼠标位置被移动 获得焦点 失去焦点 按下某键 放开某键 字符输入 滚轮被滚动 被显示 被隐藏 位置被改变 尺寸被改变 被激活 被取消激活 首次激活 空闲 可否被关闭 窗口可否被关闭 将被销毁 绘画 被单击").split(' ');
    if(auto w=qobject_cast<QWidget*>(obj);w && events.contains(evt)) {
        auto &filter=ui.events[obj];
        if(!filter) filter=new Events(w);
        filter->bind(evt,handler);
        return;
    }
    error("无法绑定事件 "+name+"."+evt);
}
void e_draw(const char *target,i32 ellipse,i32 x,i32 y,i32 right,i32 bottom) {
    auto canvas=dynamic_cast<Canvas*>(ui.get(QString::fromUtf8(target)));
    if(!canvas) error("该方法需要画板");
    canvas->prepare();
    QPainter p(&canvas->pixels);
    p.setPen(QPen(color(canvas->pen),canvas->penWidth));p.setBrush(color(canvas->brush));
    QRect rect(QPoint(x,y),QPoint(right,bottom));
    if(ellipse) p.drawEllipse(rect);else p.drawRect(rect);
    if(!canvas->property("drawing").toBool()) canvas->viewport()->update();
}
void e_draw_text(const char *target,i32 x,i32 y,Object *arg) {
    auto canvas=dynamic_cast<Canvas*>(ui.get(QString::fromUtf8(target)));
    if(!canvas) error("定位写出需要画板");
    canvas->prepare();
    QPainter p(&canvas->pixels);
    p.setPen(color(canvas->fg));
    p.drawText(x,y+p.fontMetrics().ascent(),str(arg));
    canvas->transcript+=str(arg);
    if(!canvas->property("drawing").toBool()) canvas->viewport()->update();
}
i32 e_list(const char *name,i32 op,i32 index,Object *value,i32 number) {
    return listCommand(ui.get(QString::fromUtf8(name)),op,index,str(value),number).toInt();
}
Object *e_list_text(const char *name,i32 index) {
    return text(listCommand(ui.get(QString::fromUtf8(name)),239,index,{},0).toString());
}
static Object *rowIndices(const QVariantList &rows) {
    auto array=new Array(false);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for(int i=0;i<rows.size();++i) array->data[i].value=rows.at(i).toInt();
    return array;
}
Object *e_list_selection(const char *name) {
    return rowIndices(listCommand(ui.get(QString::fromUtf8(name)),254,0,{},0).toList());
}
static QVariant callItem(const char *target,i32 op,i32 tags,const i32 *numbers,Object *const *refs) {
    QVariantList args;
    for(int i=0;tags && i<7;++i,tags>>=2) {
        switch(tags&3) {
        case 0:args<<QVariant{};break;
        case 1:args<<numbers[i];break;
        case 2:args<<str(refs[i]);break;
        case 3:{
            auto a=dynamic_cast<Array*>(refs[i]);
            if(!a || a->dims.size()!=1) error("加入树型框项目需要一维数组");
            QVariantList values;
            values.reserve(int(a->data.size()));
            for(auto &item:a->data) {
                if(a->managed) values<<str(item.object);
                else values<<i32(item.value);
            }
            args<<QVariant(values);
            break;
        }
        }
    }
    return itemCommand(ui.get(QString::fromUtf8(target)),op,args);
}
i32 e_item_number(const char *target,i32 op,i32 tags,const i32 *numbers,Object *const *refs) {
    return callItem(target,op,tags,numbers,refs).toInt();
}
Object *e_item_object(const char *target,i32 op,i32 tags,const i32 *numbers,Object *const *refs) {
    auto value=callItem(target,op,tags,numbers,refs);
    return op==58?rowIndices(value.toList()):text(value.toString());
}
Object *e_status_cmd(const char *target,i32 op,i32 index,Object *value,i32 width,Object *tip,i32 icon,i32 style) {
    return text(statusCommand(ui.get(QString::fromUtf8(target)),op,index,str(value),width,str(tip),icon,style));
}
i32 e_calendar_cmd(const char *target,i32 command,i32 year,i32 month,i32 day,i32 extra) {
    return changeDate(ui.get(QString::fromUtf8(target)),command,year,month,day,extra);
}
void e_command(const char *target,const char *cmd,Object *arg) {
    auto obj=ui.get(QString::fromUtf8(target));
    auto name=QString::fromUtf8(cmd);
    if(name=="销毁" || name=="关闭") {
        if(auto w=qobject_cast<QWidget*>(obj)) return void(w->close());
    }
    if(name=="获取焦点") if(auto w=qobject_cast<QWidget*>(obj)) return w->setFocus();
    if(name=="刷新显示") if(auto w=qobject_cast<QWidget*>(obj)) return w->repaint();
    if(name=="调整层次") if(auto w=qobject_cast<QWidget*>(obj)) return str(arg).toInt()==2?w->lower():w->raise();
    if(auto edit=qobject_cast<QPlainTextEdit*>(obj)) {
        if(auto canvas=dynamic_cast<Canvas*>(edit)) {
            if(name=="写文本行" && !canvas->pixels.isNull()) {canvas->transcript+=str(arg)+"\n";return;}
            canvas->pixels={};canvas->transcript.clear();canvas->viewport()->update();
        }
        if(name=="滚动写行" || name=="写文本行") return edit->appendPlainText(str(arg));
        if(name=="清除") return edit->clear();
        if(name=="加入文本" || name=="写出" || name=="滚动写出") return edit->insertPlainText(str(arg));
    }
    if(auto edit=qobject_cast<QLineEdit*>(obj)) {
        if(name=="加入文本") return edit->setText(edit->text()+str(arg));
        if(name=="清除") return edit->clear();
    }
    if(auto x=qobject_cast<QComboBox*>(obj)) {
        if(name=="加入项目") return x->addItem(str(arg));
        if(name=="清空") return x->clear();
    }
    if(auto x=qobject_cast<QListWidget*>(obj)) {
        if(name=="加入项目") return x->addItem(str(arg));
        if(name=="清空") return x->clear();
    }
    error("未实现的组件方法 "+name);
}
Object *e_input(Object *hint,Object *title,Object *initial,i32 mode) {
    if(!ui.app) return nullptr;
    if(ui.options.contains("--ecc-test")) {
        for(const auto &s:ui.options) if(s.startsWith("--input=")) return text(s.mid(8));
        return nullptr;
    }
    QInputDialog d(ui.forms.value(ui.start));
    d.setWindowTitle(str(title));d.setLabelText(str(hint));
    d.setOkButtonText("确认输入");d.setCancelButtonText("取消");
    if(mode==2) {d.setIntRange(INT_MIN,INT_MAX);d.setIntValue(str(initial).toInt());}
    else if(mode==3) {d.setDoubleRange(-1.e30,1.e30);d.setDoubleDecimals(8);d.setDoubleValue(str(initial).toDouble());}
    else {d.setTextValue(str(initial));if(mode==4) d.setTextEchoMode(QLineEdit::Password);}
    if(!d.exec()) return nullptr;
    if(mode==2) return text(QString::number(d.intValue()));
    if(mode==3) return text(QString::number(d.doubleValue(),'g',15));
    return text(d.textValue());
}
i32 e_message(Object *message,i32 buttons,Object *title) {
    if(!ui.app || ui.options.contains("--ecc-test")) {
        e_print(message,1);
        return 1;
    }
    auto buttonsMask=(buttons&15)==1?QMessageBox::Ok|QMessageBox::Cancel:
                      (buttons&15)==4?QMessageBox::Yes|QMessageBox::No:QMessageBox::Ok;
    auto result=QMessageBox::information(ui.forms.value(ui.start),str(title),str(message),buttonsMask);
    return result==QMessageBox::Ok?1:result==QMessageBox::Cancel?2:result==QMessageBox::Yes?6:7;
}
i32 e_ui_run() {
    struct Cleanup {~Cleanup(){ui.finish();}} cleanup;
    if(ui.start.isEmpty()) return 0;
    ui.forms[ui.start]->show();
    for(auto &handler:ui.loaded) if(handler.first==ui.start) handler.second();
    if(ui.options.contains("--ecc-test")) {
        for(auto &arg:ui.options) {
            auto target=arg.section('=',1,1);
            if(!ui.forms.contains(target.section('.',0,0))) target=ui.start+"."+target;
            if(arg.startsWith("--click=")) {
                auto b=qobject_cast<QAbstractButton*>(ui.get(target));
                if(!b) error("无法单击 "+target);
                b->click();
            } else if(arg.startsWith("--tool=")) {
                auto toolbar=qobject_cast<QToolBar*>(ui.get(target.section(',',0,0)));
                auto action=toolbar?toolbar->actions().value(target.section(',',1,1).toInt()):nullptr;
                if(!action) error("工具条按钮索引超出范围");
                if(action->isEnabled() && action->isVisible()) action->trigger();
            } else if(arg.startsWith("--mouse=")) {
                auto w=qobject_cast<QWidget*>(ui.get(target.section(',',0,0)));
                if(!w) error("非窗口组件不能接收鼠标事件");
                QPointF pos(target.section(',',1,1).toInt(),target.section(',',2,2).toInt());
                QMouseEvent down(QEvent::MouseButtonPress,pos,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QMouseEvent up(QEvent::MouseButtonRelease,pos,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                QCoreApplication::sendEvent(w,&down);
                QCoreApplication::sendEvent(w,&up);
            } else if(arg.startsWith("--pixel=")) {
                auto canvas=dynamic_cast<Canvas*>(ui.get(target.section(',',0,0)));
                QPoint point(target.section(',',1,1).toInt(),target.section(',',2,2).toInt());
                if(!canvas || !canvas->pixels.rect().contains(point)) error("画板坐标无效");
                std::printf("%d\n",colorValue(canvas->pixels.pixelColor(point)));
            } else if(arg.startsWith("--read=")) {
                auto s=ui.read(target.section('.',0,-2),target.section('.',-1));
                std::puts(s.toUtf8().constData());
            } else if(arg.startsWith("--set=")) {
                ui.write(target.section('.',0,-2),target.section('.',-1),arg.section('=',2));
            }
        }
        return 0;
    }
    return ui.app->exec();
}
} // extern "C"
