#pragma once
#include "dependencies.hpp"

namespace e::resolution {
// A read cache can be reused across the target variants of one inspection.
// Every target gets its own active set and resolved interfaces.
using ProjectCache = QMap<Str, Project>;
Dependencies inspectResolved(const Project &p, const MacroTarget &target, ProjectCache *cache = nullptr);
} // namespace e::resolution
