#include "../rt.hpp"
#include <QtEndian>
#include <optional>
#include <limits>

using namespace e::rt;
namespace {
constexpr quint32 dpHeader=0x033e0f0d;
struct Encoding {
    QTextCodec *codec=nullptr;
    bool ascii=false,ucs2=false,ignore=false;
    int bom=0;
    explicit Encoding(const Object *object) {
        auto name=bytes(object).trimmed().toUpper();
        if(name.endsWith("//IGNORE")) {ignore=true;name.chop(8);}
        if(name.isEmpty() || name.contains('\0') || name.size()>128) return;
        if(name=="CHAR") name="GBK";
        if(name=="WCHAR_T" || name=="UCS-2-INTERNAL") name="UTF-16LE";
        if(name=="UCS-4-INTERNAL") name="UTF-32LE";
        if(name=="CP936" || name=="EUC-CN") name="GBK";
        if(name=="CP950") name="BIG5";
        if(name=="CP932") name="SHIFT_JIS";
        name.replace("UTF16","UTF-16").replace("UTF32","UTF-32");
        if(name=="UTF-16" || name=="UTF-32") {
            bom=name=="UTF-16"?2:4;
            name+="BE";
        }
        if(name.startsWith("UCS-2") || name.startsWith("UCS-4")) {
            ucs2=name[4]=='2';
            name=(ucs2?"UTF-16":"UTF-32")+(name.size()==5?QByteArray("BE"):name.mid(5));
        }
        if(name=="ASCII" || name=="US-ASCII") {ascii=true;name="ISO-8859-1";}
        codec=QTextCodec::codecForName(name);
    }
    QByteArray prefix() const {
        return bom==2?QByteArray::fromHex("feff"):bom==4?QByteArray::fromHex("0000feff"):QByteArray{};
    }
    void matchBom(QByteArray &source) {
        auto header=prefix();
        if(source.startsWith(header)) source.remove(0,bom);
        else if(source.startsWith(bom==2?QByteArray::fromHex("fffe"):QByteArray::fromHex("fffe0000"))) {
            codec=QTextCodec::codecForName(bom==2?"UTF-16LE":"UTF-32LE");
            source.remove(0,bom);
        }
        bom=0;
    }
};
struct Conversion {
    Encoding from,to;
    Conversion(const Object *a,const Object *b):from(a),to(b){}
    bool valid() const {return from.codec && to.codec;}
    Object *convert(QByteArray input,bool *success) {
        if(success) *success=false;
        if(!valid()) return nullptr;
        if(input.isEmpty()) {
            if(success) *success=true;
            return nullptr;
        }
        if(from.bom) from.matchBom(input);
        if(from.ascii) for(auto c:input) if(uchar(c)>=128) return nullptr;
        QTextCodec::ConverterState read(QTextCodec::IgnoreHeader);
        auto unicode=from.codec->toUnicode(input.constData(),input.size(),&read);
        if(read.invalidChars || read.remainingChars) return nullptr;
        if(from.ucs2) for(auto c:unicode) if(c.isSurrogate()) return nullptr;
        if(to.ascii || to.ucs2 || to.ignore) {
            QString filtered;filtered.reserve(unicode.size());
            for(int i=0;i<unicode.size();++i) {
                auto c=unicode.at(i);
                int length=(c.isHighSurrogate() && i+1<unicode.size() && unicode.at(i+1).isLowSurrogate())?2:1;
                if((to.ascii && c.unicode()>127) || (to.ucs2 && c.isSurrogate()) ||
                   (to.ignore && !to.codec->canEncode(unicode.mid(i,length)))) {
                    if(!to.ignore) return nullptr;
                } else filtered.append(unicode.constData()+i,length);
                i+=length-1;
            }
            unicode=filtered;
        }
        QTextCodec::ConverterState write(QTextCodec::IgnoreHeader);
        auto result=to.codec->fromUnicode(unicode.constData(),unicode.size(),&write);
        if(write.invalidChars || write.remainingChars) return nullptr;
        if(!result.isEmpty() && to.bom) {
            result.prepend(to.prefix());
            to.bom=0;
        }
        if(success) *success=true;
        return new Text(std::move(result));
    }
};
// Easy programs pass a 32 bit integer. Never expose or truncate a host pointer.
struct Converters {
    QMutex mutex;
    QMap<i32,Conversion> items;
    i32 next=0;
};
Converters &converters() {static Converters state;return state;}
} // namespace
extern "C" {
Object *e_transcode(Object *data,Object *from,Object *to,bool *success) {
    return Conversion(from,to).convert(bytes(data),success);
}
i32 e_transcode_open(Object *from,Object *to) {
    Conversion conversion(from,to);
    if(!conversion.valid()) return -1;
    auto &state=converters();
    QMutexLocker lock(&state.mutex);
    do {
        state.next=state.next==std::numeric_limits<i32>::max()?1:state.next+1;
    } while(state.items.contains(state.next));
    state.items.insert(state.next,conversion);
    return state.next;
}
Object *e_transcode_run(i32 handle,Object *data,bool *success) {
    auto &state=converters();
    QMutexLocker lock(&state.mutex);
    auto it=state.items.find(handle);
    if(it==state.items.end()) {
        if(success) *success=false;
        return nullptr;
    }
    return it->convert(bytes(data),success);
}
i32 e_transcode_close(i32 handle) {
    auto &state=converters();
    QMutexLocker lock(&state.mutex);
    return state.items.remove(handle)!=0;
}
Object *e_compress(Object *data) {
    auto raw=bytes(data);
    auto encoded=qCompress(raw);
    if(encoded.size()<4 && !raw.isEmpty()) return nullptr;
    QByteArray result(8,0);
    qToLittleEndian<quint32>(dpHeader,result.data());
    qToLittleEndian<quint32>(raw.size(),result.data()+4);
    // Qt and dp1 both store zlib streams. Their length fields have opposite byte order.
    if(!raw.isEmpty()) result+=encoded.mid(4);
    return new Text(std::move(result));
}
Object *e_uncompress(Object *data) {
    auto encoded=bytes(data);
    if(encoded.size()<8 || qFromLittleEndian<quint32>(encoded.constData())!=dpHeader) return nullptr;
    auto length=qFromLittleEndian<quint32>(encoded.constData()+4);
    if(!length || length>512*1024*1024 || encoded.size()<16) return nullptr;
    encoded.remove(0,4);
    qToBigEndian<quint32>(length,encoded.data());
    auto result=qUncompress(encoded);
    return quint32(result.size())==length?new Text(std::move(result)):nullptr;
}
Object *e_md5(Object *data) {return new Text(QCryptographicHash::hash(bytes(data),QCryptographicHash::Md5).toHex());}
} // extern "C"
