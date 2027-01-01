#pragma once
#include "frontend.hpp"
#include <optional>

namespace e::ir {
// A missing match must leave the IR untouched. V{} is a successful command
// with no return value. Arguments remain expressions until a handler needs
// them, preserving optional arguments and lvalues.
class BuiltinCall {
    Generator &ir;
    const Str &name;
    const QVector<Expr> &args;
    bool expectBinary;

    void arity(int minimum, int maximum) const;
    bool exists(int index) const;
    V arg(int index) const;
    Value *intArg(int index, int fallback = 0) const;
    Value *textArg(int index) const;
    Value *realArg(int index) const;
    Value *binaryArg(int index) const;
    Str constantText(int index) const;
    std::optional<V> lowerCompatibility() const;
    std::optional<V> lowerWindows() const;
    std::optional<V> lowerSelection() const;
    std::optional<V> lowerAddresses() const;
    std::optional<V> lowerPhonetics() const;
    std::optional<V> lowerMedia() const;
    std::optional<V> lowerEnvironment() const;
    std::optional<V> lowerFiles() const;
    std::optional<V> lowerSettings() const;
    std::optional<V> lowerStreams() const;
    std::optional<V> lowerPictures() const;
    std::optional<V> lowerInteraction() const;
    std::optional<V> lowerBits() const;
    std::optional<V> lowerAssignment() const;
    std::optional<V> lowerNumbers() const;
    std::optional<V> lowerBinary() const;
    std::optional<V> lowerStrings() const;
    std::optional<V> lowerFormatting() const;
    std::optional<V> lowerDates() const;
    std::optional<V> lowerSearch() const;
    std::optional<V> lowerArrays() const;

public:
    BuiltinCall(Generator &ir, const Str &name, const QVector<Expr> &args, bool binary)
        : ir(ir), name(name), args(args), expectBinary(binary) {}
    std::optional<V> lower() const;
};
} // namespace e::ir
