#include "project.hpp"
#include "gb18030.hpp"

namespace e {
static QTextCodec *codec() {
    static auto c = QTextCodec::codecForName("GB18030");
    require(c, "当前 Qt 缺少 GB18030 编解码器");
    return c;
}
Str gb18030::decode(const Bytes &data,QTextCodec::ConverterState *state) {
    // Some Qt 5 codecs truncate a supplementary scalar to a single QChar.
    // Decode those ranges directly, keeping Qt's mapping of all BMP ranges.
    const char *p=data.constData();
    int size=data.size(),begin=0;
    Str result;
    for(int i=0;i<=size-4;) {
        uchar first=p[i];
        if(first<0x81 || first>0xfe) {++i;continue;}
        if(!fourBytes(p+i)) {
            uchar trail=p[i+1];
            i+=trail>=0x40 && trail<=0xfe && trail!=0x7f?2:1;
            continue;
        }
        if(first>=0x90) {
            // GB18030 pointers 189000..1237575 map to U+10000..U+10FFFF.
            uint scalar=0x10000+(((first-0x90)*10+p[i+1]-'0')*126+uchar(p[i+2])-0x81)*10+p[i+3]-'0';
            if(scalar<=0x10ffff) {
                if(begin<i) result+=codec()->toUnicode(p+begin,i-begin,state);
                result+=QChar(QChar::highSurrogate(scalar));
                result+=QChar(QChar::lowSurrogate(scalar));
                begin=i+4;
            }
        }
        i+=4;
    }
    if(!begin) return codec()->toUnicode(p,size,state);
    if(begin<size) result+=codec()->toUnicode(p+begin,size-begin,state);
    return result;
}
Str gb(const Bytes &s) { return gb18030::decode(s); }
Bytes toGb(const Str &s) {
    auto b = codec()->fromUnicode(s);
    require(gb(b) == s, "原格式不能表示该字符 " + s.left(64));
    return b;
}
} // namespace e
