#include "runtime/internal.hpp"
#include "rt_record.hpp"
#include "libs/variant.hpp"
#include <algorithm>

using namespace e::rt;
namespace {
Object *copyObject(Object *o) {
    if (auto native = dynamic_cast<NativeObject *>(o))
        return native->clone();
    if (auto blob = dynamic_cast<Text *>(o))
        return new Text(blob->data, blob->original);
    if (auto a = dynamic_cast<Array *>(o)) {
        auto result = new Array(a->managed);
        result->data = a->data;
        result->dims = a->dims;
        result->make = a->make;
        if (result->managed)
            for (auto &s : result->data)
                s.object = copyObject(s.object);
        return result;
    }
    auto r = dynamic_cast<Record *>(o);
    if (!r)
        return retain(o);
    // Preserve the dynamic class when a derived object is copied through
    // a base variable or array. A copy owns its own fields and destructor.
    return new Record(*r, copyObject);
}
// User records and native objects do not have a QVariant representation.
// Preserve the managed value and its exact type, never a caller's stack slot.
struct BoxedObject final : ComponentValue {
    Object *object;
    e::ir::T type;
    i32 typeId;
    BoxedObject(Object *value, i32 tag, i32 id)
        : ComponentValue({}), object(retain(value)), type(e::ir::T(tag)), typeId(id) {}
    ~BoxedObject() override { release(object); }
    e::ir::T kind() const override { return type; }
};
Object *boxedObject(const ComponentValue *value, i32 tag, i32 id) {
    auto box = dynamic_cast<const BoxedObject *>(value);
    if (!box || box->type != e::ir::T(tag) || box->typeId != id)
        error("通用型中的对象类型不匹配");
    return box->object;
}
} // namespace
extern "C" {
Object *e_retain(Object *o) {
    return retain(o);
}
Object *e_copy(Object *o) {
    return copyObject(o);
}
Object *e_record(i32 count, const char *kinds, void **table, i32 methods, Record::Destructor destroy) {
    return new Record(count, kinds, table, methods, destroy);
}
void *e_field(Record *r, i32 index) {
    if (!r || index < 0 || index >= int(r->fields.size()))
        error("无效的成员引用");
    return &r->fields[index];
}
void *e_virtual(Record *r, i32 index) {
    if (!r || index < 0 || index >= r->methods || !r->vtable[index])
        error("无效的对象方法");
    return r->vtable[index];
}
void e_release(Object *o) {
    release(o);
}
void e_store(Object **dst, Object *src) {
    retain(src);
    release(*dst);
    *dst = src;
}
Object *e_array(i32 managed, i32 count, i32 *dims, Object *(*make)()) {
    auto a = new Array(managed);
    a->make = make;
    a->resize(false, count, dims);
    return a;
}
void e_append_texts(Array *dest, Object *value, i32 array) {
    // dest is a fresh one-dimensional temporary. Retain its elements before
    // evaluating another argument, which may change the source variable.
    const auto input = array ? static_cast<const Array *>(value) : nullptr;
    const auto count = input ? input->data.size() : size_t(!array);
    if (dest->data.size() + count > 32000000)
        error("文本数组成员数超出范围");
    auto start = dest->data.size();
    dest->data.resize(start + count);
    for (size_t n = 0; n < count; ++n)
        dest->data[start + n].object = retain(input ? input->data[n].object : value);
    dest->dims[0] = i32(dest->data.size());
}
Object *e_array_text(Array *array) {
    QByteArray data;
    if (array)
        for (const auto &slot : array->data) {
            if (!(slot.value & 255))
                break;
            data.append(char(slot.value & 255));
        }
    return fromAnsi(data);
}
Object *e_array_bytes(Object *object, i32 width, i32 boolean) {
    auto a = static_cast<Array *>(object);
    if (!a)
        return nullptr;
    QByteArray result;
    result.reserve(int(a->data.size()) * width);
    for (auto &slot : a->data) {
        quint64 bits = 0;
        std::memcpy(&bits, &slot, sizeof(bits));
        if (boolean)
            bits &= 1;
        result.append(reinterpret_cast<const char *>(&bits), width);
    }
    return new Text(std::move(result));
}
void e_clear_array(Object *o) {
    auto a = dynamic_cast<Array *>(o);
    if (!a)
        return;
    for (auto &item : a->data) {
        if (a->managed) {
            auto old = item.object;
            item.object = a->make ? a->make() : nullptr;
            release(old);
        } else
            item.value = 0;
    }
}
void e_resize(Object *o, i32 preserve, i32 count, i32 *dims) {
    if (!o)
        error("没有数组");
    static_cast<Array *>(o)->resize(preserve, count, dims);
}
i32 e_bound(Object *o, i32 dim) {
    auto a = static_cast<Array *>(o);
    // A runtime zero uses the same first dimension as an omitted index.
    if (!dim)
        dim = 1;
    return a && dim >= 1 && dim <= int(a->dims.size()) ? a->dims[dim - 1] : 0;
}
i32 e_count(Object *o, i32 dim) {
    if (dim)
        return e_bound(o, dim);
    return o ? i32(static_cast<Array *>(o)->data.size()) : 0;
}
void *e_slot(Object *o, i32 count, i32 *indices) {
    if (!o)
        error("没有数组");
    auto a = static_cast<Array *>(o);
    if (count == 1 && indices[0] >= 1 && indices[0] <= int(a->data.size()))
        return &a->data[indices[0] - 1];
    if (count != int(a->dims.size()))
        error("数组维数不匹配");
    size_t pos = 0;
    for (int i = 0; i < count; ++i) {
        int index = indices[i];
        if (index < 1 || index > a->dims[i])
            error(QString("数组下标 %1 越界，有效范围 1 到 %2").arg(index).arg(a->dims[i]));
        pos = pos * a->dims[i] + (index - 1);
    }
    return &a->data[pos];
}
static size_t insertSlots(Array *a, i32 pos, size_t count) {
    if (!a)
        error("没有数组");
    if (pos == 0)
        pos = int(a->data.size()) + 1;
    if (pos < 1 || pos > int(a->data.size()) + 1)
        error("插入位置越界");
    if (a->data.size() + count > 32000000)
        error("数组成员数超出范围");
    auto start = size_t(pos - 1);
    a->data.insert(a->data.begin() + start, count, Array::Slot{});
    a->dims.assign(1, i32(a->data.size()));
    return start;
}
void *e_insert(Object *o, i32 pos) {
    auto a = static_cast<Array *>(o);
    auto start = insertSlots(a, pos, 1);
    return &a->data[start];
}
void e_insert_array(Array *a, i32 pos, const Array *source) {
    if (!source || !a || source->managed != a->managed)
        error("数组成员类型不匹配");
    const size_t count = source->data.size();
    const size_t start = insertSlots(a, pos, count);
    // For self-insertion the original suffix now follows the gap. Read
    // from the two intact ranges, never from a slot we just filled.
    for (size_t i = 0; i < count; ++i) {
        const auto &item = source->data[source == a && i >= start ? i + count : i];
        auto &dest = a->data[start + i];
        if (a->managed)
            dest.object = copyObject(item.object);
        else
            dest = item;
    }
}
i32 e_remove(Object *o, i32 pos, i32 count) {
    auto a = static_cast<Array *>(o);
    if (!a || pos < 1 || pos > int(a->data.size()) + 1)
        error("删除位置越界");
    int first = pos - 1;
    int n = std::clamp<int>(count, 0, int(a->data.size()) - first);
    a->releaseRange(size_t(first), size_t(first + n));
    a->data.erase(a->data.begin() + first, a->data.begin() + first + n);
    a->dims.assign(1, i32(a->data.size()));
    return n;
}
void e_sort(Object *o, i32 kind, i32 asc) {
    auto a = static_cast<Array *>(o);
    if (!a)
        error("没有数组");
    const auto less = [kind](const Array::Slot &p, const Array::Slot &q) {
        switch (kind) {
            case e::ir::Text:
                return e_cmp(p.object, q.object) < 0;
            case e::ir::Byte:
                return loadValue<quint8>(&p) < loadValue<quint8>(&q);
            case e::ir::Short:
                return loadValue<qint16>(&p) < loadValue<qint16>(&q);
            case e::ir::Int:
                return loadValue<i32>(&p) < loadValue<i32>(&q);
            case e::ir::Long:
                return p.value < q.value;
            default: {
                // Keep a strict ordering even when an expression produced NaN.
                double x = kind == e::ir::Float ? loadValue<float>(&p) : loadValue<double>(&p);
                double y = kind == e::ir::Float ? loadValue<float>(&q) : loadValue<double>(&q);
                return x < y || (std::isnan(y) && !std::isnan(x));
            }
        }
    };
    std::sort(a->data.begin(), a->data.end(),
              [&](const Array::Slot &p, const Array::Slot &q) { return asc ? less(p, q) : less(q, p); });
}
ComponentValue *e_box(const void *slot, i32 type) {
    auto result = new ComponentValue(typedValue(slot, type));
    if (slot && type == e::ir::Date)
        result->originalDate = loadValue<double>(slot);
    if (slot && type == e::ir::Text)
        if (auto value = loadValue<Text *>(slot))
            result->originalText = value->original;
    return result;
}
Array *e_box_array(const Array *source, i32 type) {
    auto result = new Array(true);
    if (!source) {
        result->dims = {0};
        return result;
    }
    result->dims = source->dims;
    result->data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i)
        result->data[i].object = e_box(&source->data[i], type);
    return result;
}
Array *e_box_object_array(const Array *source, i32 type, i32 id) {
    auto result = new Array(true);
    if (!source) {
        result->dims = {0};
        return result;
    }
    result->dims = source->dims;
    result->data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i)
        result->data[i].object = new BoxedObject(source->data[i].object, type, id);
    return result;
}
void e_append_values(Array *dest, const void *slot, i32 tag) {
    // Materialize each argument before evaluating the next. The caller may
    // reuse or resize the same input array in a subsequent expression.
    const auto array = tag >= 256 ? loadValue<const Array *>(slot) : nullptr;
    auto kind = tag >= 256 ? tag - 256 : tag;
    size_t count = array ? array->data.size() : size_t(tag < 256);
    auto start = dest->data.size();
    if (start + count > 32000000)
        error("通用型数组成员数超出范围");
    dest->data.resize(start + count);
    for (size_t i = 0; i < count; ++i) {
        const void *item = array ? &array->data[i] : slot;
        dest->data[start + i].object =
            kind == e::ir::Dynamic ? retain(loadValue<Object *>(item)) : e_box(item, kind);
    }
    dest->dims[0] = i32(dest->data.size());
}
i32 e_value_kind(const ComponentValue *value) {
    return value ? value->kind() : e::ir::Void;
}
ComponentValue *e_box_object(Object *object, i32 type, i32 id) {
    return new BoxedObject(object, type, id);
}
i32 e_box_object_type(const ComponentValue *value) {
    auto box = dynamic_cast<const BoxedObject *>(value);
    return box ? box->typeId : 0;
}
Object *e_unbox_object(const ComponentValue *value, i32 type, i32 id) {
    return retain(boxedObject(value, type, id));
}
void e_object_writeback(const ComponentValue *value, Object **slot, i32 type, i32 id) {
    auto next = boxedObject(value, type, id);
    if (*slot == next)
        return;
    auto copy = copyObject(next);
    release(*slot);
    *slot = copy;
}
ComponentValue *e_box_record(const Record *record, const char *layout) {
    if (!record || record->fields.size() != std::strlen(layout))
        error("组件参数的记录格式不匹配");
    QVariantList fields;
    for (size_t i = 0; i < record->fields.size(); ++i)
        fields << readValue(&record->fields[i], layout[i]);
    return new ComponentValue(fields);
}
void e_unbox_record(const ComponentValue *value, Record *record, const char *layout) {
    const auto fields = value ? value->value.toList() : QVariantList{};
    if (!record || record->fields.size() != std::strlen(layout) ||
        size_t(fields.size()) != record->fields.size())
        error("组件返回的记录格式不匹配");
    for (int i = 0; i < fields.size(); ++i)
        if (!writeValue(&record->fields[size_t(i)], layout[i], fields.at(i)))
            error("组件返回的记录字段类型不符");
}
void e_unbox(const ComponentValue *value, void *slot, i32 type) {
    if (value && value->kind() >= e::ir::Native)
        error("通用型中的对象不能转换为基本类型");
    if (value && type == e::ir::Text && (value->kind() == e::ir::Binary || !value->originalText.isNull())) {
        auto old = loadValue<Object *>(slot);
        storeValue(slot, value->kind() == e::ir::Binary ? binaryAsText(value->value.toByteArray())
                                                        : fromAnsi(value->originalText));
        release(old);
        return;
    }
    if (value && value->originalDate && (type == e::ir::Date || type == e::ir::Real)) {
        storeValue(slot, *value->originalDate);
        return;
    }
    if (!writeValue(slot, type, value ? value->value : QVariant{}))
        error("通用型数据无法转换");
}
void e_unbox_array(const Array *source, Array *dest, i32 type) {
    if (!dest || !source || !source->managed || dest->managed != e::ir::managed(e::ir::T(type)))
        error("通用型数组无法写回");
    // Build the converted storage first. Keep the destination array object
    // itself so other references observe both resizing and member updates.
    Array converted(dest->managed);
    converted.dims = source->dims;
    converted.data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i)
        e_unbox(static_cast<const ComponentValue *>(source->data[i].object), &converted.data[i], type);
    dest->data.swap(converted.data);
    dest->dims.swap(converted.dims);
}
void e_unbox_object_array(const Array *source, Array *dest, i32 type, i32 id) {
    if (!source || !dest || !source->managed || !dest->managed)
        error("通用型对象数组无法写回");
    // Resizing a generic array creates empty slots. Materialize these with
    // the original array's constructor, and preserve unchanged identities.
    Array converted(true);
    converted.dims = source->dims;
    converted.data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i) {
        auto boxed = static_cast<const ComponentValue *>(source->data[i].object);
        auto &item = converted.data[i].object;
        if (!boxed)
            item = dest->make ? dest->make() : nullptr;
        else {
            auto next = boxedObject(boxed, type, id);
            item = i < dest->data.size() && dest->data[i].object == next ? retain(next) : copyObject(next);
        }
    }
    dest->data.swap(converted.data);
    dest->dims.swap(converted.dims);
}
} // extern "C"
