#pragma once
#include "../rt_array.hpp"
#include <cmath>
#include <cstring>
#include <algorithm>
#include <limits>

namespace e::rt::math {
using Values = std::vector<double>;
inline int length(const Array *a) {
    return a && !a->managed && a->dims.size() == 1 ? a->dims[0] : 0;
}
inline int rows(const Array *a) {
    return a && !a->managed && a->dims.size() == 2 && a->dims[1] > 0 ? a->dims[0] : 0;
}
inline int cols(const Array *a) {
    return rows(a) > 0 ? a->dims[1] : 0;
}
// Array slots also hold integers and pointers. Copy the representation rather
// than aliasing slots as a double buffer or assuming a particular host ABI.
inline double get(const Array *a, int i) {
    double v;
    static_assert(sizeof(v) == sizeof(Array::Slot));
    std::memcpy(&v, &a->data[i].value, sizeof(v));
    return v;
}
inline void set(Array *a, int i, double v) {
    std::memcpy(&a->data[i].value, &v, sizeof(v));
}
inline Array *create(int height = 1, int width = 0) {
    auto a = new Array(false);
    const i32 shape[]{height, width};
    a->resize(false, width ? 2 : 1, shape);
    return a;
}
inline Values read(const Array *a) {
    Values v(a->data.size());
    for (int i = 0; i < int(v.size()); ++i)
        v[i] = get(a, i);
    return v;
}
inline void write(Array *a, const Values &v) {
    for (int i = 0; i < int(v.size()); ++i)
        set(a, i, v[i]);
}
inline bool finiteValues(const Values &v) {
    return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); });
}
} // namespace e::rt::math
