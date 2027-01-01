#pragma once
#include "completion.hpp"

namespace e::ide {
struct FormattedLine {
    Str text, tag, error;
};
struct Argument {
    // Offsets in the underlying statement, not a copy of its value.
    int begin = 0, end = 0, precedence = 0;
    Str name, hint, prefix;
    Str separator;
    int minimum = 0;
};
struct EditLanguage {
    const CompletionIndex *index;
    const Str &file;
    int number;
    FormattedLine format(const Str &input, bool fragment = false, int precedence = 0) const;
    QVector<Argument> arguments(const Str &text, bool statement = true) const;
    static bool flow(const Str &name);
    static Str closing(const Str &tag);
};
} // namespace e::ide
