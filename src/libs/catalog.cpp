#include "catalog.hpp"
#include "../support.hpp"

namespace e {
void widgetInterface(Library &lib);
namespace {
using namespace catalog;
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
    if(index==2) lib.widgetTypes.insert(6);
    if(index==3) lib.widgetTypes.insert(2);
    if(index==3) lib.widgetTypes.insert(1);
    if(index==2) lib.widgetTypes.unite({1,2,3,7});
    if(index==1) {
        const int values[]{0,1,2,0,1,2,3,4,1,2,4,8,16,0,1,2};
        for(int i=0;i<16;++i) lib.constantValues[lib.constants.at(i)]=values[i];
    }
    if(index==3) lib.constantValues["支持库代号"]="iext3";
    if(index==2) {
        lib.nativeRecords={4,5};
        const int values[]{16,1,2,3};
        for(int i=0;i<4;++i) lib.constantValues[lib.constants.at(i)]=values[i];
        lib.command(23,"转换文档","e_rich_convert",string,{{"转换结果存放变量",string,ref}});
        lib.command(24,"加入图片","e_image_group_add",integer,{{"图片组数据变量",binary,ref},{"欲加入图片",binary},{"图片透明色",integer,optional,-16777216}});
        lib.command(25,"合并图片组","e_image_group_merge",binary,{{"图片组数据1",binary},{"图片组数据2",binary}});
        lib.command(26,"提取加入图片","e_image_group_extract",integer,{{"图片组数据变量",binary,ref},{"图标所在文件",string},{"图标索引",integer,optional,0},{"提取小图标",boolean,optional,0}});
        lib.command(27,"取文件内图标数","e_icon_count",integer,{{"图标所在文件",string}});
        lib.command(28,"删除图片组图片","e_image_group_remove",boolean,{{"图片组数据变量",binary,ref},{"欲删除图片位置",integer},{"欲删除图片数目",integer,optional,1}});
        lib.command(29,"取图片组图片数","e_image_group_count",integer,{{"图片组数据",binary}});
        lib.command(30,"建空图片组","e_image_group_create",binary,{{"单一图片宽度",integer},{"单一图片高度",integer}});
        lib.command(31,"取图片组图片","e_image_group_get",binary,{{"图片组数据",binary},{"欲获取图片位置",integer},{"透明填充色",integer,optional,16777215}});
        lib.command(32,"RTF到纯文本","e_rich_plain",string,{{"RTF文本",string}});
        lib.categories=QStringList{"文档转换","图片组"};
        for(int i=23;i<=32;++i) lib.group[i]=i==23 || i==32?1:2;
    }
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

    constexpr Id arr=32;
    for(int type=2;type<=8;++type) c.nativeTypes[type]="e_science_new";
    Parameter ma{"实数矩阵1",real,arr},mb{"实数矩阵2",real,arr},m{"实数矩阵",real,arr};
    c.method(2,13,"矩阵相乘","e_matrix_mul",real,{ma,mb},true);
    c.method(2,15,"矩阵相加","e_matrix_add",real,{ma,mb},true);
    c.method(2,17,"实矩阵逆","e_matrix_inverse",real,{m,{"保留参数",real,ref|optional}},true);
    c.method(2,19,"矩阵转置","e_matrix_transpose",real,{m},true);
    c.method(2,21,"求矩阵特征","e_matrix_eigen",0,{m,{"向量",real,arr},{"返回实数矩阵",real,arr},
        {"记数",integer,ref},{"收敛标志",boolean,ref}});
    c.method(2,22,"矩阵标量乘积","e_matrix_scale",real,{m,{"标量操作数",real}},true);

