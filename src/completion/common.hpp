#pragma once
#include "completion.hpp"

namespace e::ide::completion {
extern const QStringList declarations, typeFields, constants;
bool eq(const Str &a, const Str &b);
Symbol make(Str name, Str kind, Str type = {}, Str owner = {});
Str signature(const Symbol &symbol, int active = -1);
int spellingRank(const Str &code, const Symbol &s, bool exact, const EditorSettings &settings);
int priority(const Symbol &s, int spelling, int distance);
} // namespace e::ide::completion
