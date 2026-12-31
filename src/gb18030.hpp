#pragma once
#include <QTextCodec>

namespace e::gb18030 {
// The caller must have four bytes available, starting at a character boundary.
inline bool fourBytes(const char *p) {
    auto lead=[](char c) {return uchar(c)>=0x81 && uchar(c)<=0xfe;};
    auto digit=[](char c) {return c>='0' && c<='9';};
    return lead(p[0]) && digit(p[1]) && lead(p[2]) && digit(p[3]);
}
QString decode(const QByteArray &data,QTextCodec::ConverterState *state=nullptr);
} // namespace e::gb18030
