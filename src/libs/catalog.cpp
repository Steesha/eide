#include "catalog.hpp"
#include "../support.hpp"

namespace e {
void widgetInterface(Library &lib);
namespace {
using namespace catalog;
Catalog calendarWidgets() {
    Catalog c("CnCalendar", "{18C0788E-59AE-4112-B452-6BF0C1B727FB}", "农历日期支持库", 2, 0, 53);
    c.types << "农历日期框";
    while (c.types.size() < 10)
        c.types << Str{};
    c.types << "农历月历";
    widgetInterface(c);
    return c;
}
Library widgets(int index) {
    Catalog lib =
        index == 1 ? Catalog("iext", "27bb20fdd3e145e4bee3db39ddd6e64c", "扩展界面支持库一", 2, 0, 90)
        : index == 2
            ? Catalog("iext2", "AF6AD80AA4244A59AFB3D83ECF5173CC", "扩展界面支持库二", 2, 0, 118)
            : Catalog("iext3", "{B6F7542F-B8FE-46a8-9605-98856A687097}", "扩展界面支持库三", 3, 1, 111);
    widgetInterface(lib);
    if (index == 2)
        lib.widgetTypes.insert(6);
    if (index == 3)
        lib.widgetTypes.insert(2);
    if (index == 3)
        lib.widgetTypes.insert(1);
    if (index == 2)
        lib.widgetTypes.unite({1, 2, 3, 7});
    if (index == 1) {
        const int values[]{0, 1, 2, 0, 1, 2, 3, 4, 1, 2, 4, 8, 16, 0, 1, 2};
        for (int i = 0; i < 16; ++i)
            lib.constantValues[lib.constants.at(i)] = values[i];
    }
    if (index == 3)
        lib.constantValues["支持库代号"] = "iext3";
    return lib;
}
Catalog compilerIntrinsics() {
    Catalog c("spec", "A512548E76954B6E92C21055517615B0", "特殊功能支持库", 3, 1, 16);
    // The compiler retains argument types and array dimensions for these
    // three variadic commands. A normal source procedure cannot do that.
    constexpr Id any = 0x80000000;
    c.command(4, "调试输出", "e_spec_text", 0, {{"欲输出值", any, optional}},
              "在输出面板中显示一行，以 | 分隔多项数据。");
    c.command(5, "验证", "e_trace_break", 0, {{"欲检查值", any, optional}},
              "计算全部实参，调试时遇到空值或零值暂停。");
    c.command(12, "取文本", "e_spec_text", string, {{"原始文本", any}, {"参数", any, optional}},
              "格式化文本，支持 %s、%t、%T、%n、%N 和数组参数。");
    c.compilerCommands = {4, 5, 12};
    for (int i : c.compilerCommands) {
        c.group[i] = i == 12 ? 4 : 2;
        auto &sig = c.signatures[i];
        sig.english = i == 4 ? "Trace" : i == 5 ? "Verify" : "GetText";
        sig.variadic = true;
        sig.abi->flags |= 32;
    }
    return c;
}
Str compactGuid(Str s) {
    return s.remove('-').remove('{').remove('}').toLower();
}
} // namespace

Library catalog::bundledCompanion(const Str &name) {
    if (name == "spec")
        return compilerIntrinsics();
    if (name == "CnCalendar")
        return calendarWidgets();
    if (name == "iext2")
        return widgets(2);
    if (name == "Figures")
        return figureWidgets();
    if (name == "EVectorAFrame")
        return vectorframeWidgets();
    if (name == "eOALib")
        return oaWidgets();
    return {};
}
void catalog::addImageGroupPlatform(Catalog &c) {
    c.command(2183, "平台转换文档", "e_rich_convert", string, {{"转换结果存放变量", string, ref}});
    c.command(2184, "平台加入图片", "e_image_group_add", integer,
              {{"图片组数据变量", binary, ref}, {"欲加入图片", binary}, {"图片透明色", integer}});
    c.command(2185, "平台合并图片组", "e_image_group_merge", binary,
              {{"图片组数据1", binary}, {"图片组数据2", binary}});
    c.command(2186, "平台提取加入图片", "e_image_group_extract", integer,
              {{"图片组数据变量", binary, ref},
               {"图标所在文件", string},
               {"图标索引", integer},
               {"提取小图标", boolean}});
    c.command(2187, "平台取文件内图标数", "e_icon_count", integer, {{"图标所在文件", string}});
    c.command(2188, "平台删除图片组图片", "e_image_group_remove", boolean,
              {{"图片组数据变量", binary, ref}, {"欲删除图片位置", integer}, {"欲删除图片数目", integer}});
    c.command(2189, "平台取图片组图片数", "e_image_group_count", integer, {{"图片组数据", binary}});
    c.command(2190, "平台建空图片组", "e_image_group_create", binary,
              {{"单一图片宽度", integer}, {"单一图片高度", integer}});
    c.command(2191, "平台取图片组图片", "e_image_group_get", binary,
              {{"图片组数据", binary}, {"欲获取图片位置", integer}, {"透明填充色", integer}});
    c.command(2192, "平台RTF到纯文本", "e_rich_plain", string, {{"RTF文本", string}});
    constexpr Id handle = 0x80000401; // 长整数型 also holds a Win64 HIMAGELIST.
    c.command(2193, "平台保存系统图片组", "e_image_group_save_native", binary, {{"图片组句柄", handle}},
              "读取调用者持有的 Windows 图片组，生成易语言图片组字节集。保留原句柄的所有权。");
    c.command(2194, "平台还原系统图片组", "e_image_group_load_native", handle, {{"图片组数据", binary}},
              "在 Windows 创建图片组，返回的句柄由调用者销毁。失败或不支持时返回零。");
}

void catalog::addCalendarPlatform(Catalog &c) {
    Parameter y{"农历年", integer}, m{"农历月", integer}, d{"农历日", integer}, leap{"是否闰月", boolean};
    Parameter solar{"公历日期", date}, zodiac{"属相序号", integer, ref};
    c.command(2160, "平台农历转公历", "e_lunar_to_solar", boolean,
              {y, m, d, leap, {"转换后公历日期", date, ref}});
    c.command(2161, "平台公历转农历", "e_solar_to_lunar", boolean,
              {solar,
               {"转换后农历年", integer, ref},
               {"转换后农历月", integer, ref},
               {"转换后农历日", integer, ref},
               {"转换后是否闰月", boolean, ref}});
    c.command(2162, "平台取农历月总天数", "e_lunar_month_days", integer, {y, m, leap});
    c.command(2164, "平台取农历闰月", "e_lunar_leap", integer, {y});
    c.command(2165, "平台取农历节气", "e_lunar_term", string, {y, m, d, leap, {"节气序号", integer, ref}});
    c.command(2166, "平台取年属相", "e_year_animal", string, {y, zodiac});
    c.command(2167, "平台取天干地支", "e_stem_branch", string,
              {{"天干序号", integer}, {"地支序号", integer}});
    c.command(2170, "平台取四柱序号", "e_pillar_numbers", boolean,
              {solar,
               {"年柱序号", integer, ref},
               {"月柱序号", integer, ref},
               {"日柱序号", integer, ref},
               {"时柱序号", integer, ref}});
    c.command(2171, "平台取六十甲子纳音", "e_cycle_element", string, {{"六十甲子文本", string}});
    c.command(2172, "平台格式化日期", "e_lunar_format", string, {solar, {"格式化文本", string}});
    c.command(2173, "平台取交节气时刻", "e_solar_term", date,
              {{"公历年份", integer}, {"节气序号", integer}});
    c.command(2174, "平台取属相", "e_solar_animal", string, {solar, zodiac});
}

static const QVector<Library> &ports();
const QSet<Str> &nativeWidgets() {
    static const QSet<Str> supported = [] {
        QSet<Str> kinds{"菜单",       "按钮",       "图形按钮",   "标签",     "编辑框",     "选择框",
                        "单选框",     "分组框",     "组合框",     "列表框",   "选择列表框", "通用对话框",
                        "打印机",     "驱动器框",   "目录框",     "文件框",   "进度条",     "滑块条",
                        "纵向滚动条", "横向滚动条", "画板",       "图片框",   "超级链接框", "时钟",
                        "动画框",     "动画物体",   "颜色选择器", "选择夹",   "高级选择夹", "农历日期框",
                        "农历月历",   "日期框",     "月历",       "树型框",   "工具条",     "超级列表框",
                        "状态条",     "超级按钮",   "分隔条",     "透明标签", "超级编辑框", "IP编辑框",
                        "外形框"};
        const auto db = wedbLibrary();
        for (auto i : db.widgetTypes)
            kinds.insert(db.types.at(i - 1));
        for (const auto &lib : ports()) {
            for (auto i : lib.widgetTypes)
                if (!lib.types.value(i - 1).isEmpty())
                    kinds.insert(lib.types.at(i - 1));
            for (auto i : lib.nativeComponents)
                if (!lib.types.value(i - 1).isEmpty())
                    kinds.insert(lib.types.at(i - 1));
        }
        return kinds;
    }();
    return supported;
}

static thread_local int localDepth = 0;
LocalCatalogScope::LocalCatalogScope() {
    ++localDepth;
}
LocalCatalogScope::~LocalCatalogScope() {
    --localDepth;
}

static const QVector<Library> &ports() {
    static const auto compiled = [] {
        QVector<Library> entries{widgets(1),
                                 widgets(3),
                                 catalog::platformLibrary(),
                                 catalog::gridLibrary(),
                                 catalog::chartLibrary(),
                                 catalog::logoLibrary(),
                                 catalog::iext6Library(),
                                 catalog::iext5Library(),
                                 catalog::codeeditLibrary(),
                                 catalog::htmlviewLibrary(),
                                 catalog::vclbaseLibrary(),
                                 catalog::jediLibrary(),
                                 catalog::captureLibrary(),
                                 catalog::extmenuLibrary(),
                                 catalog::scriptLibrary()};
        return entries;
    }();
    if (localDepth)
        return compiled;
    static const auto catalog = [] {
        auto entries = compiled;
        addBundledSupport(entries);
        return entries;
    }();
    return catalog;
}
QStringList nativeLibraryNames() {
    QStringList result{"krnln"};
    for (const auto &lib : ports())
        result << lib.name;
    return result;
}
Library nativeLibrary(const Str &name, const Str &guid) {
    for (const auto &lib : ports())
        if (!name.compare(lib.name, Qt::CaseInsensitive) &&
            (guid.isEmpty() || compactGuid(guid) == compactGuid(lib.guid)))
            return lib;
    return {};
}
} // namespace e
