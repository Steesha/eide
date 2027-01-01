#pragma once
#include "../ir_types.hpp"
#include "../rt.hpp"
#include "dates.hpp"
#include <cstring>
#include <limits>
#include <optional>

namespace e::rt {
struct ComponentValue : Object {
    QVariant value;
    // QDateTime rounds fractional days to milliseconds. Keep the original
    // number when a date passes through a source library and back unchanged.
    std::optional<double> originalDate;
    // A text slice may end in the middle of a multibyte character.
    QByteArray originalText;
    explicit ComponentValue(QVariant v) : value(std::move(v)) {}
    virtual ir::T kind() const {
        switch (value.userType()) {
            case QMetaType::UChar:
                return ir::Byte;
            case QMetaType::Short:
                return ir::Short;
            case QMetaType::Int:
            case QMetaType::UInt:
                return ir::Int;
            case QMetaType::LongLong:
            case QMetaType::ULongLong:
                return ir::Long;
            case QMetaType::Float:
                return ir::Float;
            case QMetaType::Double:
                return ir::Real;
            case QMetaType::Bool:
                return ir::Bool;
            case QMetaType::QDateTime:
            case QMetaType::QDate:
                return ir::Date;
            case QMetaType::QString:
                return ir::Text;
            case QMetaType::QByteArray:
                return ir::Binary;
            default:
                return ir::Void;
        }
    }
};
// The frontend supplies either the address of a caller variable or a temporary
// of exactly the LLVM type in the tag. Never store that borrowed address.
template <class T> inline T loadValue(const void *slot) {
    T value;
    std::memcpy(&value, slot, sizeof(value));
    return value;
}
template <class T> inline bool storeValue(void *slot, T value) {
    std::memcpy(slot, &value, sizeof(value));
    return true;
}
inline QVariant readValue(const void *slot, i32 type) {
    if (!slot)
        return {};
    switch (type) {
        case ir::Dynamic: {
            auto value = loadValue<ComponentValue *>(slot);
            return value ? value->value : QVariant{};
        }
        case ir::Byte:
            return loadValue<quint8>(slot);
        case ir::Short:
            return loadValue<qint16>(slot);
        case ir::Int:
            return loadValue<i32>(slot);
        case ir::Long:
            return qlonglong(loadValue<i64>(slot));
        case ir::Float:
            return loadValue<float>(slot);
        case ir::Real:
            return loadValue<double>(slot);
        case ir::Bool:
            return bool(loadValue<quint8>(slot));
        case ir::Date:
            return civil(loadValue<double>(slot));
        case ir::Text:
            return str(loadValue<Object *>(slot));
        case ir::Binary:
            return bytes(loadValue<Object *>(slot));
        default:
            return {};
    }
}
// Preserve the declared numeric width in generic component arguments.
// QVariant's converting constructors would promote small integers to int.
inline QVariant typedValue(const void *slot, i32 type) {
    if (!slot)
        return {};
    switch (type) {
        case ir::Byte:
            return QVariant::fromValue(loadValue<quint8>(slot));
        case ir::Short:
            return QVariant::fromValue(loadValue<qint16>(slot));
        case ir::Float:
            return QVariant::fromValue(loadValue<float>(slot));
        default:
            return readValue(slot, type);
    }
}
inline QString valueString(const QVariant &v) {
    switch (v.type()) {
        case QVariant::DateTime:
            return dateText(v.toDateTime());
        case QVariant::Bool:
            return v.toBool() ? "真" : "假";
        case QVariant::ByteArray:
            return decode(v.toByteArray());
        default:
            return v.toString();
    }
}
inline bool writeValue(void *slot, i32 type, const QVariant &value) {
    if (!slot)
        return false;
    if (type == ir::Text || type == ir::Binary) {
        Object *next = type == ir::Text
                           ? text(valueString(value))
                           : new Text(value.type() == QVariant::ByteArray ? value.toByteArray()
                                                                          : ansi(valueString(value)));
        auto old = loadValue<Object *>(slot);
        storeValue(slot, next);
        release(old);
        return true;
    }
    QVariant v = value;
    if (!v.isValid())
        v = 0;
    if (v.type() == QVariant::ByteArray)
        v = decode(v.toByteArray());
    if (v.type() == QVariant::DateTime) {
        auto dt = v.toDateTime();
        if (!dt.isValid())
            return false;
        v = serial(dt.date(), dt.time());
    }
    if (v.type() == QVariant::String) {
        const auto s = v.toString().trimmed();
        if (type == ir::Date) {
            auto date = parseDate(s);
            if (date.isValid())
                return storeValue(slot, serial(date.date(), date.time()));
        }
        if (s == "真" || s.compare("true", Qt::CaseInsensitive) == 0)
            v = 1;
        if (s == "假" || s.compare("false", Qt::CaseInsensitive) == 0)
            v = 0;
    }
    bool ok;
    if (type == ir::Bool || type == ir::Real || type == ir::Date || type == ir::Float) {
        double number = v.toDouble(&ok);
        if (!ok)
            return false;
        if (type == ir::Float)
            return storeValue(slot, float(number));
        if (type == ir::Bool)
            return storeValue(slot, quint8(number != 0));
        return storeValue(slot, number);
    }
    auto integer = v.toLongLong(&ok);
    if (!ok || v.userType() == QMetaType::Float || v.type() == QVariant::Double) {
        double number = v.toDouble(&ok);
        if (!ok || !(number >= -0x1p63 && number < 0x1p63))
            return false;
        integer = qlonglong(number);
    }
    switch (type) {
        case ir::Byte:
            return storeValue(slot, quint8(integer));
        case ir::Short:
            return storeValue(slot, qint16(integer));
        case ir::Int:
            return storeValue(slot, i32(integer));
        case ir::Long:
            return storeValue(slot, i64(integer));
        default:
            return false;
    }
}
// A 通用型 参考 argument may borrow a caller's typed variable. Validate
// conversion before replacing the value, so a failed read leaves it intact.
inline bool writeBoxedValue(ComponentValue **out, const QVariant &value) {
    if (!out)
        return false;
    const auto kind = *out ? (*out)->kind() : ir::Void;
    ComponentValue *next;
    if (kind == ir::Void)
        next = new ComponentValue(value);
    else if (kind == ir::Text)
        next = new ComponentValue(valueString(value));
    else if (kind == ir::Binary)
        next = new ComponentValue(value.type() == QVariant::ByteArray ? value.toByteArray()
                                                                      : ansi(valueString(value)));
    else {
        i64 slot = 0;
        if (!writeValue(&slot, kind, value))
            return false;
        next = new ComponentValue(typedValue(&slot, kind));
        if (kind == ir::Date)
            next->originalDate = loadValue<double>(&slot);
    }
    release(*out);
    *out = next;
    return true;
}
} // namespace e::rt
