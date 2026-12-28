#include "project.hpp"

namespace e {
void widgetInterface(Library &lib);
namespace {
constexpr Id integer=0x80000301,boolean=0x80000002,date=0x80000003,string=0x80000004,binary=0x80000005;
constexpr Id optional=2,ref=4;
struct Parameter {const char *name; Id type; Id flags=0;};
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
        sig.result=basicType(result);
        for(const auto &arg:args) {
            auto value=Str(arg.name)+" "+basicType(arg.type);
            if(arg.flags&ref) value+=" 参考";
            if(arg.flags&optional) value="["+value+"]";
            sig.args<<value;
            sig.abi->parameters.append({arg.type,arg.flags});
        }
        group[ordinal]=1;
        commands[ordinal]=name;
        signatures[ordinal]=sig;
        help[ordinal]=description;
        if(symbol) nativeSymbols[ordinal]=symbol;
    }
};
Catalog calendar() {
    Catalog c("CnCalendar","{18C0788E-59AE-4112-B452-6BF0C1B727FB}","农历日期支持库",2,0,53);
    c.types=Str("农历日期框 天干 地支 属相 节气      农历月历").split(' ');
    c.constants<<"支持库代号";
    auto enumeration=[&](int index,QString values) {
        int n=0;
        for(auto &value:values.split(' ')) c.enums[index][value]=++n;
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
    if(index==2) {
        lib.categories=QStringList{"文档转换","图片组"};
        for(int i=23;i<=32;++i) lib.group[i]=i==23 || i==32?1:2;
    }
    return lib;
}
Str compactGuid(Str s) {return s.remove('-').remove('{').remove('}').toLower();}
} // namespace

const QSet<Str> &nativeWidgets() {
    static const QSet<Str> supported{"按钮","图形按钮","标签","编辑框","选择框","单选框","分组框","组合框","列表框",
        "进度条","滑块条","纵向滚动条","横向滚动条","画板","图片框","时钟","颜色选择器","选择夹","高级选择夹",
        "农历日期框","农历月历","日期框","月历","状态条","超级按钮","分隔条","透明标签","超级编辑框","IP编辑框","外形框"};
    return supported;
}

Library nativeLibrary(const Str &name,const Str &guid) {
    static const QVector<Library> catalog{calendar(),widgets(1),widgets(2),widgets(3)};
    for(const auto &lib:catalog)
        if(!name.compare(lib.name,Qt::CaseInsensitive) && (guid.isEmpty() || compactGuid(guid)==compactGuid(lib.guid)))
            return lib;
    return {};
}
} // namespace e
