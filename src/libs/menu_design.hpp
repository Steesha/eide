#pragma once
#include <QtCore>
#include <QtEndian>
#include <array>

namespace e::menu {
constexpr int defaultColor = -16777216;
inline const QStringList colors{"底色",           "文本颜色",    "禁止文本颜色",    "点燃颜色",
                                "渐变条颜色1",    "渐变条颜色2", "菜单条点燃颜色1", "菜单条点燃颜色2",
                                "点燃区边框颜色", "分割条颜色",  "菜单条背景色"};
// COLORREF (not QRgb), in the order of the original property sheet.
inline constexpr int schemes[][11]{
    {16251129, 0, 9276813, 12775167, 16773091, 14986888, 13432063, 10344447, 8388608, 13339754,
     defaultColor},
    {16251129, 0, 9276813, 13811126, 16251129, 13423831, 13811126, 13811126, 6956042, 10921638,
     defaultColor},
    {16251129, 0, 9276813, 11659735, 16777215, 10006936, 16777215, 10006936, 6710784, 8429696,
     defaultColor},
    {16116991, 0, 5322643, 14336511, 16777215, 12615935, 16777215, 12615935, 128, 24768, defaultColor},
    {16116717, 0, 13010578, 16566256, 16777215, 16625350, 16777215, 16625350, 10485760, 12275776,
     defaultColor},
    {14150655, 0, 24768, 6519789, 10801663, 24768, 10801663, 24768, 128, 24768, defaultColor}};
inline int integer(const QByteArray &data, int offset) {
    return qFromLittleEndian<qint32>(data.constData() + offset);
}

// ExtMenu v4 stores references to the menu command IDs, not positions in
// the menu bar. Preserve unmatched IDs and the extra fields after LOGFONT.
struct Design {
    QByteArray suffix = QByteArray(2, 0);
    Design() { select(1); }
    QByteArray indices = QByteArray(2, 0), images, fontData;
    int scheme = 1, background = 0;
    std::array<int, 11> value{};
    void select(int n) {
        scheme = n;
        if (n >= 1 && n <= 6)
            std::copy_n(schemes[n - 1], value.size(), value.begin());
    }
    bool restore(const QByteArray &raw) {
        if (raw.size() < 30 || integer(raw, 0) != 4)
            return false;
        int length = 2 + 8 * qFromLittleEndian<quint16>(raw.constData() + 28);
        int at = 28 + length;
        if (at > raw.size() - 4)
            return false;
        auto size = integer(raw, at);
        at += 4;
        if (size < 0 || size > raw.size() - at - 84)
            return false;
        indices = raw.mid(28, length);
        images = raw.mid(at, size);
        at += size;
        select(integer(raw, at));
        for (int i = 0; i < 4; ++i)
            value[4 + i] = integer(raw, 4 + i * 4);
        value[0] = integer(raw, 20);
        value[3] = integer(raw, 24);
        value[1] = integer(raw, at + 4);
        value[8] = integer(raw, at + 8);
        value[9] = integer(raw, at + 12);
        value[2] = integer(raw, at + 16);
        value[10] = integer(raw, at + 20);
        fontData = raw.mid(at + 24, 60);
        suffix = raw.mid(at + 84);
        if (suffix.size() >= 2)
            background = qFromLittleEndian<qint16>(suffix.constData());
        return true;
    }
    void setIndex(const QByteArray &data) {
        if (data.isEmpty())
            indices = QByteArray(2, 0);
        else if (data.size() >= 2 && 2 + 8 * qFromLittleEndian<quint16>(data.constData()) == data.size())
            indices = data;
    }

    QByteArray encode() const {
        QByteArray raw;
        auto put = [&](qint32 n) {
            auto v = qToLittleEndian(n);
            raw.append(reinterpret_cast<const char *>(&v), sizeof(v));
        };
        put(4);
        for (int index : {4, 5, 6, 7, 0, 3})
            put(value[index]);
        raw += indices;
        put(images.size());
        raw += images;
        put(scheme);
        for (int index : {1, 8, 9, 2, 10})
            put(value[index]);
        raw += fontData.leftJustified(60, 0, true);
        auto tail = suffix;
        if (tail.size() >= 2 || background) {
            if (tail.size() < 2)
                tail.prepend(QByteArray(2, 0));
            qToLittleEndian<qint16>(qint16(background), tail.data());
        }
        return raw + tail;
    }
    QJsonArray iconsById() const {
        QJsonArray list;
        for (int pos = 2; pos <= indices.size() - 8; pos += 8)
            list << QJsonObject{{"编号", integer(indices, pos)}, {"图片索引", integer(indices, pos + 4)}};
        return list;
    }
    static QByteArray packed(const QJsonArray &rows) {
        if (rows.size() > 65535)
            return {};
        QByteArray result(2 + 8 * rows.size(), 0);
        qToLittleEndian<quint16>(quint16(rows.size()), result.data());
        for (int i = 0; i < rows.size(); ++i) {
            auto row = rows.at(i).toObject();
            qToLittleEndian<qint32>(row["编号"].toInt(), result.data() + 2 + 8 * i);
            qToLittleEndian<qint32>(row["图片索引"].toInt(-1), result.data() + 6 + 8 * i);
        }
        return result;
    }
};
} // namespace e::menu
