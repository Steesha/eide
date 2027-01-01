#include "iext_rows.hpp"

namespace e::wire {
List unpackRows(const Str &key, const Bytes &value) {
    Reader r(value);
    List rows;
    static const int style[] = {0, 2, 6, 8, 1};
    const bool counted = key == "工具条按钮" || key == "栏目";
    Id count = (counted && r.left()) ? r.u32() : 0;
    if (key == "栏目")
        require(count <= 4096, "状态条栏目过多");
    while (r.left()) {
        require(rows.size() < 1000000, "组件项目过多");
        if (counted)
            require(Id(rows.size()) < count, key + "数量不正确");
        Json item;
        auto ints = [&](std::initializer_list<const char *> fields) {
            for (auto field : fields)
                item[field] = qint32(r.u32());
        };
        if (key == "栏目") {
            ints({"宽度", "类型", "图片"});
            item["文本"] = r.zstr();
            item["提示"] = r.zstr();
        } else if (key == "工具条按钮") {
            ints({"图片"});
            item["状态"] = r.u8() ^ 4;
            int prop = r.u8(), kind = -1;
            for (int i = 0; i < 5; ++i)
                if (style[i] == (prop & 15))
                    kind = i;
            require(kind >= 0, "未知工具条按钮样式");
            item["类型"] = kind;
            if (prop & 0xf0)
                item["附加样式"] = prop & 0xf0;
            item["标题"] = r.zstr();
            item["提示"] = r.zstr();
        } else if (key == "项目") {
            item["文本"] = r.zstr();
            ints({"图片", "选中图片", "数值"});
            auto mask = r.u32();
            item["加粗"] = bool(mask & 1);
            item["扩展"] = bool(mask & 2);
            if (mask >> 28)
                item["检查框状态"] = int(mask >> 28) - 1;
            if (mask & 0x0ffffffcu)
                item["附加标志"] = double(mask & 0x0ffffffcu);
            ints({"层次"});
        } else if (key == "报表列") {
            item["图片居右"] = r.u8() != 0;
            ints({"图片", "对齐方式", "宽度"});
            item["标题"] = r.zstr();
        } else {
            item["选中"] = r.u8() != 0;
            ints({"图片", "状态图片", "缩进", "数值"});
            item["标题"] = r.zstr();
            item["说明"] = r.zstr();
        }
        rows.append(item);
    }
    if (counted)
        require(count == Id(rows.size()), key + "数量不正确");
    return rows;
}
Bytes packRows(const Str &key, const List &rows) {
    Bytes value;
    if (key == "栏目")
        require(rows.size() <= 4096, "状态条栏目过多");
    if (key == "工具条按钮" || key == "栏目")
        value = dword(rows.size());
    for (auto v : rows) {
        require(v.isObject(), key + " 需要一组项目");
        auto item = v.toObject();
        auto number = [&](const char *field, int fallback = 0) {
            value += dword(item[field].toInt(fallback));
        };
        auto string = [&](const char *field) {
            value += zstr(item[field].toString());
        };
        if (key == "栏目") {
            number("宽度", 50);
            number("类型");
            number("图片", -1);
            string("文本");
            string("提示");
        } else if (key == "工具条按钮") {
            static const int style[] = {0, 2, 6, 8, 1};
            int kind = item["类型"].toInt();
            require(kind >= 0 && kind < 5, "未知工具条按钮类型");
            number("图片", -1);
            value += char(item["状态"].toInt() ^ 4);
            value += char(style[kind] | (item["附加样式"].toInt() & 0xf0));
            string("标题");
            string("提示");
        } else if (key == "项目") {
            string("文本");
            number("图片", -1);
            number("选中图片", -1);
            number("数值");
            int checked = item["检查框状态"].toInt(-1);
            require(checked >= -1 && checked <= 14, "树型框检查框状态超出范围");
            auto flags = Id(item["附加标志"].toInt()) & 0x0ffffffcu;
            value += dword(flags | (Id(checked + 1) << 28) | int(item["加粗"].toBool()) |
                           (item["扩展"].toBool() ? 2 : 0));
            number("层次", 1);
        } else if (key == "报表列") {
            value += char(item["图片居右"].toBool());
            number("图片", -1);
            number("对齐方式");
            number("宽度", 50);
            string("标题");
        } else {
            value += char(item["选中"].toBool());
            number("图片", -1);
            number("状态图片", -1);
            number("缩进");
            number("数值");
            string("标题");
            string("说明");
        }
    }
    return value;
}
} // namespace e::wire
