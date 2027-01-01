#pragma once
#include <QtCore>
#include <QtEndian>
#include <array>

// Shared by the .e reader/writer and the native iext3 widget. A page title,
// tooltip or font may contain non-canonical legacy bytes. Keep their exact
// payloads until that particular field is edited.
namespace e::tabdata {
constexpr int maximum = 4096;
constexpr int systemColor = -16777216;
inline const QStringList images{"图标图片组", "背景图片组", "滚动按钮图片组", "子夹背景图片"};
inline const QStringList initial{"表头方向", "允许多行表头", "现行子夹", "隐藏表头"};
inline const QStringList header{"子夹头高度", "界面风格", "表头样式", "标题对齐方式"};
inline const QStringList options{"表头底色渐变",
                                 "正常表头底色",
                                 "点燃表头底色",
                                 "选中表头底色",
                                 "",
                                 "正常标题颜色",
                                 "点燃标题颜色",
                                 "选中标题颜色",
                                 "",
                                 "页面底色",
                                 "边框颜色",
                                 "背景颜色",
                                 "竖排子夹名称",
                                 "隐藏自身",
                                 "显示隐藏子夹",
                                 "启用禁止子夹",
                                 "",
                                 "",
                                 "指定渐变起始色",
                                 "正常渐变起始色",
                                 "点燃渐变起始色",
                                 "选中渐变起始色",
                                 "",
                                 "",
                                 "不点燃选中子夹"};
inline const QStringList flags{"允许多行表头", "隐藏表头",       "隐藏自身",
                               "表头底色渐变", "竖排子夹名称",   "显示隐藏子夹",
                               "启用禁止子夹", "指定渐变起始色", "不点燃选中子夹"};

inline QByteArray word(qint32 value) {
    auto n = qToLittleEndian(value);
    return QByteArray(reinterpret_cast<const char *>(&n), 4);
}
inline QByteArray blob(const QByteArray &data) {
    return word(data.size()) + data;
}
struct Reader {
    const QByteArray &data;
    int at = 0;
    bool ok = true;
    int left() const { return data.size() - at; }
    int number() {
        if (!ok || left() < 4) {
            ok = false;
            return 0;
        }
        at += 4;
        return qFromLittleEndian<qint32>(data.constData() + at - 4);
    }
    QByteArray take(int n) {
        if (!ok || n < 0 || n > left()) {
            ok = false;
            return {};
        }
        at += n;
        return data.mid(at - n, n);
    }
    QByteArray field() { return take(number()); }
    bool done() const { return ok && left() == 0; }
};

struct Page {
    QByteArray name, tip;
    std::array<int, 21> state{{-1, -1, -1, -1, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, -1, 0, 1, 1, 0, 0, 0}};
    int extra = 0;
};
struct Pages {
    int version = 3;
    QVector<Page> items;
    bool parse(const QByteArray &data) {
        Reader r{data};
        version = r.number();
        int count = r.number();
        if (version < 1 || version > 3 || count < 1 || count > maximum)
            return false;
        items.clear();
        for (int i = 0; i < count; ++i) {
            Page page;
            page.name = r.field();
            for (auto &v : page.state)
                v = r.number();
            if (version >= 2)
                page.tip = r.field();
            if (version >= 3)
                page.extra = r.number();
            if (!r.ok)
                return false;
            items.append(std::move(page));
        }
        return r.done();
    }
    QByteArray bytes() const {
        QByteArray out = word(version) + word(items.size());
        for (const auto &page : items) {
            out += blob(page.name);
            for (auto v : page.state)
                out += word(v);
            if (version >= 2)
                out += blob(page.tip);
            if (version >= 3)
                out += word(page.extra);
        }
        return out;
    }
};
struct Design {
    int version = 6;
    std::array<int, 4> start{{0, 1, 0, 0}}, bar{{20, 1, 0, 0}};
    std::array<QByteArray, 4> assets;
    QByteArray font = word(-12) + QByteArray(12, 0) + word(400) + word(qint32(0x86000000u)) + word(0) +
                      QByteArray::fromHex("cbcecce5") + QByteArray(28, 0);
    Pages pages;
    QVector<int> tail{0,           systemColor, systemColor, systemColor, 0, 0, 255, 0xff0000, 0,
                      systemColor, 0xb4a791,    systemColor, 0,           0, 0, 0,   0,        0,
                      0,           0xececec,    0xececec,    0xececec,    0, 0, 0};
    bool parse(const QByteArray &raw) {
        Reader r{raw};
        version = r.number();
        if (version < 1 || version > 6)
            return false;
        for (auto &n : start)
            n = r.number();
        font = r.take(60);
        if (!pages.parse(r.field()))
            return false;
        for (auto &n : bar)
            n = r.number();
        for (auto &image : assets)
            image = r.field();
        if (!r.ok || r.left() < 48 || r.left() > 256 || r.left() % 4)
            return false;
        tail.clear();
        while (r.left())
            tail.append(r.number());
        return r.done();
    }
    template <class Fn> void visit(Fn fn) {
        for (int i = 0; i < initial.size(); ++i)
            fn(initial[i], start[i]);
        for (int i = 0; i < header.size(); ++i)
            fn(header[i], bar[i]);
        for (int i = 0; i < qMin(tail.size(), options.size()); ++i)
            if (!options[i].isEmpty())
                fn(options[i], tail[i]);
    }
    QByteArray bytes() const {
        QByteArray out = word(version);
        for (auto n : start)
            out += word(n);
        out += font;
        out += blob(pages.bytes());
        for (auto n : bar)
            out += word(n);
        for (const auto &image : assets)
            out += blob(image);
        for (auto n : tail)
            out += word(n);
        return out;
    }
};
} // namespace e::tabdata
