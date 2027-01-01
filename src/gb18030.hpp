#pragma once
#include <QTextCodec>

namespace e::gb18030 {
inline bool lead(char c) {
    return uchar(c) >= 0x81 && uchar(c) <= 0xfe;
}
inline bool digit(char c) {
    return c >= '0' && c <= '9';
}

// The caller must have four bytes available, starting at a character boundary.
inline bool fourBytes(const char *p) {
    return lead(p[0]) && digit(p[1]) && lead(p[2]) && digit(p[3]);
}

// At a character boundary, zero denotes a partial sequence, -1 an invalid one.
inline int sequenceLength(const char *p, int available) {
    if (!lead(p[0]))
        return uchar(p[0]) == 0xff ? -1 : 1;
    if (available == 1)
        return 0;
    const uchar trail = p[1];
    if (!digit(trail))
        return trail >= 0x40 && trail <= 0xfe && trail != 0x7f ? 2 : -1;
    if (available < 4)
        return available == 3 && !lead(p[2]) ? -1 : 0;
    return fourBytes(p) ? 4 : -1;
}

inline QString decode(QTextCodec *codec, const QByteArray &data,
                      QTextCodec::ConverterState *state = nullptr) {
    // Some Qt 5 codecs truncate a supplementary scalar to a single QChar.
    // Decode those ranges directly, keeping Qt's mapping of all BMP ranges.
    const char *p = data.constData();
    int size = data.size(), begin = 0;
    QString result;
    for (int i = 0; i < size;) {
        const int length = sequenceLength(p + i, size - i);
        // Some Qt backends silently buffer incomplete input or replace bad bytes.
        // Callers requesting conversion status need a complete, one-shot decode.
        if (length <= 0 && state) {
            if (!length)
                state->remainingChars = size - i;
            else
                ++state->invalidChars;
            return {};
        }
        if (length != 4) {
            i += length > 0 ? length : 1;
            continue;
        }
        const uchar first = p[i];
        if (first >= 0x90) {
            // GB18030 pointers 189000..1237575 map to U+10000..U+10FFFF.
            const uint prefix = (first - 0x90) * 10 + (p[i + 1] - '0');
            const uint scalar = 0x10000 + (prefix * 126 + uchar(p[i + 2]) - 0x81) * 10 + (p[i + 3] - '0');
            if (scalar <= 0x10ffff) {
                if (begin < i)
                    result += codec->toUnicode(p + begin, i - begin, state);
                result += QChar(QChar::highSurrogate(scalar));
                result += QChar(QChar::lowSurrogate(scalar));
                begin = i + 4;
            } else if (state) {
                ++state->invalidChars;
                return {};
            }
        }
        i += 4;
    }
    if (!begin)
        return codec->toUnicode(p, size, state);
    if (begin < size)
        result += codec->toUnicode(p + begin, size - begin, state);
    return result;
}
} // namespace e::gb18030
