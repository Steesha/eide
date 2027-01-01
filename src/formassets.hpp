#pragma once
#include "project.hpp"
#include <QtEndian>

namespace e {
// A new menu has a name before the legacy writer assigns an object number.
// Keep the name in .efrm, then resolve against the owning window only.
inline void resolveMenuIcons(List &controls, bool importing = false) {
    QMap<Str, int> identifiers;
    QMap<int, Str> names;
    int ordinal = 0;
    for (auto value : controls) {
        auto row = value.toObject();
        if (row["类型"] != "菜单")
            continue;
        int number = row["编号"].toInt(++ordinal);
        auto name = row["名称"].toString();
        names[number] = name;
        identifiers[name.toCaseFolded()] = number;
    }
    for (int i = 0; i < controls.size(); ++i) {
        auto style = controls.at(i).toObject();
        if (style["类型"] != "超级菜单" || !style["菜单项图片索引"].isArray())
            continue;
        auto rows = style["菜单项图片索引"].toArray();
        require(rows.size() <= 65535, "菜单图片索引项太多");
        for (int j = 0; j < rows.size(); ++j) {
            auto row = rows.at(j).toObject();
            int number = row["编号"].toInt();
            if (importing) {
                if (names.contains(number))
                    row["菜单名"] = names.value(number);
            } else {
                auto name = row["菜单名"].toString();
                // An unmodified legacy entry may have lost its target.
                // Preserve it verbatim, including any unknown ID.
                if (!name.isEmpty()) {
                    auto match = identifiers.constFind(name.toCaseFolded());
                    if (match != identifiers.cend())
                        row["编号"] = *match;
                    else
                        require(number != 0, "菜单图片的目标不存在 " + name);
                }
                require(row["编号"].isDouble() && row["图片索引"].isDouble(),
                        "菜单图片索引需要菜单名和图片编号");
            }
            rows[j] = row;
        }
        style["菜单项图片索引"] = rows;
        controls[i] = style;
    }
}

// Legacy controls have their own private settings record, sometimes split
// into hex fragments and resource files. Keep the same length-prefixed
// representation for the runtime compiler and the form designer.
template <class Load> void restoreControlAttributes(Json &control, Load load) {
    constexpr int limit = 256 * 1024 * 1024;
    const auto fragments = control.value("原格式").toObject().value("属性").toArray();
    Bytes raw;
    for (auto fragment : fragments) {
        if (fragment.isString()) {
            auto hex = fragment.toString();
            require(hex.size() / 2 <= limit - raw.size(), "组件属性数据过长 " + control["名称"].toString());
            raw += Bytes::fromHex(hex.toLatin1());
        } else if (fragment.isObject()) {
            auto data = load(fragment.toObject()["资源"].toString());
            require(data.size() <= limit - raw.size() - 4,
                    "组件属性数据过长 " + control["名称"].toString());
            auto size = qToLittleEndian<quint32>(data.size());
            raw.append(reinterpret_cast<const char *>(&size), sizeof size);
            raw += data;
        }
    }
    if (!raw.isEmpty())
        control["原属性"] = Str::fromLatin1(raw.toBase64());
}
} // namespace e
