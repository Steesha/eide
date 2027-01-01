#pragma once
#include "project.hpp"
#include <QtEndian>
#include <cstring>

namespace e::wire {
inline Bytes word(quint16 n) {
    char data[2];
    qToLittleEndian(n, data);
    return {data, 2};
}
inline Bytes dword(Id n) {
    char data[4];
    qToLittleEndian(n, data);
    return {data, 4};
}
inline Bytes real(double x) {
    quint64 bits;
    std::memcpy(&bits, &x, 8);
    char data[8];
    qToLittleEndian(bits, data);
    return {data, 8};
}
inline Bytes blob(const Bytes &data) {
    return dword(data.size()) + data;
}
inline Bytes string(const Str &s) {
    return blob(toGb(s));
}
inline Bytes zstr(const Str &s) {
    require(!s.contains(QChar::Null), "字段中不允许出现空字符");
    return toGb(s) + '\0';
}
inline Str bin(const Bytes &b) {
    return Str::fromLatin1(b.toHex());
}
inline Bytes bytes(const QJsonValue &value) {
    auto text = value.toString().toLatin1();
    auto b = Bytes::fromHex(text);
    require(b.toHex() == text, "原格式字段损坏");
    return b;
}
inline Id id(const QJsonValue &field) {
    auto n = field.toDouble(-1);
    require(n >= 0 && n <= 4294967295.0 && n == Id(n), "需要 32 位无符号数");
    return Id(n);
}

struct Reader {
    Bytes data;
    int pos = 0;
    int origin = 0;
    explicit Reader(Bytes b, int base = 0) : data(std::move(b)), origin(base) {}
    int offset() const { return origin + pos; }
    Reader sub(quint32 forBytes) {
        auto start = offset();
        return Reader(take(forBytes), start);
    }
    Reader block() { return sub(u32()); }
    int left() const { return data.size() - pos; }
    void check(quint64 n) const {
        if (n > quint64(left()))
            fail(Str("二进制数据越界，位置 %1，需要 %2 字节，剩余 %3 字节")
                     .arg(offset())
                     .arg(n)
                     .arg(left()));
    }
    Bytes take(quint32 n) {
        check(n);
        auto value = data.mid(pos, int(n));
        pos += int(n);
        return value;
    }
    void skip(quint32 n) {
        check(n);
        pos += int(n);
    }
    int peek() const {
        check(1);
        return uchar(data[pos]);
    }
    int u8() {
        auto n = peek();
        ++pos;
        return n;
    }
    quint16 u16() {
        check(2);
        auto v = qFromLittleEndian<quint16>(data.constData() + pos);
        pos += 2;
        return v;
    }
    Id u32() {
        check(4);
        auto v = qFromLittleEndian<Id>(data.constData() + pos);
        pos += 4;
        return v;
    }
    double f64() {
        check(8);
        auto v = qFromLittleEndian<quint64>(data.constData() + pos);
        double x;
        std::memcpy(&x, &v, 8);
        pos += 8;
        return x;
    }
    Bytes blob() { return take(u32()); }
    Str text() { return gb(blob()); }
    Bytes zero() {
        int end = data.indexOf('\0', pos);
        if (end < 0)
            fail(Str("缺少字符串结尾，位置 %1").arg(offset()));
        auto b = take(end - pos);
        ++pos;
        return b;
    }
    Str zstr() { return gb(zero()); }
    void done() const {
        if (left())
            fail(Str("多余的二进制数据 %1 字节，位置 %2").arg(left()).arg(offset()));
    }
};
inline QVector<Id> numbers(const Bytes &data) {
    require(data.size() % 4 == 0, "无效的整数表");
    QVector<Id> out;
    out.reserve(data.size() / 4);
    Reader r(data);
    while (r.left())
        out.append(r.u32());
    return out;
}
inline Bytes pack(const QVector<Id> &values) {
    Bytes b;
    for (Id v : values)
        b += dword(v);
    return b;
}

// In a directory, all identifiers precede all legacy in-memory addresses.
struct Directory {
    QVector<Id> ids;
    Bytes pointers;
    explicit Directory(Reader &r) {
        auto a = r.blob();
        require(a.size() % 8 == 0, "对象目录长度无效");
        ids = numbers(a.left(a.size() / 2));
        pointers = a.mid(a.size() / 2);
    }
    static Bytes write(const QVector<Id> &ids, Bytes pointers) {
        auto data = pack(ids);
        pointers = pointers.left(data.size()).leftJustified(data.size(), '\0');
        return wire::blob(data + pointers);
    }
};

// Packed tables are used by variables, controls, constants and resources.
// The second array here contains byte offsets instead of native addresses.
struct TableEntry {
    Id id;
    Bytes payload;
    bool sizeIncludesHeader = false;
};
using Table = QVector<TableEntry>;
template <class Read> void readRecords(Reader &r, const Str &kind, Read read) {
    auto start = r.offset();
    auto n = r.u32();
    auto data = r.block();
    if (quint64(n) * 8 > quint64(data.left()))
        fail(Str("%1表目录越界，位置 %2，共 %3 条").arg(kind).arg(start).arg(n));
    auto ids = numbers(data.take(n * 4));
    auto offsets = numbers(data.take(n * 4));
    offsets.append(data.left());
    if (offsets.first() != 0)
        fail(Str("%1表起点无效，位置 %2").arg(kind).arg(start));
    for (int i = 0; i < ids.size(); ++i) {
        auto here = data.offset();
        try {
            require(offsets[i + 1] >= offsets[i] && offsets[i + 1] <= offsets.last(), "对象表偏移越界");
            auto rec = data.sub(offsets[i + 1] - offsets[i]);
            read(ids[i], rec);
            rec.done();
        } catch (const Error &e) {
            fail(Str("%1 第 %2 条（编号 0x%3，记录起点 %4）  %5")
                     .arg(kind)
                     .arg(i + 1)
                     .arg(hex(ids[i]))
                     .arg(here)
                     .arg(e.message));
        }
    }
    data.done();
}
template <class Read> void readTable(Reader &r, const Str &kind, Read read) {
    readRecords(r, kind, [&](Id id, Reader &rec) {
        auto payload = rec.block();
        rec.done();
        read(id, payload);
        payload.done();
    });
}
inline Bytes table(const Table &items) {
    Bytes ids, offsets, data;
    for (auto &it : items) {
        ids += dword(it.id);
        offsets += dword(data.size());
        data += dword(Id(it.payload.size()) + (it.sizeIncludesHeader ? 4u : 0u));
        data += it.payload;
    }
    return dword(items.size()) + blob(ids + offsets + data);
}
} // namespace e::wire
