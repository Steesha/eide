#pragma once
#include "lexer.hpp"
#include "project.hpp"
namespace e {
// The original editor encodes a call result used as a receiver as a
// subscript of this reserved reference. Old .ecc imports used its spelling.
inline constexpr Id callResultId = 0x0500fffe;
inline bool callResultName(const Str &name) {
    static const Str placeholder = symbolPlaceholder(callResultId);
    return !name.compare(placeholder, Qt::CaseInsensitive);
}
struct Expr {
    enum Kind {
        Empty,
        Name,
        Number,
        String,
        Boolean,
        Date,
        Constant,
        Pointer,
        Array,
        Member,
        Index,
        Call,
        Operator
    };
    Kind kind = Empty;
    Str text;
    QVector<Expr> args;
    // Half-open UTF-16 source ranges. A missing argument has begin == end.
    // Synthetic expressions built by the binary reader have no source range.
    int begin = -1, end = -1, commandEnd = -1;
    Expr() = default;
    Expr(Kind k, Str t, QVector<Expr> a = {}) : kind(k), text(std::move(t)), args(std::move(a)) {}
    Str format(int parent = 0) const;
    int argumentPrecedence(int index) const;
    bool empty() const { return kind == Empty; }
    bool legacyCallResult() const {
        return kind == Index && args.size() == 2 && args[0].kind == Name && callResultName(args[0].text) &&
               args[1].kind == Call;
    }
};
// The wire format names an SDK command by its library and ordinal. This
// spelling also disambiguates a call if both public names are shadowed.
inline Str commandPlaceholder(int library, Id index) {
    return "_命令_" + Str::number(quint16(library)) + "_" + hex(index);
}
Str operatorName(int cmd);
int operatorId(const Str &op);
Expr expression(const Str &source);
Expr statement(const Str &source);
struct Line {
    Str file;
    int number = 0;
    QVector<Token> tokens;
    Str text, comment;
    Str directive;
    QStringList fields;
    // Keep the source location for diagnostics, but hide compiler-generated
    // locals and duplicate return instructions from the debugger.
    bool synthetic = false;
    bool longText = false;
    Str name() const { return fields.value(0); }
    bool commentOnly() const {
        return !comment.isEmpty() &&
               (text.isEmpty() || (directive == "禁用" && text.mid(3).trimmed().isEmpty()));
    }
    Str location() const;
    Expr parse() const;
    [[noreturn]] void error(const Str &message) const;
};
Line splitLine(const Str &source, int n, const Str &file);
QVector<Line> sourceLines(const Str &source, const Str &file, const QVector<int> &originalLines = {});
Str declaration(const Str &tag, QStringList fields);
Str lifecycleName(const Str &directive);
struct Method {
    Line head;
    QVector<Line> params, locals, body;
    bool explicitOverride = false, sealed = false;
    Str name() const { return head.fields.value(0); }
};
struct Unit {
    Line head;
    QVector<Line> fields;
    QVector<Method> methods;
    bool sealed = false;
    Str name() const { return head.fields.value(0); }
};
struct Source {
    QVector<Unit> units;
    QVector<Line> declarations;
    static Source parse(const Project &p, const QMap<Str, QVector<int>> &originalLines = {});
    void clearModuleTests(const Project &p, bool publishRoot);
    void checkClassContracts(bool allowMissingBase = false) const;

private:
    void lowerClassExtensions();
};
} // namespace e
