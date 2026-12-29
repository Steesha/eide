#include "../rt_array.hpp"
#include "variant.hpp"
#include <QtEndian>
#include <limits>

using namespace e::rt;
namespace {
namespace type=e::ir;
constexpr i32 maximumSize=std::numeric_limits<i32>::max();

// All positions, even in RapidString, address the original ANSI bytes.
// A reverse search includes only matches ending at or before its start.
i32 position(i32 index,i32 size) {
    if(index<0) return size+index;
    return index?index-1:0;
}
void changeCase(QByteArray &data,i32 first,i32 count,bool upper) {
    const i32 end=first+count;
    auto p=data.data();
    for(int i=0;i<end;) {
        auto ch=uchar(p[i]);
        // GB18030 trail bytes can themselves look like Latin letters.
        if(ch>=0x81 && ch<=0xfe && i+1<data.size()) {
            i+=p[i+1]>='0' && p[i+1]<='9'?4:2;
            continue;
        }
        if(i>=first) {
            if(upper && ch>='a' && ch<='z') p[i]=char(ch-32);
            if(!upper && ch>='A' && ch<='Z') p[i]=char(ch+32);
        }
        ++i;
    }
}
QByteArray folded(QByteArray value) {
    changeCase(value,0,value.size(),false);
    return value;
}
template<class T> QByteArray littleEndian(T bits) {
    bits=qToLittleEndian(bits);
    return QByteArray(reinterpret_cast<const char*>(&bits),sizeof(bits));
}
QByteArray rawValue(const void *slot,i32 tag) {
    if(!slot) return {};
    switch(tag) {
    case type::Byte:return QByteArray(1,char(loadValue<quint8>(slot)));
    case type::Short:return littleEndian(loadValue<quint16>(slot));
    case type::Int:
    case type::Float:return littleEndian(loadValue<quint32>(slot));
    case type::Long:
    case type::Real:
    case type::Date:return littleEndian(loadValue<quint64>(slot));
    case type::Bool:return littleEndian(quint32(loadValue<quint8>(slot)!=0));
    case type::Text:return ansiBytes(loadValue<Object*>(slot)).append(char(0));
    case type::Binary:return bytes(loadValue<Object*>(slot));
    default:return {};
    }
}
QByteArray stringValue(const void *slot,i32 tag) {
    switch(tag) {
    case type::Byte:return QByteArray::number(loadValue<quint8>(slot));
    case type::Short:return QByteArray::number(loadValue<qint16>(slot));
    case type::Int:return QByteArray::number(loadValue<i32>(slot));
    case type::Long:return QByteArray::number(qlonglong(loadValue<i64>(slot)));
    case type::Float:return QByteArray::number(loadValue<float>(slot),'g',7);
    case type::Real:return QByteArray::number(loadValue<double>(slot),'g',15);
    case type::Bool:return ansi(loadValue<quint8>(slot)?"真":"假");
    case type::Date:return ansi(dateText(civil(loadValue<double>(slot))));
    case type::Text:return ansiBytes(loadValue<Object*>(slot));
    case type::Binary:return bytes(loadValue<Object*>(slot));
    default:return {};
    }
}

struct Rapid: NativeObject {
    QByteArray data;
    bool isText;
    i32 minimum=10240,maximum=maximumSize,growth=10240;
    explicit Rapid(bool isText):isText(isText){}
    Rapid *clone() const override {return new Rapid(*this);}
    Object *value(const QByteArray &part) const {
        if(!isText) return new Text(part);
        auto end=part.indexOf(char(0));
        return fromAnsi(end<0?part:part.left(end));
    }
    // Changing the memory settings does not revoke previously reserved
    // capacity. The new maximum applies the next time the buffer must grow.
    i32 limit() const {return qMax(maximum,data.capacity());}
    bool prepare(i64 size) {
        if(size<0 || size>limit()) return false;
        if(size>data.capacity()) {
            const i64 target=qMin<i64>(maximum,qMax<i64>(minimum,size+growth));
            data.reserve(int(target));
        }
        return true;
    }
    bool splice(i32 at,i32 count,const QByteArray &part) {
        if(at<0 || at>data.size() || count<0) return false;
        count=qMin(count,data.size()-at);
        if(!prepare(i64(data.size())-count+part.size())) return false;
        data.replace(at,count,part);
        return true;
    }
    bool series(i32 at,bool reset,i32 count,const void *const *slots,const i32 *tags) {
        if(at<0 || at>data.size()) return false;
        // Build the new segment before touching the object, since a later
        // argument can be invalid or exceed the configured memory limit.
        QByteArray part;
        auto available=limit()-(reset?0:data.size());
        auto add=[&](const QByteArray &item) {
            if(item.size()>available-part.size()) return false;
            part.append(item);
            return true;
        };
        auto scalar=[&](const void *slot,i32 tag) {
            return add(isText?stringValue(slot,tag):rawValue(slot,tag));
        };
        for(i32 i=0;i<count;++i) {
            auto tag=tags[i];
            if(tag>=256) {
                auto array=loadValue<Array*>(slots[i]);
                if(array) for(const auto &item:array->data) if(!scalar(&item,tag-256)) return false;
            } else if(!scalar(slots[i],tag)) return false;
        }
        return splice(at,reset?data.size():0,part);
    }
    i32 find(const QByteArray &pattern,i32 start,bool reverse,bool sensitive=true) const {
        auto at=position(start,data.size());
        if(pattern.isEmpty() || at<0 || at>=data.size()) return -1;
        if(reverse && (at-=pattern.size()-1)<0) return -1;
        auto haystack=sensitive?data:folded(data);
        auto needle=sensitive?pattern:folded(pattern);
        auto found=reverse?haystack.lastIndexOf(needle,at):haystack.indexOf(needle,at);
        return found<0?-1:found+1;
    }
    i32 substitute(const QByteArray &from,const QByteArray &to,i32 start,i32 maxCount,bool sensitive=true) {
        auto pos=position(start,data.size());
        if(from.isEmpty() || pos<0 || pos>=data.size() || maxCount==0) return 0;
        const auto source=sensitive?data:folded(data);
        const auto pattern=sensitive?from:folded(from);
        QByteArray output;
        i32 cursor=0,total=0;
        while(maxCount<0 || total<maxCount) {
            auto next=source.indexOf(pattern,pos);
            if(next<0) break;
            if(i64(output.size())+next-cursor+to.size()>limit()) return 0;
            output.append(data.constData()+cursor,next-cursor);
            output.append(to);
            cursor=pos=next+pattern.size();
            ++total;
        }
        if(total && i64(output.size())+data.size()-cursor<=limit()) {
            output.append(data.constData()+cursor,data.size()-cursor);
            data=std::move(output);
            return total;
        }
        return 0;
    }
    i32 changeLetters(i32 start,i32 count,bool upper) {
        auto at=position(start,data.size());
        if(at<0 || at>=data.size() || count< -1) return 0;
        changeCase(data,at,count<0?data.size()-at:qMin(count,data.size()-at),upper);
        return 1;
    }
    i32 changeWidth(bool full) {
        auto s=decode(data);
        for(auto &ch:s) {
            auto code=ch.unicode();
            if(full && code>=33 && code<=126) ch=QChar(code+0xfee0);
            else if(full && code==32) ch=QChar(0x3000);
            else if(!full && code>=0xff01 && code<=0xff5e) ch=QChar(code-0xfee0);
            else if(!full && code==0x3000) ch=' ';
        }
        return splice(0,data.size(),ansi(s));
    }
    i32 trim(bool left,bool right) {
        auto s=decode(data);
        auto space=[](QChar c){return c==' ' || c.unicode()==0x3000;};
        i32 first=0,last=s.size();
        if(left) while(first<last && space(s.at(first))) ++first;
        if(right) while(first<last && space(s.at(last-1))) --last;
        return splice(0,data.size(),ansi(s.mid(first,last-first)));
    }
};
} // namespace

