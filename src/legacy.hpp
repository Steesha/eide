#pragma once
#include "bytecode.hpp"

namespace e::legacy {
using namespace wire;
struct State {
    Json layout;
    Symbols names;
    Stats stats;
    Id next=0x10000;
    Id allocate(int kind) {
        require(next<0xffffff,"对象编号已用完");
        return (Id(kind)<<24) | ++next;
    }
};
Str field(const Str &value);
Str unfield(const Str &value);
Str physicalName(const Str &name,Id id);
void readForms(State &,Project &,Reader &);
void registerForms(State &,Project &);
Bytes writeForms(State &,const Project &);
Str addResource(Project &,const Str &name,const Bytes &data);
} // namespace e::legacy
