#pragma once
#include "project.hpp"
namespace e {
enum class Output { Check, IR, Object };
Bytes compile(const Project &project, Output kind);
void build(const Project &project,const Str &output);
} // namespace e
