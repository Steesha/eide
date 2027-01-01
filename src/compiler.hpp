#pragma once
#include "preprocessor.hpp"
#include <functional>
namespace e {
enum class Output { Check, CheckMethods, IR, Object, ProgramObject };
using CompileNotice = std::function<void(const Str &)>;
Bytes compile(const Project &project, Output kind, bool debug = false,
              const MacroTarget &target = MacroTarget::host(), const CompileNotice &notice = {});
struct Toolchain {
    Str runtime, rpath, linker;
    QStringList libraries, linkOptions;
};
Toolchain toolchain(bool debug, const MacroTarget &target = MacroTarget::host());
void build(const Project &project, const Str &output, bool debug = false,
           const MacroTarget &target = MacroTarget::host(), const CompileNotice &notice = {});
} // namespace e
