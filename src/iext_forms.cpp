#include "legacy.hpp"
#include "libs/iext_rows.hpp"
#include "libs/menu_design.hpp"

// Many core and extended controls use a fixed property block followed
// by independent length-prefixed objects. Keep old versions, private bits and
// unedited strings verbatim, including files with noncanonical GBK bytes.
namespace e::legacy {
namespace {
struct Format {
    QStringList keys;
    QVector<Id> defaults;
    QStringList blobs;
    int versions = 1;
    int fields(int version) const {
        if (versions == 3)
            return version + 15;
        if (blobs.contains("背景图片") && version == 1)
            return 3;
        return keys.size();
    }
    QStringList payloads(int version) const {
        if (versions == 2 && version == 1)
            return blobs.contains("背景图片") ? QStringList{"背景图片"} : QStringList{"图片"};
        return blobs;
    }
};
const Format *format(const Str &type) {
    static const Format drop{Str("+接收文本 +接收超文本 +接收URL +接收文件").split(' '), {0, 0, 0, 0}, {}};
    static const Format html{Str("字体大小 +离线浏览 +静默").split(' '), {2, 0, 0}, {"地址"}};
    if (type == "拖放对象")
        return &drop;
    if (type == "超文本浏览框")
        return &html;
    static const Format tree{
        Str("边框 文本颜色 背景颜色 +显示加减框 +显示连线 +显示根部线 +允许编辑 +始终显示选择项 现行选中项 行高")
            .split(' '),
        {1, 0, 0xffffff, 1, 1, 0, 0, 0, 0, 0xffffffff},
        {"字体", "图片组", "项目"}};
    static const Format bar{Str("背景颜色 位置 +平面 +上边线 +列表方式 +允许多行 起始空白").split(' '),
                            {0xff000000, 0, 1, 1, 0, 1, 0},
                            {"字体", "图片组", "热点图片组", "禁止图片组", "工具条按钮"}};
    static const Format list{
        Str("边框 文本颜色 文本背景色 背景颜色 类型值 图标对齐方式 +自动排列图标 +标题自动换行 +无表头 "
            "+表头可单击 +整行选择 +显示表格线 +表列可拖动 +热点跟踪 +手形指针 +标注非热点 +标注热点 "
            "+允许编辑 排序方式 +是否有检查框 +平面滚动条 +单一选择 现行选中项 +始终显示选择项")
            .split(' '),
        {1, 0, 0xffffff, 0xffffff, 0, 0, 1, 1, 0, 1, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 0xffffffff, 0},
        {"字体", "表头图片组", "图片组", "报表列", "状态图片组", "表项"}};
    static const Format status{
        Str("背景颜色 位置 +尺寸调节器").split(' '), {0xff000000, 0, 0}, {"字体", "图片组", "状态栏数据"}};
    static const Format graphic{Str("类型值 +选中 透明颜色").split(' '),
                                {0, 0, 0xff000000},
                                {"正常图片", "点燃图片", "按下图片", "禁止图片"}};
    if (type == "图形按钮")
        return &graphic;
    static const Format board{
        Str("边框 画板背景色 底图方式 +自动重画 绘画单位 画笔类型 画出方式 画笔粗细 画笔颜色 刷子类型 刷子颜色 文本颜色 文本背景颜色")
            .split(' '),
        {0, 0xff000000, 1, 0, 0, 1, 12, 0, 0, 1, 0xffffff, 0, 0xff000000},
        {"字体", "底图"}};
    static const Format picture{Str("边框 背景颜色 显示方式 +播放动画").split(' '),
                                {0, 0xff000000, 0, 1},
                                {"图片", "数据源", "数据列"},
                                2};
    static const Format link{Str("类型值 文本颜色 访问后的颜色 热点颜色 背景颜色 边框").split(' '),
                             {1, 0xff0000, 128, 0xff9933, 0xff000000, 0},
                             {"字体", "标题", "电子信箱地址", "Internet地址"}};
    static const Format printer{
        Str("绘画单位 画笔类型 画出方式 画笔粗细 画笔颜色 刷子类型 刷子颜色 文本颜色 文本背景颜色 "
            "左边空 顶边空 右边空 底边空 打印份数 +多份打印方式 最小页号 最大页号 首页页号 末页页号 打印选择区")
            .split(' '),
        {1, 1, 12, 0, 0, 1,          0xffffff,   0, 0xff000000, 0,
         0, 0, 0,  1, 0, 0xffffffff, 0xffffffff, 1, 0xffffffff, 0xffffffff},
        {"打印作业名", "字体"}};
    if (type == "打印机")
        return &printer;
    if (type == "画板")
        return &board;
    if (type == "图片框")
        return &picture;
    if (type == "超级链接框")
        return &link;
    static const Format stage{
        Str("边框 背景颜色 显示方式 画笔类型 画出方式 画笔粗细 画笔颜色 刷子类型 刷子颜色 文本颜色 文本背景颜色")
            .split(' '),
        {0, 0xff000000, 0, 1, 12, 0, 0, 1, 0xffffff, 0, 0xff000000},
        {"字体", "背景图片"},
        2};
    static const Format sprite{
        Str("文本颜色 +自动取透明色 透明色 透明度 缩放比 +播放动画 动画间隔时间 动画自动销毁 趋向色 "
            "趋向程度 亮度 层次 角度 +旋转跟随 生存时间 +允许碰撞 类型值 翻转")
            .split(' '),
        {0, 0, 0xff000000, 0, 1000, 0, 0, 0, 0xffffff, 0, 0, 0, 0, 0, 0, 0, 0, 0},
        {"文字", "字体", "图片", "创建声音", "销毁声音", "碰撞声音"},
        3};
    if (type == "动画框")
        return &stage;
    if (type == "动画物体")
        return &sprite;
    if (type == "树型框")
        return &tree;
    if (type == "工具条")
        return &bar;
    if (type == "超级列表框")
        return &list;
    if (type == "状态条")
        return &status;
    return nullptr;
}
bool plain(const Str &key) {
    return key == "地址" || key == "打印作业名" || key == "文字" || key == "标题" ||
           key == "电子信箱地址" || key == "Internet地址" || key == "数据源" || key == "数据列";
}
bool collection(const Str &key) {
    return key == "项目" || key == "表项" || key == "报表列" || key == "工具条按钮";
}
struct Block {
    Id version = 1;
    QVector<Id> values;
    QMap<Str, Bytes> parts;
    Bytes extra;
    bool check = false;
    int states = 2;
    bool parse(const Format &spec, const Bytes &data) {
        values = spec.defaults;
        version = spec.versions;
        if (data.isEmpty())
            return true;
        try {
            Reader r(data);
            version = r.u32();
            if (version > Id(spec.versions) || (!version && !spec.blobs.contains("项目")))
                return false;
            for (int i = 0; i < spec.fields(version); ++i)
                values[i] = r.u32();
            for (auto &key : spec.payloads(version))
                parts[key] = r.blob();
            if (version == 0) {
                if (r.u32() != 1)
                    return false;
                check = r.u32() != 0;
                states = qint32(r.u32());
                parts["检查框图片组"] = r.blob();
            }
            extra = r.take(r.left());
            return true;
        } catch (const Error &) {
            return false;
        }
    }
};
} // namespace
void readExtended(Json &c, const Bytes &data, const Project &p, const List &refs) {
    if (c["类型"] == "超级菜单") {
        menu::Design style;
        if (!style.restore(data))
            return;
        c["配色方案"] = style.scheme;
        for (int i = 0; i < menu::colors.size(); ++i)
            c[menu::colors.at(i)] = style.value[i];
        c["菜单条底图"] = style.background;
        c["菜单项图片索引"] = style.iconsById();
        c["字体数据"] = bin(style.fontData);
        for (auto ref : refs) {
            auto file = ref.toObject()["资源"].toString();
            if (!file.isEmpty() && p.files.value(file) == style.images) {
                c["菜单项图片组"] = file;
                break;
            }
        }
        return;
    }
    auto spec = format(c["类型"].toString());
    Block block;
    if (!spec || data.isEmpty() || !block.parse(*spec, data))
        return;
    for (int i = 0; i < spec->keys.size(); ++i) {
        auto key = spec->keys[i];
        if (key.startsWith('+'))
            c[key.mid(1)] = bool(block.values[i]);
        else
            c[key] = qint32(block.values[i]);
    }
    if (spec->blobs.contains("项目")) {
        c["是否有检查框"] = block.check;
        c["检查框状态数"] = block.states;
    }
    for (auto it = block.parts.cbegin(); it != block.parts.cend(); ++it) {
        if (collection(it.key())) {
            try {
                c[it.key()] = unpackRows(it.key(), it.value());
            } catch (const Error &) { /* A different private record layout stays opaque. */
            }
        } else if (plain(it.key()))
            c[it.key()] = gb(it.value());
        else if (it.key() == "字体" && !it.value().isEmpty())
            c["字体数据"] = bin(it.value());
        else if (!it.value().isEmpty() && (it.value().startsWith("MITL") || spec->versions > 1 ||
                                           it.key() == "底图" || it.key().endsWith("图片"))) {
            for (auto ref : refs) {
                auto name = ref.toObject()["资源"].toString();
                if (!name.isEmpty() && p.files.value(name) == it.value()) {
                    c[it.key()] = name;
                    break;
                }
            }
        }
    }
}
Bytes writeExtended(const Json &c, const Project &p, const Bytes &data) {
    if (c["类型"] == "超级菜单") {
        menu::Design style;
        if (!data.isEmpty() && !style.restore(data))
            return data;
        if (data.isEmpty() && c.contains("原格式") && !c.contains("配色方案") &&
            !c.contains("菜单项图片索引") && !c.contains("菜单项图片组") && !c.contains("字体数据") &&
            !c.contains("菜单条底图") &&
            std::none_of(menu::colors.cbegin(), menu::colors.cend(),
                         [&](const Str &name) { return c.contains(name); }))
            return data;
        if (c.contains("配色方案") && c["配色方案"].toInt() != style.scheme)
            style.select(c["配色方案"].toInt());
        for (int i = 0; i < menu::colors.size(); ++i) {
            auto name = menu::colors.at(i);
            if (c.contains(name))
                style.value[i] = c[name].toInt();
        }
        if (c.contains("菜单项图片组")) {
            const auto ref = c["菜单项图片组"].toString();
            require(ref.isEmpty() || p.paths("资源").contains(ref), "找不到菜单项图片组 " + ref);
            style.images = p.files.value(ref);
        }
        if (c.contains("菜单条底图")) {
            style.background = c["菜单条底图"].toInt();
            require(style.background >= -32768 && style.background <= 32767, "菜单条底图超出原版编号范围");
        }
        if (c.contains("字体数据")) {
            style.fontData = bytes(c["字体数据"]);
            require(style.fontData.isEmpty() || style.fontData.size() == 60, "菜单项字体记录长度无效");
        }
        if (c["菜单项图片索引"].isArray())
            style.indices = menu::Design::packed(c["菜单项图片索引"].toArray());
        return style.encode();
    }
    auto spec = format(c["类型"].toString());
    Block block;
    if (!spec || !block.parse(*spec, data))
        return data;
    bool changed = !c.contains("原格式");
    for (int i = 0; i < spec->keys.size(); ++i) {
        auto key = spec->keys[i];
        bool flag = key.startsWith('+');
        if (flag)
            key = key.mid(1);
        if (!c.contains(key))
            continue;
        auto &n = block.values[i];
        auto v = c[key];
        if (flag && v.toBool() == bool(n))
            continue;
        Id next = flag ? Id(v.toBool()) : Id(v.toInt());
        if (n != next && spec->versions > 1)
            while (i >= spec->fields(block.version))
                ++block.version;
        changed |= n != next;
        n = next;
    }
    auto keys = spec->blobs;
    if (keys.contains("字体") && c.contains("字体数据")) {
        auto font = bytes(c["字体数据"]);
        if (font != block.parts.value("字体")) {
            if (spec->versions == 2)
                block.version = 2;
            block.parts["字体"] = font;
            changed = true;
        }
    }
    if (keys.contains("项目")) {
        bool check = c["是否有检查框"].toBool(block.check);
        int states = c["检查框状态数"].toInt(block.states);
        if (check != block.check || states != block.states || c.contains("检查框图片组")) {
            changed |= check != block.check || states != block.states || block.version != 0;
            block.version = 0;
            block.check = check;
            block.states = states;
        }
        if (!block.version)
            keys << "检查框图片组";
    }
    for (auto &key : keys) {
        if (!c.contains(key))
            continue;
        auto &part = block.parts[key];
        if (collection(key)) {
            auto rows = c[key].toArray();
            if (unpackRows(key, part) == rows)
                continue;
            part = packRows(key, rows);
            changed = true;
        } else if (plain(key)) {
            if (gb(part) == c[key].toString())
                continue;
            if (key == "数据列" || key == "数据源")
                block.version = 2;
            part = toGb(c[key].toString());
            changed = true;
        } else if (key == "底图" || key.endsWith("图片组") || key.endsWith("图片") ||
                   key.endsWith("声音")) {
            auto ref = c[key].toString();
            require(ref.isEmpty() || p.files.contains(ref), "缺少组件资源 " + ref);
            auto value = p.files.value(ref);
            changed |= part != value;
            part = value;
        }
    }
    if (!changed)
        return data;
    Bytes out = dword(block.version) + pack(block.values.mid(0, spec->fields(block.version)));
    for (auto &key : spec->payloads(block.version))
        out += blob(block.parts[key]);
    if (!block.version)
        out += dword(1) + dword(block.check) + dword(block.states) + blob(block.parts["检查框图片组"]);
    return out + block.extra;
}
} // namespace e::legacy