extern "C" {
Object *e_rapid_string_new() {return new Rapid(true);}
Object *e_rapid_binary_new() {return new Rapid(false);}
i32 e_rapid_length(Rapid *r) {return r->data.size();}
Object *e_rapid_slice(Rapid *r,i32 start,i32 count) {
    auto at=position(start,r->data.size());
    if(at<0 || at>=r->data.size() || count<=0) return r->value({});
    return r->value(r->data.mid(at,qMin(count,r->data.size()-at)));
}
i32 e_rapid_set(Rapid *r,i32 count,const void *const *slots,const i32 *tags) {
    return r->series(0,true,count,slots,tags);
}
i32 e_rapid_clear(Rapid *r) {r->data.resize(0);return 1;}
i32 e_rapid_append(Rapid *r,i32 count,const void *const *slots,const i32 *tags) {
    return r->series(r->data.size(),false,count,slots,tags);
}
i32 e_rapid_insert(Rapid *r,i32 index,i32 count,const void *const *slots,const i32 *tags) {
    return r->series(position(index,r->data.size()),false,count,slots,tags);
}
i32 e_rapid_delete(Rapid *r,i32 start,i32 count) {
    auto at=position(start,r->data.size());
    if(r->isText && count==-1) count=r->data.size();
    return at<r->data.size() && r->splice(at,count,{});
}
quint8 e_rapid_byte(Rapid *r,i32 index) {
    auto at=position(index,r->data.size());
    if(at<0 || at>=r->data.size()) error("快速字节集对象.取字节 位置索引越界");
    return quint8(r->data.at(at));
}
i32 e_rapid_find_text(Rapid *r,Object *pattern,i32 start,i32 sensitive) {
    return r->find(ansiBytes(pattern),start,false,sensitive);
}
i32 e_rapid_rfind_text(Rapid *r,Object *pattern,i32 start,i32 sensitive) {
    return r->find(ansiBytes(pattern),start,true,sensitive);
}
i32 e_rapid_find_bytes(Rapid *r,const void *slot,i32 tag,i32 start) {
    return r->find(rawValue(slot,tag),start,false);
}
i32 e_rapid_rfind_bytes(Rapid *r,const void *slot,i32 tag,i32 start) {
    return r->find(rawValue(slot,tag),start,true);
}
i32 e_rapid_replace_text(Rapid *r,i32 start,i32 count,Object *replacement) {
    return r->splice(position(start,r->data.size()),count,ansiBytes(replacement));
}
i32 e_rapid_replace_bytes(Rapid *r,i32 start,i32 count,const void *slot,i32 tag) {
    return r->splice(position(start,r->data.size()),count,rawValue(slot,tag));
}
i32 e_rapid_sub_text(Rapid *r,Object *from,Object *to,i32 start,i32 maximum,i32 sensitive) {
    return r->substitute(ansiBytes(from),ansiBytes(to),start,maximum,sensitive);
}
i32 e_rapid_sub_bytes(Rapid *r,const void *from,i32 sourceType,const void *to,i32 targetType,i32 start,i32 maximum) {
    return r->substitute(rawValue(from,sourceType),rawValue(to,targetType),start,maximum);
}
Object *e_rapid_split(Rapid *r,Object *separator,i32 supplied,i32 maximum) {
    auto sep=supplied?(r->isText?ansiBytes(separator):bytes(separator)):QByteArray(1,r->isText?',':char(0));
    auto out=new Array(true);
    i32 at=0;
    do {
        if(i32(out->data.size())==maximum) break;
        if(out->data.size()>=32000000) error("分割后数组成员过多");
        auto end=sep.isEmpty()?-1:r->data.indexOf(sep,at);
        out->data.emplace_back();
        out->data.back().object=r->value(r->data.mid(at,end<0?-1:end-at));
        if(end<0) break;
        at=end+sep.size();
    } while(at<r->data.size());
    out->dims.push_back(i32(out->data.size()));
    return out;
}
i32 e_rapid_upper(Rapid *r,i32 start,i32 count) {return r->changeLetters(start,count,true);}
i32 e_rapid_lower(Rapid *r,i32 start,i32 count) {return r->changeLetters(start,count,false);}
i32 e_rapid_full(Rapid *r) {return r->changeWidth(true);}
i32 e_rapid_half(Rapid *r) {return r->changeWidth(false);}
i32 e_rapid_trim_left(Rapid *r) {return r->trim(true,false);}
i32 e_rapid_trim_right(Rapid *r) {return r->trim(false,true);}
i32 e_rapid_trim(Rapid *r) {return r->trim(true,true);}
i32 e_rapid_trim_all(Rapid *r) {
    auto s=decode(r->data);
    s.remove(' ').remove(QChar(0x3000));
    return r->splice(0,r->data.size(),ansi(s));
}
i32 e_rapid_read(Rapid *r,Object *filename) {
    QFile file(str(filename));
    if(!file.open(QIODevice::ReadOnly) || file.size()>r->limit()) return 0;
    QByteArray contents;
    while(!file.atEnd()) {
        auto block=file.read(65536);
        if(file.error()!=QFileDevice::NoError || block.isEmpty() || block.size()>r->limit()-contents.size()) return 0;
        contents.append(block);
    }
    return r->splice(0,r->data.size(),contents);
}
i32 e_rapid_write(Rapid *r,Object *filename) {
    QSaveFile file(str(filename));
    return file.open(QIODevice::WriteOnly) && file.write(r->data)==r->data.size() && file.commit();
}
i32 e_rapid_limits(Rapid *r,i32 minimum,i32 setMin,i32 maximum,i32 setMax) {
    if(!setMin) minimum=r->minimum;
    if(!setMax) maximum=r->maximum;
    if(minimum<0 || maximum<minimum) return 0;
    r->minimum=minimum;
    r->maximum=maximum;
    return 1;
}
i32 e_rapid_growth(Rapid *r,i32 increment) {
    if(increment<0) return 0;
    r->growth=increment;
    return 1;
}
} // extern "C"
