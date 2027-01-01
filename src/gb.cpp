#include "project.hpp"
#include "gb18030.hpp"

namespace e {
static QTextCodec *codec() {
    static auto c = QTextCodec::codecForName("GB18030");
    require(c, "当前 Qt 缺少 GB18030 编解码器");
    return c;
}
Str gb(const Bytes &s) {
    return gb18030::decode(codec(), s);
}
Bytes toGb(const Str &s) {
    auto b = codec()->fromUnicode(s);
    require(gb(b) == s, "原格式不能表示该字符 " + s.left(64));
    return b;
}
} // namespace e
