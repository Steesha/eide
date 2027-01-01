#pragma once
#include "project.hpp"
#include <QtEndian>

namespace e::test {
// A two-frame 2x2 uncompressed AVI. Each row has two bytes of DIB padding.
inline Str solidFrames() {
    auto number = [](quint32 n) {
        Bytes b(4, 0);
        qToLittleEndian(n, b.data());
        return b;
    };
    auto chunk = [&](Bytes tag, Bytes body) {
        return tag + number(body.size()) + body;
    };
    auto frame = [&](int r, int g, int b) {
        Bytes row;
        for (int i = 0; i < 2; ++i) {
            row += char(b);
            row += char(g);
            row += char(r);
        }
        row += Bytes(2, 0);
        return chunk("00db", row + row);
    };
    auto main = chunk("avih", number(500000) + Bytes(12, 0) + number(2) + number(0) + number(1) +
                                  number(16) + number(2) + number(2) + Bytes(16, 0));
    auto stream = chunk("strh", "vidsDIB " + Bytes(12, 0) + number(1) + number(2) + number(0) + number(2) +
                                    Bytes(20, 0));
    auto bitmap = chunk("strf", number(40) + number(2) + number(2) + number(0x180001) + number(0) +
                                    number(16) + Bytes(16, 0));
    auto header = chunk("LIST", "hdrl" + main + chunk("LIST", "strl" + stream + bitmap));
    auto movie = chunk("LIST", "movi" + frame(255, 0, 0) + frame(0, 0, 255));
    auto avi = chunk("RIFF", "AVI " + header + movie);
    QStringList bytes;
    for (uchar c : avi)
        bytes << Str::number(c);
    return "{" + bytes.join(',') + "}";
}
} // namespace e::test
