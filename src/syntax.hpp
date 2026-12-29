#pragma once
#include "lexer.hpp"
namespace e {
struct Expr {
    enum Kind { Empty, Name, Number, String, Boolean, Date, Constant, Pointer,
                Array, Member, Index, Call, Operator };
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
    bool empty() const { return kind==Empty; }
};
Str operatorName(int cmd);
int operatorId(const Str &op);
Expr expression(const Str &source);
struct Line {
    Str file;
    int number = 0;
    QVector<Token> tokens;
    Str text, comment;
    Str directive;
    QStringList fields;
    Str name() const {return fields.value(0);}
    Str location() const;
    Expr parse() const;
    [[noreturn]] void error(const Str &message) const;
};
Line splitLine(const Str &source, int n, const Str &file);
QVector<Line> sourceLines(const Str &source, const Str &file);
Str declaration(const Str &tag, QStringList fields);
struct Method {
    Line head;
    QVector<Line> params, locals, body;
    Str name() const {return head.fields.value(0);}
};
struct Unit {
    Line head;
    QVector<Line> fields;
    QVector<Method> methods;
    Str name() const {return head.fields.value(0);}
};
struct Source {
    QVector<Unit> units;
    QVector<Line> declarations;
    static Source parse(const Project &p);
};
} // namespace e
