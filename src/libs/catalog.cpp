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
                                          special(),desktop(),
                                          catalog::sqliteLibrary(true),catalog::sqliteLibrary(false),
                                          catalog::commobjLibrary(),
                                          catalog::bitmapLibrary(),
                                          catalog::consoleLibrary(),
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
                                          catalog::scriptLibrary()};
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
