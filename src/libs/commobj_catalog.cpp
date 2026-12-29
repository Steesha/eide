#include "catalog.hpp"
#include <limits>

namespace e::catalog {
Library commobjLibrary() {
    Catalog c("commobj","{A068799B-7551-46b9-8CA8-EEF8357AFEA4}","通用对象支持库",2,0,140);
    constexpr Id any=0x80000000,byte=0x80000101;
    c.types<<"快速文本对象"<<"快速字节集对象";
    c.typeEnglish={{0,"RapidString"},{1,"RapidBinary"}};
    c.nativeTypes={{1,"e_rapid_string_new"},{2,"e_rapid_binary_new"}};
    Parameter position{"起始位置",integer,optional,1},limit{"要返回的子文本数目",integer,optional,-1};
    Parameter start{"起始寻找位置",integer,optional,1},reverse{"起始寻找位置",integer,optional,-1};
    Parameter matchCase{"是否区分大小写",boolean,1,1},offset{"起始替换位置",integer};
    Parameter length{"替换长度",integer},begin{"起始替换位置",integer,optional,1};
    Parameter maximum{"最大替换次数",integer,optional,-1},file{"文件名",string};
    Parameter data{"数据",any,tagged|64},more{"欲添加的数据",any,tagged|64},insert{"欲插入的数据",any,tagged|64};
    constexpr auto slice="位置从 1 开始，负数从末尾倒数，-1 为最后一位。省略长度时返回至末尾。";
    constexpr auto series="接受多个基本类型值或数组，按参数顺序和数组成员顺序拼接。";
    constexpr auto reverseHelp="从指定位置向前搜索，默认从末尾开始。返回从 1 开始的位置，未找到时返回 -1。";
    constexpr auto pointerHelp="原版通过 32 位整数传递内存首地址。原生编译不提供这个接口，请用取值、插入和替换方法操作数据。";
    // The SDK reserves 60 consecutive ordinals per object, including
    // lifecycle slots and unused entries. The byte object starts at 80.
    for(int owner:{1,2}) {
        bool isText=owner==1;
        auto method=[&](int index,const char *name,const char *alias,const char *symbol,Id result,
                        std::initializer_list<Parameter> args={},const char *help="",bool array=false) {
            int id=isText?index:index+60;
            c.method(owner,id,name,symbol,result,args,array,help);
            auto &sig=c.signatures[id];
            sig.english=alias;
            if(index==25 || index==27 || index==28) {
                sig.variadic=true;
                sig.abi->flags|=32;
            }
        };
        method(23,"取长度","GetLength","e_rapid_length",integer,{},isText?"按字节计算文本长度，常用汉字占两个字节。":"返回字节数。");
        method(24,isText?"取文本":"取字节集",isText?"GetText":"GetData","e_rapid_slice",isText?string:binary,
               {position,{isText?"字符数":"字节数",integer,optional,std::numeric_limits<int>::max()}},slice);
        method(25,isText?"置文本":"置字节集",isText?"SetText":"SetData","e_rapid_set",boolean,{data},series);
        method(26,isText?"清除文本":"清除字节集",isText?"EmptyText":"Empty","e_rapid_clear",boolean);
        method(27,"添加","Append","e_rapid_append",boolean,{more},series);
        method(28,"插入","Insert","e_rapid_insert",boolean,{{"插入位置",integer,isText?optional:0,1},insert},
               "将多个值或数组的内容插到指定位置之前。负数位置从末尾倒数。");
        method(29,isText?"删除字符":"删除字节",isText?"DeleteChars":"DeleteBytes","e_rapid_delete",boolean,
               {{"起始删除位置",integer},{isText?"欲删除的字符数":"欲删除的字节数",integer}});
        if(isText) {
            Parameter find{"欲寻找的文本",string},replace{"替换为文本",string,optional};
            Parameter first{"起始字符位置",integer,optional,1},count{"字符个数",integer,optional,-1};
            method(34,"寻找文本","Find","e_rapid_find_text",integer,{find,start,matchCase});
            method(35,"倒找文本","FindReverse","e_rapid_rfind_text",integer,{find,reverse,matchCase},reverseHelp);
            method(36,"替换文本","ReplaceText","e_rapid_replace_text",boolean,{offset,length,replace});
            method(37,"替换子文本","ReplaceSubText","e_rapid_sub_text",integer,
                   {{"被替换文本",string},replace,begin,maximum,matchCase},"返回替换次数，省略替换文本则删除匹配项。");
            method(38,"分割文本","SplitText","e_rapid_split",string,
                   {{"用作分割的文本",string,optional|presence},limit},"默认按半角逗号分割。空分隔符将保留整个文本。",true);
            method(45,"到大写","UpperCase","e_rapid_upper",boolean,{first,count});
            method(46,"到小写","LowerCase","e_rapid_lower",boolean,{first,count});
            method(47,"到全角","QJCase","e_rapid_full",boolean);
            method(48,"到半角","QJCase","e_rapid_half",boolean);
            method(49,"删首空","TrimLeft","e_rapid_trim_left",boolean);
            method(50,"删尾空","TrimRight","e_rapid_trim_right",boolean);
            method(51,"删首尾空","Trim","e_rapid_trim",boolean);
            method(52,"删全部空","TrimAll","e_rapid_trim_all",boolean,{},"去除所有全角和半角空格。");
        } else {
            Parameter find{"欲寻找的数据",any,tagged};
            method(30,"取字节","GetByte","e_rapid_byte",byte,{{"位置索引",integer}});
            method(34,"寻找字节集","Find","e_rapid_find_bytes",integer,{find,start});
            method(35,"倒找字节集","FindReverse","e_rapid_rfind_bytes",integer,{find,reverse},reverseHelp);
            method(36,"替换字节集","ReplaceBin","e_rapid_replace_bytes",boolean,
                   {offset,length,{"替换为字节集",any,optional|tagged}});
            method(37,"替换子字节集","ReplaceSubBin","e_rapid_sub_bytes",integer,
                   {{"被替换数据",any,tagged},{"替换为数据",any,optional|tagged},begin,maximum});
            method(38,"分割字节集","SplitBinary","e_rapid_split",binary,
                   {{"用作分隔的字节集",binary,optional|presence},limit},"默认按字节 0 分割。",true);
        }
        method(66,"从文件读","ReadFromFile","e_rapid_read",boolean,{file});
        method(67,"写到文件","WriteToFile","e_rapid_write",boolean,{file},"写入对象的全部内容，覆盖已有文件。");
        method(70,"取缓冲区","GetBuffer",nullptr,integer,{{"缓冲区大小",integer,optional}},pointerHelp);
        if(isText) method(71,"释放缓冲区","ReleaseBuffer",nullptr,boolean,{},pointerHelp);
        else method(71,"释放缓冲区","ReleaseBuffer",nullptr,boolean,{{"数据长度",integer}},pointerHelp);
        method(72,"置可用内存","SetMemLength","e_rapid_limits",boolean,
               {{"最小可用内存",integer,optional|presence},{"最大可用内存",integer,optional|presence}},
               "按字节设置内存下限和上限，省略的值保持不变。");
        method(73,"置内存增量","SetMemGrowSize","e_rapid_growth",boolean,{{"内存增量",integer}},
               "设置扩容时额外预留的字节数。");
    }
    return c;
}
} // namespace e::catalog
