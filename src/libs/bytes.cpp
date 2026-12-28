#include "../rt.hpp"
#include <QtEndian>
#include <cstring>

using namespace e::rt;
namespace {
int startAt(i32 pos) {return qMax(1,pos)-1;}
void nextIndex(i32 *out,qint64 next,int size) {
    if(out) *out=next>size?-1:i32(next);
}
} // namespace
extern "C" {
char *e_byte_slot(Object *o,i32 pos) {
    if(!o || pos<1 || pos>static_cast<Text*>(o)->data.size())
        error(QString("字节集下标 %1 越界，有效范围 1 到 %2").arg(pos).arg(bytes(o).size()));
    return static_cast<Text*>(o)->data.data()+pos-1;
}
Object *e_pack(i64 bits,i32 width) {
    quint64 value=qToLittleEndian(quint64(bits));
    return new Text(QByteArray(reinterpret_cast<const char*>(&value),width));
}
i64 e_unpack(Object *data,i32 width,i32 pos,i32 *index) {
    auto raw=bytes(data);
    nextIndex(index,qint64(pos)+width,raw.size());
    quint64 bits=0;
    if(pos>0 && pos<=raw.size())
        std::memcpy(&bits,raw.constData()+pos-1,qMin(width,raw.size()-pos+1));
    return i64(qFromLittleEndian(bits));
}
Object *e_unpack_string(Object *data,i32 pos,i32 *index) {
    auto raw=bytes(data);
    if(pos<1 || pos>raw.size()) {
        nextIndex(index,pos,raw.size());
        return nullptr;
    }
    auto end=raw.indexOf('\0',pos-1);
    if(end<0) end=raw.size();
    nextIndex(index,qint64(end)+2,raw.size());
    return text(decode(raw.mid(pos-1,end-pos+1)));
}
Object *e_byte_slice(Object *data,i32 pos,i32 length,i32 right) {
    auto raw=bytes(data);
    if(length<1) return nullptr;
    return new Text(right?raw.right(length):raw.mid(startAt(pos),length));
}
i32 e_byte_find(Object *data,Object *pattern,i32 pos,i32 backwards) {
    auto raw=bytes(data),find=bytes(pattern);
    if(find.isEmpty()) return -1;
    auto end=qMin(pos,raw.size());
    if(backwards && end<find.size()) return -1;
    auto index=backwards?raw.lastIndexOf(find,end-find.size()):raw.indexOf(find,startAt(pos));
    return index==-1?-1:index+1;
}
Object *e_byte_splice(Object *data,i32 pos,i32 length,Object *replacement) {
    auto raw=bytes(data);
    int begin=qMin(startAt(pos),raw.size());
    raw.replace(begin,qBound(0,length,raw.size()-begin),bytes(replacement));
    return new Text(std::move(raw));
}
Object *e_byte_replace(Object *data,Object *pattern,Object *replacement,i32 pos,i32 count) {
    auto raw=bytes(data),find=bytes(pattern),add=bytes(replacement);
    int offset=0,start=startAt(pos);
    QByteArray output;
    while(!find.isEmpty() && count!=0) {
        auto at=raw.indexOf(find,start);
        if(at<0) break;
        if(qint64(output.size())+at-offset+add.size()>512*1024*1024) error("替换后字节集过长");
        output.append(raw.constData()+offset,at-offset);
        output.append(add);
        offset=start=at+find.size();
        if(count>0) --count;
    }
    output+=raw.mid(offset);
    return new Text(std::move(output));
}
Object *e_byte_repeat(i32 count,Object *data,i32 blank) {
    if(count<=0) return nullptr;
    auto part=blank?QByteArray(1,0):bytes(data);
    if(qint64(count)*part.size()>512*1024*1024) error("重复字节集过长");
    return new Text(part.repeated(count));
}
} // extern "C"
