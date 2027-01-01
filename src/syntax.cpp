#include "syntax.hpp"
#include <QRegularExpression>

namespace e {
namespace {
const QMap<int, Str> operators{{15, "×"},  {16, "÷"},  {17, "\\"}, {18, "％"}, {19, "＋"}, {20, "－"},
                               {21, "负"}, {38, "＝"}, {39, "≠"},  {40, "＜"}, {41, "＞"}, {42, "≤"},
                               {43, "≥"},  {44, "≈"},  {45, "且"}, {46, "或"}};
int precedence(const Str &op) {
    switch (operatorId(op)) {
        case 46:
            return 1;
        case 45:
            return 2;
        case 38:
        case 39:
        case 40:
        case 41:
        case 42:
        case 43:
        case 44:
            return 3;
        case 19:
        case 20:
            return 4;
        case 15:
        case 16:
        case 17:
        case 18:
            return 5;
        case 21:
            return 6;
        default:
            return 0;
    }
}
using K = TokenKind;
Str lexicalError(const Token &t) {
    return t.raw.startsWith('[') || t.raw.startsWith("［") ? "日期常量缺少 ]" : "文本常量缺少结束引号";
}
class Parser {
    const QVector<Token> &tokens;
    int index = 0, depth = 0, last = 0;
    Token current;
    Str token;
    void next() {
        last = current.offset + current.length;
        int col = current.column + current.length;
        while (index < tokens.size()) {
            current = tokens[index++];
            if (current.trivia())
                continue;
            if (current.kind == K::Invalid)
                fail(lexicalError(current));
            token = current.kind == K::Directive ? current.spelling.mid(1) : current.spelling;
            return;
        }
        current = {};
        current.column = col;
        token.clear();
    }
    bool take(const Str &s) {
        if (token != s)
            return false;
        next();
        return true;
    }
    void expect(const Str &s) {
        if (!take(s))
            fail("需要 " + s + "，实际为 " + (token.isEmpty() ? Str("行尾") : token));
    }
    Str name() {
        require(current.kind == K::Identifier || current.kind == K::Directive ||
                    current.kind == K::Boolean ||
                    (current.kind == K::Operator && current.raw.at(0).isLetter()),
                "需要名称，实际为 " + (token.isEmpty() ? Str("行尾") : token));
        auto s = current.kind == K::Operator ? current.raw : token;
        next();
        return s;
    }
    QVector<Expr> list(const Str &end) {
        QVector<Expr> args;
        if (take(end))
            return args;
        do {
            if (token == "," || token == end) {
                Expr gap;
                gap.begin = gap.end = current.offset;
                args.append(gap);
            } else
                args.append(parse(1));
        } while (take(","));
        expect(end);
        return args;
    }
    Expr primary() {
        if (take("(")) {
            auto x = parse(1);
            expect(")");
            return x;
        }
        if (take("－"))
            return {Expr::Operator, "负", {parse(6)}};
        if (take("＋"))
            return parse(6);
        if (take("#")) {
            auto value = name();
            if (take("."))
                value += "." + name();
            return {Expr::Constant, value};
        }
        if (take("&"))
            return {Expr::Pointer, name()};
        if (take("{"))
            return {Expr::Array, {}, list("}")};
        if (current.kind == K::Date) {
            auto date = token.mid(1, token.size() - 2);
            next();
            return {Expr::Date, date};
        }
        if (current.kind == K::Text) {
            auto x = unquote(token);
            next();
            return {Expr::String, x};
        }
        if (current.kind == K::Number) {
            auto s = token;
            bool ok;
            s.toDouble(&ok);
            require(ok, "数值格式错误 " + s);
            next();
            return {Expr::Number, s};
        }
        auto s = name();
        if (s == "真" || s == "假")
            return {Expr::Boolean, s};
        return {Expr::Name, s};
    }
    Expr parse(int min, bool statement = false) {
        require(++depth <= 128, "表达式嵌套过深");
        int start = current.offset;
        auto x = primary();
        int count = 0;
        for (;;) {
            x.begin = start;
            x.end = last;
            require(++count <= 1024, "表达式过长");
            if (take("."))
                x = {Expr::Member, name(), {x}};
            else if (take("[")) {
                x = {Expr::Index, {}, {x, parse(1)}};
                expect("]");
            } else if (token == "(") {
                int callee = last;
                next();
                require(x.kind == Expr::Name || x.kind == Expr::Member, "需要命令名");
                auto args = list(")");
                args.prepend(x.kind == Expr::Name ? Expr{} : x.args[0]);
                x = {Expr::Call, x.text, args};
                x.commandEnd = callee;
            } else {
                auto op = token;
                int level = precedence(op);
                if (level < min || op == "负")
                    break;
                next();
                // A statement's first '=' after an assignable target is the
                // assignment command. Comparisons and logical operations on
                // its right belong to the assigned expression.
                bool assign = statement && op == "＝" &&
                              (x.kind == Expr::Name || x.kind == Expr::Index || x.kind == Expr::Member);
                auto y = parse(assign ? 1 : level + 1);
                if ((op == "＋" || op == "－" || op == "×" || op == "÷" || op == "且" || op == "或") &&
                    x.kind == Expr::Operator && x.text == op)
                    x.args.append(y);
                else
                    x = {Expr::Operator, op, {x, y}};
            }
        }
        --depth;
        return x;
    }

public:
    explicit Parser(const QVector<Token> &list) : tokens(list) {}
    Expr run(bool statement = false) {
        try {
            next();
            auto x = parse(1, statement);
            require(token.isEmpty(), "无法识别 " + token);
            return x;
        } catch (const Error &e) {
            fail(Str("第 %1 列，").arg(current.column) + e.message);
        }
    }
};
} // namespace

Str operatorName(int cmd) {
    return operators.value(cmd);
}
int operatorId(const Str &op) {
    return operators.key(op, -1);
}
Expr expression(const Str &source) {
    return Parser(Lexer(source).all()).run();
}
Expr statement(const Str &source) {
    return Parser(Lexer(source).all()).run(true);
}
int Expr::argumentPrecedence(int index) const {
    if (kind != Operator)
        return 0;
    int level = precedence(text);
    // The right side of a left-associative operator must retain its grouping.
    return level + int(text != "负" && index > 0);
}
Str Expr::format(int parent) const {
    switch (kind) {
        case String:
            return quote(text);
        case Date:
            return "[" + text + "]";
        case Pointer:
            return "＆" + text;
        case Constant:
            return "#" + text;
        case Member:
            return args[0].format(7) + "." + text;
        case Index:
            return args[0].format(7) + "[" + args[1].format() + "]";
        case Call:
        case Array: {
            QStringList items;
            for (int i = kind == Call ? 1 : 0; i < args.size(); ++i)
                items << args[i].format();
            if (kind == Array)
                return "{" + items.join(", ") + "}";
            Str prefix = args[0].empty() ? Str{} : args[0].format(7) + ".";
            return prefix + text + " (" + items.join(", ") + ")";
        }
        case Operator: {
            int p = precedence(text);
            Str s;
            if (text == "负")
                s = "－" + args[0].format(p);
            else {
                QStringList a;
                for (int i = 0; i < args.size(); ++i)
                    a << args[i].format(argumentPrecedence(i) + int(i == 0 && args[i].text == text));
                s = a.join(" " + text + " ");
            }
            return parent > p ? "(" + s + ")" : s;
        }
        default:
            return text;
    }
}
Str Line::location() const {
    return file + ":" + Str::number(number);
}
void Line::error(const Str &message) const {
    fail(location() + "  " + message);
}
Expr Line::parse() const {
    try {
        return Parser(tokens).run(true);
    } catch (const Error &x) {
        error(x.message);
    }
}

namespace {
// The final declaration column is free-form text. It may contain either
// kind of comma, including whitespace that belongs to the note itself.
// Flag checkboxes share one source field even if the IDE draws several cells.
int noteIndex(const Str &tag) {
    static const QHash<Str, int> columns{
        {"数据类型", 2},   {"程序集", 3},   {"类", 3},       {"子程序", 3},   {"参数", 3},    {"常量", 3},
        {"图片", 3},       {"声音", 3},     {"长文本", 3},   {"外部文件", 3}, {"成员", 4},    {"类变量", 4},
        {"程序集变量", 4}, {"全局变量", 4}, {"局部变量", 4}, {"DLL命令", 5},  {"外部命令", 6}};
    return columns.value(tag, INT_MAX);
}
Line fromTokens(QVector<Token> list, int n, const Str &file) {
    Line line;
    line.file = file;
    line.number = n;
    line.tokens = std::move(list);
    int first = -1, note = INT_MAX;
    Str field;
    for (int i = 0; i < line.tokens.size(); ++i) {
        auto &t = line.tokens.at(i);
        if (t.kind == K::Invalid)
            line.error(Str("第 %1 列，").arg(t.column) + lexicalError(t));
        if (t.kind == K::Comment) {
            line.comment = t.raw.mid(1);
            if (line.comment.startsWith(' '))
                line.comment.remove(0, 1);
            while (!line.comment.isEmpty() && line.comment.back().isSpace())
                line.comment.chop(1);
            break;
        }
        if (t.trivia() && first < 0)
            continue;
        if (first < 0)
            first = i;
        line.text += t.kind == K::Directive ? t.spelling : t.raw;
        if (i == first && t.kind == K::Directive) {
            line.directive = t.spelling.mid(1);
            // Long text is a constant with a distinct legacy editing flag.
            // All expression, scope and visibility rules are identical.
            if (line.directive == "长文本") {
                line.longText = true;
                line.directive = "常量";
            }
            note = noteIndex(line.directive);
        } else if (!line.directive.isEmpty()) {
            if (t.kind == K::Comma && line.fields.size() < note) {
                line.fields << field.trimmed();
                field.clear();
            } else
                field += t.raw;
        }
    }
    if (!line.directive.isEmpty())
        line.fields << field.trimmed();
    line.text = line.text.trimmed();
    return line;
}
} // namespace
Line splitLine(const Str &source, int n, const Str &file) {
    Lexer lexer(source, n);
    QVector<Token> list;
    for (;;) {
        auto t = lexer.next();
        if (t.kind == K::End || t.kind == K::Newline)
            break;
        list.append(t);
    }
    return fromTokens(std::move(list), n, file);
}
QVector<Line> sourceLines(const Str &source, const Str &file, const QVector<int> &originalLines) {
    Lexer lexer(source);
    QVector<Line> lines;
    QVector<Token> tokens;
    for (;;) {
        auto t = lexer.next();
        if (t.kind == K::Newline || t.kind == K::End) {
            if (t.kind == K::Newline || !tokens.isEmpty())
                lines.append(fromTokens(std::move(tokens), originalLines.value(t.line - 1, t.line), file));
            if (t.kind == K::End)
                return lines;
            tokens.clear();
        } else
            tokens.append(std::move(t));
    }
}
Str declaration(const Str &tag, QStringList fields) {
    while (!fields.isEmpty() && fields.last().isEmpty())
        fields.removeLast();
    return "." + tag + (fields.isEmpty() ? Str{} : " " + fields.join(", "));
}
Source Source::parse(const Project &p, const QMap<Str, QVector<int>> &originalLines) {
    Source out;
    const QStringList global{"全局变量", "数据类型", "成员", "DLL命令", "外部命令",
                             "常量",     "图片",     "声音", "长文本",  "外部文件"};
    for (auto &file : p.paths("源码")) {
        Unit *unit = nullptr;
        Method *method = nullptr;
        bool dll = false;
        for (auto &line : sourceLines(utf8(p.files.value(file)), file, originalLines.value(file))) {
            auto tag = line.directive;
            // The editable line retains its exact spelling. Contracts, native
            // calls and old-format parameter records share normalized flags.
            if (tag == "参数" && line.fields.size() > 2)
                line.fields[2].replace("传址", "参考");
            if (tag == "版本" || tag == "支持库") {
                if (tag == "版本" && line.fields.first() != "2")
                    line.error("当前仅支持 .版本 2");
                continue;
            }
            if (tag == "程序集" || tag == "类") {
                out.units.append(Unit{line, {}, {}});
                unit = &out.units.last();
                method = nullptr;
                dll = false;
            } else if (tag == "程序集变量" || tag == "类变量") {
                if (!unit || method)
                    line.error("程序集变量须声明在子程序之前");
                unit->fields.append(line);
            } else if (tag == "子程序" || !lifecycleName(tag).isEmpty()) {
                if (!unit)
                    line.error("请先声明程序集");
                unit->methods.append(Method{line, {}, {}, {}});
                method = &unit->methods.last();
                dll = false;
            } else if (global.contains(tag) || (dll && tag == "参数")) {
                dll = tag == "DLL命令" || tag == "外部命令" || tag == "参数";
                out.declarations.append(line);
                method = nullptr;
            } else if (tag == "参数" || tag == "局部变量") {
                if (!method)
                    line.error("缺少子程序声明");
                for (auto &prev : method->body)
                    if (!prev.text.isEmpty())
                        line.error("参数与局部变量须在语句之前声明");
                (tag == "参数" ? method->params : method->locals).append(line);
            } else if (method)
                method->body.append(line);
            else if (!line.text.isEmpty())
                line.error("无法识别的声明 " + line.text);
        }
    }
    out.lowerClassExtensions();
    out.checkClassContracts(!p.index["模块"].toArray().isEmpty());
    return out;
}
void Source::clearModuleTests(const Project &p, bool publishRoot) {
    // The original compiler keeps the declaration and every call site.
    // Only the module being run as the root can execute its test code.
    if (!publishRoot && p.linkedSources.isEmpty())
        return;
    for (auto &unit : units) {
        if (unit.head.directive == "类")
            continue;
        const bool imported = p.linkedSources.contains(unit.head.file);
        if (!imported && !publishRoot)
            continue;
        for (auto &method : unit.methods) {
            const auto name = method.name();
            if ((imported ? p.linkedOriginalNames.value(name.toCaseFolded(), name) : name) != "_临时子程序")
                continue;
            method.locals.clear();
            // The .ec writer in the original IDE leaves a single blank
            // editor row. Preserve an already empty, zero-row record too.
            if (!method.body.isEmpty())
                method.body = {splitLine({}, method.head.number + 1, method.head.file)};
        }
    }
}
} // namespace e
