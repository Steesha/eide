#pragma once
#include "target.hpp"

namespace e {
struct Toolchain {
    Str runtime, rpath, linker;
    QStringList libraries, linkOptions;
};
Toolchain toolchain(bool debug, const MacroTarget &target = MacroTarget::host());
void linkProgram(QStringList objects, const Str &output, bool debug, const MacroTarget &target);
} // namespace e
