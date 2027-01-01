#pragma once
#include "preprocessor.hpp"
#include "linker.hpp"
#include <functional>
namespace e {
enum class Output { Check, CheckMethods, IR, Object, ProgramObject };
using CompileNotice = std::function<void(const Str &)>;
Bytes compile(const Project &project, Output kind, bool debug = false,
              const MacroTarget &target = MacroTarget::host(), const CompileNotice &notice = {});
void build(const Project &project, const Str &output, bool debug = false,
           const MacroTarget &target = MacroTarget::host(), const CompileNotice &notice = {});
} // namespace e
