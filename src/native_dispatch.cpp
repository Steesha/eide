#include "native_dispatch.hpp"
#include <QRegularExpression>
#include <QStringList>

namespace e::ide {
namespace {
struct Token {
    QString text;
    int line;
};

// Only compiler dispatch is indexed here. Skip comments and keep quoted
// literals intact so braces, operators and examples in them never affect scope.
QVector<Token> tokenize(const QString &source) {
    static const QRegularExpression pattern(
        R"rx(//[^\n]*|/\*[\s\S]*?\*/|R"(?<raw>\w{0,16})\([\s\S]*?\)\k<raw>"|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|\w+|::|==|&&|\|\||\S)rx");
    auto matches = pattern.globalMatch(source);
    QVector<Token> tokens;
    int previous = 0, line = 1;
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto text = match.captured();
        if (text.startsWith("//") || text.startsWith("/*"))
            continue;
        const int offset = match.capturedStart();
        line += source.midRef(previous, offset - previous).count('\n');
        previous = offset;
        tokens.push_back({text, line});
    }
    return tokens;
}

class Cursor {
    const QVector<Token> &tokens;
    int index;

public:
    Cursor(const QVector<Token> &tokens, int index) : tokens(tokens), index(index) {}
    bool done() const { return index >= tokens.size(); }
    QString take() { return done() ? QString{} : tokens.at(index++).text; }
    int line() const { return done() ? 0 : tokens.at(index).line; }

    bool match(std::initializer_list<const char *> words) {
        int end = index;
        for (const auto *word : words) {
            if (end >= tokens.size() || tokens.at(end++).text != QLatin1String(word))
                return false;
        }
        index = end;
        return true;
    }
};

QString literal(const QString &token) {
    if (token.size() > 2 && token.front() == '"' && token.back() == '"')
        return token.mid(1, token.size() - 2);
    return {};
}

QStringList namesInBranch(Cursor input, const QString &function) {
    if (!input.match({"if", "("}))
        return {};
    bool grouped = false;
    if (function == "line") {
        if (!input.match({"x", ".", "kind", "==", "Expr", "::", "Call", "&&", "x", ".", "args", "[", "0",
                          "]", ".", "empty", "(", ")", "&&"}))
            return {};
        grouped = input.match({"("});
    }
    QStringList names;
    do {
        if (function == "line") {
            if (!input.match({"x", ".", "text"}))
                return {};
        } else if (!input.match({function == "builtin" ? "name" : "tag"})) {
            return {};
        }
        if (!input.match({"=="}))
            return {};
        auto name = literal(input.take());
        if (name.isEmpty())
            return {};
        if (name != "判断开始")
            names.append(name);
    } while (input.match({"||"}));
    if (grouped && !input.match({")"}))
        return {};
    return input.match({")", "{"}) ? names : QStringList{};
}

// Look up a static command table only when the immediately following branch
// actually uses that table for name dispatch.
void appendTable(Cursor input, QVector<CommandBranch> &result) {
    if (!input.match({"static", "const"}) ||
        !(input.match({"QMap", "<", "Str", ",", "int", ">"}) || input.match({"QStringList"})))
        return;
    const auto table = input.take();
    if (!input.match({"{"}))
        return;
    QStringList names;
    while (!input.done() && !input.match({";"})) {
        auto name = literal(input.take());
        if (!name.isEmpty())
            names.append(name);
    }
    const int line = input.line();
    if (!input.match({"if", "("}))
        return;
    input.match({"int", "op", "="});
    if (input.take() != table || !input.match({"."}) ||
        !(input.match({"value"}) || input.match({"contains"})) ||
        !input.match({"(", "name", ")", ")", "{"}))
        return;
    for (const auto &name : names)
        result.append({name, line});
}
} // namespace

QVector<CommandBranch> commandBranches(const QString &source) {
    const auto tokens = tokenize(source);
    QVector<CommandBranch> result;
    int depth = 0, body = -1;
    QString function;
    for (int i = 0; i < tokens.size(); ++i) {
        const auto &token = tokens.at(i);
        if (token.text == "{") {
            ++depth;
        } else if (token.text == "}") {
            if (depth-- == body)
                body = -1;
        } else if (body < 0 && (token.text == "Generator" || token.text == "BuiltinCall")) {
            Cursor input(tokens, i + 1);
            if (!input.match({"::"}))
                continue;
            function = input.take();
            if (token.text == "BuiltinCall") {
                if (!function.startsWith("lower") || !input.match({"(", ")", "const", "{"}))
                    continue;
                function = "builtin";
                body = depth + 1;
                continue;
            }
            if (function != "builtin" && function != "line" && function != "controlFlow")
                continue;
            if (!input.match({"("}))
                continue;
            while (!input.done() && !input.match({")"}))
                input.take();
            if (input.match({"{"}))
                body = depth + 1;
        } else if (depth == body && token.text == "if") {
            const auto names = namesInBranch({tokens, i}, function);
            for (const auto &name : names)
                result.append({name, token.line});
        } else if (depth == body && function == "builtin" && token.text == "static") {
            appendTable({tokens, i}, result);
        }
    }
    return result;
}
} // namespace e::ide
