#pragma once
#include <QtCore>
#include <limits>

namespace e::rt::torrent {
constexpr int maxMetadata = 16 * 1024 * 1024;
struct Failure {
    QString reason;
    int code;
};
[[noreturn]] inline void fail(const QString &reason, int code = -1) {
    throw Failure{reason, code};
}

// Strings are bytes, including the concatenated SHA-1 digests. Keep the
// offsets as well, since re-encoding the info dictionary can change its hash.
struct Value {
    char kind = 0;
    int start = 0, end = 0;
    QByteArray data;
    qint64 number = 0;
    QVector<Value> list;
    QMap<QByteArray, Value> map;

    const Value *find(const QByteArray &key) const {
        auto it = map.constFind(key);
        return it == map.cend() ? nullptr : &it.value();
    }
    const Value &member(const QByteArray &key, char expected) const {
        auto entry = find(key);
        if (!entry || entry->kind != expected)
            fail("发布文件缺少有效的 " + QString::fromLatin1(key) + " 字段");
        return *entry;
    }
};

class Reader {
    const QByteArray &raw;
    int at = 0, entries = 0;
    char peek() const {
        if (at >= raw.size())
            fail("发布文件内容不完整");
        return raw.at(at);
    }
    qint64 number(char delimiter) {
        int first = at;
        if (peek() == '-' && delimiter == 'e')
            ++at;
        int begin = at;
        while (peek() >= '0' && peek() <= '9') {
            if (at - begin >= 19)
                fail("发布文件的整数过长");
            ++at;
        }
        if (begin == at || peek() != delimiter ||
            (raw.at(begin) == '0' && (first != begin || at - begin != 1)))
            fail("发布文件的整数或长度格式无效");
        bool ok = false;
        auto result = raw.mid(first, at - first).toLongLong(&ok);
        if (!ok)
            fail("发布文件的整数超出范围");
        ++at;
        return result;
    }
    QByteArray string(int limit) {
        auto length = number(':');
        if (length < 0 || length > limit || length > raw.size() - at)
            fail("发布文件的字节串长度无效");
        auto data = raw.mid(at, int(length));
        at += int(length);
        return data;
    }
    Value read(int depth) {
        if (depth > 32 || ++entries > 100000)
            fail("发布文件的嵌套深度或条目数超出限制");
        Value value;
        value.start = at;
        char tag = peek();
        if (tag == 'd' || tag == 'l') {
            value.kind = tag;
            ++at;
            while (peek() != 'e') {
                if (tag == 'l')
                    value.list.append(read(depth + 1));
                else {
                    auto key = string(1024);
                    if (value.map.contains(key))
                        fail("发布文件中存在重复键");
                    value.map.insert(key, read(depth + 1));
                }
            }
            ++at;
        } else if (tag == 'i') {
            value.kind = tag;
            ++at;
            value.number = number('e');
        } else {
            value.kind = 's';
            value.data = string(maxMetadata);
        }
        value.end = at;
        return value;
    }

public:
    explicit Reader(const QByteArray &input) : raw(input) {}
    Value parse() {
        if (raw.isEmpty() || raw.size() > maxMetadata)
            fail("发布文件为空或超过 16 MiB");
        auto root = read(0);
        if (root.kind != 'd' || at != raw.size())
            fail("发布文件不是单个完整的字典");
        return root;
    }
};
inline QByteArray encoded(const QByteArray &bytes) {
    return QByteArray::number(bytes.size()) + ':' + bytes;
}
inline QByteArray encoded(qint64 number) {
    return 'i' + QByteArray::number(number) + 'e';
}
} // namespace e::rt::torrent
