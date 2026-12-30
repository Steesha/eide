#pragma once
#include "preprocessor.hpp"
namespace e {
enum class Output { Check, IR, Object };
Bytes compile(const Project &project,Output kind,bool debug=false,const MacroTarget &target=MacroTarget::host());
struct Toolchain {
    Str runtime,rpath,linker;
    QStringList libraries,linkOptions;
};
Toolchain toolchain(bool debug,const MacroTarget &target=MacroTarget::host());
void build(const Project &project,const Str &output,bool debug=false,const MacroTarget &target=MacroTarget::host());
} // namespace e
