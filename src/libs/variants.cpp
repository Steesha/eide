#include "variant.hpp"
#include "../rt_array.hpp"
#include <cmath>

using namespace e;
using namespace e::rt;
namespace {
// Public type IDs are the 变体类型 enum. 创建数组 uses a different table
// retaining the original numeric width for conversion on later writes.
enum Kind {Empty=0,Numeric=1,String=2,Logical=3,Calendar=4,EmptyObject=5,
           NumericList=7,StringList,LogicalList,CalendarList,ObjectList,VariantList=13};
enum Element {Scalar=0,Octet,Int16,Int32,Single,Double,Chars,Truth,Day,Dispatch,Any,Int64};
constexpr double earliest=-657434.; // 100年1月1日
constexpr int maxDepth=48;

struct Value {
    Kind kind=Empty;
    Element element=Scalar;
    int depth=0;
    QVariant scalar;
    QByteArray octets;
    QVector<Value> members;
    Value()=default;
    Value(Kind type,QVariant data):kind(type),scalar(std::move(data)) {}
    int count() const {
        if(element==Scalar) return -1;
        return element==Octet?octets.size():members.size();
    }
    Value at(int index,bool indexed) const {
        if(!indexed || element==Scalar) return *this;
        if(index<1 || index>count()) return {};
        if(element==Octet) return {Numeric,int(uchar(octets.at(index-1)))};
        return members.at(index-1);
    }
    bool numeric(double &out) const {
        switch(kind) {
        case Empty:out=0;return true;
        case Logical:out=scalar.toBool()?-1:0;return true;
        case Calendar:
        case Numeric:out=scalar.toDouble();return std::isfinite(out);
        case String: {
            bool ok=false;
            out=QLocale::c().toDouble(scalar.toString().trimmed(),&ok);
            return ok && std::isfinite(out);
        }
        default:return false;
        }
    }
    bool logical(bool &out) const {
        if(kind==String) {
            const auto s=scalar.toString().trimmed();
            if(!s.compare("true",Qt::CaseInsensitive)) {out=true;return true;}
            if(!s.compare("false",Qt::CaseInsensitive)) {out=false;return true;}
        }
        double d;
        if(!numeric(d)) return false;
        out=d!=0;
        return true;
    }
    bool date(double &out) const {
        if(kind!=String) return numeric(out) && out>=earliest && out<2958466.;
        auto s=scalar.toString().trimmed();
        const auto dt=parseDate(s);
        if(dt.isValid()) {
            out=serial(dt.date(),dt.time());
            return out>=earliest;
        }
        // The original automation conversion accepts both 1:25 and 1.25.
        s.replace('.',':');
        auto time=QTime::fromString(s,"H:m:s");
        if(!time.isValid()) time=QTime::fromString(s,"H:m");
        if(!time.isValid()) return false;
        out=time.msecsSinceStartOfDay()/86400000.;
        return true;
    }
    QString string() const {
        switch(kind) {
        case String:return scalar.toString();
        case Logical:return scalar.toBool()?"-1":"0";
        case Numeric:
            if(scalar.type()==QVariant::LongLong) return QString::number(scalar.toLongLong());
            return QString::number(scalar.toDouble(),'G',scalar.userType()==QMetaType::Float?7:15);
        case Calendar: {
            const auto d=civil(scalar.toDouble());
            if(!d.isValid()) return {};
            const auto t=d.time().toString("H:mm:ss");
            if(d.date()==QDate(1899,12,30)) return t;
            auto value=QString::number(d.date().year())+d.date().toString("/M/d");
            if(d.time()!=QTime(0,0)) value+=" "+t;
            return value;
        }
        default:return {};
        }
    }
    QByteArray binary() const {
        if(element==Octet) return octets;
        if(kind!=String) return {};
        const auto s=scalar.toString();
        if(s.isEmpty() || s.size()>std::numeric_limits<int>::max()/2) return {};
        QByteArray data(s.size()*2,Qt::Uninitialized);
        qToLittleEndian<quint16>(s.utf16(),s.size(),data.data());
        return data;
    }

