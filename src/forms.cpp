#include "legacy.hpp"
#include "hierarchy.hpp"
#include "formassets.hpp"
#include "libs/advancedtabs_format.hpp"
#include "libs/iext_rows.hpp"
#include <array>

namespace e::legacy {
namespace {
Str extension(const Bytes &b) {
    if (b.startsWith("MITL") && b.mid(8, 2) == "IL")
        return ".eimg";
    if (b.startsWith("BM"))
        return ".bmp";
    if (b.startsWith("\x89PNG\r\n\x1a\n"))
        return ".png";
    if (b.startsWith("GIF87a") || b.startsWith("GIF89a"))
        return ".gif";
    if (b.startsWith("\xff\xd8\xff"))
        return ".jpg";
    if (b.startsWith("RIFF") && b.mid(8, 4) == "WAVE")
        return ".wav";
    if (b.startsWith("MThd"))
        return ".mid";
    if (b.startsWith("ID3"))
        return ".mp3";
    if (b.startsWith(Bytes("\0\0\1\0", 4)) && b.size() > 22)
        return ".ico";
    return ".bin";
}
Id at(const Bytes &b, int i) {
    require(i >= 0 && i <= b.size() - 4, "窗口属性长度无效");
    return qFromLittleEndian<Id>(b.constData() + i);
}

// Serialized control data is private to each library. Preserve unrecognised
// fields in sequence. Only split length-prefixed payloads with known layouts.
List parts(Project &p, const Str &name, const Bytes &data) {
    List output;
    int prev = 0;
    for (int i = 0; i + 16 <= data.size(); ++i) {
        Id n = at(data, i);
        if (n < 12 || n > Id(data.size() - i - 4))
            continue;
        auto kind = extension(data.mid(i + 4, qMin(32, int(n))));
        if (kind == ".bin")
            continue;
        if (kind == ".ico" &&
            (n < 40 || at(data, i + 22) >= n || at(data, i + 18) > n || !at(data, i + 18)))
            continue;
        if (kind == ".bmp" && at(data, i + 6) != n)
            continue;
        if (i > prev)
            output.append(bin(data.mid(prev, i - prev)));
        auto path = addResource(p, name, data.mid(i + 4, n));
        output.append(Json{{"资源", path}});
        prev = i + 4 + n;
        i = prev - 1;
    }
    if (prev < data.size())
        output.append(bin(data.mid(prev)));
    return output;
}
Bytes join(const Project &p, const List &list) {
    Bytes b;
    for (auto v : list) {
        if (v.isString())
            b += bytes(v);
        else {
            auto ref = v.toObject()["资源"].toString();
            require(p.files.contains(ref), "找不到组件资源 " + ref);
            b += blob(p.files[ref]);
        }
    }
    return b;
}

// Every visual object starts with a variable-size header shared by the IDE.
// Child IDs are ordered back to front within their parent. Zero separates
// pages of a tab control. The mouse pointer and tag change all later offsets.
Bytes common(const Bytes &q, Json &c, Json &layout) {
    if (q.size() < 77)
        return q.mid(20);
    Reader r(q);
    r.skip(20);
    auto reserved = r.u32(), parent = r.u32(), n = r.u32();
    require(n <= Id(r.left() / 4), "子组件数量错误");
    auto children = numbers(r.take(n * 4));
    auto mouse = r.blob();
    auto tag = r.zero();
    auto reserved2 = r.u32(), flags = r.u32(), order = r.u32();
    // Older projects can keep their event table inline. Its length moves
    // the control-specific payload, including list data and captions.
    auto eventCount = r.u32();
    if (reserved || reserved2 || mouse.size() < 4 || r.left() < 20 || eventCount > Id((r.left() - 20) / 8))
        return q.mid(20);
    auto events = r.take(int(eventCount) * 8);
    if (r.take(20) != Bytes(20, 0))
        return q.mid(20);
    if (eventCount)
        layout["内嵌事件"] = bin(events);
    layout["通用属性"] = true;
    if (parent)
        c["父组件编号"] = double(parent);
    if (!children.isEmpty()) {
        List list;
        for (auto child : children)
            list.append(double(child));
        c["子组件编号"] = list;
    }
    c["鼠标指针"] = qint32(at(mouse, 0));
    if (mouse.size() > 4)
        layout["指针图形"] = bin(mouse.mid(4));
    c["标记"] = gb(tag);
    if (tag != toGb(gb(tag)))
        layout["标记原值"] = bin(tag);
    c["可视"] = bool(flags & 1);
    c["禁止"] = bool(flags & 2);
    c["可停留焦点"] = bool(flags & 4);
    if (flags & ~7u)
        layout["其它标志"] = double(flags & ~7u);
    if (order)
        c["停留次序"] = qint32(order);
    return r.take(r.left());
}
Bytes emitCommon(const Json &c, const Json &layout, Id type) {
    if (!layout.isEmpty() && !layout["通用属性"].toBool())
        return {};
    auto parent = c["父组件编号"];
    auto children = c["子组件编号"].toArray();
    Bytes data = dword(0) + dword(parent.isDouble() ? id(parent) : 0) + dword(children.size());
    for (auto v : children)
        data += dword(id(v));
    data += blob(dword(c["鼠标指针"].toInt()) + bytes(layout["指针图形"]));
    auto tag = c["标记"].toString();
    auto raw = bytes(layout["标记原值"]);
    data += layout.contains("标记原值") && gb(raw) == tag ? raw + '\0' : zstr(tag);
    Id flags = layout.contains("其它标志") ? id(layout["其它标志"]) : 0;
    if (c["可视"].toBool(true))
        flags |= 1;
    if (c["禁止"].toBool())
        flags |= 2;
    if (c["可停留焦点"].toBool(type == 0x1000b || type == 0x10005 || type == 0x1000c || type == 0x1000d))
        flags |= 4;
    auto events = bytes(layout["内嵌事件"]);
    require(events.size() % 8 == 0, "组件内嵌事件长度无效");
    return data + dword(0) + dword(flags) + dword(c["停留次序"].toInt()) + dword(events.size() / 8) +
           events + Bytes(20, 0);
}
struct Property {
    const char *name;
    int index;
    bool flag = false;
    Id mask = ~Id(0);
};
QVector<Property> fields(Id type, const Json &control, const Bytes &data) {
    if (control["类型"] == "透明标签" && data.size() >= 28 && at(data, 0) == 1)
        return {{"效果", 1},
                {"文本颜色", 2},
                {"横向对齐方式", 3},
                {"纵向对齐方式", 4},
                {"是否自动折行", 5, true, 1}};
    if (control["类型"] == "分隔条" && data.size() >= 12 && at(data, 0) == 1)
        return {{"背景颜色", 1}, {"方向", 2}};
    if (control["类型"] == "超级按钮" && data.size() >= 76 && (at(data, 0) == 1 || at(data, 0) == 2))
        return {{"按钮风格", 1},          {"选择框方式", 2, true},  {"选中", 3, true},
                {"对齐方式", 4},          {"压入方式", 5},          {"绘制边框", 6, true},
                {"绘制焦点", 7, true},    {"通常图片透明色", 8},    {"点燃图片透明色", 9},
                {"使用默认色", 10, true}, {"标准音提示", 11, true}, {"默认类型", 12},
                {"通常前景色", 13},       {"通常背景色", 14},       {"点燃前景色", 15},
                {"点燃背景色", 16},       {"焦点前景色", 17},       {"焦点背景色", 18}};
    if (control["类型"] == "超级编辑框" && data.size() >= 44 && at(data, 0) == 1)
        return {{"内容格式", 1},           {"边框", 2},           {"背景颜色", 3},
                {"是否允许多行", 4, true}, {"自动换行", 5, true}, {"只读", 6, true},
                {"隐藏选择", 7, true},     {"最大允许长度", 8},   {"起始选择位置", 9},
                {"被选择字符数", 10}};
    switch (type) {
        case 0x10001:
            return {{"边框", 1},
                    {"底色", 3},
                    {"控制按钮", 6, true},
                    {"最大化按钮", 7, true},
                    {"最小化按钮", 8, true}};
        case 0x10005:
            return {{"边框", 1},           {"文本颜色", 2},     {"背景颜色", 3},
                    {"隐藏选择", 4, true}, {"最大允许长度", 5}, {"是否允许多行", 6, true},
                    {"滚动条", 7},         {"对齐方式", 8},     {"输入方式", 9}};
        case 0x10007:
            return {{"背景颜色", 1}, {"外形", 2},     {"线条效果", 3}, {"线型", 4},
                    {"线宽", 5},     {"线条颜色", 6}, {"填充颜色", 7}};
        case 0x10009:
            return {{"对齐方式", 1}, {"文本颜色", 2}, {"背景颜色", 3}};
        case 0x1000a:
            return {{"效果", 1},           {"渐变边框宽度", 2},
                    {"边框", 3},           {"渐变边框颜色1", 4},
                    {"渐变边框颜色2", 5},  {"渐变边框颜色3", 6},
                    {"文本颜色", 7},       {"背景颜色", 8},
                    {"底图方式", 9},       {"渐变背景方式", 10},
                    {"渐变背景颜色1", 11}, {"渐变背景颜色2", 12},
                    {"渐变背景颜色3", 13}, {"横向对齐方式", 14},
                    {"纵向对齐方式", 15},  {"是否自动折行", 16, true}};
        case 0x1000b:
            return {{"横向对齐方式", 2}, {"纵向对齐方式", 3}};
        case 0x1000c:
        case 0x1000d:
            return {{"文本颜色", 6}, {"背景颜色", 7}, {"选中", 8, true}};
        case 0x1000e:
            return {{"类型值", 1},   {"最大文本长度", 2}, {"自动排序", 5, true}, {"行间距", 6},
                    {"文本颜色", 7}, {"背景颜色", 8},     {"现行选中项", 9}};
        case 0x1000f:
            return {{"边框", 1},     {"自动排序", 2, true}, {"多列", 3, true},         {"行间距", 4},
                    {"文本颜色", 5}, {"背景颜色", 6},       {"允许选择多项", 7, true}, {"现行选中项", 8}};
        case 0x10010:
            return {{"边框", 1},   {"自动排序", 2, true}, {"多列", 3, true},
                    {"行间距", 4}, {"单选", 5, true},     {"现行选中项", 6}};
        case 0x10011:
        case 0x10012:
            return {{"最小位置", 1}, {"最大位置", 2}, {"页改变值", 3},
                    {"行改变值", 4}, {"位置", 5},     {"允许拖动跟踪", 6, true}};
        case 0x10013:
            return {{"边框", 1},     {"方向", 2},     {"显示方式", 3},
                    {"最小位置", 4}, {"最大位置", 5}, {"位置", 6}};
        case 0x10014:
            return {{"边框", 1},           {"方向", 2},       {"刻度类型", 3},  {"单位刻度值", 4},
                    {"允许选择", 5, true}, {"首选择位置", 6}, {"选择长度", 7},  {"页改变值", 8},
                    {"行改变值", 9},       {"最小位置", 10},  {"最大位置", 11}, {"位置", 12}};
        case 0x10015:
            return {{"表头方向", 1}, {"允许多行表头", 2, true}, {"现行子夹", 3}};
        case 0x1001a:
            return {{"边框", 1}, {"背景颜色", 2}};
        case 0x1001b:
            return {{"允许选择多项", 1, true}, {"通常", 2, true}, {"存档", 3, true}, {"只读", 4, true},
                    {"系统", 5, true},         {"隐藏", 6, true}, {"边框", 11},      {"文本颜色", 12},
                    {"背景颜色", 13}};
        case 0x1001c:
            return {{"颜色", 1}};
        case 0x1001f:
            return {{"类型值", 1},
                    {"初始过滤器", 2},
                    {"创建时提示", 3, true},
                    {"文件必须存在", 4, true},
                    {"文件覆盖提示", 5, true},
                    {"目录必须存在", 6, true},
                    {"不改变目录", 7, true},
                    {"字体颜色", 8},
                    {"加粗", 9, true},
                    {"倾斜", 10, true},
                    {"删除线", 11, true},
                    {"下划线", 12, true},
                    {"字体大小", 13},
                    {"帮助命令", 14},
                    {"帮助标志值", 15}};
        case 0x10020:
            return {{"时钟周期", 1}};
        case 0x10029:
            if (data.size() >= 44 && at(data, 0) == 1)
                return {{"表格线颜色", 1},         {"背景颜色", 2},           {"缩放比", 3},
                        {"允许选择块", 4, true},   {"显示标尺", 5, true},     {"显示空表格线", 6, true},
                        {"禁止调整行高", 7, true}, {"禁止调整列宽", 8, true}, {"允许粘贴扩展", 9, true}};
            break;
        case 0x1002a:
            if (data.size() >= 20 && at(data, 0) == 1)
                return {{"只读", 1, true}, {"允许添加", 2, true}, {"允许删除", 3, true}};
            break;
        case 0x1002b:
            if (data.size() >= 12 && at(data, 0) == 1)
                return {{"初始行数", 1}, {"初始列数", 2}};
            break;
        case 0x1002c:
            if (data.size() >= 12 && (at(data, 0) == 1 || at(data, 0) == 2))
                return {{"字节集字段处理", 1}};
            break;
        default:
            return {};
    }
    return {};
}
// The editor's password character occupies two bytes. The remaining
// integers in its fixed prefix are unaligned, followed by a LOGFONT blob.
constexpr const char *editorFields[]{"转换方式",     "调节器方式",   "调节器底限值",
                                     "调节器上限值", "起始选择位置", "被选择字符数"};
Str maskChar(const Bytes &data) {
    auto raw = data.mid(40, 2);
    int end = raw.indexOf('\0');
    return gb(end < 0 ? raw : raw.left(end));
}
void readFields(Json &c, const Bytes &data, Id type) {
    if (type == 0x10005 && data.size() >= 66) {
        c["密码遮盖字符"] = maskChar(data);
        for (int i = 0; i < 6; ++i)
            c[editorFields[i]] = qint32(at(data, 42 + i * 4));
    }
    if (data.size() < 4)
        return;
    for (auto &field : fields(type, c, data)) {
        int pos = 4 * field.index;
        if (pos + 4 > data.size())
            break;
        auto value = at(data, pos);
        c[field.name] = field.flag ? QJsonValue(bool(value & field.mask)) : QJsonValue(qint32(value));
    }
}
Bytes writeFields(const Json &c, Bytes data, Id type) {
    if (type == 0x10005 && data.size() >= 66) {
        if (c.contains("密码遮盖字符") && c["密码遮盖字符"].toString() != maskChar(data)) {
            auto s = c["密码遮盖字符"].toString();
            auto mask = toGb(s);
            require(s.size() <= 1 && mask.size() <= 2 && !mask.contains('\0'),
                    "密码遮盖字符只能设置一个可写入易程序的字符");
            data.replace(40, 2, mask.leftJustified(2, '\0'));
        }
        for (int i = 0; i < 6; ++i)
            if (c.contains(editorFields[i]))
                data.replace(42 + i * 4, 4, dword(c[editorFields[i]].toInt()));
    }
    for (auto &field : fields(type, c, data)) {
        int pos = 4 * field.index;
        if (pos + 4 > data.size())
            break;
        if (!c.contains(field.name))
            continue;
        auto value = c[field.name];
        auto original = at(data, pos);
        if (field.flag && value.toBool() == bool(original & field.mask))
            continue;
        data.replace(pos, 4,
                     dword(field.flag ? (original & ~field.mask) | Id(value.toBool()) : Id(value.toInt())));
    }
    return data;
}
struct TabNames {
    int offset = 0, tail = 0;
    List names;
    bool parse(const Bytes &data) {
        if (data.size() < 24)
            return false;
        try {
            Reader r(data);
            auto version = r.u32();
            if (version != 2 && version != 3)
                return false;
            r.skip(version == 3 ? 24 : 16);
            r.blob();
            int count = r.u16();
            if (count < 1 || count > 4096)
                return false;
            offset = r.pos;
            for (int i = 0; i < count; ++i) {
                auto raw = r.blob();
                auto name = gb(raw);
                if (toGb(name) != raw)
                    return false;
                names.append(name);
            }
            tail = r.pos;
            return true;
        } catch (const Error &) {
            return false;
        }
    }
    Bytes update(Bytes data, const List &titles) const {
        if (titles == names)
            return data;
        require(!titles.isEmpty() && titles.size() <= 4096, "子夹数量必须在 1 至 4096 之间");
        Bytes entries;
        for (auto title : titles)
            entries += string(title.toString());
        data.replace(offset, tail - offset, entries);
        data.replace(offset - 2, 2, word(titles.size()));
        return data;
    }
};
void readAdvancedTabs(Json &c, const Bytes &raw, const Project &p, const List &refs) {
    tabdata::Design design;
    if (!design.parse(raw))
        return;
    List titles;
    for (const auto &page : design.pages.items)
        titles.append(gb(page.name));
    c["页标题"] = titles;
    c["字体数据"] = bin(design.font);
    design.visit([&](const Str &key, int n) {
        c[key] = tabdata::flags.contains(key) ? QJsonValue(bool(n)) : QJsonValue(n);
    });
    for (int i = 0; i < tabdata::images.size(); ++i) {
        if (design.assets[i].isEmpty())
            continue;
        for (auto ref : refs) {
            auto path = ref.toObject()["资源"].toString();
            if (!path.isEmpty() && p.files.value(path) == design.assets[i]) {
                c[tabdata::images[i]] = path;
                break;
            }
        }
    }
}
Bytes writeAdvancedTabs(const Json &c, const Project &p, const Bytes &raw) {
    tabdata::Design design;
    if (c.contains("原格式") || !raw.isEmpty()) {
        if (!design.parse(raw))
            return raw;
    }
    if (c.contains("页标题") || design.pages.items.isEmpty()) {
        auto names = c.value("页标题").toArray(List{"子夹1"});
        require(!names.isEmpty() && names.size() <= tabdata::maximum, "子夹数量必须在 1 至 4096 之间");
        design.pages.items.resize(names.size());
        for (int i = 0; i < names.size(); ++i) {
            auto &bytes = design.pages.items[i].name;
            auto title = names.at(i).toString();
            if (gb(bytes) != title)
                bytes = toGb(title);
        }
    }
    if (c.contains("字体数据")) {
        auto font = bytes(c["字体数据"]);
        require(font.isEmpty() || font.size() == 60, "高级选择夹字体长度无效");
        if (!font.isEmpty())
            design.font = font;
    }
    for (int i = 0; i < tabdata::images.size(); ++i) {
        const auto &key = tabdata::images[i];
        if (!c.contains(key))
            continue;
        auto path = c[key].toString();
        require(path.isEmpty() || p.paths("资源").contains(path), "找不到组件资源 " + path);
        design.assets[i] = p.files.value(path);
    }
    if (c.contains("不点燃选中子夹") && design.tail.size() < tabdata::options.size()) {
        design.version = 6;
        design.tail.resize(tabdata::options.size());
    }
    design.visit([&](const Str &key, int &n) {
        if (!c.contains(key))
            return;
        if (tabdata::flags.contains(key)) {
            if (c[key].toBool() != bool(n))
                n = c[key].toBool();
        } else
            n = c[key].toInt();
    });
    return design.bytes();
}
int caption(const Bytes &q, Id type, const Str &name) {
    if (q.size() >= 8 &&
        (name == "超级按钮" || name == "透明标签" || name == "IP编辑框" || name == "超级编辑框")) {
        try {
            Reader r(q);
            if (name == "超级按钮") {
                r.skip(76);
                for (int i = 0; i < 5; ++i)
                    r.blob();
            } else if (name == "透明标签") {
                r.skip(24);
                r.blob();
            } else if (name == "超级编辑框") {
                r.skip(44);
            } else {
                r.skip(4);
                r.blob();
            }
            int offset = r.pos;
            auto data = r.blob();
            if (data.contains('\0') || toGb(gb(data)) != data)
                return -1;
            if (name == "超级按钮")
                r.blob();
            else if (r.left())
                return -1;
            return offset;
        } catch (const Error &) {
            return -1;
        }
    }
    if (q.size() < 8 || (type >> 16) != 1)
        return -1;
    int kind = type & 65535;
    int trail;
    switch (kind) {
        case 1:
            trail = 4;
            break;
        case 5:
        case 10:
        case 12:
            trail = at(q, 0) >= 2 ? 8 : 0;
            break;
        case 11:
        case 9:
        case 13:
            trail = 0;
            break;
        default:
            return -1;
    }
    int end = q.size() - trail;
    if (kind == 5 && q.size() >= 74 && at(q, 66) <= Id(q.size() - 74)) {
        int i = 70 + int(at(q, 66));
        if (at(q, i) <= Id(q.size() - i - 4))
            return i;
    }
    for (int i = qMax(4, end - 65540); i + 4 <= end; ++i) {
        int n = end - i - 4;
        if (at(q, i) != Id(n))
            continue;
        auto data = q.mid(i + 4, n);
        if (kind == 5 && data.endsWith('\0'))
            data.chop(1);
        if (data.contains('\0') || toGb(gb(data)) != data)
            continue;
        return i;
    }
    return -1;
}
// For the ordinary caption controls the font and picture are length-prefixed
// immediately before the caption. Keep the tail and unknown versions verbatim.
struct Appearance {
    int offset = 0, last = 0;
    QStringList keys;
    QVector<Bytes> blobs;
    bool parse(Id type, const Bytes &data, const Str &kind) {
        if (kind == "超级按钮" && data.size() >= 76 && (at(data, 0) == 1 || at(data, 0) == 2)) {
            offset = 76;
            keys << "点燃图片" << "通常图片" << "字体" << "经过提示音" << "单击提示音";
        } else if (kind == "IP编辑框" && data.size() >= 8 && at(data, 0) == 1) {
            offset = 4;
            keys << "字体";
        } else if (kind == "透明标签" && data.size() >= 28 && at(data, 0) == 1) {
            offset = 24;
            keys << "字体";
        } else
            switch (type) {
                case 0x10005:
                    offset = 66;
                    keys << "字体";
                    break;
                case 0x10009:
                    offset = 16;
                    keys << "字体";
                    break;
                case 0x1000a:
                    offset = 68;
                    keys << "字体" << "底图";
                    break;
                case 0x1000b:
                    offset = 16;
                    keys << "图片" << "字体";
                    break;
                case 0x1000c:
                case 0x1000d:
                    offset = 36;
                    keys << "图片" << "字体";
                    break;
                case 0x1000e:
                    offset = 40;
                    keys << "字体";
                    break;
                case 0x1000f:
                    offset = 36;
                    keys << "字体";
                    break;
                case 0x10010:
                    offset = 28;
                    keys << "字体";
                    break;
                default:
                    return false;
            }
        try {
            Reader r(data);
            r.skip(offset);
            for (auto &key : keys) {
                auto payload = r.blob();
                if (key == "字体" && !payload.isEmpty() && payload.size() != 60)
                    return false;
                blobs.append(payload);
            }
            last = r.pos;
            return true;
        } catch (const Error &) {
            return false;
        }
    }
    void read(Id type, const Bytes &data, Json &c, const Project &p, const List &parts) {
        if (!parse(type, data, c["类型"].toString()))
            return;
        for (int i = 0; i < keys.size(); ++i) {
            auto &value = blobs[i];
            if (value.isEmpty())
                continue;
            if (keys[i] == "字体")
                c["字体数据"] = bin(value);
            else
                for (auto item : parts) {
                    auto name = item.toObject()["资源"].toString();
                    if (!name.isEmpty() && p.files.value(name) == value) {
                        c[keys[i]] = name;
                        break;
                    }
                }
        }
    }
    void write(Id type, Bytes &data, const Json &c, const Project &p) {
        if (!parse(type, data, c["类型"].toString()))
            return;
        Bytes next;
        for (int i = 0; i < keys.size(); ++i) {
            auto &key = keys[i];
            if (key == "字体" && c.contains("字体数据")) {
                auto font = bytes(c["字体数据"]);
                require(font.isEmpty() || font.size() == 60, "字体属性长度无效");
                next += blob(font);
            } else if (c.contains(key) && key != "字体") {
                auto name = c[key].toString();
                require(name.isEmpty() || p.paths("资源").contains(name), "找不到组件资源 " + name);
                next += blob(p.files.value(name));
            } else
                next += blob(blobs[i]);
        }
        data.replace(offset, last - offset, next);
    }
};
// Super buttons put the tooltip after the caption. Version 2 adds a
// transparency key and a disabled-state bitmap to this suffix.
struct ButtonSuffix {
    Bytes tip, image, tail;
    int key = -16777216;
    bool parse(const Bytes &data, bool extended) {
        try {
            Reader reader(data);
            tip = reader.blob();
            if (extended) {
                key = qint32(reader.u32());
                image = reader.blob();
            }
            tail = reader.take(reader.left());
            return true;
        } catch (const Error &) {
            return false;
        }
    }
    void read(Json &c, const Bytes &data, bool extended, const Project &p, const List &refs) {
        if (!parse(data, extended))
            return;
        c["提示文本"] = gb(tip);
        if (!extended)
            return;
        c["禁止图片透明色"] = key;
        if (image.isEmpty())
            return;
        for (auto part : refs) {
            auto name = part.toObject()["资源"].toString();
            if (!name.isEmpty() && p.files.value(name) == image) {
                c["禁止图片"] = name;
                break;
            }
        }
    }
    Bytes write(const Json &c, const Project &p, Bytes &prefix, const Bytes &data) {
        if (prefix.size() < 76 || (at(prefix, 0) != 1 && at(prefix, 0) != 2))
            return data;
        bool extended = at(prefix, 0) == 2;
        if (!parse(data, extended))
            return data;
        if (c.contains("提示文本") && c["提示文本"].toString() != gb(tip))
            tip = toGb(c["提示文本"].toString());
        if (c.contains("禁止图片")) {
            auto path = c["禁止图片"].toString();
            require(path.isEmpty() || p.paths("资源").contains(path), "找不到组件资源 " + path);
            image = p.files.value(path);
        }
        if (extended || c.contains("禁止图片") || c.contains("禁止图片透明色")) {
            prefix.replace(0, 4, dword(2));
            key = c["禁止图片透明色"].toInt(key);
            return blob(tip) + dword(key) + blob(image) + tail;
        }
        return blob(tip) + tail;
    }
};
struct FileOptions {
    int offset = 0, tail = 0;
    QMap<int, Str> labels;
    QVector<Bytes> strings;
    bool parse(const Bytes &data, Id type) {
        if (type == 0x1001f) {
            offset = 64;
            labels = {{0, "标题"},         {1, "文件名"},   {2, "过滤器"},    {3, "初始目录"},
                      {4, "默认文件后缀"}, {5, "字体名称"}, {6, "帮助文件名"}};
        } else if (type == 0x1001b) {
            offset = 56;
            labels = {{0, "通配符"}};
        } else
            return false;
        if (data.size() < offset || at(data, 0) != 1)
            return false;
        try {
            Reader r(data);
            r.skip(offset);
            for (int i = 0; i < labels.size(); ++i)
                strings.append(r.blob());
            tail = r.pos;
            return true;
        } catch (const Error &) {
            return false;
        }
    }
    void read(Json &c, const Bytes &data, Id type) {
        if (parse(data, type)) {
            for (int i = 0; i < labels.size(); ++i)
                c[labels[i]] = gb(strings[i]);
            if (type == 0x1001b) {
                Reader r(data);
                r.skip(28);
                for (auto name : {"最小日期", "最大日期"}) {
                    double value = r.f64();
                    if (value >= -657434 && value < 2958466 && value != 0)
                        c[name] = value;
                }
            }
        } else if (type == 0x10019 && data.size() >= 21 && at(data, 0) == 1) {
            c["类型值"] = qint32(at(data, 5));
            c["文本颜色"] = qint32(at(data, 9));
            c["背景颜色"] = qint32(at(data, 13));
            if (data[4] >= 'A' && data[4] <= 'Z')
                c["驱动器"] = QString(QChar::fromLatin1(data[4]));
        }
    }
    void write(const Json &c, Bytes &data, Id type) {
        if (parse(data, type)) {
            Bytes body;
            for (int i = 0; i < labels.size(); ++i) {
                auto key = labels[i];
                auto value = c[key].toString();
                body += blob(!c.contains(key) || gb(strings[i]) == value ? strings[i] : toGb(value));
            }
            data.replace(offset, tail - offset, body);
            if (type == 0x1001b)
                for (auto name : {"最小日期", "最大日期"}) {
                    int pos = Str(name) == "最小日期" ? 28 : 36;
                    if (c[name].isDouble())
                        data.replace(pos, 8, real(c[name].toDouble()));
                }
        } else if (type == 0x10019 && data.size() >= 21 && at(data, 0) == 1) {
            if (c.contains("驱动器"))
                data[4] = c["驱动器"].toString().toUpper().toLatin1().leftJustified(1, 0)[0];
            if (c.contains("类型值"))
                data.replace(5, 4, dword(c["类型值"].toInt()));
            if (c.contains("文本颜色"))
                data.replace(9, 4, dword(c["文本颜色"].toInt()));
            if (c.contains("背景颜色"))
                data.replace(13, 4, dword(c["背景颜色"].toInt()));
        }
    }
};
struct Collection {
    int start = 0, end = 0;
    List items, values;
    Bytes rawValues;
    Str content;
    bool parse(const Bytes &data, const Str &type) {
        try {
            Reader r(data);
            if (type == "状态条") {
                if (r.u32() != 1)
                    return false;
                r.skip(12);
                r.blob();
                r.blob();
                start = r.pos;
                items = unpackRows("栏目", r.blob());
            } else if (type == "组合框" || type == "列表框" || type == "选择列表框") {
                auto version = r.u32();
                if (!version || version > (type == "选择列表框" ? 1u : 3u))
                    return false;
                r.skip(type == "组合框" ? 36 : type == "列表框" ? 32 : 24);
                r.blob(); // LOGFONTA
                start = r.pos;
                rawValues = r.blob();
                if (rawValues.size() % 4 == 0)
                    for (auto n : numbers(rawValues))
                        values.append(qint32(n));
                if (type == "组合框")
                    content = r.text();
                int count = r.u16();
                if (count > r.left() / 4)
                    return false;
                for (int i = 0; i < count; ++i)
                    items.append(r.text());
            } else
                return false;
            end = r.pos;
            return true;
        } catch (const Error &) {
            return false;
        }
    }
    void put(Bytes &data, const Json &c) const {
        bool status = c["类型"] == "状态条";
        auto next = c[status ? "栏目" : "列表项目"].toArray();
        auto text = c["类型"] == "组合框" ? c["内容"].toString() : content;
        auto payload = c.contains("项目数值") ? c["项目数值"].toArray() : values;
        if (next == items && text == content && payload == values)
            return;
        require(next.size() <= 65535, "栏目或项目过多");
        Bytes output;
        if (status) {
            output = blob(packRows("栏目", next));
        } else {
            if (payload == values)
                output = blob(rawValues);
            else {
                Bytes raw;
                for (auto n : payload)
                    raw += dword(n.toInt());
                output = blob(raw);
            }
            if (c["类型"] == "组合框")
                output += string(text);
            output += word(next.size());
            for (auto v : next)
                output += string(v.toString());
        }
        data.replace(start, end - start, output);
    }
};
// Core data bindings are length-prefixed GB strings. In version 2 they
// follow the caption or list, so searching backwards for a possible caption
// otherwise mistakes the source name for the actual title of a label.
struct DataBinding {
    int start = 0, end = 0, title = -1;
    bool upgrade = false;
    QStringList keys;
    QVector<Bytes> raw;
    bool parse(Id type, const Str &kind, const Bytes &data) {
        if (data.size() < 4)
            return false;
        try {
            Reader r(data);
            auto version = at(data, 0);
            switch (type) {
                case 0x10029: // 表格
                    if (version != 1)
                        return false;
                    r.skip(40);
                    keys << "数据源";
                    break;
                case 0x1002a: // 数据源
                    if (version != 1)
                        return false;
                    r.skip(16);
                    keys << "数据提供者";
                    break;
                case 0x1002c: // 数据库提供者, version 2 adds a private password field.
                    if (version < 1 || version > 2)
                        return false;
                    r.skip(8);
                    keys << "数据库文件名";
                    break;
                case 0x1002f: // 连接文本, 查询SQL and a private trailing byte.
                    if (version != 1)
                        return false;
                    r.skip(4);
                    keys << "连接文本" << "查询SQL";
                    break;
                case 0x10005:
                case 0x1000a:
                case 0x1000c: {
                    if (version < 1 || version > 2)
                        return false;
                    Appearance prefix;
                    if (!prefix.parse(type, data, kind))
                        return false;
                    r.skip(prefix.last);
                    auto offset = r.pos;
                    auto caption = r.blob();
                    if (type == 0x10005 && caption.endsWith('\0'))
                        caption.chop(1);
                    if (caption.contains('\0') || toGb(gb(caption)) != caption)
                        return false;
                    title = offset;
                    keys << "数据源" << "数据列";
                    upgrade = version == 1;
                    break;
                }
                case 0x1000e:
                case 0x1000f: {
                    Collection collection;
                    if (!collection.parse(data, kind))
                        return false;
                    r.skip(collection.end);
                    keys << "数据源" << "数据列";
                    upgrade = version == 1;
                    break;
                }
                case 0x10017:
                    if (version < 1 || version > 2)
                        return false;
                    r.skip(44);
                    keys << "数据源" << "数据列";
                    upgrade = version == 1;
                    break;
                default:
                    return false;
            }
            start = r.pos;
            for (int i = 0; i < keys.size(); ++i) {
                auto field = upgrade ? Bytes() : r.blob();
                if (field.contains('\0'))
                    return false;
                raw << field;
            }
            end = r.pos;
            return true;
        } catch (const Error &) {
            return false;
        }
    }
    void read(Json &control) const {
        for (int i = 0; i < keys.size(); ++i)
            if (!raw[i].isEmpty())
                control[keys[i]] = gb(raw[i]);
    }
    static Bytes write(Id type, const Json &c, Bytes data) {
        DataBinding fields;
        if (!fields.parse(type, c["类型"].toString(), data))
            return data;
        bool changed = false;
        Bytes result;
        for (int i = 0; i < fields.keys.size(); ++i) {
            auto key = fields.keys[i];
            auto value = c[key].toVariant().toString();
            if (!c.contains(key) || value == gb(fields.raw[i]))
                result += blob(fields.raw[i]);
            else {
                require(!value.contains(QChar::Null), "数据源字段不能含有空字符");
                result += string(value);
                changed = true;
            }
        }
        if (!changed)
            return data;
        if (fields.upgrade)
            data.replace(0, 4, dword(2));
        data.replace(fields.start, fields.end - fields.start, result);
        return data;
    }
};
Str textField(const Str &kind) {
    if (kind == "编辑框" || kind == "超级编辑框")
        return "内容";
    if (kind == "IP编辑框")
        return "地址";
    return "标题";
}
int dateOffset(const Str &kind) {
    if (kind == "日期框")
        return 12;
    if (kind == "农历日期框" || kind == "农历月历")
        return 4;
    return -1;
}

// Two generations of the UDP control share the same public name. The
// form retains the exact original type number alongside the display name.
Str controlTypeName(const State &st, Id type) {
    if (type == 0x10024 && !st.names.libs.isEmpty() && st.names.libs.first().types.value(35) == "数据报" &&
        st.names.libs.first().types.value(34) == "数据报")
        return "数据报";
    return st.names.type(type);
}
Json control(State &st, Project &p, Id id, Reader &r, const Str &window, Id unit) {
    auto type = r.u32();
    auto header = r.take(20);
    auto rawName = r.zero(), rawDoc = r.zero();
    auto name = gb(rawName);
    if (id >> 24 == 6 && name.isEmpty())
        name = window;
    if (id >> 24 != 6)
        name = st.names.define(id, name, unit, type);
    auto kind = controlTypeName(st, type);
    Json c{{"编号", double(id)}, {"类型", kind}, {"名称", name}, {"备注", gb(rawDoc)}};
    Json layout{{"类型号", double(type)}};
    if (rawName.isEmpty())
        layout["匿名"] = true;
    if (header != Bytes(20, 0))
        layout["头"] = bin(header);
    if (toGb(gb(rawName)) != rawName)
        layout["名称原值"] = bin(rawName);
    if (toGb(gb(rawDoc)) != rawDoc)
        layout["备注原值"] = bin(rawDoc);
    auto q = r.take(r.left());
    if (id >> 24 == 0x26 || q.size() < 20) {
        layout["菜单"] = bin(q);
        if (id >> 24 == 0x26 && q.size() >= 13) {
            int end = q.indexOf('\0', 12);
            if (end >= 12) {
                c["标题"] = gb(q.mid(12, end - 12));
                c["快捷键"] = qint32(at(q, 0));
                c["层次"] = qint32(at(q, 4));
                auto flags = at(q, 8);
                c["可视"] = !(flags & 1);
                c["禁止"] = bool(flags & 2);
                c["选中"] = bool(flags & 4);
            }
        }
    } else {
        layout["句柄"] = bin(q.left(4));
        c["左边"] = qint32(at(q, 4));
        c["顶边"] = qint32(at(q, 8));
        c["宽度"] = qint32(at(q, 12));
        c["高度"] = qint32(at(q, 16));
        q = common(q, c, layout);
        if (layout["通用属性"].toBool())
            readFields(c, q, type);
        if (kind == "选择夹") {
            TabNames tabs;
            if (tabs.parse(q)) {
                c["页标题"] = tabs.names;
                c["现行子夹"] = qint32(at(q, 12));
            }
        }
        int date = dateOffset(kind);
        if (date >= 0 && q.size() >= date + 8) {
            Reader field(q);
            field.skip(date);
            auto n = field.f64();
            if (n >= -657434 && n < 2958466 && n != 0.)
                c[kind == "日期框" ? "今天" : "公历日期"] = n;
        }
        Collection list;
        if (list.parse(q, kind)) {
            c[kind == "状态条" ? "栏目" : "列表项目"] = list.items;
            if (kind == "组合框")
                c["内容"] = list.content;
            if (!list.values.isEmpty())
                c["项目数值"] = list.values;
        }
        DataBinding binding;
        bool known = layout["通用属性"].toBool() && binding.parse(type, kind, q);
        if (known)
            binding.read(c);
        int i = known && binding.title >= 0 ? binding.title : caption(q, type, kind);
        auto textKey = textField(kind);
        if (i >= 0) {
            int n = int(at(q, i));
            auto data = q.mid(i + 4, n);
            if (data.endsWith('\0')) {
                data.chop(1);
                layout["尾零"] = true;
            }
            c[textKey] = gb(data);
            layout["前"] = parts(p, window + "_" + name, q.left(i));
            layout["后"] = parts(p, window + "_" + name, q.mid(i + 4 + n));
            if (layout["通用属性"].toBool())
                Appearance().read(type, q.left(i), c, p, layout["前"].toArray());
            if (kind == "超级按钮" && layout["通用属性"].toBool())
                ButtonSuffix().read(c, q.mid(i + 4 + n), at(q, 0) == 2, p, layout["后"].toArray());
        } else {
            c[textKey] = type == 0x1000b ? "按钮" : kind == "透明标签" && q.isEmpty() ? "透明标签" : "";
            layout["属性"] = parts(p, window + "_" + name, q);
            if (layout["通用属性"].toBool()) {
                if (kind == "高级选择夹")
                    readAdvancedTabs(c, q, p, layout["属性"].toArray());
                readExtended(c, q, p, layout["属性"].toArray());
                Appearance().read(type, q, c, p, layout["属性"].toArray());
                FileOptions().read(c, q, type);
            }
        }
    }
    c["原格式"] = layout;
    return c;
}

Bytes standardProps(Id type, const Str &text) {
    Bytes props;
    switch (type) {
        case 0x10001:
            props = pack({5, 2, 1, 0xff000000, 0, 0, 1, 1, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0});
            return props + string(text) + dword(0);
        case 0x10009:
            return pack({1, 0, 0, 0xff000000, 0}) + string(text);
        case 0x1000c:
        case 0x1000d:
            return pack({1, 0, 0, 0, 0, 1, 0, 0xff000000, 0, 0, 0}) + string(text);
        case 0x1000e:
            return pack({3, 1, 0, 0, 0, 0, 1, 0, 0xffffff, 0xffffffff, 0, 0, 0}) + word(0) + Bytes(12, 0);
        case 0x1000f:
            return pack({3, 1, 0, 0, 1, 0, 0xffffff, 0, 0xffffffff, 0, 0}) + word(0) + Bytes(12, 0);
        case 0x10010:
            return pack({1, 1, 0, 0, 0, 0, 0xffffffff, 0, 0}) + word(0);
        case 0x10011:
        case 0x10012:
            return pack({1, 1, 100, 10, 1, 1, 1});
        case 0x10013:
            return pack({1, 3, 0, 0, 0, 100, 0});
        case 0x10014:
            return pack({1, 0, 0, 2, 1, 0, 0, 0, 5, 1, 1, 10, 1});
        case 0x10019:
            return dword(1) + Bytes(1, 0) + pack({0, 0, 0xffffff, 0});
        case 0x1001a:
            return pack({1, 1, 0xffffff, 0});
        case 0x1001b:
            return pack({1, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0xffffff, 0, 0});
        case 0x1001f:
            return pack({1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0}) + Bytes(28, 0);
        case 0x10020:
            return pack({1, 1000});
        case 0x1001c:
            return pack({1, 0xffffff, 0});
        case 0x10015:
            return pack({2, 0, 0, 0, 0, 0}) + word(2) + string("子夹1") + string("子夹2");
        case 0x10017:
            return pack({2, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0});
        case 0x10029:
            return pack({1, 0, 0xffffff, 100, 1, 1, 1, 0, 0, 1, 0});
        case 0x1002a:
            return pack({1, 0, 1, 1, 0});
        case 0x1002b:
            return pack({1, 0, 0});
        case 0x1002c:
            return pack({2, 0, 0, 0});
        case 0x1002f:
            return pack({1, 0, 0}) + Bytes(1, 0);
        case 0x1000b:
            return pack({1, 0, 1, 1, 0, 0}) + string(text);
        case 0x1000a:
            return pack({2, 0, 8, 0, 0x808080, 0xffffff, 0x808080, 0, 0xff000000, 1, 0, 0x808080, 0xffffff,
                         0x808080, 1, 1, 0, 0, 0}) +
                   string(text) + dword(0) + dword(0);
        case 0x10005:
            return pack({1, 1, 0, 0xffffff, 1, 0, 0, 0, 0, 0}) + word('*') + pack({0, 0, 0, 100, 0, 0, 0}) +
                   blob(zstr(text));
        default:
            fail("该组件尚不支持写入标题");
    }
}
Bytes emitControl(const State &st, const Project &p, const Json &c, bool main) {
    const auto meta = c["原格式"].toObject();
    Id type = meta.contains("类型号") ? id(meta["类型号"]) : st.names.findType(c["类型"].toString());
    require(controlTypeName(st, type) == c["类型"].toString() ||
                st.names.type(type) == c["类型"].toString(),
            "更改组件类型需要新建组件");
    auto name = c["名称"].toString();
    auto rawName = (main || meta["匿名"].toBool()) ? Str{} : physicalName(name, id(c["编号"]));
    auto head = bytes(meta["头"]).leftJustified(20, '\0');
    auto doc = c["备注"].toString();
    auto getZ = [&](const Str &key, const Str &s) {
        if (meta.contains(key) && gb(bytes(meta[key])) == s)
            return bytes(meta[key]) + '\0';
        return zstr(s);
    };
    Bytes b = dword(type) + head + getZ("名称原值", rawName) + getZ("备注原值", doc);
    auto kind = c["类型"].toString();
    auto title = c[textField(kind)].toString();
    if (meta.contains("菜单") || kind == "菜单") {
        Bytes data = meta.contains("菜单") ? bytes(meta["菜单"]) : Bytes(33, 0);
        if (kind == "菜单" && data.size() >= 13) {
            if (c.contains("层次"))
                data.replace(4, 4, dword(c["层次"].toInt()));
            if (c.contains("快捷键"))
                data.replace(0, 4, dword(c["快捷键"].toInt()));
            Id flags = at(data, 8);
            if (c.contains("可视"))
                flags = (flags & ~1u) | !c["可视"].toBool();
            if (c.contains("禁止"))
                flags = (flags & ~2u) | (c["禁止"].toBool() ? 2u : 0u);
            if (c.contains("选中"))
                flags = (flags & ~4u) | (c["选中"].toBool() ? 4u : 0u);
            data.replace(8, 4, dword(flags));
        }
        int end = data.indexOf('\0', 12);
        if (c.contains("标题") && end >= 12 && title != gb(data.mid(12, end - 12)))
            data.replace(12, end - 12, toGb(title));
        return b + data;
    }
    b += bytes(meta["句柄"]).leftJustified(4, '\0');
    for (auto key : {"左边", "顶边", "宽度", "高度"})
        b += dword(c[key].toInt());
    b += emitCommon(c, meta, type);
    auto update = [&](Bytes props) {
        if (!meta.isEmpty() && !meta["通用属性"].toBool())
            return props;
        if (kind == "高级选择夹")
            return writeAdvancedTabs(c, p, props);
        int date = dateOffset(kind);
        auto value = c[kind == "日期框" ? "今天" : "公历日期"];
        if (date >= 0 && props.size() >= date + 8 && value.isDouble())
            props.replace(date, 8, real(value.toDouble()));
        // An untouched status bar may have no private record at all.
        // Materialize the standard block only when adding its first panel.
        if (kind == "状态条" && props.isEmpty() && !c["栏目"].toArray().isEmpty()) {
            auto initial = c;
            initial.remove("原格式");
            props = writeExtended(initial, p, {});
        } else
            props = writeExtended(c, p, props);
        FileOptions().write(c, props, type);
        Appearance().write(type, props, c, p);
        if (c.contains("栏目") || c.contains("列表项目") || c.contains("项目数值") ||
            (kind == "组合框" && c.contains("内容"))) {
            Collection items;
            if (items.parse(props, kind))
                items.put(props, c);
        }
        if (c.contains("页标题")) {
            TabNames tabs;
            if (tabs.parse(props)) {
                props = tabs.update(props, c["页标题"].toArray());
                props.replace(12, 4, dword(c["现行子夹"].toInt()));
            }
        }
        return writeFields(c, props, type);
    };
    if (meta.contains("前")) {
        auto data = toGb(title);
        if (meta["尾零"].toBool())
            data += '\0';
        auto before = update(join(p, meta["前"].toArray())), after = join(p, meta["后"].toArray());
        if (kind == "超级按钮" && meta["通用属性"].toBool())
            after = ButtonSuffix().write(c, p, before, after);
        auto combined = before + blob(data) + after;
        return b + (meta["通用属性"].toBool() ? DataBinding::write(type, c, combined) : combined);
    }
    if (kind == "超级按钮" && meta.isEmpty()) {
        auto before =
            update(pack({2, 0, 0,        0, 0,        0, 1,        0, 0xff000000, 0xff000000, 1, 0,
                         0, 0, 0xf0f0f0, 0, 0xffffff, 0, 0xf0f0f0, 0, 0,          0,          0, 0}));
        auto after = ButtonSuffix().write(c, p, before, pack({0, 0xff000000, 0}));
        return b + before + string(title) + after;
    }
    if (kind == "IP编辑框" && meta.isEmpty())
        return b + update(pack({1, 0})) + string(title);
    if (kind == "分隔条" && meta.isEmpty())
        return b + update(pack({1, 0xff000000, 0}));
    if (kind == "超级编辑框" && meta.isEmpty())
        return b + update(pack({1, 0, 1, 0xff000000, 1, 1, 0, 1, 0, 0, 0})) + string(title);
    auto props = join(p, meta["属性"].toArray());
    if (kind == "透明标签" && props.isEmpty() && (meta.isEmpty() || meta["通用属性"].toBool())) {
        if (!c.contains("标题"))
            title = "透明标签";
        // Untouched controls without a private block have the built-in caption.
        if (!meta.isEmpty() && title == "透明标签" && !c.contains("字体数据") && !c.contains("效果") &&
            !c.contains("文本颜色") && !c.contains("横向对齐方式") && !c.contains("纵向对齐方式") &&
            !c.contains("是否自动折行"))
            return b;
        return b + update(pack({1, 0, 0, 0, 1, 0, 0})) + string(title);
    }
    if (type >= 0x10011 && type <= 0x10014 && props.isEmpty()) {
        // Original controls with untouched defaults store no private block.
        for (auto &property : fields(type, c, props))
            if (c.contains(property.name)) {
                props = standardProps(type, {});
                break;
            }
    }
    Str original = type == 0x1000b ? "按钮" : "";
    bool defaults =
        meta.isEmpty() && (type == 0x1000e || type == 0x1000f || type == 0x10010 || type == 0x1000a ||
                           type == 0x10005 || type == 0x1000b || type == 0x10009 || type == 0x1000c ||
                           type == 0x1000d || type == 0x10020 || type == 0x1001c || type == 0x10015);
    bool fileWidget = (type >= 0x10019 && type <= 0x1001b) || type == 0x1001f;
    if (fileWidget && props.isEmpty() &&
        (meta.isEmpty() || !title.isEmpty() || c.contains("过滤器") || c.contains("通配符") ||
         c.contains("类型值")))
        props = standardProps(type, title);
    if (!fileWidget && type != 0x1001d && (title != original || defaults)) {
        int remaining = meta.isEmpty() || meta["通用属性"].toBool() ? 0 : 57;
        require(props.size() == remaining, "尚未识别该组件的标题字段 " + name);
        props += standardProps(type, title);
    }
    bool sourceWidget = (type >= 0x10029 && type <= 0x1002c) || type == 0x1002f;
    if (props.isEmpty() && (sourceWidget || type == 0x10017) &&
        (meta.isEmpty() || c.contains("数据源") || c.contains("数据提供者") || c.contains("初始行数") ||
         c.contains("初始列数") || c.contains("数据库文件名") || c.contains("连接文本") ||
         c.contains("查询SQL")))
        props = standardProps(type, title);
    auto result = update(props);
    return b + (meta.isEmpty() || meta["通用属性"].toBool() ? DataBinding::write(type, c, result) : result);
}
} // namespace
Str addResource(Project &project, const Str &name, const Bytes &data) {
    auto file = project.uniquePath("资源", name, extension(data));
    project.add("资源", file, data);
    return file;
}
void readForms(State &st, Project &p, Reader &r) {
    Directory dir(r);
    st.layout["窗口指针"] = bin(dir.pointers);
    for (auto wid : dir.ids) {
        ++st.stats.windows;
        auto raw = r.u32(), unit = r.u32();
        auto n = r.text(), doc = r.text();
        auto name = st.names.define(wid, n, unit, 0x10001);
        List controls;
        Json form;
        readTable(r, "窗口组件", [&](Id item, Reader &payload) {
            auto c = control(st, p, item, payload, name, unit ? unit : wid);
            if (item >> 24 == 6 && form.isEmpty())
                form = c;
            else {
                controls.append(c);
                ++st.stats.controls;
            }
        });
        if (form.isEmpty())
            form["无窗体"] = true;
        else {
            auto ctrl = id(form["编号"]);
            st.names.formOfUnit[unit] = ctrl;
            st.names.define(ctrl, "本窗口", unit, wid);
        }
        if (form["名称"].toString() != name)
            form["窗体名"] = form["名称"];
        if (!form["备注"].toString().isEmpty())
            form["窗体备注"] = form["备注"];
        form["窗口编号"] = double(wid);
        form["程序集编号"] = double(unit);
        form["程序集"] = unit ? st.names.name(unit) : Str{};
        form["原标志"] = double(raw);
        form["名称"] = name;
        form["备注"] = doc;
        resolveMenuIcons(controls, true);
        form["组件"] = controls;
        p.add("窗口", p.uniquePath("窗口", name, ".efrm"), dump(form));
    }
}
void registerForms(State &st, Project &p) {
    for (auto &path : p.paths("窗口")) {
        auto f = json(p.files[path]);
        auto name = f["名称"].toString();
        Id unit = f.contains("程序集编号") ? id(f["程序集编号"]) : st.names.find(f["程序集"].toString());
        if (!f.contains("窗口编号"))
            f["窗口编号"] = double(st.allocate(0x52));
        if (!f.contains("编号"))
            f["编号"] = double(st.names.formOfUnit.isEmpty() ? 0x06010000 : st.allocate(0x06));
        if (!f.contains("类型"))
            f["类型"] = "窗口";
        f["程序集编号"] = double(unit);
        st.names.define(id(f["窗口编号"]), name, unit, 0x10001);
        if (!f["无窗体"].toBool()) {
            auto ctrl = id(f["编号"]);
            st.names.formOfUnit[unit] = ctrl;
            st.names.define(ctrl, "本窗口", unit, id(f["窗口编号"]));
        }
        List controls;
        for (auto value : f["组件"].toArray()) {
            Json c = value.toObject();
            if (!c.contains("编号"))
                c["编号"] = double(st.allocate(c["类型"] == "菜单" ? 0x26 : 0x16));
            auto meta = c["原格式"].toObject();
            auto type =
                meta.contains("类型号") ? id(meta["类型号"]) : st.names.findType(c["类型"].toString());
            st.names.define(id(c["编号"]), c["名称"].toString(), unit ? unit : id(f["窗口编号"]), type);
            controls.append(c);
        }
        resolveMenuIcons(controls);
        // Convert named references only on the export copy. Preserve the original
        // child order and zero separators for every untouched legacy form.
        Hierarchy hierarchy(controls);
        for (int i = 0; i < controls.size(); ++i) {
            auto c = controls.at(i).toObject();
            if (c["父组件"].toString().isEmpty())
                continue;
            auto node = hierarchy.nodes.at(i);
            require(hierarchy.valid && node.parent >= 0, "父组件不存在或存在循环 " + c["名称"].toString());
            auto parent = controls.at(node.parent).toObject();
            auto children = parent["子组件编号"].toArray();
            auto tabs = parent["页标题"].toArray();
            require(node.page >= 0 && node.page < qMax(tabs.size(), 1),
                    "所属子夹不存在 " + c["名称"].toString());
            int pages = 1;
            for (auto v : children)
                if (!v.toDouble())
                    ++pages;
            while (pages < tabs.size()) {
                children.append(0);
                ++pages;
            }
            int page = 0, at = 0;
            for (; at < children.size(); ++at)
                if (!children.at(at).toDouble() && page++ == node.page)
                    break;
            children.insert(at, c["编号"]);
            parent["子组件编号"] = children;
            c["父组件编号"] = parent["编号"];
            controls[i] = c;
            controls[node.parent] = parent;
        }
        f["组件"] = controls;
        p.files[path] = dump(f);
    }
}
Bytes writeForms(State &st, const Project &p) {
    QVector<Id> ids;
    Bytes data;
    for (auto &file : p.paths("窗口")) {
        Json f = json(p.files[file]);
        Id wid = id(f["窗口编号"]);
        ids << wid;
        data += dword(f.contains("原标志") ? id(f["原标志"]) : 0) + dword(id(f["程序集编号"]));
        data += string(physicalName(f["名称"].toString(), wid)) + string(f["备注"].toString());
        Table controls;
        if (!f["无窗体"].toBool()) {
            f["备注"] = f["窗体备注"];
            if (f.contains("窗体名"))
                f["名称"] = f["窗体名"];
            controls.append({id(f["编号"]), emitControl(st, p, f, true)});
        }
        for (auto item : f["组件"].toArray()) {
            auto c = item.toObject();
            controls.append({id(c["编号"]), emitControl(st, p, c, false)});
        }
        data += table(controls);
    }
    return Directory::write(ids, bytes(st.layout["窗口指针"])) + data;
}
} // namespace e::legacy
