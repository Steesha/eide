#pragma once
#include "project.hpp"

namespace e::ide {
// Locations always come from the runtime sources of this build. Library
// snapshots are never allowed to supply native symbols or filesystem paths.
struct NativeDefinition {
    Str file,symbol;
    int line=0;
};
NativeDefinition nativeDefinition(const Library &lib,int ordinal);
bool nativeSourceFile(const Str &file);
bool nativeDefinitionMatches(const Str &file,const Str &source,const Str &symbol,int line);
} // namespace e::ide