    Parameter re{"数据集实值",real,arr},im{"数据集虚值",real,arr},count{"数据点数",integer};
    c.method(3,24,"求傅立叶变换","e_fft",boolean,{re,im,count});
    c.method(3,25,"求傅立叶反变换","e_fft_inverse",boolean,{re,im,count});
    c.method(3,26,"窗口傅立叶","e_fft_window",boolean,{re,im,count,{"抽样数据窗口",integer}});
    c.method(3,27,"二维傅立叶变换","e_fft_2d",boolean,{re,im,{"标志",boolean}});
    c.method(3,28,"求能谱周期图","e_fft_power",boolean,{re,im,{"时间间隔",real}});

    c.method(4,29,"离散化数值积分","e_sample_integral",real,{{"浮点向量",real,arr},
        {"样本区间",real},{"积分下限",integer},{"积分上限",integer}});
    c.method(4,30,"函数数值积分","e_exp_integral",real,{{"样本区间",integer},{"积分下限",real},{"积分上限",real}},
        false,"用辛普森公式对 exp(x) 积分。自定义函数请用算式解析的求积分表达式。");
    c.method(4,31,"一阶微分方程","e_first_order",boolean,{{"x已知值",real},{"y已知值",real},
        {"要求解的x",real},{"允许误差",real},{"初始步长",real},{"最小步长",real},{"y的估值",real,ref},{"状态",boolean,ref}},
        false,"求解 y′ ＝ y ＋ exp(2x)，将估值和收敛状态写回。");

    c.method(5,32,"统计数据概要","e_statistics",boolean,{{"原数据",real,arr},{"最小值",real,arr},
        {"最大值",real,arr},{"范围值",real,arr},{"总和",real,arr},{"平均值",real,arr},{"方差值",real,arr},
        {"标准偏差值",real,arr},{"标准误差",real,arr},{"众数值",real,arr}});
    c.method(6,33,"线性方程组","e_linear_solve",boolean,{{"x变量系数",real,arr},{"y向量",real,arr},
        {"x变量解",real,arr},{"x变量系数逆阵",real,arr},{"x矩阵行列式",real,ref}});
    Parameter fitted{"y估值",real,arr},residual{"残差值",real,arr},se{"标准误差",real,ref},
        seCoeff{"估计标准误差",real,arr},rsq{"r平方值",real,ref},corr{"r值",real,ref};
    c.method(7,35,"多重回归","e_regress",boolean,{{"原始数据",real,arr},{"x矩阵行列式",real,arr},
        {"回归方程系数",real,arr},fitted,residual,se,seCoeff,rsq,corr,{"是否回归矩阵奇异",integer,ref}});
    c.method(8,36,"二乘曲线拟合","e_fit_curve",boolean,{{"独立变量观察值",real,arr},{"相关变量观察值",real,arr},
        {"多项式系数",real,arr},fitted,residual,se,seCoeff,rsq,corr,{"是否奇异",integer,ref}});
    Parameter sx{"x值",real,arr},spline{"三次样条方程系数",real,arr};
    c.method(8,37,"三次多项式方程","e_spline",boolean,{sx,{"y值",real,arr},spline});
    c.method(8,38,"三次样条插值","e_interpolate",boolean,{sx,spline,{"插值x",real},{"y值",real,ref}});

