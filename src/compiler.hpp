#pragma once
#include "project.hpp"
namespace e {
enum class Output { Check, IR, Object };
Bytes compile(const Project &project, Output kind,bool debug=false);
struct Toolchain {
    Str runtime,rpath;
    QStringList libraries;
};
Toolchain toolchain(bool debug);
void build(const Project &project,const Str &output,bool debug=false);
} // namespace e
