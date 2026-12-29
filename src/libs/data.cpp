#include "../rt.hpp"
#include <QtEndian>

using namespace e::rt;
namespace {
constexpr quint32 dpHeader=0x033e0f0d;
} // namespace
extern "C" {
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
