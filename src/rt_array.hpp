#pragma once
#include "rt.hpp"
#include <vector>

namespace e::rt {
struct Array : Object {
    union Slot {
        i64 value;
        Object *object;
        Slot() : value(0) {}
    };
    std::vector<Slot> data;
    std::vector<i32> dims;
    Object *(*make)() = nullptr;
    bool managed;
    explicit Array(bool owns) : managed(owns) {}
    void releaseRange(size_t first, size_t end) {
        if (managed)
            for (size_t i = first; i < end; ++i)
                release(data[i].object);
    }
    void clear(int start) { releaseRange(size_t(start), data.size()); }
    ~Array() override { clear(0); }
    void resize(bool preserve, int count, const i32 *sizes) {
        if (count < 1 || count > 32)
            error("数组维数超出范围");
        i64 length = 1;
        for (int i = 0; i < count; ++i) {
            if (sizes[i] < 0 || (length *= sizes[i]) > 32000000)
                error("数组成员数超出范围");
        }
        if (!preserve) {
            clear(0);
            data.clear();
        } else if (length < i64(data.size()))
            clear(int(length));
        auto previous = data.size();
        data.resize(size_t(length));
        if (make)
            for (size_t i = previous; i < data.size(); ++i)
                data[i].object = make();
        if (count == 1)
            dims.assign(1, *sizes);
        else
            dims.assign(sizes, sizes + count);
    }
};
inline Object *stringArray(const QStringList &values) {
    auto out = new Array(true);
    out->dims = {values.size()};
    out->data.resize(values.size());
    for (int i = 0; i < values.size(); ++i)
        out->data[i].object = text(values[i]);
    return out;
}
} // namespace e::rt
