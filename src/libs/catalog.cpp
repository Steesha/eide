#include "project.hpp"

namespace e {
void widgetInterface(Library &lib);
namespace {
constexpr Id integer=0x80000301,boolean=0x80000002,date=0x80000003,string=0x80000004,binary=0x80000005;
constexpr Id optional=2,ref=4;
struct Parameter {const char *name; Id type; Id flags=0; int initial=0;};
struct Catalog : Library {
    Catalog(Str name,Str guid,Str caption,int major,int minor,int count) {
        this->name=name;this->guid=guid;this->caption=caption;
        this->major=major;this->minor=minor;
        categories<<caption;
        group.resize(count);
        for(int i=0;i<count;++i) {commands<<Str{};help<<Str{};}
    }
    void command(int ordinal,const char *name,const char *symbol,Id result,
                 std::initializer_list<Parameter> args,const char *description="") {
        Signature sig;
        sig.abi.emplace();
        sig.abi->result=result;
        auto typeName=[&](Id id) {
            if(id && id<=Id(types.size())) return types.value(int(id)-1);
            if(id==0x80000000) return Str("通用型");
            return basicType(id);
        };
        sig.result=typeName(result);
        for(const auto &arg:args) {
            auto value=Str(arg.name)+" "+typeName(arg.type);
            if(arg.flags&ref) value+=" 参考";
            if(arg.flags&3) value="["+value+"]";
            if(arg.flags&1)
                sig.defaults[sig.args.size()]=arg.type==boolean?QJsonValue(bool(arg.initial)):QJsonValue(arg.initial);
            sig.args<<value;
            sig.abi->parameters.append({arg.type,arg.flags,arg.initial});
        }
        group[ordinal]=1;
        commands[ordinal]=name;
        signatures[ordinal]=sig;
        help[ordinal]=description;
        if(symbol) nativeSymbols[ordinal]=symbol;
    }
    void method(int owner,int ordinal,const char *name,const char *symbol,Id result,
                std::initializer_list<Parameter> args={},bool array=false,const char *description="") {
        command(ordinal,name,symbol,result,args,description);
        group[ordinal]=-1;
        members[owner].append(ordinal);
        if(array) {
            auto &sig=signatures[ordinal];
            sig.abi->flags|=64;
            sig.result+="[]";
        }
    }
};
Catalog calendar() {
    Catalog c("CnCalendar","{18C0788E-59AE-4112-B452-6BF0C1B727FB}","农历日期支持库",2,0,53);
    c.types=Str("农历日期框 天干 地支 属相 节气      农历月历").split(' ');
    c.constants<<"支持库代号";
    c.constantValues["支持库代号"]="CnCalendar";
    auto enumeration=[&](int index,QString values) {
        int n=0;
        c.enumOrder[index]=values.split(' ');
        for(auto &value:c.enumOrder[index]) c.enums[index][value]=++n;
    };
    enumeration(2,"甲 乙 丙 丁 戊 己 庚 辛 壬 癸");
    enumeration(3,"子 丑 寅 卯 辰 巳 午 未 申 酉 戌 亥");
    enumeration(4,"鼠 牛 虎 兔 龙 蛇 马 羊 猴 鸡 狗 猪");
    enumeration(5,"立春 雨水 惊蛰 春分 清明 谷雨 立夏 小满 芒种 夏至 小暑 大暑 立秋 处暑 白露 秋分 寒露 霜降 立冬 小雪 大雪 冬至 小寒 大寒");
    Parameter y{"农历年",integer},m{"农历月",integer},d{"农历日",integer},leap{"是否闰月",boolean};
    Parameter solar{"公历日期",date},zodiac{"属相序号",integer,optional|ref};
    c.command(0,"农历转公历","e_lunar_to_solar",boolean,{y,m,d,leap,{"转换后公历日期",date,ref}},
              "将公历日期写入最后一个参数。转换失败时返回假。");
    c.command(1,"公历转农历","e_solar_to_lunar",boolean,{solar,{"转换后农历年",integer,ref},
        {"转换后农历月",integer,ref},{"转换后农历日",integer,ref},{"转换后是否闰月",boolean,ref}});
    c.command(2,"取农历月总天数","e_lunar_month_days",integer,{y,m,leap});
    c.command(3,"取农历年总天数","e_lunar_year_days",integer,{y});
    c.command(4,"取农历闰月","e_lunar_leap",integer,{y});
    c.command(5,"取农历节气","e_lunar_term",string,{y,m,d,leap,{"节气序号",integer,optional|ref}});
    c.command(6,"取年属相","e_year_animal",string,{y,zodiac},"按年取属相。需要区分立春时刻时请用取属相。");
    c.command(7,"取天干地支","e_stem_branch",string,{{"天干序号",integer},{"地支序号",integer}});
    c.command(8,"取六十甲子","e_cycle_name",string,{{"六十花甲序号",integer}});
    c.command(9,"取四柱","e_pillars",boolean,{solar,{"年柱",string,optional|ref},{"月柱",string,optional|ref},
        {"日柱",string,optional|ref},{"时柱",string,optional|ref}});
    c.command(10,"取四柱序号","e_pillar_numbers",boolean,{solar,{"年柱序号",integer,optional|ref},
        {"月柱序号",integer,optional|ref},{"日柱序号",integer,optional|ref},{"时柱序号",integer,optional|ref}});
    c.command(11,"取六十甲子纳音","e_cycle_element",string,{{"六十甲子文本",string}});
    c.command(12,"格式化日期","e_lunar_format",string,{solar,{"格式化文本",string,optional}},
              "默认格式为 %Y年(%S)%M%D %y-%m-%d。大写表示干支年、属相、农历月和日，小写表示公历年月日。");
    c.command(13,"取交节气时刻","e_solar_term",date,{{"公历年份",integer},{"节气序号",integer}},
              "支持 1880 至 2079 年，序号 1 对应立春，23 对应小寒。");
    c.command(14,"取属相","e_solar_animal",string,{solar,zodiac},"以交立春时刻为界取属相。");
    widgetInterface(c);
    return c;
}
Library widgets(int index) {
    Catalog lib=index==1?Catalog("iext","27bb20fdd3e145e4bee3db39ddd6e64c","扩展界面支持库一",2,0,90):
                index==2?Catalog("iext2","AF6AD80AA4244A59AFB3D83ECF5173CC","扩展界面支持库二",2,0,118):
                         Catalog("iext3","{B6F7542F-B8FE-46a8-9605-98856A687097}","扩展界面支持库三",3,1,111);
    widgetInterface(lib);
    if(index==1) {
        const int values[]{0,1,2,0,1,2,3,4,1,2,4,8,16,0,1,2};
        for(int i=0;i<16;++i) lib.constantValues[lib.constants.at(i)]=values[i];
    }
    if(index==3) lib.constantValues["支持库代号"]="iext3";
    if(index==2) {
        lib.categories=QStringList{"文档转换","图片组"};
        for(int i=23;i<=32;++i) lib.group[i]=i==23 || i==32?1:2;
    }
    return lib;
}
Catalog encodings() {
    Catalog lib("iconv","{A0005538-9391-4dd9-B4D6-8EB7B9360F08}","编码转换支持库",2,0,4);
    const auto codecs=Str(
        "GB2312 EUC-CN HZ GBK GB18030 EUC-TW BIG5 CP950 "
        "BIG5-HKSCS ISO-2022-CN ISO-2022-CN-EXT EUC-JP SHIFT_JIS CP932 ISO-2022-JP ISO-2022-JP-2 "
        "ISO-2022-JP-1 EUC-JISX0213 Shift_JISX0213 ISO-2022-JP-3 EUC-KR CP949 ISO-2022-KR JOHAB "
        "UTF-8 UCS-2 UCS-2BE UCS-2LE UCS-4 UCS-4BE UCS-4LE UTF-16 "
        "UTF-16BE UTF-16LE UTF-32 UTF-32BE UTF-32LE UTF-7 C99 JAVA "
        "UCS-2-INTERNAL UCS-4-INTERNAL ASCII ISO-8859-1 ISO-8859-2 ISO-8859-3 ISO-8859-4 ISO-8859-5 "
        "ISO-8859-7 ISO-8859-9 ISO-8859-10 ISO-8859-13 ISO-8859-14 ISO-8859-15 ISO-8859-16 KOI8-R "
        "KOI8-U KOI8-RU CP1250 CP1251 CP1252 CP1253 CP1254 CP1257 "
        "CP850 CP866 MacRoman MacCentralEurope MacIceland MacCroatian MacRomania MacCyrillic "
        "MacUkraine MacGreek MacTurkish Macintosh CP437 CP737 CP775 CP852 "
        "CP853 CP855 CP857 CP858 CP860 CP861 CP863 CP865 "
        "CP869 CP1125 ISO-8859-6 ISO-8859-8 CP1255 CP1256 CP862 MacHebrew "
        "MacArabic CP864 ARMSCII-8 Georgian-Academy Georgian-PS KOI8-T TIS-620 CP874 "
        "MacThai MuleLao-1 CP1133 VISCII TCVN CP1258 TDS565 HP-ROMAN8 "
        "NEXTSTEP RISCOS-LATIN1 char wchar_t").split(' ');
    for(auto codec:codecs) {
        auto name="编码_"+Str(codec).replace('-','_');
        lib.constants<<name;
        lib.constantValues[name]=codec;
    }
    Parameter data{"被转换数据",binary},from{"转换前的数据编码",string},to{"转换后的数据编码",string};
    Parameter ok{"执行结果",boolean,optional|ref},handle{"转换句柄",integer};
    lib.command(0,"编码转换","e_transcode",binary,{data,from,to,ok},"编码不支持或数据无效时返回空字节集，并将执行结果置为假。");
    lib.command(1,"编码转换_打开","e_transcode_open",integer,{from,to},"创建可重复使用的转换句柄，失败返回 -1。");
    lib.command(2,"编码转换_转换","e_transcode_run",binary,{handle,data,ok});
    lib.command(3,"编码转换_关闭","e_transcode_close",boolean,{handle});
    return lib;
}
Catalog dataProcessing() {
    Catalog lib("dp1","4BB4003860154917BC7D8230BF4FA58A","数据操作支持库一",2,0,7);
    lib.constants<<"DES算法"<<"RC4算法";
    lib.constantValues["DES算法"]=1;
    lib.constantValues["RC4算法"]=2;
    Parameter data{"字节集数据",binary},password{"密码文本",string},algorithm{"加密算法",integer,optional};
    lib.command(0,"压缩数据","e_compress",binary,{data});
    lib.command(1,"解压数据","e_uncompress",binary,{data});
    lib.command(2,"取数据摘要","e_md5",string,{data},"返回与原版兼容的 MD5 十六进制文本。");
    lib.command(3,"加密数据",nullptr,binary,{data,password,algorithm});
    lib.command(4,"解密数据",nullptr,binary,{data,password,algorithm});
    lib.command(5,"数字签名",nullptr,string,{{"待签署字节集数据",binary},{"签署者私钥文本",string},{"签署者公共模数",string}});
    lib.command(6,"签名验证",nullptr,boolean,{{"待验证被签署字节集",binary},{"签署结果文本",string},
                                            {"签署者公钥文本",string},{"签署者公共模数",string}});
    return lib;
}
Catalog regularExpressions(bool deelx) {
    constexpr Id expression=1,match=2;
    Parameter input{"欲被搜索的文本",string},pattern{"正则表达式文本",string};
    if(!deelx) {
        Catalog lib("RegEx","684944CB04624eb7BD5412A519421D34","正则表达式支持库",2,0,17);
        lib.types<<"正则表达式"<<"搜索结果";
        lib.nativeTypes={{expression,"e_regex_new"},{match,"e_regex_match_new"}};
        lib.method(expression,0,"匹配","e_regex_test",boolean,{{"用来匹配的文本",string}});
        lib.method(expression,3,"创建","e_regex_create",boolean,{pattern,{"是否区分大小写",boolean,optional,1}});
        lib.method(expression,4,"是否为空","e_regex_empty",boolean);
        lib.method(expression,5,"取文本","e_regex_pattern",string);
        lib.method(expression,6,"取子表达式个数","e_regex_groups",integer);
        lib.method(expression,7,"搜索","e_regex_find",match,
            {input,{"起始搜索位置",integer,1,1},{"搜索长度",integer,optional,-1}},false,
            "搜索范围采用原文本的字节位置，从 1 开始。");
        lib.method(match,10,"是否为空","e_regex_match_empty",boolean);
        Parameter original{"被搜索的文本",string},position{"起始位置",integer,ref|optional};
        lib.method(match,11,"取匹配文本","e_regex_substring",string,{original,position},false,
            "需要传入搜索时的文本。可选的起始位置返回从 0 开始的字节偏移。");
        lib.method(match,12,"取子匹配文本","e_regex_group",string,{original,{"子表达式索引",integer},position});
        lib.method(expression,15,"替换","e_regex_replace",string,{{"欲被替换的文本",string},{"替换格式",string},
            {"起始替换位置",integer,1,1},{"替换长度",integer,optional,-1},{"是否包含不匹配部分",boolean,1,1},
            {"是否全部替换",boolean,1,1}});
        lib.method(expression,16,"搜索全部","e_regex_all",match,{input},true);
        return lib;
    }
    Catalog lib("DeelxRegEx","6CE139EAF3484af3AE10E402BB263AB8","正则表达式支持库(Deelx版)",2,3,44);
    lib.types=Str("正则表达式DEELX 搜索结果DEELX    正则常量").split(' ');
    lib.nativeTypes={{expression,"e_regex_new"},{match,"e_deelx_match_new"}};
    lib.enumOrder[6]=Str("单行模式 多行模式 全局模式 忽略大小写 从右向左 扩展模式").split(' ');
    for(int i=0;i<6;++i) lib.enums[6][lib.enumOrder[6].at(i)]=1<<i;
    Parameter mode{"匹配模式",integer,optional},find{"用来匹配的文本",string,optional};
    Parameter wide{"用来匹配的文本",binary,optional},start{"开始查找匹配的位置",integer,optional,-1};
    Parameter group{"分组编号",integer},selector{"子表达式索引或名称",0x80000000};
    Parameter offset{"起始替换位置",integer,optional,-1},times{"替换进行的次数",integer,optional,-1};
    Parameter first{"搜索结果起始位置",integer,1},end{"搜索结果结束位置",integer,1};
    Parameter count{"要返回的子文本数目",integer,optional},limit{"要返回的匹配文本数目",integer,optional};
    lib.method(expression,2,"创建","e_deelx_create",boolean,{pattern,mode,{"支持转义符",boolean,optional}});
    lib.method(expression,5,"查找匹配","e_deelx_find",match,{find,start});
    lib.method(match,6,"是否为空","e_regex_match_empty",boolean);
    lib.method(match,7,"获取开始位置","e_deelx_begin",integer,{},false,"返回从 0 起算的 UTF-16 位置。未匹配时返回 -1。");
    lib.method(match,8,"获取结束位置","e_deelx_end",integer,{},false,"返回匹配末尾的下一位置。未匹配时返回 -1。");
    lib.method(match,9,"获取分组开始位置","e_deelx_group_begin",integer,{group});
    lib.method(match,10,"获取分组结束位置","e_deelx_group_end",integer,{group});
    lib.method(match,11,"取最大分组编号","e_deelx_groups",integer);
    lib.method(expression,12,"绝对匹配","e_deelx_full",match,{find});
    lib.method(expression,13,"获取命名分组编号","e_deelx_id",integer,{{"命名分组名",string}});
    lib.method(expression,14,"对象匹配","e_deelx_find",match,{find,start});
    lib.method(expression,15,"替换","e_deelx_replace",string,
        {{"欲被替换的文本",string},{"用作替换的文本",string,optional},offset,times});
    lib.method(expression,16,"释放字符串","e_deelx_free",boolean,{{"由(替换)返回的字符串",string,optional}});
    lib.method(expression,17,"取表达式文本","e_regex_pattern",string);
    lib.method(expression,18,"取结果文本","e_deelx_slice",string,{first,end});
    lib.method(match,19,"取子表达式个数","e_deelx_groups",integer);
    lib.method(match,20,"取匹配文本","e_deelx_text",string);
    lib.method(match,21,"取子匹配文本","e_deelx_capture",string,{selector});
    lib.method(match,22,"是否匹配","e_deelx_ok",integer);
    lib.method(expression,23,"搜索","e_deelx_find",match,{find,start});
    lib.method(expression,24,"搜索下一个","e_deelx_next",match);
    lib.method(expression,25,"搜索全部","e_deelx_all",match,{find,start},true);
    lib.method(expression,26,"创建W","e_deelx_create_w",boolean,{{"正则表达式文本",binary},mode});
    lib.method(expression,27,"查找匹配W","e_deelx_find_w",match,{wide,start});
    lib.method(expression,28,"搜索W","e_deelx_find_w",match,{wide,start});
    lib.method(expression,29,"搜索全部W","e_deelx_all_w",match,{wide,start},true);
    lib.method(expression,30,"替换W","e_deelx_replace_w",binary,
        {{"欲被替换的文本",binary},{"用作替换的文本",binary,optional},offset,times});
    lib.method(expression,31,"取表达式文本W","e_deelx_pattern_w",binary);
    lib.method(expression,32,"取结果文本W","e_deelx_slice_w",binary,{first,end});
    lib.method(match,33,"取匹配文本W","e_deelx_text_w",binary);
    lib.method(match,34,"取子匹配文本W","e_deelx_capture_w",binary,{selector});
    lib.method(expression,35,"绝对匹配W","e_deelx_full_w",match,{wide});
    lib.method(expression,36,"测试匹配","e_deelx_test",boolean,{find});
    lib.method(expression,37,"测试匹配W","e_deelx_test_w",boolean,{wide});
    lib.method(expression,38,"分割","e_deelx_split",string,{{"待分割文本",string},count},true);
    lib.method(expression,39,"分割W","e_deelx_split_w",binary,{{"待分割文本",binary},count},true);
    lib.method(expression,40,"取所有匹配文本","e_deelx_strings",string,{{"用来匹配的文本",string},limit},true);
    lib.method(expression,41,"取所有匹配文本W","e_deelx_strings_w",binary,{{"用来匹配的文本",binary},limit},true);
    return lib;
}
Catalog calculation() {
    Catalog c("eCalc","306AA9E31B5940399723021A0D782077","数值计算支持库",2,3,112);
    c.types=Str("复数运算 矩阵运算 傅立叶变换 微积分 概要统计 联立方程 多重回归 曲线拟合 其他计算 大数 算式解析").split(' ');
    constexpr Id complexType=1,big=10,real=0x80000601;
    c.nativeTypes[complexType]="e_complex_new";
    Parameter left{"复数数据1",complexType},right{"复数数据2",complexType},arg{"复数数据",complexType};
    c.method(1,2,"复数相加","e_complex_add",complexType,{left,right});
    c.method(1,3,"复数相减","e_complex_sub",complexType,{left,right});
    c.method(1,4,"复数相乘","e_complex_mul",complexType,{left,right});
    c.method(1,5,"复数相除","e_complex_div",complexType,{left,right});
    c.method(1,6,"求复数指数","e_complex_exp",complexType,{arg});
    c.method(1,7,"求复数长度","e_complex_abs",real,{arg});
    c.method(1,8,"求复数极角","e_complex_arg",real,{arg});
    c.method(1,9,"取实数","e_complex_real",real);
    c.method(1,10,"取虚数","e_complex_imag",real);
    c.method(1,11,"置实数","e_complex_set_real",boolean,{{"要设置的数据",real}});
    c.method(1,12,"置虚数","e_complex_set_imag",boolean,{{"要设置的数据",real}});

    c.nativeTypes[big]="e_big_new";
    Parameter other{"计算数据",big},compare{"比较数据",big},precision{"计算精度",integer,1,3};
    c.method(big,64,"销毁","e_big_clear",boolean);
    c.method(big,65,"导入文本文件","e_big_load",boolean,{{"文本文件名",string},{"忽略非法字符",boolean,1,1}});
    c.method(big,66,"导出文本文件","e_big_save",boolean,{{"文本文件名",string},{"覆盖现有",boolean,1,1}});
    c.method(big,67,"导入文本","e_big_read",boolean,{{"数字文本",string}});
    c.method(big,68,"导出文本","e_big_text",string);
    c.method(big,69,"导入数字","e_calc_number",boolean,{{"数字",0x80000000}});
    c.method(big,70,"取类型","e_big_type",integer);
    c.method(big,71,"取长度","e_big_length",integer);
    c.method(big,72,"取整数长度","e_big_integral_length",integer);
    c.method(big,73,"取小数长度","e_big_fraction_length",integer);
    c.method(big,74,"取字符","e_big_char",0x80000101,{{"字符位置序号",integer}});
    c.method(big,75,"导出字节","e_big_byte",0x80000101);
    c.method(big,76,"导出短整数","e_big_short",0x80000201);
    c.method(big,77,"导出整数","e_big_int",integer);
    c.method(big,78,"导出长整数","e_big_long",0x80000401);
    c.method(big,81,"复制到","e_big_copy",boolean,{{"目标大数",big}});
    c.method(big,82,"取符号","e_big_positive",boolean);
    c.method(big,83,"是否有小数","e_big_has_fraction",boolean);
    c.method(big,84,"是否为零","e_big_is_zero",boolean);
    c.method(big,85,"等于","e_big_eq",boolean,{compare});
    c.method(big,86,"大于","e_big_gt",boolean,{compare});
    c.method(big,87,"小于","e_big_lt",boolean,{compare});
    c.method(big,88,"大于等于","e_big_ge",boolean,{compare});
    c.method(big,89,"小于等于","e_big_le",boolean,{compare});
    c.method(big,90,"取整数","e_big_trunc",big);
    c.method(big,91,"取小数","e_big_fraction",big,{},false,"含有小数时，原对象也保留小数部分。");
    c.method(big,92,"加","e_big_add",big,{other});
    c.method(big,93,"减","e_big_sub",big,{other});
    c.method(big,94,"乘","e_big_mul",big,{other});
    c.method(big,95,"除","e_big_div",big,{other,{"除法精度",integer,1,1}});
    c.method(big,96,"整除","e_big_quotient",big,{other});
    c.method(big,97,"求余","e_big_mod",big,{other});
    c.method(big,99,"取绝对值","e_big_abs",big);
    c.method(big,100,"负","e_big_flip",boolean);
    c.method(big,101,"四舍五入","e_big_round",big,{{"舍入位置",integer,1,0}});
    c.method(big,102,"清除小数","e_big_drop_fraction",boolean);
    c.method(big,103,"清除整数","e_big_drop_integral",boolean);
    c.method(big,104,"清除尾导零","e_big_trim",boolean);
    c.method(big,105,"求正弦","e_big_sin",big,{precision});
    c.method(big,106,"求余弦","e_big_cos",big,{precision});
    c.method(big,107,"求正切","e_big_tan",big,{precision});
    c.method(big,108,"求余切","e_big_cot",big,{precision});
    return c;
}
Catalog special() {
    Catalog c("spec","A512548E76954B6E92C21055517615B0","特殊功能支持库",3,1,16);
    constexpr Id any=0x80000000;
    c.command(0,"置入代码",nullptr,0,{{"代码数据",any}});
    c.command(1,"取变量地址",nullptr,integer,{{"欲获取其地址的变量",any}});
    c.command(2,"取子程序地址",nullptr,integer,{{"欲获取其地址的子程序",0x80000006}});
    c.command(3,"取变量数据地址",nullptr,integer,{{"变量",any}});
    c.command(4,"调试输出","e_spec_text",0,{{"欲输出值",any,2}});
    c.command(5,"验证","e_trace_break",0,{{"欲检查值",any,2}});
    c.command(6,"调用子程序",nullptr,boolean,{{"子程序指针或子程序地址",any},{"保留参数",any,2},{"返回值",any,6},{"参数",any,2}});
    c.command(7,"延迟","e_spec_delay",0,{{"等待时间",integer}});
    c.command(8,"推迟调用子程序",nullptr,boolean,{{"推迟时间",integer},{"子程序指针或子程序地址",any},{"保留参数",any,2},{"返回值",any,6},{"参数",any,2}});
    c.command(9,"申请内存",nullptr,integer,{{"欲申请的内存字节数",integer},{"是否清零",boolean,2}});
    c.command(10,"释放内存",nullptr,0,{{"欲释放的内存地址",integer}});
    c.command(11,"调用易系统功能",nullptr,integer,{{"功能号",integer},{"参数一",integer,2},{"参数二",integer,2}});
    c.command(12,"取文本","e_spec_text",string,{{"原始文本",any},{"参数",any,2}});
    c.command(13,"取文本_属性设置","e_spec_set",boolean,{{"半角双引号替换符",string,2},{"全角左引号替换符",string,2},{"全角右引号替换符",string,2},{"文本替换符前缀",string,2}});
    c.command(14,"取文本_属性读取","e_spec_get",0,{{"半角双引号替换符",string,6},{"全角左引号替换符",string,6},{"全角右引号替换符",string,6},{"文本替换符前缀",string,6}});
    c.command(15,"推迟调用子程序_高精度计时",nullptr,boolean,{{"推迟时间",integer},{"子程序指针或子程序地址",any},{"保留参数",any,2},{"返回值",any,6},{"参数",any,2}});
    for(int i:{4,5,6,8,12,15}) c.signatures[i].variadic=true;
    c.help[4]="在输出面板中显示一行，以 | 分隔多项数据。";
    c.help[5]="计算全部实参，调试时遇到空值或零值暂停。";
    c.help[7]="等待指定毫秒数，同时处理窗口事件。";
    c.help[12]="格式化文本，支持 %s、%t、%T、%n、%N 和数组参数。";
    return c;
}
Str compactGuid(Str s) {return s.remove('-').remove('{').remove('}').toLower();}
} // namespace

const QSet<Str> &nativeWidgets() {
    static const QSet<Str> supported{"菜单","按钮","图形按钮","标签","编辑框","选择框","单选框","分组框","组合框","列表框","选择列表框",
        "通用对话框","驱动器框","目录框","文件框","进度条","滑块条","纵向滚动条","横向滚动条","画板","图片框","超级链接框","时钟","动画框","动画物体","颜色选择器","选择夹","高级选择夹",
        "农历日期框","农历月历","日期框","月历","树型框","工具条","超级列表框","状态条","超级按钮","分隔条","透明标签","超级编辑框","IP编辑框","外形框"};
    return supported;
}

static const QVector<Library> &ports() {
    static const QVector<Library> catalog{calendar(),widgets(1),widgets(2),widgets(3),encodings(),dataProcessing(),
                                          regularExpressions(false),regularExpressions(true),special(),calculation()};
    return catalog;
}
QStringList nativeLibraryNames() {
    QStringList result{"krnln"};
    for(const auto &lib:ports()) result<<lib.name;
    return result;
}
Library nativeLibrary(const Str &name,const Str &guid) {
    for(const auto &lib:ports())
        if(!name.compare(lib.name,Qt::CaseInsensitive) && (guid.isEmpty() || compactGuid(guid)==compactGuid(lib.guid)))
            return lib;
    return {};
}
} // namespace e
