#include "data.hpp"
#include "../rt.hpp"
#include <QtEndian>
#include <boost/beast/zlib/inflate_stream.hpp>

namespace e::rt {
InflateResult inflateZlib(const QByteArray &source,int expected,QByteArray &destination) {
    namespace z=boost::beast::zlib;
    if(expected<=0 || expected>512*1024*1024 || source.size()<8) return InflateResult::Invalid;
    const auto header=qFromBigEndian<quint16>(source.constData());
    if(header%31 || (header&0x0f20)!=0x0800 || header>=0x8000) return InflateResult::Invalid;

    z::inflate_stream decoder;
    z::z_params stream{};
    stream.next_in=source.constData()+2;
    stream.avail_in=size_t(source.size()-5); // one look-ahead byte from the trailer
    // Grow with actual output. A corrupt length must not trigger a large
    // allocation, and an overlong stream must stop at its first extra byte.
    QByteArray out,block(qMin(expected+1,65536),Qt::Uninitialized);
    quint32 s1=1,s2=0;
    for(;;) {
        int room=qMin(block.size(),expected-out.size()+1);
        const auto before=stream.avail_in;
        stream.next_out=block.data();
        stream.avail_out=size_t(room);
        boost::beast::error_code error;
        decoder.write(stream,z::Flush::none,error);
        const int produced=room-int(stream.avail_out);
        if(produced>expected-out.size()) return InflateResult::Invalid;
        out.append(block.constData(),produced);
        for(int i=0;i<produced;++i) {
            s1=(s1+uchar(block.at(i)))%65521;
            s2=(s2+s1)%65521;
        }
        if(error==z::error::end_of_stream) break;
        if((error && error!=z::error::need_buffers) || (!produced && stream.avail_in==before))
            return InflateResult::Invalid;
    }
    if(out.size()!=expected || stream.avail_in+(stream.data_type&63)/8!=1) return InflateResult::Invalid;
    if(qFromBigEndian<quint32>(source.constData()+source.size()-4)!=(s2<<16|s1))
        return InflateResult::ChecksumMismatch;
    destination=std::move(out);
    return InflateResult::Ok;
}
} // namespace e::rt

using namespace e::rt;
extern "C" {
Object *e_zlib_compress(Object *data) {
    // qCompress prepends a four-byte length to the zlib stream.
    auto encoded=qCompress(bytes(data));
    return encoded.size()>4?new Text(encoded.mid(4)):nullptr;
}
Object *e_zlib_uncompress(Object *data,i32 expected) {
    QByteArray result;
    if(inflateZlib(bytes(data),expected,result)!=InflateResult::Ok) return nullptr;
    return new Text(std::move(result));
}
Object *e_md5(Object *data) {return new Text(QCryptographicHash::hash(bytes(data),QCryptographicHash::Md5).toHex());}
} // extern "C"
