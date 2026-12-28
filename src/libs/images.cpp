#include "images.hpp"
#include <QtEndian>

namespace e::rt {
namespace {
quint16 u16(const QByteArray &b,int pos) {return qFromLittleEndian<quint16>(b.constData()+pos);}
quint32 u32(const QByteArray &b,int pos) {return qFromLittleEndian<quint32>(b.constData()+pos);}
// ImageList_Write stores two DIBs back to back. bfSize may describe just the
// headers, even when the entire image is present.
QImage bitmap(const QByteArray &data,int &pos) {
    if(data.size()-pos<54 || data.mid(pos,2)!="BM" || u32(data,pos+14)!=40) return {};
    quint32 width=u32(data,pos+18),height=u32(data,pos+22),offset=u32(data,pos+10);
    int depth=u16(data,pos+28);
    if(!width || width>32768 || !height || height>65536 || qint64(width)*height>32000000 ||
       !depth || depth>32 || u32(data,pos+30)!=0 || offset<54) return {};
    auto length=offset+4LL*((width*depth+31)/32)*height;
    if(length>data.size()-pos) return {};
    auto b=data.mid(pos,int(length));
    qToLittleEndian<quint32>(quint32(length),b.data()+2);
    pos+=int(length);
    return QImage::fromData(b,"BMP");
}
} // namespace
QVector<QPixmap> imageList(const QByteArray &input) {
    int start=input.startsWith("MITL")?8:0;
    if(input.size()<start+28 || input.mid(start,2)!="IL") return {};
    int count=u16(input,start+4),w=u16(input,start+10),h=u16(input,start+12);
    if(!w || !h || !count || count>16384) return {};
    int pos=start+28;
    auto pixels=bitmap(input,pos).convertToFormat(QImage::Format_ARGB32);
    if(pixels.isNull() || (pixels.width()/w)*(pixels.height()/h)<count) return {};
    if(u16(input,start+18)&1) {
        auto mask=bitmap(input,pos);
        if(!mask.isNull() && mask.size()==pixels.size()) {
            for(int y=0;y<pixels.height();++y) {
                auto row=reinterpret_cast<QRgb*>(pixels.scanLine(y));
                for(int x=0;x<pixels.width();++x) if(qGray(mask.pixel(x,y))>127) row[x]=0;
            }
        }
    }
    QVector<QPixmap> result;
    int columns=pixels.width()/w;
    for(int i=0;i<count;++i)
        result.append(QPixmap::fromImage(pixels.copy(i%columns*w,i/columns*h,w,h)));
    return result;
}
} // namespace e::rt
