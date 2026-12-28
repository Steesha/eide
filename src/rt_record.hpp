#pragma once
#include "rt_array.hpp"

namespace e::rt {
struct Record: Object {
    using Destructor=void(*)(Record*);
    std::vector<Array::Slot> fields;
    std::vector<char> kinds;
    void **vtable;
    int methods;
    Destructor destroy;
    Record(int count,const char *types,void **table,int n,Destructor drop)
        :fields(count),kinds(types,types+count),vtable(table),methods(n),destroy(drop){}
    ~Record() override {
        if(destroy) destroy(this);
        for(auto i=fields.size();i>0;--i) if(kinds[i-1]) release(fields[i-1].object);
    }
};
} // namespace e::rt
