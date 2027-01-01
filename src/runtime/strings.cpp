#include "runtime/internal.hpp"
#include "rt_array.hpp"
#include "libs/pinyin.hpp"

using namespace e::rt;
namespace {
// A legacy text search starts on a byte offset, then steps over the second
// and subsequent bytes of each character. A trail byte can itself be ASCII,
// for example a backslash. The match may end on a partial character.
int textIndex(const QByteArray &data, const QByteArray &pattern, int start, int end, bool reverse = false) {
    if (start >= end)
        return -1;
    if (pattern.isEmpty())
        return 0;
    auto lead = [](char c) {
        return quint8(c) >= 0x81 && quint8(c) <= 0xfe;
    };
    int last = end - pattern.size();
    int run = end, pairs = end;
    while (start <= last) {
        int at = reverse ? data.lastIndexOf(pattern, last) : data.indexOf(pattern, start);
        if (at < start || at > last)
            break;
        // An odd run of lead bytes immediately before the match puts it
        // inside a character. Reuse the run boundary when searching back.
        if (at < run || !reverse) {
            run = at;
            while (run > start && lead(data[run - 1]))
                --run;
        }
        if ((at - run) % 2 == 0) {
            // For adjacent four-byte characters, count lead/digit pairs
            // from the start of the run. Its first lead can be a GBK trail.
            if (at - start < 2 || at > data.size() - 2 || !e::gb18030::fourBytes(data.constData() + at - 2))
                return at;
            if (at < pairs || !reverse) {
                pairs = at - 2;
                while (pairs - start >= 2 && e::gb18030::fourBytes(data.constData() + pairs - 2))
                    pairs -= 2;
                int first = pairs;
                while (first > start && lead(data[first - 1]))
                    --first;
                if ((pairs - first) % 2)
                    pairs += 2;
            }
            if ((at - pairs) % 4 == 0)
                return at;
        }
        if (reverse)
            last = at - 1;
        else
            start = at + 1;
    }
    return -1;
}

// Both SDK split commands keep a leading or interior empty field. A
// delimiter at the end finishes the preceding field without adding one.
Object *splitFields(const QByteArray &input, const QByteArray &separator, i32 limit, bool binary) {
    auto list = new Array(true);
    int start = 0;
    while (start < input.size() && int(list->data.size()) < limit) {
        if (list->data.size() >= 32000000)
            error("分割结果的成员过多");
        int end = separator.isEmpty() ? -1
                  : binary            ? input.indexOf(separator, start)
                                      : textIndex(input, separator, start, input.size());
        list->data.emplace_back();
        if (end != start) {
            auto part = input.mid(start, end < 0 ? -1 : end - start);
            list->data.back().object = binary ? new Text(std::move(part)) : fromAnsi(part);
        }
        if (end < 0)
            break;
        start = end + separator.size();
    }
    list->dims.push_back(int(list->data.size()));
    return list;
}
} // namespace
// Legacy 到文本 reads a zero-terminated byte string, even for a boxed
// byte set. Keep the original bytes up to that point for split GBK pairs.
Object *e::rt::binaryAsText(const QByteArray &data) {
    int end = data.indexOf('\0');
    if (end == 0 || data.isEmpty())
        return nullptr;
    return fromAnsi(end < 0 ? data : data.left(end));
}
extern "C" {
Object *e_literal(const char *ptr, i32 size) {
    return new Text(QByteArray(ptr, size));
}
Object *e_cat(Object *a, Object *b) {
    if ((a && !static_cast<Text *>(a)->original.isNull()) ||
        (b && !static_cast<Text *>(b)->original.isNull()))
        return fromAnsi(ansiBytes(a) + ansiBytes(b));
    return new Text(bytes(a) + bytes(b));
}
Object *e_int_text(i64 n) {
    return text(QString::number(qlonglong(n)));
}
Object *e_real_text(double d) {
    return text(QString::number(d, 'g', 15));
}
Object *e_bool_text(i32 b) {
    return text(b ? "真" : "假");
}
i32 e_binary_cmp(Object *a, Object *b) {
    return bytes(a).compare(bytes(b));
}
i32 e_cmp(Object *a, Object *b) {
    return ansiBytes(a).compare(ansiBytes(b));
}
i32 e_similar(Object *a, Object *b) {
    return bytes(a).startsWith(bytes(b));
}
i32 e_len(Object *s, i32 binary) {
    return binary ? bytes(s).size() : ansiBytes(s).size();
}
Object *e_slice(Object *s, i32 pos, i32 length, i32 op) {
    auto x = ansiBytes(s);
    if (length <= 0 || pos <= 0 || x.isEmpty())
        return nullptr;
    if (op == 78)
        pos = qMax(1, x.size() - length + 1);
    if (pos > x.size())
        return nullptr;
    return fromAnsi(x.mid(pos - 1, length));
}
Object *e_string(i32 op, Object *s, i32 count) {
    if (op == 90)
        return binaryAsText(bytes(s));
    if (op == 102) {
        auto data = ansiBytes(s);
        return data.isEmpty() ? nullptr : new Text(std::move(data));
    }
    auto x = str(s);
    switch (op) {
        case 80:
            return quint8(count) ? fromAnsi(QByteArray(1, char(count))) : nullptr;
        case 84:
            return text(x.toUpper());
        case 85:
            return text(x.toLower());
        case 86:
        case 87:
            for (auto &c : x) {
                int code = c.unicode();
                if (op == 86 && code >= 33 && code <= 126)
                    c = QChar(code + 0xfee0);
                else if (op == 86 && code == 32)
                    c = QChar(0x3000);
                else if (op == 87 && code >= 0xff01 && code <= 0xff5e)
                    c = QChar(code - 0xfee0);
                else if (op == 87 && code == 0x3000)
                    c = ' ';
            }
            return text(x);
        case 91:
            while (x.startsWith(' '))
                x.remove(0, 1);
            break;
        case 92:
            while (x.endsWith(' '))
                x.chop(1);
            break;
        case 93:
            x = x.trimmed();
            break;
        case 94:
            x.remove(' ');
            break;
        case 97:
        case 98:
            if (op == 97)
                x = " ";
            if (count <= 0 || x.isEmpty())
                return nullptr;
            if (qint64(x.size()) * count > 100000000)
                error("重复文本过长");
            return text(x.repeated(count));
        default:
            error("未知文本命令");
    }
    return x.isEmpty() ? nullptr : text(x);
}
i32 e_code(Object *s, i32 pos) {
    auto data = ansiBytes(s);
    // krnln Asc returns a signed byte promoted to a 32-bit integer, even
    // on targets whose plain char type is unsigned.
    return pos < 1 || pos > data.size() ? 0 : qint8(data.at(pos - 1));
}
i32 e_compare(Object *s, Object *t, i32 sensitive) {
    return sensitive ? e_cmp(s, t) : ansi(str(s).toUpper()).compare(ansi(str(t).toUpper()));
}
Object *e_splice(Object *s, i32 pos, i32 n, Object *replacement) {
    auto data = ansiBytes(s);
    if (pos > 0 && pos <= data.size() + 1)
        data.replace(pos - 1, qMax(0, n), ansiBytes(replacement));
    return fromAnsi(data);
}
i32 e_find(Object *s, Object *sub, i32 pos, i32 reverse, i32 insensitive) {
    auto a = ansiBytes(s), b = ansiBytes(sub);
    if (insensitive) {
        a = a.toLower();
        b = b.toLower();
    }
    // 倒找文本 ends just before the supplied position. 倒找字节集
    // instead includes the byte at that position.
    int offset = qMax(pos, 1) - 1;
    int index =
        reverse ? textIndex(a, b, 0, qMin(a.size(), offset), true) : textIndex(a, b, offset, a.size());
    return index < 0 ? -1 : index + 1;
}
Object *e_replace(Object *s, Object *from, Object *to, i32 pos, i32 count, i32 sensitive) {
    auto a = ansiBytes(s), b = ansiBytes(from), c = ansiBytes(to);
    if (b.isEmpty() || !count || pos > a.size())
        return fromAnsi(a);
    auto search = sensitive ? a : a.toLower();
    if (!sensitive)
        b = b.toLower();
    int start = qMax(pos, 1) - 1, copy = 0;
    QByteArray result;
    while (count != 0) {
        auto index = textIndex(search, b, start, a.size());
        if (index < 0)
            break;
        result.append(a.constData() + copy, index - copy);
        result.append(c);
        start = copy = index + b.size();
        if (count > 0)
            --count;
    }
    if (!copy)
        return fromAnsi(a);
    result.append(a.constData() + copy, a.size() - copy);
    return fromAnsi(result);
}
Object *e_pronunciations(Object *s) {
    auto values = e::pinyin::readings(str(s));
    auto list = new Array(true);
    list->dims.push_back(values.size());
    list->data.resize(values.size());
    for (int i = 0; i < values.size(); ++i)
        list->data[i].object = text(values.at(i));
    return list;
}
i32 e_pronunciation_count(Object *s) {
    return e::pinyin::readings(str(s)).size();
}
Object *e_pinyin(Object *s, i32 index, i32 part) {
    return index < 1 ? nullptr : text(e::pinyin::readings(str(s), part).value(index - 1));
}
i32 e_sound_compare(Object *a, Object *b, i32 southern, i32 option, i32 input) {
    if (input)
        return e::pinyin::inputMatches(str(a), str(b), southern, option);
    return e::pinyin::sameSound(str(a), str(b), southern, option);
}
Object *e_split_bytes(Object *s, Object *sep, i32 limit) {
    return splitFields(bytes(s), bytes(sep), limit, true);
}
Object *e_split(Object *s, Object *sep, i32 limit) {
    return splitFields(ansiBytes(s), ansiBytes(sep), limit, false);
}
} // extern "C"
