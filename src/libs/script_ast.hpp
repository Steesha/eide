#pragma once
#include <QtCore>
#include <memory>

namespace e::rt::script {
// The tree contains scalar operations and direct calls only. It has no
// references to C++ objects, host properties, dynamic code or Qt's metatypes.
constexpr int maxText = 65536, maxTokens = 16384, maxNames = 256, maxParameters = 64;
struct Failure {
    int line;
    QString reason;
};
[[noreturn]] inline void fail(int line, const QString &reason) {
    throw Failure{line, reason};
}
struct Budget {
    QElapsedTimer clock;
    int millis, steps = 100000, characters = 4 * 1024 * 1024;
    explicit Budget(int timeout) : millis(timeout < 0 ? 1000 : qBound(1, timeout, 1000)) { clock.start(); }
    void tick(int line) {
        if (--steps < 0)
            fail(line, "脚本执行超过步数限制");
        if (clock.elapsed() >= millis)
            fail(line, "脚本执行超时");
    }
    void text(int line, int n) {
        if (n < 0 || n > maxText || (characters -= n) < 0)
            fail(line, "脚本文本超过容量限制");
    }
};
struct Depth {
    int &n;
    Depth(int &level, int line) : n(level) {
        if (++n > 64)
            fail(line, "脚本嵌套过深");
    }
    ~Depth() { --n; }
};
enum class Kind { Name, Number, Text, Sign, End };
struct Token {
    Kind kind;
    QString text;
    int line;
};
inline bool nameStart(QChar ch, bool vb) {
    return ch.isLetter() || ch == '_' || (!vb && ch == '$');
}
inline QVector<Token> tokenize(const QString &source, bool vb, Budget &budget) {
    budget.text(1, source.size());
    QVector<Token> result;
    auto at = [&](int i) {
        return i < source.size() ? source.at(i) : QChar{};
    };
    int line = 1;
    auto append = [&](Kind kind, const QString &s) {
        budget.tick(line);
        if (result.size() >= maxTokens)
            fail(line, "脚本标记过多");
        result.append(Token{kind, s, line});
    };
    auto hex = [](QChar c) {
        auto n = c.toLower().unicode();
        return n >= '0' && n <= '9' ? n - '0' : n >= 'a' && n <= 'f' ? n - 'a' + 10 : -1;
    };
    auto newline = [&](int &p) {
        if (at(p) == '\r' && at(p + 1) == '\n')
            ++p;
        ++p;
        ++line;
    };
    for (int p = 0; p < source.size();) {
        int start = p;
        auto c = at(p), next = at(p + 1);
        if (c == '\r' || c == '\n') {
            if (vb && !result.isEmpty() && result.last().text != ";")
                append(Kind::Sign, ";");
            newline(p);
            continue;
        }
        if (c.isSpace() || c.unicode() == 0xfeff) {
            ++p;
            continue;
        }
        if ((vb && c == '\'') || (!vb && c == '/' && next == '/')) {
            while (p < source.size() && at(p) != '\r' && at(p) != '\n')
                ++p;
            continue;
        }
        if (!vb && c == '/' && next == '*') {
            p += 2;
            while (p < source.size() && !(at(p) == '*' && at(p + 1) == '/')) {
                if (at(p) == '\n' || at(p) == '\r')
                    newline(p);
                else
                    ++p;
            }
            if (p == source.size())
                fail(line, "注释未结束");
            p += 2;
            continue;
        }
        if (c == '"' || (!vb && c == '\'')) {
            ++p;
            QString s;
            while (true) {
                if (p == source.size() || at(p) == '\r' || at(p) == '\n')
                    fail(line, "文本引号未闭合");
                auto ch = at(p++);
                if (ch == c) {
                    if (vb && at(p) == c)
                        ++p;
                    else
                        break;
                } else if (!vb && ch == '\\') {
                    if (p == source.size())
                        fail(line, "转义字符不完整");
                    ch = at(p++);
                    if (ch == 'n')
                        ch = '\n';
                    else if (ch == 't')
                        ch = '\t';
                    else if (ch == 'r')
                        ch = '\r';
                    else if (ch == 'b')
                        ch = '\b';
                    else if (ch == 'f')
                        ch = '\f';
                    else if (ch == 'v')
                        ch = '\v';
                    else if (ch == 'u' || ch == 'x') {
                        int digits = ch == 'x' ? 2 : 4, value = 0;
                        for (int i = 0; i < digits; ++i) {
                            int nibble = hex(at(p++));
                            if (nibble < 0)
                                fail(line, "十六进制转义无效");
                            value = value * 16 + nibble;
                        }
                        ch = QChar(ushort(value));
                    }
                }
                s += ch;
            }
            append(Kind::Text, s);
        } else if ((vb && c == '&' && next.toLower() == 'h') ||
                   (!vb && c == '0' && next.toLower() == 'x')) {
            p += 2;
            while (hex(at(p)) >= 0)
                ++p;
            bool ok = false;
            auto n = source.mid(start + 2, p - start - 2).toULongLong(&ok, 16);
            if (!ok)
                fail(line, "十六进制数无效");
            append(Kind::Number, QString::number(n));
        } else if (c.isDigit() || (c == '.' && next.isDigit())) {
            while (at(p).isDigit())
                ++p;
            if (at(p) == '.') {
                ++p;
                while (at(p).isDigit())
                    ++p;
            }
            if (at(p).toLower() == 'e') {
                ++p;
                if (at(p) == '+' || at(p) == '-')
                    ++p;
                while (at(p).isDigit())
                    ++p;
            }
            append(Kind::Number, source.mid(start, p - start));
        } else if (nameStart(c, vb)) {
            ++p;
            while (nameStart(at(p), vb) || at(p).isDigit())
                ++p;
            auto name = source.mid(start, p - start);
            if (name.size() > 128)
                fail(line, "名称过长");
            if (vb) {
                name = name.toCaseFolded();
                if (name == "rem" && (result.isEmpty() || result.last().text == ";")) {
                    while (p < source.size() && at(p) != '\r' && at(p) != '\n')
                        ++p;
                    continue;
                }
                if (name == "_") {
                    while (at(p) == ' ' || at(p) == '\t')
                        ++p;
                    if (at(p) == '\r' || at(p) == '\n') {
                        newline(p);
                        continue;
                    }
                }
            }
            append(Kind::Name, name);
        } else {
            static const QStringList js{"===", "!==", ">>>", "<=", ">=", "==", "!=", "&&", "||", "++",
                                        "--",  "+=",  "-=",  "*=", "/=", "%=", "**", "<<", ">>"};
            static const QStringList basic{"<>", "<=", ">="};
            auto &signs = vb ? basic : js;
            int n = 1;
            for (auto &s : signs)
                if (source.midRef(p, s.size()) == s) {
                    n = s.size();
                    break;
                }
            p += n;
            append(Kind::Sign, vb && c == ':' ? QString(";") : source.mid(start, n));
        }
    }
    append(Kind::End, {});
    return result;
}
enum class Op {
    Literal,
    Variable,
    Unary,
    Binary,
    Ternary,
    Call,
    Method,
    Property,
    Assign,
    Postfix,
    Declare,
    Const,
    Block,
    If,
    For,
    Count,
    While,
    Do,
    Return,
    Exit,
    Break,
    Continue
};
struct Node {
    Op op;
    int line;
    QString name;
    QVector<int> args;
    QVariant literal;
};
struct Function {
    QStringList params;
    int body = -1;
    bool sub = false;
};
struct Program {
    QVector<Node> nodes;
    QMap<QString, Function> functions;
    int main = -1, chars = 0;
    bool explicitNames = false;
};
using Code = std::shared_ptr<const Program>;
class Parser {
    const QVector<Token> tokens;
    const bool vb;
    int pos = 0, depth = 0;
    Program code;
    bool inFunction = false;
    int loops = 0;
    const Token &token(int delta = 0) const { return tokens.at(qBound(0, pos + delta, tokens.size() - 1)); }
    bool is(const char *s, int delta = 0) const {
        auto &t = token(delta);
        return (t.kind == Kind::Sign || t.kind == Kind::Name) && t.text == QLatin1String(s);
    }
    bool end() const { return token().kind == Kind::End; }
    bool take(const char *s) {
        if (!is(s))
            return false;
        ++pos;
        return true;
    }
    void need(const char *s) {
        if (!take(s))
            fail(token().line, QString("需要 %1").arg(s));
    }
    QString identifier() {
        if (token().kind != Kind::Name)
            fail(token().line, "需要变量或函数名");
        return tokens[pos++].text;
    }
    void separator() {
        if (take(";") || end() || (!vb && (is("}") || token(-1).line < token().line)) || (vb && is("else")))
            return;
        fail(token().line, "语句未结束");
    }
    int add(Op op, int line, const QString &name = {}, const QVector<int> &args = {},
            const QVariant &value = {}) {
        if (code.nodes.size() >= maxTokens)
            fail(line, "脚本节点过多");
        code.nodes.append(Node{op, line, name, args, value});
        return code.nodes.size() - 1;
    }
    QString variable(int id) const {
        auto &n = code.nodes.at(id);
        if (n.op != Op::Variable)
            fail(n.line, "赋值目标必须是变量");
        return n.name;
    }
    QVector<int> arguments(bool parens) {
        QVector<int> args;
        if (parens && take(")"))
            return args;
        do {
            if (args.size() >= maxParameters)
                fail(token().line, "参数过多");
            args << expression();
        } while (take(",") && !(parens && is(")")));
        if (parens)
            need(")");
        return args;
    }
    int priority() const {
        if (token().kind != Kind::Sign && token().kind != Kind::Name)
            return 0;
        static const QHash<QString, int> basic{{"xor", 2}, {"or", 3}, {"and", 4}, {"=", 6},   {"<>", 6},
                                               {"<", 6},   {">", 6},  {"<=", 6},  {">=", 6},  {"&", 7},
                                               {"+", 8},   {"-", 8},  {"mod", 9}, {"\\", 10}, {"*", 11},
                                               {"/", 11},  {"^", 13}};
        static const QHash<QString, int> js{
            {"=", 1},  {"+=", 1}, {"-=", 1}, {"*=", 1}, {"/=", 1},  {"%=", 1},  {"?", 2},    {"||", 3},
            {"&&", 4}, {"|", 5},  {"^", 6},  {"&", 7},  {"==", 8},  {"!=", 8},  {"===", 8},  {"!==", 8},
            {"<", 9},  {">", 9},  {"<=", 9}, {">=", 9}, {"<<", 10}, {">>", 10}, {">>>", 10}, {"+", 11},
            {"-", 11}, {"*", 12}, {"/", 12}, {"%", 12}, {"**", 14}};
        return (vb ? basic : js).value(token().text);
    }
    int atom() {
        auto t = token();
        int out;
        if (take("(")) {
            out = expression();
            need(")");
        } else if (take("+") || take("-") ||
                   (vb ? take("not") : take("!") || take("~") || take("typeof"))) {
            out = add(Op::Unary, t.line, t.text, {expression(vb ? (t.text == "not" ? 5 : 12) : 13)});
        } else if (!vb && (take("++") || take("--"))) {
            out = add(Op::Assign, t.line, identifier(), {}, t.text);
        } else if (t.kind == Kind::Text) {
            ++pos;
            out = add(Op::Literal, t.line, {}, {}, t.text);
        } else if (t.kind == Kind::Number) {
            ++pos;
            bool ok = false;
            auto value = t.text.toDouble(&ok);
            if (!ok)
                fail(t.line, "数值无效");
            out = add(Op::Literal, t.line, {}, {}, value);
        } else if (take("true") || take("false")) {
            out = add(Op::Literal, t.line, {}, {}, t.text == "true");
        } else if (take("null")) {
            out = add(Op::Literal, t.line, {}, {}, QVariant::fromValue(nullptr));
        } else if (vb ? take("empty") : take("undefined")) {
            out = add(Op::Literal, t.line);
        } else if (t.kind == Kind::Name) {
            ++pos;
            if (take("("))
                out = add(Op::Call, t.line, t.text, arguments(true));
            else
                out = add(Op::Variable, t.line, t.text);
        } else
            fail(t.line, "需要标量表达式");
        while (!vb && take(".")) {
            auto prop = identifier();
            if (take("(")) {
                auto params = arguments(true);
                params.prepend(out);
                out = add(Op::Method, t.line, prop, params);
            } else
                out = add(Op::Property, t.line, prop, {out});
        }
        if (!vb && token().line == token(-1).line && (take("++") || take("--")))
            out = add(Op::Postfix, t.line, variable(out), {}, token(-1).text);
        return out;
    }
    int expression(int min = 1) {
        Depth guard(depth, token().line);
        int lhs = atom();
        for (int power = priority(); power >= min; power = priority()) {
            auto op = token();
            ++pos;
            if (!vb && power == 1) {
                auto name = variable(lhs);
                lhs = add(Op::Assign, op.line, name, {expression()}, op.text);
            } else if (!vb && power == 2) {
                int positive = expression();
                need(":");
                lhs = add(Op::Ternary, op.line, {}, {lhs, positive, expression()});
            } else {
                bool right = !vb && op.text == "**";
                lhs = add(Op::Binary, op.line, op.text, {lhs, expression(power + (right ? 0 : 1))});
            }
        }
        return lhs;
    }
    int declaration() {
        auto t = token();
        ++pos;
        QVector<int> vars;
        do {
            auto name = identifier();
            int value = take("=") ? expression() : -1;
            if (value < 0 && t.text == "const")
                fail(t.line, "常量需要初值");
            vars << add(t.text == "const" ? Op::Const : Op::Declare, t.line, name, {value});
        } while (take(","));
        return add(Op::Block, t.line, {}, vars);
    }
    int block(bool root = false) {
        int line = token().line;
        QVector<int> body;
        while (!end()) {
            if (take(";"))
                continue;
            if (!root &&
                (vb ? (is("end") || is("else") || is("elseif") || is("wend") || is("next") || is("loop"))
                    : is("}")))
                break;
            if (root && (is("function") || (vb && is("sub"))))
                function();
            else if (root && vb && take("option")) {
                need("explicit");
                separator();
                code.explicitNames = true;
            } else
                body << statement();
        }
        return add(Op::Block, line, {}, body);
    }
    void function() {
        bool sub = is("sub");
        ++pos;
        auto name = identifier();
        Function f;
        f.sub = sub;
        if (take("(")) {
            if (!take(")")) {
                do {
                    if (vb)
                        take("byval");
                    if (f.params.size() >= maxParameters)
                        fail(token().line, "形参过多");
                    auto arg = identifier();
                    if (f.params.contains(arg))
                        fail(token().line, "形参重名");
                    f.params << arg;
                } while (take(","));
                need(")");
            }
        } else if (!vb)
            fail(token().line, "函数需要参数列表");
        inFunction = true;
        if (vb) {
            need(";");
            f.body = block();
            need("end");
            need(sub ? "sub" : "function");
            separator();
        } else {
            need("{");
            f.body = block();
            need("}");
        }
        inFunction = false;
        if (code.functions.size() >= maxNames)
            fail(token().line, "函数过多");
        code.functions.insert(name, f);
    }
    int basicIf(int line) {
        Depth guard(depth, line);
        int test = expression();
        need("then");
        int yes, no = -1;
        if (take(";")) {
            yes = block();
            if (take("elseif"))
                no = basicIf(token(-1).line);
            else {
                if (take("else"))
                    no = block();
                need("end");
                need("if");
                separator();
            }
        } else {
            yes = statement();
            if (take("else"))
                no = statement();
        }
        return add(Op::If, line, {}, {test, yes, no});
    }
    int basicStatement(int line) {
        if (take("if"))
            return basicIf(line);
        if (take("exit")) {
            int id;
            if (inFunction && (take("function") || take("sub")))
                id = add(Op::Exit, line);
            else if (loops && (take("for") || take("do")))
                id = add(Op::Break, line);
            else
                fail(line, "Exit 只能退出当前函数、过程或循环");
            separator();
            return id;
        }
        if (take("for")) {
            auto name = identifier();
            need("=");
            int from = expression();
            need("to");
            int to = expression();
            int step = take("step") ? expression() : -1;
            need(";");
            ++loops;
            int body = block();
            --loops;
            need("next");
            if (token().kind == Kind::Name && identifier() != name)
                fail(line, "Next 变量不匹配");
            separator();
            return add(Op::Count, line, name, {from, to, step, body});
        }
        if (is("do") || is("while")) {
            bool isDo = take("do");
            bool until = isDo && take("until");
            int test = until || take("while") ? expression() : -1;
            need(";");
            ++loops;
            int body = block();
            --loops;
            need(isDo ? "loop" : "wend");
            bool after = test < 0;
            if (after && ((until = take("until")) || take("while")))
                test = expression();
            separator();
            return add(after ? Op::Do : Op::While, line, until ? "until" : "while", {test, body});
        }
        if (is("dim") || is("const")) {
            int d = declaration();
            separator();
            return d;
        }
        bool call = take("call");
        auto name = identifier();
        int id;
        if (!call && take("="))
            id = add(Op::Assign, line, name, {expression()}, "=");
        else {
            QVector<int> args;
            if (take("("))
                args = arguments(true);
            else if (!end() && !is(";") && !is("else"))
                args = arguments(false);
            id = add(Op::Call, line, name, args);
        }
        separator();
        return id;
    }
    int jsCondition() {
        need("(");
        int test = expression();
        need(")");
        return test;
    }
    int statement() {
        int line = token().line;
        Depth guard(depth, line);
        if (take(";"))
            return add(Op::Block, line);
        if (vb)
            return basicStatement(line);
        if (take("{")) {
            int b = block();
            need("}");
            return b;
        }
        if (take("if")) {
            int test = jsCondition(), yes = statement(), no = take("else") ? statement() : -1;
            return add(Op::If, line, {}, {test, yes, no});
        }
        if (take("return")) {
            if (!inFunction)
                fail(line, "return 只能用于函数");
            int value = end() || is("}") || is(";") || token().line > line ? -1 : expression();
            separator();
            return add(Op::Return, line, {}, {value});
        }
        if (take("break") || take("continue")) {
            if (!loops)
                fail(line, "需要循环语句");
            bool stop = is("break", -1);
            separator();
            return add(stop ? Op::Break : Op::Continue, line);
        }
        if (take("for")) {
            need("(");
            int init = is(";")                                   ? -1
                       : (is("var") || is("let") || is("const")) ? declaration()
                                                                 : expression();
            need(";");
            int condition = is(";") ? -1 : expression();
            need(";");
            int step = is(")") ? -1 : expression();
            need(")");
            ++loops;
            int body = statement();
            --loops;
            return add(Op::For, line, {}, {init, condition, step, body});
        }
        if (take("while")) {
            int test = jsCondition();
            ++loops;
            int body = statement();
            --loops;
            return add(Op::While, line, {}, {test, body});
        }
        if (take("do")) {
            ++loops;
            int body = statement();
            --loops;
            need("while");
            int test = jsCondition();
            separator();
            return add(Op::Do, line, {}, {test, body});
        }
        int id = (is("var") || is("const") || is("let")) ? declaration() : expression();
        separator();
        return id;
    }

public:
    Parser(const QString &source, bool basic, Budget &budget)
        : tokens(tokenize(source, basic, budget)), vb(basic) {
        code.chars = source.size();
    }
    Code parse(bool single) {
        code.main = single ? expression() : block(true);
        if (!end())
            fail(token().line, "表达式后有多余内容");
        return std::make_shared<const Program>(std::move(code));
    }
};
} // namespace e::rt::script