    bool resize(Element type,int count) {
        if(count<0 || count>32000000 || (type!=Octet &&
           quint64(count)*sizeof(Value)>256*1024*1024)) return false;
        element=type;
        depth=1;
        Value item;
        switch(element) {
        case Octet:kind=NumericList;octets=QByteArray(count,'\0');return true;
        case Int16:case Int32:case Single:case Double:case Int64:kind=NumericList;item={Numeric,0};break;
        case Chars:kind=StringList;item={String,QString()};break;
        case Truth:kind=LogicalList;item={Logical,false};break;
        case Day:kind=CalendarList;item={Calendar,0.};break;
        case Dispatch:kind=ObjectList;item={EmptyObject,{}};break;
        case Any:kind=VariantList;break;
        default:return false;
        }
        members.fill(item,count);
        return true;
    }
    bool put(int index,const Value &value) {
        if(index<1 || index>count() || value.depth>=maxDepth) return false;
        const int slot=index-1;
        if(element==Any) {
            depth=qMax(depth,1+value.depth);
            members[slot]=value;
            return true;
        }
        if(value.element!=Scalar) return false;
        double n=0;
        bool b=false;
        switch(element) {
        case Chars:
            if(value.kind==EmptyObject) return false;
            members[slot]={String,value.string()};return true;
        case Truth:
            if(!value.logical(b)) return false;
            members[slot]={Logical,b};return true;
        case Day:
            if(!value.date(n)) return false;
            members[slot]={Calendar,n};return true;
        case Dispatch:return value.kind==EmptyObject;
        case Int64:
            if(value.scalar.type()==QVariant::LongLong) {members[slot]=value;return true;}
            break;
        default:break;
        }
        if(!value.numeric(n)) return false;
        if(element==Single) {
            if(std::abs(n)>std::numeric_limits<float>::max()) return false;
            members[slot]={Numeric,QVariant::fromValue(float(n))};return true;
        }
        if(element==Double) {members[slot]={Numeric,n};return true;}
        // Round half to even without depending on the process rounding mode.
        const double lower=std::floor(n),fraction=n-lower;
        n=lower+(fraction>.5 || (fraction==.5 && std::fmod(lower,2.)!=0));
        if(element==Octet) {
            if(value.kind==Logical) n=value.scalar.toBool()?255:0;
            if(n<0 || n>255) return false;
            octets[slot]=char(int(n));return true;
        }
        if((element==Int16 && (n<-32768 || n>32767)) ||
           (element==Int32 && (n<-2147483648. || n>2147483647.)) ||
           !(n>=-0x1p63 && n<0x1p63)) return false;
        members[slot]={Numeric,qlonglong(n)};
        return true;
    }
};

struct Variant final:NativeObject {
    Value value;
    explicit Variant(Value v={Numeric,0}):value(std::move(v)) {}
    Variant *clone() const override {return new Variant(value);}
};

bool readScalar(const void *slot,i32 tag,Value &out) {
    if(tag==ir::Native) {
        auto *v=dynamic_cast<Variant *>(loadValue<Object *>(slot));
        if(!v) return false;
        out=v->value;
        return true;
    }
    if(tag==ir::Date) {
        const double d=loadValue<double>(slot);
        if(!(d>=earliest && d<2958466.)) return false;
        out={Calendar,d};
        return true;
    }
    const auto item=typedValue(slot,tag);
    switch(item.userType()) {
    case QMetaType::QByteArray:
        out.kind=NumericList;out.element=Octet;out.octets=item.toByteArray();out.depth=1;
        return true;
    case QMetaType::QString:out={String,item};return true;
    case QMetaType::Bool:out={Logical,item};return true;
    case QMetaType::QDateTime: {
        const auto d=item.toDateTime();
        if(!d.isValid()) return false;
        out={Calendar,serial(d.date(),d.time())};
        return true;
    }
    case QMetaType::UChar:case QMetaType::Short:case QMetaType::Int:
    case QMetaType::LongLong:case QMetaType::UInt:case QMetaType::Float:case QMetaType::Double:
        out={Numeric,item};return true;
    default:return false;
    }
}
bool read(const void *slot,i32 tag,Value &out) {
    if(tag<256) return readScalar(slot,tag,out);
    auto *list=loadValue<Array *>(slot);
    if(!list || list->dims.size()!=1) return false;
    const int type=tag-256;
    Element storage;
    switch(type) {
    case ir::Byte:storage=Octet;break;
    case ir::Short:storage=Int16;break;
    case ir::Int:storage=Int32;break;
    case ir::Long:storage=Int64;break;
    case ir::Float:storage=Single;break;
    case ir::Real:storage=Double;break;
    case ir::Text:storage=Chars;break;
    case ir::Bool:storage=Truth;break;
    case ir::Date:storage=Day;break;
    case ir::Native:storage=Any;break;
    default:return false;
    }
    if(!out.resize(storage,int(list->data.size()))) return false;
    for(int i=0;i<out.count();++i) {
        Value item;
        if(!readScalar(&list->data[size_t(i)],type,item) || !out.put(i+1,item)) return false;
    }
    return true;
}
} // namespace

extern "C" {
Object *e_variant_new() {return new Variant;}
void e_variant_copy(Variant *dst,Variant *src) {dst->value=src->value;}
void e_variant_clear(Variant *self) {self->value={};}
i32 e_variant_type(Variant *self) {return self->value.kind;}
i32 e_variant_count(Variant *self) {return self->value.count();}
Object *e_variant_text(Variant *self,i32 index,i32 present) {
    return text(self->value.at(index,present).string());
}
double e_variant_number(Variant *self,i32 index,i32 present) {
    double value=0;
    return self->value.at(index,present).numeric(value)?value:0;
}
i32 e_variant_bool(Variant *self,i32 index,i32 present) {
    bool value=false;
    return self->value.at(index,present).logical(value) && value;
}
double e_variant_date(Variant *self,i32 index,i32 present) {
    auto &v=self->value;
    if(present && v.element!=Scalar && (index<1 || index>v.count())) return earliest;
    double value=0;
    return v.at(index,present).date(value)?value:earliest;
}
Object *e_variant_get(Variant *self,i32 index,i32 present) {
    return new Variant(self->value.at(index,present));
}
i32 e_variant_set(Variant *self,const void *slot,i32 tag,i32 index,i32 present) {
    if(!slot) {
        if(!present) self->value={};
        return false;
    }
    if(present && (index<1 || index>self->value.count())) return false;
    Value value;
    if(!read(slot,tag,value)) return false;
    if(present) return self->value.put(index,value);
    self->value=std::move(value);
    return true;
}
i32 e_variant_array(Variant *self,i32 kind,i32 count) {
    Value value;
    if(kind<1 || kind>10 || !value.resize(Element(kind),count)) return false;
    self->value=std::move(value);
    return true;
}
i32 e_variant_reset(Variant *self,i32 kind) {
    switch(kind) {
    case Numeric:self->value={Numeric,0};return true;
    case String:self->value={String,QString()};return true;
    case Logical:self->value={Logical,false};return true;
    case Calendar:self->value={Calendar,0.};return true;
    default:self->value={};return kind==Empty;
    }
}
Object *e_variant_binary(Variant *self,i32 index,i32 present) {
    return new Text(self->value.at(index,present).binary());
}
}
