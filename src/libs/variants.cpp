#include "automation.hpp"

namespace e::rt::automation {
bool readScalar(const void *slot, i32 tag, Value &out) {
    if (tag == ir::Native) {
        auto *object = loadValue<Object *>(slot);
        if (auto *v = dynamic_cast<Variant *>(object))
            out = v->value;
        else if (auto *a = dynamic_cast<Automation *>(object)) {
            out.kind = ObjectValue;
            out.dispatch = a->ref;
        } else
            return false;
        return true;
    }
    if (tag == ir::Date) {
        const double d = loadValue<double>(slot);
        if (!(d >= earliest && d < 2958466.))
            return false;
        out = {Calendar, d};
        return true;
    }
    const auto item = typedValue(slot, tag);
    switch (item.userType()) {
        case QMetaType::QByteArray:
            out.kind = NumericList;
            out.element = Octet;
            out.octets = item.toByteArray();
            out.depth = 1;
            return true;
        case QMetaType::QString:
            out = {String, item};
            return true;
        case QMetaType::Bool:
            out = {Logical, item};
            return true;
        case QMetaType::QDateTime: {
            const auto d = item.toDateTime();
            if (!d.isValid())
                return false;
            out = {Calendar, serial(d.date(), d.time())};
            return true;
        }
        case QMetaType::UChar:
        case QMetaType::Short:
        case QMetaType::Int:
        case QMetaType::LongLong:
        case QMetaType::UInt:
        case QMetaType::Float:
        case QMetaType::Double:
            out = {Numeric, item};
            return true;
        default:
            return false;
    }
}
bool read(const void *slot, i32 tag, Value &out) {
    if (tag < 256)
        return readScalar(slot, tag, out);
    auto *list = loadValue<Array *>(slot);
    if (!list || list->dims.size() != 1)
        return false;
    const int type = tag - 256;
    Element storage;
    switch (type) {
        case ir::Byte:
            storage = Octet;
            break;
        case ir::Short:
            storage = Int16;
            break;
        case ir::Int:
            storage = Int32;
            break;
        case ir::Long:
            storage = Int64;
            break;
        case ir::Float:
            storage = Single;
            break;
        case ir::Real:
            storage = Double;
            break;
        case ir::Text:
            storage = Chars;
            break;
        case ir::Bool:
            storage = Truth;
            break;
        case ir::Date:
            storage = Day;
            break;
        case ir::Native:
            storage = Any;
            break;
        default:
            return false;
    }
    if (!out.resize(storage, int(list->data.size())))
        return false;
    for (int i = 0; i < out.count(); ++i) {
        Value item;
        if (!readScalar(&list->data[size_t(i)], type, item) || !out.put(i + 1, item))
            return false;
    }
    return true;
}
} // namespace e::rt::automation

using namespace e::rt;
using namespace e::rt::automation;

extern "C" {
Object *e_variant_new() {
    return new Variant;
}
void e_variant_copy(Variant *dst, Variant *src) {
    dst->value = src->value;
}
void e_variant_clear(Variant *self) {
    self->value = {};
}
i32 e_variant_type(Variant *self) {
    return self->value.kind;
}
i32 e_variant_count(Variant *self) {
    return self->value.count();
}
Object *e_variant_text(Variant *self, i32 index, i32 present) {
    return text(self->value.at(index, present).string());
}
double e_variant_number(Variant *self, i32 index, i32 present) {
    double value = 0;
    return self->value.at(index, present).numeric(value) ? value : 0;
}
i32 e_variant_bool(Variant *self, i32 index, i32 present) {
    bool value = false;
    return self->value.at(index, present).logical(value) && value;
}
double e_variant_date(Variant *self, i32 index, i32 present) {
    auto &v = self->value;
    if (present && v.element != Scalar && (index < 1 || index > v.count()))
        return earliest;
    double value = 0;
    return v.at(index, present).date(value) ? value : earliest;
}
Object *e_variant_dispatch(Variant *self, i32 index, i32 present) {
    return new Automation(self->value.at(index, present).dispatch);
}
Object *e_variant_get(Variant *self, i32 index, i32 present) {
    return new Variant(self->value.at(index, present));
}
i32 e_variant_set(Variant *self, const void *slot, i32 tag, i32 index, i32 present) {
    if (!slot) {
        if (!present)
            self->value = {};
        return false;
    }
    if (present && (index < 1 || index > self->value.count()))
        return false;
    Value value;
    if (!read(slot, tag, value))
        return false;
    if (present)
        return self->value.put(index, value);
    self->value = std::move(value);
    return true;
}
i32 e_variant_array(Variant *self, i32 kind, i32 count) {
    Value value;
    if (kind < 1 || kind > 10 || !value.resize(Element(kind), count))
        return false;
    self->value = std::move(value);
    return true;
}
i32 e_variant_reset(Variant *self, i32 kind) {
    switch (kind) {
        case ObjectValue:
            self->value = {};
            self->value.kind = ObjectValue;
            return true;
        case ErrorValue:
            self->value = {ErrorValue, 0};
            return true;
        case Numeric:
            self->value = {Numeric, 0};
            return true;
        case String:
            self->value = {String, QString()};
            return true;
        case Logical:
            self->value = {Logical, false};
            return true;
        case Calendar:
            self->value = {Calendar, 0.};
            return true;
        default:
            self->value = {};
            return kind == Empty;
    }
}
Object *e_variant_binary(Variant *self, i32 index, i32 present) {
    return new Text(self->value.at(index, present).binary());
}
}
