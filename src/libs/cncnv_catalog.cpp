#include "catalog.hpp"

namespace e::catalog {
Library cncnvLibrary() {
    Catalog lib("cncnv","63AA4BEA120C4DABAD567115556DE054","文字编码转换支持库",2,0,1);
    lib.command(0,"内码转换","e_chinese_code",string,{{"待转换文本",string},{"转换方式",integer}},
                "支持简繁转换和 GBK、BIG5、SJIS 的内码转换。用到字节集可取得转换后的原始字节。");
    lib.signatures[0].english="CNCnv";
    lib.constants=Str("GBK到BIG5 BIG5到GBK GBK繁体到简体 GBK简体到繁体 BIG5到GBK简体 GBK到SJIS SJIS到GBK").split(' ');
    for(int i=0;i<lib.constants.size();++i) lib.constantValues[lib.constants.at(i)]=i+1;
    return lib;
}
} // namespace e::catalog
