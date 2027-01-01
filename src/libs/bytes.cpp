#include "variant.hpp"
#include "wide.hpp"
#include <QtEndian>
#include <cstring>

using namespace e::rt;
namespace {
int startAt(i32 pos) {
    return qMax(1, pos) - 1;
}
void nextIndex(i32 *out, qint64 next, int size) {
    if (out)
        *out = next > size ? -1 : i32(next);
}
} // namespace
extern "C" {
// 原版的文本到 UTF8 没有结束零，文本到 UTF16 和取统一文本默认有。
// 宽文本固定采用 UTF-16LE，不能取宿主 wchar_t 的宽度或字节序。
Object *e_unicode_bytes(Object *source, i32 wide, i32 terminated) {
    if (!wide) {
        auto result = bytes(source);
        if (terminated)
            result.append('\0');
        return new Text(std::move(result));
    }
    return new Text(encodeWide(str(source), terminated != 0));
}
i32 e_unicode_length(Object *source, i32 wide) {
    return wide ? str(source).size() : bytes(source).size();
}
Object *e_unicode_text(Object *source, i32 wide) {
    auto data = bytes(source);
    if (!wide) {
        int end = data.indexOf('\0');
        return text(QString::fromUtf8(data.constData(), end < 0 ? data.size() : end));
    }
    return text(decodeWide(data));
}
// 这两条命令的偏移从零开始，允许未对齐的访问。
i32 e_byte_integer(Object *source, i32 offset, i32 reverse) {
    auto data = bytes(source);
    if (offset < 0 || offset > data.size() - 4)
        return 0;
    auto p = data.constData() + offset;
    return reverse ? qFromBigEndian<i32>(p) : qFromLittleEndian<i32>(p);
}
void e_byte_set_integer(Object *source, i32 offset, i32 value, i32 reverse) {
    if (!source)
        return;
    auto &data = static_cast<Text *>(source)->data;
    if (offset < 0 || offset > data.size() - 4)
        return;
    auto p = data.data() + offset;
    if (reverse)
        qToBigEndian(value, p);
    else
        qToLittleEndian(value, p);
}
char *e_byte_slot(Object *o, i32 pos) {
    if (!o || pos < 1 || pos > static_cast<Text *>(o)->data.size())
        error(QString("字节集下标 %1 越界，有效范围 1 到 %2").arg(pos).arg(bytes(o).size()));
    return static_cast<Text *>(o)->data.data() + pos - 1;
}
Object *e_pack(i64 bits, i32 width) {
    quint64 value = qToLittleEndian(quint64(bits));
    return new Text(QByteArray(reinterpret_cast<const char *>(&value), width));
}
// 到字节集 preserves the declared width even after a value has passed
// through a 通用型 parameter. QVariant::toByteArray would format numbers.
Object *e_value_bytes(const ComponentValue *source) {
    if (!source)
        return nullptr;
    const auto &v = source->value;
    switch (source->kind()) {
        case e::ir::Void:
            return nullptr;
        case e::ir::Byte:
            return e_pack(v.toUInt(), 1);
        case e::ir::Short:
            return e_pack(v.toInt(), 2);
        case e::ir::Int:
            return e_pack(v.toInt(), 4);
        case e::ir::Long:
            return e_pack(v.toLongLong(), 8);
        case e::ir::Bool:
            return e_pack(v.toBool(), 4);
        case e::ir::Float: {
            const float number = v.toFloat();
            return e_pack(loadValue<i32>(&number), 4);
        }
        case e::ir::Real:
        case e::ir::Date: {
            double number = 0;
            if (source->originalDate)
                number = *source->originalDate;
            else if (!writeValue(&number, e::ir::Real, v))
                error("通用型数据无法转换为字节集");
            return e_pack(loadValue<i64>(&number), 8);
        }
        case e::ir::Text:
            return new Text(source->originalText.isNull() ? ansi(v.toString()) : source->originalText);
        case e::ir::Binary:
            return new Text(v.toByteArray());
        default:
            error("到字节集不支持对象类型");
    }
}
i64 e_unpack(Object *data, i32 width, i32 pos, i32 *index) {
    auto raw = bytes(data);
    nextIndex(index, qint64(pos) + width, raw.size());
    quint64 bits = 0;
    if (pos > 0 && pos <= raw.size())
        std::memcpy(&bits, raw.constData() + pos - 1, qMin(width, raw.size() - pos + 1));
    return i64(qFromLittleEndian(bits));
}
Object *e_unpack_string(Object *data, i32 pos, i32 *index) {
    auto raw = bytes(data);
    if (pos < 1 || pos > raw.size()) {
        nextIndex(index, pos, raw.size());
        return nullptr;
    }
    auto end = raw.indexOf('\0', pos - 1);
    if (end < 0)
        end = raw.size();
    nextIndex(index, qint64(end) + 2, raw.size());
    return fromAnsi(raw.mid(pos - 1, end - pos + 1));
}
ComponentValue *e_box(const void *slot, i32 type);
ComponentValue *e_unpack_value(Object *data, i32 code, i32 pos, i32 *index) {
    using namespace e::ir;
    // Public type codes 1..8 match the scalar tags. Text is 10, not 9.
    if (code == 10) {
        auto value = e_unpack_string(data, pos, index);
        auto result = e_box(&value, e::ir::Text);
        release(value);
        return result;
    }
    int width = storedWidth(T(code));
    if (!width)
        error(QString("不支持读取的字节集数据类型 %1").arg(code));
    auto bits = e_unpack(data, width, pos, index);
    if (code == Bool) {
        quint8 flag = bits != 0;
        return e_box(&flag, code);
    }
    // e_unpack returns host-order bits. Box only the low bytes of that
    // word so floats, short integers and dates retain their original type.
    auto start = reinterpret_cast<const char *>(&bits);
    if (Q_BYTE_ORDER == Q_BIG_ENDIAN)
        start += sizeof(bits) - width;
    return e_box(start, code);
}
Object *e_byte_slice(Object *data, i32 pos, i32 length, i32 right) {
    auto raw = bytes(data);
    if (length < 1)
        return nullptr;
    return new Text(right ? raw.right(length) : raw.mid(startAt(pos), length));
}
i32 e_byte_find(Object *data, Object *pattern, i32 pos, i32 backwards) {
    auto raw = bytes(data), find = bytes(pattern);
    if (find.isEmpty())
        return -1;
    auto end = qMin(pos, raw.size());
    if (backwards && end < find.size())
        return -1;
    auto index = backwards ? raw.lastIndexOf(find, end - find.size()) : raw.indexOf(find, startAt(pos));
    return index == -1 ? -1 : index + 1;
}
Object *e_byte_splice(Object *data, i32 pos, i32 length, Object *replacement) {
    auto raw = bytes(data);
    int begin = qMin(startAt(pos), raw.size());
    raw.replace(begin, qBound(0, length, raw.size() - begin), bytes(replacement));
    return new Text(std::move(raw));
}
Object *e_byte_replace(Object *data, Object *pattern, Object *replacement, i32 pos, i32 count) {
    auto raw = bytes(data), find = bytes(pattern), add = bytes(replacement);
    int offset = 0, start = startAt(pos);
    QByteArray output;
    while (!find.isEmpty() && count != 0) {
        auto at = raw.indexOf(find, start);
        if (at < 0)
            break;
        if (qint64(output.size()) + at - offset + add.size() > 512 * 1024 * 1024)
            error("替换后字节集过长");
        output.append(raw.constData() + offset, at - offset);
        output.append(add);
        offset = start = at + find.size();
        if (count > 0)
            --count;
    }
    output += raw.mid(offset);
    return new Text(std::move(output));
}
Object *e_byte_repeat(i32 count, Object *data, i32 blank) {
    if (count <= 0)
        return nullptr;
    auto part = blank ? QByteArray(1, 0) : bytes(data);
    if (qint64(count) * part.size() > 512 * 1024 * 1024)
        error("重复字节集过长");
    return new Text(part.repeated(count));
}
} // extern "C"
