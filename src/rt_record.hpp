#pragma once
#include "rt_array.hpp"

namespace e::rt {
struct Record : Object {
    using Destructor = void (*)(Record *);
    std::vector<Array::Slot> fields;
    std::vector<char> kinds;
    void **vtable;
    int methods;
    Destructor destroy;
    Record(int count, const char *types, void **table, int n, Destructor drop)
        : fields(count), kinds(types, types + count), vtable(table), methods(n), destroy(drop) {}
    Record(const Record &source, Object *(*copy)(Object *))
        : Object(), fields(source.fields), kinds(source.kinds), vtable(source.vtable),
          methods(source.methods), destroy(source.destroy) {
        for (size_t i = 0; i < fields.size(); ++i) {
            if (kinds[i] == 1)
                fields[i].object = copy(fields[i].object);
            else if (kinds[i] == 2)
                retain(fields[i].object);
        }
    }
    ~Record() override {
        if (destroy)
            destroy(this);
        for (size_t i = 0; i < fields.size(); ++i)
            if (kinds[i])
                release(fields[i].object);
    }
};
} // namespace e::rt