    c.nativeTypes[9]="e_science_new";
    Parameter x{"x",real},y{"y",real},a{"a",real},b{"b",real},gamma{"欲求Gamma的值",real},
        code{"错误码",integer,ref},order{"n",real},degree{"n",integer};
    c.method(9,39,"求双曲正切","e_tanh",real,{x});
    c.method(9,40,"求双曲余弦","e_cosh",real,{x});
    c.method(9,41,"求双曲正弦","e_sinh",real,{x});
    c.method(9,42,"求双曲正割","e_sech",real,{x});
    c.method(9,43,"求反双曲正切","e_atanh",real,{x});
    c.method(9,44,"求伽玛","e_gamma",real,{gamma,code});
    c.method(9,45,"求伽玛对数","e_log_gamma",real,{gamma});
    c.method(9,46,"求不完全伽玛","e_gamma_p",real,{a,x});
    c.method(9,47,"求不完全伽玛2","e_gamma_q",real,{a,x});
    c.method(9,48,"求贝它","e_beta",real,{x,y,code});
    c.method(9,49,"求不完全贝它","e_beta_i",real,{a,b,x});
    c.method(9,50,"求贝塞尔","e_bessel_j",real,{{"v",real},x,code});
    c.method(9,51,"求修正贝塞尔","e_bessel_i",real,{order,y,code});
    c.method(9,52,"求修正贝塞尔R","e_bessel_r",real,{order,y,code});
    c.method(9,53,"求高斯误差","e_erf",real,{x,code});
    c.method(9,54,"求误差余","e_erfc",real,{x,code});
    c.method(9,55,"求误差实部","e_erf_real",real,{x,y,code});
    c.method(9,56,"求误差虚部","e_erf_imag",real,{x,y});
    c.method(9,57,"求厄密多项式","e_hermite",real,{degree,x,code});
    c.method(9,58,"求勒让德方程系数","e_legendre",real,{degree,x,code});
    c.method(9,59,"求拉格尔","e_laguerre",real,{degree,a,x,code});
    c.method(9,60,"求雅各比方程","e_jacobi",real,{degree,a,b,x,code});
    c.method(9,61,"求车切多项式","e_chebyshev",real,{degree,x,code});
    c.nativeTypes[11]="e_science_new";
    c.method(11,109,"求积分表达式","e_integral_expression",boolean,{{"计算表达式",string},{"积分上限",real},
        {"积分下限",real},{"误差",real},{"计算结果",real,ref}},false,
        "按给定误差计算表达式在指定上下限之间的积分。变量为 x，ln 表示自然对数，log 表示常用对数。");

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
Catalog desktop() {
    Catalog c("shell","52F260023059454187AF826A3C07AF2A","操作系统界面功能支持库",3,0,9);
    c.constants=Str("编辑文档 浏览文件夹 寻找文件 打开文件 打印文档 我的文档 我的收藏夹 系统桌面 系统字体 "
                    "开始菜单组 程序菜单组 启动菜单组 程序数据目录 Windows安装目录 Windows系统目录 临时文件目录 "
                    "不询问删除 不提示错误 不显示进度 关机 重启 注销 休眠 冬眠").split(' ');
    const int values[]{1,2,3,4,5,1,2,3,4,5,6,7,8,9,10,11,1,2,4,1,2,3,4,5};
    for(int i=0;i<c.constants.size();++i) c.constantValues[c.constants[i]]=values[i];
    Parameter link{"快捷方式文件名",string},destination{"目的目录",string},source{"源文件",string,64};
    c.command(0,"创建快捷方式","e_shortcut_create",boolean,{link,{"指向文件路径",string},{"备注信息",string,optional},
        {"命令行文本",string,optional},{"工作目录",string,optional}},"创建 Windows 快捷方式文件。");
    c.command(1,"查询快捷方式","e_shortcut_target",string,{link},"读取 Windows 快捷方式的目标路径。");
    c.command(2,"浏览文件夹","e_browse_folder",string,{{"标题",string},{"是否包含文件",boolean,optional}});
    c.command(3,"删除到回收站","e_recycle",boolean,{{"删除选项",integer,optional},{"欲删除文件",string,64}},
              "可重复提供文件路径或文本数组，移动到系统回收站。系统不支持回收时返回假。");
    c.command(4,"进度复制文件","e_copy_progress",boolean,{destination,source},"可重复提供源文件，多个路径和文本数组可混合使用。");
    c.command(5,"进度移动文件","e_move_progress",boolean,{destination,source},"可重复提供源文件，多个路径和文本数组可混合使用。");
    for(int i:{3,4,5}) {
        c.signatures[i].variadic=true;
        c.signatures[i].abi->flags|=32;
    }
    c.command(6,"执行","e_desktop_open",0,{{"命令类型",integer,optional},{"欲操作文件名",string},
        {"命令行",string,optional},{"默认当前目录",string,optional},{"窗口显示方式",integer,optional}},
        "通过系统默认程序打开文档或目录。命令行、窗口显示方式、寻找文件和打印文档需要 Windows。");
    c.command(7,"取特定目录","e_desktop_path",string,{{"欲获取目录类型",integer}},
              "返回带末尾分隔符的目录路径。不支持的目录类型返回空文本。");
    c.command(8,"关闭系统",nullptr,boolean,{{"关闭方式",integer},{"是否强制执行",boolean,optional}});
    for(int i:{0,1}) c.commandPlatforms[i]=QStringList{"Windows"};
    for(int i:{2,4,6,9,10,11,13,14}) c.constantPlatforms[i]=QStringList{"Windows"};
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

static const QVector<Library> &ports();
const QSet<Str> &nativeWidgets() {
    static const QSet<Str> supported=[] {
        QSet<Str> kinds{"菜单","按钮","图形按钮","标签","编辑框","选择框","单选框","分组框","组合框","列表框","选择列表框",
        "通用对话框","打印机","驱动器框","目录框","文件框","进度条","滑块条","纵向滚动条","横向滚动条","画板","图片框","超级链接框","时钟","动画框","动画物体","颜色选择器","选择夹","高级选择夹",
        "农历日期框","农历月历","日期框","月历","树型框","工具条","超级列表框","状态条","超级按钮","分隔条","透明标签","超级编辑框","IP编辑框","外形框"};
        const auto db=wedbLibrary();
        for(auto i:db.widgetTypes) kinds.insert(db.types.at(i-1));
        for(const auto &lib:ports()) {
            for(auto i:lib.widgetTypes) if(!lib.types.value(i-1).isEmpty()) kinds.insert(lib.types.at(i-1));
            for(auto i:lib.nativeComponents) if(!lib.types.value(i-1).isEmpty()) kinds.insert(lib.types.at(i-1));
        }
        return kinds;
    }();
    return supported;
}

static thread_local int localDepth=0;
LocalCatalogScope::LocalCatalogScope() {++localDepth;}
LocalCatalogScope::~LocalCatalogScope() {--localDepth;}

static const QVector<Library> &ports() {
    static const auto compiled=[] {
        QVector<Library> entries{calendar(),widgets(1),widgets(2),widgets(3),dataProcessing(),
                                          regularExpressions(false),regularExpressions(true),special(),calculation(),desktop(),
                                          catalog::sqliteLibrary(true),catalog::sqliteLibrary(false),
                                          catalog::structuresLibrary(),
                                          catalog::commobjLibrary(),
                                          catalog::bitmapLibrary(),
                                          catalog::zipLibrary(),
                                          catalog::consoleLibrary(),
                                          catalog::imageconvertLibrary(),
                                          catalog::platformLibrary(),
                                          catalog::edbLibrary(),
                                          catalog::ipcLibrary(),
                                          catalog::threadsLibrary(),
                                          catalog::mysqlLibrary(),
                                          catalog::gridLibrary(),
                                          catalog::chartLibrary(),
                                          catalog::logoLibrary(),
                                          catalog::iext6Library(),
                                          catalog::iext5Library(),
                                          catalog::figuresLibrary(),
                                          catalog::codeeditLibrary(),
                                          catalog::vectorframeLibrary(),
                                          catalog::htmlviewLibrary(),
                                          catalog::vclbaseLibrary(),
                                          catalog::jediLibrary(),
                                          catalog::captureLibrary(),
                                          catalog::extmenuLibrary(),
                                          catalog::oaLibrary(),
                                          catalog::scriptLibrary(),
                                          catalog::xmlLibrary()};
        return entries;
    }();
    if(localDepth) return compiled;
    static const auto catalog=[] {
        auto entries=compiled;
        addBundledSupport(entries);
        return entries;
    }();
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
