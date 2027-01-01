#include "preprocessor.hpp"
#include "dependencies.hpp"
#include <QRegularExpression>
#include <QSysInfo>
#include <algorithm>
#include <limits>

namespace e {
MacroTarget MacroTarget::host() {
    return {hostPlatform(), QSysInfo::buildCpuArchitecture()};
}
MacroTarget MacroTarget::projectDefault(const Project &p) {
    const auto value = p.index.value("编译目标");
    if (!value.isUndefined()) {
        require(value.isString() && !value.toString().trimmed().isEmpty(), "工程的编译目标应为平台和架构");
        auto target = parse(value.toString());
        require(!target.originalFormat, "工程的编译目标请使用 win32。legacy 仅用于原格式操作。");
        return target;
    }
    // Original module sources and compiled modules open ready for F7. A
    // referenced module always takes its caller's target, never this default.
    if (p.index["类型"] == "易模块" && p.index.value("原格式").toObject().contains("程序配置"))
        return legacy();
    return host();
}
MacroTarget MacroTarget::parse(const Str &value) {
    auto text = value.trimmed().toLower();
    if (text == "host" || text == "本机")
        return host();
    if (text == "legacy")
        return original();
    if (text == "win32")
        return legacy();
    if (text == "win64")
        return {"Windows", "x86_64"};
    auto system = text.section('-', 0, 0);
    auto cpu = text.section('-', 1);
    if (system == "win")
        system = "windows";
    if (system == "darwin" || system == "mac")
        system = "macos";
    if (cpu == "x64" || cpu == "amd64" || cpu == "x86-64")
        cpu = "x86_64";
    if (cpu == "i386" || cpu == "i686")
        cpu = "x86";
    if (cpu == "aarch64")
        cpu = "arm64";
    if (cpu == "arm32")
        cpu = "arm";
    for (auto &name : allPlatforms())
        if (system == name.toLower()) {
            if (cpu.isEmpty())
                cpu = system == "windows" ? "x86_64" : host().cpu;
            if (QStringList{"x86", "x86_64", "arm", "arm64"}.contains(cpu))
                return {name, cpu};
        }
    fail("未知预处理目标 " + value +
         "。可用 win32、win64、windows-arm64、linux-x64、linux-arm64、macos-x64、macos-arm64");
}
QMap<Str, Str> MacroTarget::builtins() const {
    bool wide = bits() == 64;
    QMap<Str, Str> values{
        {"__ECC__", "1"}, {"PTR_BITS", wide ? "64" : "32"}, {wide ? "BITS_64" : "BITS_32", "1"}};
    values[originalFormat ? "__ECC_LEGACY__" : "__ECC_NATIVE__"] = "1";
    auto add = [&](const Str &names) {
        for (auto &name : names.split(' ', Qt::SkipEmptyParts))
            values[name] = "1";
    };
    if (system == "Windows") {
        add("WINDOWS _WIN32");
        add(wide ? "WIN64 _WIN64" : "WIN32");
        if (cpu == "x86")
            values["_M_IX86"] = "600";
        else if (cpu == "x86_64")
            values["_M_X64"] = "100";
        else if (cpu == "arm64")
            add("_M_ARM64");
        else if (cpu == "arm")
            values["_M_ARM"] = "7";
    } else {
        add("UNIX __unix__");
        if (system == "macOS")
            add("MACOS __APPLE__ __MACH__");
        if (system == "Linux")
            add("LINUX __linux__");
    }
    if (cpu == "x86")
        add("X86 __i386__");
    else if (cpu == "x86_64")
        add("X64 X86_64 __x86_64__");
    else if (cpu == "arm64")
        add("ARM64 AARCH64 __aarch64__ __arm64__");
    else if (cpu == "arm")
        add("ARM ARM32 __arm__");
    return values;
}

namespace {
using K = TokenKind;
using Tokens = QVector<Token>;
bool identifier(const Str &name) {
    auto token = Lexer(name).next();
    return !name.isEmpty() && token.kind == K::Identifier && token.raw == name && !name[0].isDigit();
}
const QSet<Str> &reserved() {
    static const auto names = [] {
        QSet<Str> out{"defined", "已定义", "是否定义", "__ECC_LEGACY__"};
        for (auto &os : allPlatforms())
            for (auto &cpu : QStringList{"x86", "x86_64", "arm", "arm64"})
                for (auto &name : MacroTarget{os, cpu}.builtins().keys())
                    out << name;
        return out;
    }();
    return names;
}
Tokens tokens(const Str &s) {
    auto list = Lexer(s).all();
    list.removeLast();
    return list;
}
int skip(const Tokens &list, int i) {
    while (i < list.size() && list[i].kind == K::Space)
        ++i;
    return i;
}
Tokens trim(Tokens list) {
    while (!list.isEmpty() && (list.last().kind == K::Space || list.last().kind == K::Comment))
        list.removeLast();
    return list.mid(skip(list, 0));
}
Str render(const Tokens &list) {
    Str text;
    for (auto &t : list)
        text += t.raw;
    return text;
}
// Source lines are lexed again after expansion. Only inspect the edges of
// replacements, where e.g. 取(真)且 假 could otherwise turn into 真且 假.
// Ordinary runs (including large array literals) keep their exact spelling.
void separate(Tokens &out, const Token &next) {
    if (out.isEmpty() || next.trivia() || next.raw.isEmpty())
        return;
    const auto &left = out.constLast();
    switch (left.kind) {
        case K::Dot:
            // A dot in a member access is not a leading declaration dot.
            if (!next.raw.front().isDigit())
                return;
            break;
        case K::Identifier:
        case K::Boolean:
        case K::Directive:
        case K::Number:
        case K::Operator:
        case K::Ampersand:
        case K::Other:
            break;
        default:
            return;
    }
    // Two UTF-16 units include a complete supplementary-plane character.
    auto probe = Lexer(left.raw + next.raw.left(2)).next();
    if (probe.length > left.raw.size()) {
        static const Token space = Lexer(" ").next();
        out << space;
    }
}
struct Macro {
    Tokens body;
    bool function = false;
    QStringList parameters;
};
bool definedKeyword(const Token &t) {
    return t.kind == K::Identifier && (t.raw == "defined" || t.raw == "已定义" || t.raw == "是否定义");
}
struct DefinedName {
    int name, end;
};
DefinedName definedName(const Tokens &line, int pos) {
    int n = skip(line, pos + 1);
    bool paren = n < line.size() && line[n].kind == K::LeftParen;
    if (paren)
        n = skip(line, n + 1);
    require(n < line.size() && line[n].kind == K::Identifier, "defined 缺少宏名");
    int end = paren ? skip(line, n + 1) : n;
    require(!paren || (end < line.size() && line[end].kind == K::RightParen), "defined 缺少右括号");
    return {n, end};
}

// #库.常量 is a single constant reference, including when its names happen
// to be macro parameters. The lexer also splits the prefix of 0x10/0b10.
class NameContext {
    enum { Plain, Constant, Qualifier, Member, Zero } state = Plain;

public:
    bool replaceable(const Token &t) const {
        if (t.kind != K::Identifier || state == Constant || state == Member)
            return false;
        return state != Zero || !Str("xXbB").contains(t.raw.front());
    }
    void accept(const Token &t) {
        if (t.kind == K::Space && state != Zero)
            return;
        if (t.kind == K::Hash)
            state = Constant;
        else if (state == Constant)
            state = Qualifier;
        else if (state == Qualifier && t.kind == K::Dot)
            state = Member;
        else if (t.kind == K::Number && t.raw == "0")
            state = Zero;
        else
            state = Plain;
    }
};

class Expander {
    QMap<Str, Macro> macros;
    QSet<Str> busy;
    int budget = 0;
    bool condition = false;
    bool preserveIdentifiers = false;
    Tokens arguments(const Macro &macro, const Str &name, const Tokens &source, int &i, int depth,
                     int &consumed) {
        struct Argument {
            Tokens raw, value;
            bool ready = false;
        };
        QVector<Argument> args;
        int open = i, start = open + 1;
        QVector<K> expected;
        for (i = start; i < source.size(); ++i) {
            auto kind = source[i].kind;
            if (expected.isEmpty() && (kind == K::Comma || kind == K::RightParen)) {
                auto a = trim(source.mid(start, i - start));
                if (kind == K::Comma || !args.isEmpty() || !a.isEmpty() || !macro.parameters.isEmpty())
                    args.append({std::move(a), {}});
                if (kind == K::RightParen)
                    break;
                start = i + 1;
            } else if (kind == K::LeftParen)
                expected << K::RightParen;
            else if (kind == K::LeftBracket)
                expected << K::RightBracket;
            else if (kind == K::LeftBrace)
                expected << K::RightBrace;
            else if (kind == K::RightParen || kind == K::RightBracket || kind == K::RightBrace)
                require(!expected.isEmpty() && expected.takeLast() == kind, "宏参数括号不匹配 " + name);
        }
        require(i < source.size(), "宏调用缺少右括号 " + name);
        require(args.size() == macro.parameters.size(),
                Str("宏 %1 需要 %2 个参数").arg(name).arg(macro.parameters.size()));
        consumed += i - open + 1;
        Tokens body;
        NameContext context;
        int operand = -1;
        bool edge = false;
        for (int j = 0; j < macro.body.size(); ++j) {
            auto &part = macro.body[j];
            if (condition && definedKeyword(part))
                operand = definedName(macro.body, j).name;
            int n = context.replaceable(part) ? macro.parameters.indexOf(part.raw) : -1;
            context.accept(part);
            if (n < 0) {
                if (edge)
                    separate(body, part);
                edge = false;
                body << part;
                continue;
            }
            auto &arg = args[n];
            // defined(x) needs the identifier itself. Other occurrences of
            // x in the same condition use the usual expanded argument.
            if (j != operand && !arg.ready) {
                arg.value = expand(arg.raw, depth + 1);
                arg.ready = true;
            }
            auto &value = j == operand ? arg.raw : arg.value;
            require(qint64(body.size()) + value.size() <= qint64(consumed) + budget, "单行宏展开过大");
            if (!value.isEmpty())
                separate(body, value.constFirst());
            body += value;
            edge = true;
        }
        return body;
    }
    Tokens expand(const Tokens &source, int depth = 0) {
        require(depth < 64, "宏嵌套过深");
        Tokens result;
        NameContext context;
        int pending = -1;
        bool edge = false;
        auto append = [&](const Token &t) {
            if (edge)
                separate(result, t);
            edge = false;
            if (t.kind != K::Space)
                pending = context.replaceable(t) ? result.size() : -1;
            context.accept(t);
            result << t;
        };
        for (int i = 0; i < source.size(); ++i) {
            auto &token = source[i];
            if (condition && definedKeyword(token)) {
                auto test = definedName(source, i);
                auto t = token;
                t.kind = K::Number;
                t.raw = t.spelling = macros.contains(source[test.name].raw) ? "1" : "0";
                append(t);
                i = test.end;
                continue;
            }
            // Resolve function names when the opening parenthesis arrives.
            // The preceding identifier can itself be the result of expanding
            // an alias or a function-like macro in the caller's token stream.
            bool call = token.kind == K::LeftParen && pending >= 0;
            auto found = macros.cend();
            if (call)
                found = macros.constFind(result.at(pending).raw);
            else if (context.replaceable(token))
                found = macros.constFind(token.raw);
            if (found == macros.cend() || found->function != call ||
                (preserveIdentifiers && !condition && !depth && reserved().contains(found.key()))) {
                append(token);
                continue;
            }
            auto &name = found.key();
            int consumed = 1;
            auto body = found->body;
            if (call) {
                consumed = result.size() - pending;
                result.resize(pending);
                pending = -1;
                context = {};
                body = arguments(found.value(), name, source, i, depth, consumed);
            }
            // Charge substitutions and added tokens, never the unchanged
            // input. Imported arrays can already exceed the expansion cap.
            budget -= 1 + qMax(0, body.size() - consumed);
            require(budget >= 0, "单行宏展开过大");
            require(!busy.contains(name), "递归宏 " + name);
            busy.insert(name);
            edge = true;
            for (auto &part : expand(body, depth + 1))
                append(part);
            edge = true;
            busy.remove(name);
        }
        return result;
    }

public:
    explicit Expander(const MacroTarget &target, const Json &defined, bool preserve)
        : preserveIdentifiers(preserve) {
        auto builtin = target.builtins();
        for (auto it = builtin.cbegin(); it != builtin.cend(); ++it)
            macros[it.key()].body = tokens(it.value());
        for (auto it = defined.begin(); it != defined.end(); ++it) {
            auto value = it.value();
            require(identifier(it.key()) && !reserved().contains(it.key()), "无效或保留的宏名 " + it.key());
            require(value.isDouble() || value.isString() || value.isBool(), "无效宏值 " + it.key());
            auto text = macroValueText(value);
            require(!text.contains('\r') && !text.contains('\n'), "宏值不能跨行 " + it.key());
            macros[it.key()].body = trim(tokens(text));
        }
    }
    bool contains(const Str &name) const { return macros.contains(name); }
    void remove(const Str &name) {
        require(!reserved().contains(name), "不可取消内置宏 " + name);
        macros.remove(name);
    }
    void define(const Tokens &line) {
        require(!line.isEmpty() && line.first().kind == K::Identifier, "#define 缺少宏名");
        auto name = line.first().raw;
        require(!reserved().contains(name), "不可重定义内置宏 " + name);
        Macro macro;
        int pos = 1;
        // As in C, a space before '(' starts an object-like replacement.
        if (pos < line.size() && line[pos].kind == K::LeftParen) {
            macro.function = true;
            pos = skip(line, pos + 1);
            while (pos < line.size() && line[pos].kind != K::RightParen) {
                auto arg = line[pos].raw;
                require(line[pos].kind == K::Identifier && !macro.parameters.contains(arg),
                        "宏参数无效或重复 " + arg);
                macro.parameters << arg;
                pos = skip(line, pos + 1);
                if (pos >= line.size() || line[pos].kind == K::RightParen)
                    break;
                require(line[pos].kind == K::Comma, "宏参数之间缺少逗号");
                pos = skip(line, pos + 1);
                require(pos < line.size() && line[pos].kind != K::RightParen, "缺少宏参数名");
            }
            require(pos < line.size(), "宏定义缺少右括号");
            ++pos;
        }
        macro.body = trim(line.mid(pos));
        macros[name] = macro;
    }
    Tokens operator()(const Tokens &list, bool inCondition = false) {
        budget = 65536;
        busy.clear();
        condition = inCondition;
        auto expanded = expand(list);
        qint64 size = 0;
        for (auto &t : expanded)
            size += t.raw.size();
        for (auto &t : list)
            size -= t.raw.size();
        require(size <= 1024 * 1024, "单行宏展开过大");
        return expanded;
    }
};

Str singleName(Tokens list) {
    if (list.size() >= 2 && list.first().kind == K::LeftParen && list.last().kind == K::RightParen)
        list = trim(list.mid(1, list.size() - 2));
    require(list.size() == 1 && list.first().kind == K::Identifier, "这里需要一个宏名");
    return list.first().raw;
}
class Condition {
    QStringList words;
    int pos = 0;
    static Str word(const Token &token) {
        // Keep these C-style operators local to #if / #elif. The ordinary
        // E lexer also uses single & for procedure pointers.
        if (token.raw == "！")
            return "!";
        if (token.raw == "｜")
            return "|";
        if (token.raw == "＾")
            return "^";
        if (token.raw == "～")
            return "~";
        return token.spelling;
    }
    bool take(const Str &s) {
        if (pos >= words.size() || words[pos] != s)
            return false;
        ++pos;
        return true;
    }
    static int precedence(const Str &op) {
        static const QMap<Str, int> priority{{"或", 1}, {"且", 2}, {"|", 3},  {"^", 4},  {"&", 5},
                                             {"＝", 6}, {"≠", 6},  {"＜", 7}, {"＞", 7}, {"≤", 7},
                                             {"≥", 7},  {"<<", 8}, {">>", 8}, {"＋", 9}, {"－", 9},
                                             {"×", 10}, {"÷", 10}, {"％", 10}};
        return priority.value(op);
    }
    static qint64 evaluate(qint64 a, const Str &op, qint64 b) {
        auto u = quint64(a), v = quint64(b);
        if (op == "或")
            return a || b;
        if (op == "且")
            return a && b;
        if (op == "|")
            return a | b;
        if (op == "^")
            return a ^ b;
        if (op == "&")
            return a & b;
        if (op == "＝")
            return a == b;
        if (op == "≠")
            return a != b;
        if (op == "＜")
            return a < b;
        if (op == "＞")
            return a > b;
        if (op == "≤")
            return a <= b;
        if (op == "≥")
            return a >= b;
        if (op == "＋")
            return qint64(u + v);
        if (op == "－")
            return qint64(u - v);
        if (op == "×")
            return qint64(u * v);
        if (op == "<<" || op == ">>") {
            require(b >= 0 && b < 64, "移位位数超出范围");
            return op == "<<" ? qint64(u << b) : a >> b;
        }
        require(b != 0, "条件表达式除数为零");
        require(a != std::numeric_limits<qint64>::min() || b != -1, "条件表达式除法溢出");
        return op == "÷" ? a / b : a % b;
    }
    qint64 expression(int min, bool active, int depth) {
        require(depth < 128, "预处理条件嵌套过深");
        qint64 result = 0;
        if (take("(")) {
            result = expression(1, active, depth + 1);
            require(take(")"), "条件表达式缺少右括号");
        } else if (take("!") || take("非"))
            result = !expression(11, active, depth + 1);
        else if (take("~"))
            result = ~expression(11, active, depth + 1);
        else if (take("－"))
            result = qint64(0 - quint64(expression(11, active, depth + 1)));
        else if (take("＋"))
            result = expression(11, active, depth + 1);
        else {
            require(pos < words.size(), "条件表达式缺少操作数");
            auto word = words[pos++];
            if (word == "真" || word == "true")
                result = 1;
            else if (word == "假" || word == "false" || identifier(word))
                result = 0;
            else {
                bool valid = false;
                if (word.startsWith("0b", Qt::CaseInsensitive))
                    result = qint64(word.mid(2).toULongLong(&valid, 2));
                else
                    result = qint64(
                        word.toULongLong(&valid, word.startsWith("0x", Qt::CaseInsensitive) ? 16 : 10));
                require(valid, "预处理条件需要整数或宏名 " + word);
            }
        }
        while (pos < words.size()) {
            auto op = words[pos];
            int p = precedence(op);
            if (p < min)
                break;
            ++pos;
            bool skip = (op == "且" && !result) || (op == "或" && result);
            auto rhs = expression(p + 1, active && !skip, depth + 1);
            if (active)
                result = evaluate(result, op, rhs);
        }
        return result;
    }

public:
    bool test(const Tokens &line, Expander &macros) {
        static const QMap<Str, Str> pairs{{"＜＜", "<<"}, {"＞＞", ">>"}, {"&&", "且"},
                                          {"||", "或"},   {"＝＝", "＝"}, {"!＝", "≠"},
                                          {"＜＞", "≠"},  {"＜＝", "≤"},  {"＞＝", "≥"}};
        auto parts = macros(line, true);
        for (int i = 0; i < parts.size(); ++i) {
            auto &t = parts[i];
            if (t.trivia())
                continue;
            auto current = word(t);
            if (i + 1 < parts.size()) {
                const auto &next = parts.at(i + 1);
                if (t.raw.size() == 1 && next.raw.size() == 1) {
                    auto combined = pairs.value(current + word(next));
                    if (!combined.isEmpty()) {
                        words << combined;
                        ++i;
                        continue;
                    }
                }
                if (t.raw == "0" && !next.raw.isEmpty() && Str("xXbB").contains(next.raw[0])) {
                    words << (t.raw + next.raw);
                    ++i;
                    continue;
                }
            }
            words << current;
        }
        auto result = expression(1, true, 0);
        require(pos == words.size(), "条件表达式存在多余内容 " + words.value(pos));
        return result != 0;
    }
};
struct Branch {
    int line;
    bool outer, active, taken, otherwise = false;
};
bool directiveLine(const Str &line) {
    auto lexer = Lexer(line);
    auto first = lexer.next();
    if (first.kind == K::Space)
        first = lexer.next();
    return first.kind == K::Preprocessor;
}
} // namespace
Str macroValueText(const QJsonValue &value) {
    return value.isBool() ? Str::number(value.toBool()) : value.toVariant().toString();
}
void defineMacro(Json &definitions, const Str &argument) {
    auto pos = argument.indexOf('=');
    auto name = argument.left(pos).trimmed();
    require(identifier(name) && !reserved().contains(name), "无效或保留的宏名 " + name);
    definitions[name] = pos < 0 ? Str("1") : argument.mid(pos + 1);
}
const QSet<Str> &builtinMacros() {
    return reserved();
}
bool hasDirectives(const Str &text) {
    if (!text.contains('#') && !text.contains("＃"))
        return false;
    static const QRegularExpression candidates(R"((?:^|[\r\n])\x{FEFF}?[^\S\r\n]*[#＃][^\r\n]*)",
                                               QRegularExpression::UseUnicodePropertiesOption);
    auto it = candidates.globalMatch(text);
    while (it.hasNext())
        if (directiveLine(it.next().captured().trimmed()))
            return true;
    return false;
}
int legacyX86Blocks(const Project &project) {
    int count = 0;
    static const auto prefix = legacyX86Guard.toUtf8();
    for (const auto &file : project.editableSources()) {
        const auto data = project.files.value(file);
        if (!data.contains(prefix))
            continue;
        for (const auto &line : utf8(data).split('\n'))
            if (line.trimmed() == legacyX86Guard)
                ++count;
    }
    return count;
}
bool usesMacros(const Project &p) {
    if (p.index.contains("宏定义"))
        return true;
    for (auto &file : p.editableSources()) {
        const auto data = p.files.value(file);
        if (!data.contains('#') && !data.contains("＃"))
            continue;
        if (hasDirectives(utf8(data)))
            return true;
    }
    return false;
}
// The importer surrounds architecture-specific statements with a fixed
// directive pair. A single hand-written directive restores full expansion.
static bool guardOnly(const QStringList &lines) {
    int depth = 0;
    for (const auto &raw : lines) {
        auto line = raw.trimmed();
        if (line == legacyX86Guard) {
            if (++depth > 128)
                return false;
        } else if (line == "#如果结束") {
            if (--depth < 0)
                return false;
        } else if ((line.startsWith('#') || line.startsWith("＃") || line.startsWith(QChar(0xfeff))) &&
                   directiveLine(line))
            return false;
    }
    return depth == 0;
}
// Files ported from .e often select a native implementation alongside the
// generated x86 blocks. The native/legacy switch does not distinguish two
// native CPUs. Any other directive or built-in in normal code may do so.
// Only dependency analysis uses this classification. Expansion still goes
// through the full preprocessor for hand-written directives.
static bool formatGuardsOnly(const QStringList &lines) {
    for (const auto &line : lines) {
        if (line.trimmed() == legacyX86Guard)
            continue;
        auto list = trim(tokens(line));
        if (list.isEmpty())
            continue;
        if (list.first().kind == K::Preprocessor) {
            const auto command = list.first().spelling.mid(1);
            if ((command == "else" || command == "endif") && list.size() == 1)
                continue;
            if (command != "ifdef" && command != "ifndef")
                return false;
            const auto arg = skip(list, 1);
            if (arg + 1 != list.size() ||
                (list[arg].raw != "__ECC_NATIVE__" && list[arg].raw != "__ECC_LEGACY__"))
                return false;
        } else {
            for (const auto &token : list)
                if (reserved().contains(token.raw))
                    return false;
        }
    }
    return true;
}
bool onlyLegacyGuards(const Project &p, bool *separateFormat) {
    if (p.index.contains("宏定义"))
        return false;
    for (const auto &file : p.editableSources()) {
        const auto data = p.files.value(file);
        if (!data.contains('#') && !data.contains("＃"))
            continue;
        auto lines = utf8(data).replace('\r', '\n').split('\n');
        if (guardOnly(lines))
            continue;
        if (!separateFormat || !formatGuardsOnly(lines))
            return false;
        *separateFormat = true;
    }
    return true;
}
ExpandedSource expandSource(const Str &source, const Str &file, const Json &definitions,
                            const MacroTarget &target, bool compact, bool editing) {
    auto lines = Str(source).replace("\r\n", "\n").replace('\r', '\n').split('\n');
    // The importer writes these guards around original code that may already
    // use WIN32 or X86 as identifiers. Keep built-ins in conditions and
    // explicit macro bodies, without renaming original variables or methods.
    bool generated = source.contains(legacyX86Guard) &&
                     std::any_of(lines.cbegin(), lines.cend(),
                                 [](const Str &line) { return line.trimmed() == legacyX86Guard; });
    if (generated && definitions.isEmpty() && guardOnly(lines)) {
        const bool include = target.name() == MacroTarget::legacy().name();
        ExpandedSource result;
        QStringList emitted;
        int depth = 0, number = 0;
        for (const auto &line : lines) {
            ++number;
            auto trimmed = line.trimmed();
            if (trimmed == legacyX86Guard)
                ++depth;
            else if (trimmed == "#如果结束")
                --depth;
            else if (!depth || include) {
                emitted << line;
                if (compact)
                    result.sourceLines << number;
                continue;
            } else
                result.inactive.insert(number);
            if (!compact)
                emitted << Str{};
        }
        result.text = emitted.join('\n');
        return result;
    }
    Expander macros(target, definitions, generated);
    QVector<Branch> stack;
    ExpandedSource output;
    QStringList result;
    qint64 total = 0;
    int number = 0;
    for (auto &line : lines) {
        ++number;
        bool enabled = stack.isEmpty() || stack.last().active;
        Str command;
        int before = result.size();
        try {
            auto list = tokens(line);
            auto first = skip(list, 0);
            if (first >= list.size() || list[first].kind != K::Preprocessor) {
                if (enabled) {
                    auto value = render(macros(list));
                    if (compact)
                        output.sourceLines.append(number);
                    total += qMax(0, value.size() - line.size());
                    require(total <= 64 * 1024 * 1024, "宏展开后文件过大");
                    result << value;
                } else {
                    output.inactive.insert(number);
                    if (!compact)
                        result << Str{};
                }
                continue;
            }
            if (!compact)
                result << Str{};
            command = list[first].spelling.mid(1);
            auto args = trim(list.mid(first + 1));
            if (command == "if" || command == "ifdef" || command == "ifndef") {
                require(stack.size() < 128, "条件编译嵌套过深");
                bool yes = enabled &&
                           (command == "if" ? Condition().test(args, macros)
                                            : macros.contains(singleName(args)) == (command == "ifdef"));
                stack.append(Branch{number, enabled, yes, yes});
            } else if (command == "else" || command == "elif" || command == "endif") {
                require(!stack.isEmpty(), "缺少匹配的条件编译指令 " + list[first].raw);
                auto &branch = stack.last();
                require(command == "elif" || args.isEmpty(), list[first].raw + " 后有多余内容");
                if (command == "endif") {
                    stack.removeLast();
                    continue;
                }
                require(!branch.otherwise, "#else 后不能再添加分支");
                branch.otherwise = command == "else";
                branch.active =
                    branch.outer && !branch.taken && (branch.otherwise || Condition().test(args, macros));
                branch.taken |= branch.active;
            } else if (enabled) {
                if (command == "define") {
                    macros.define(args);
                    if (editing)
                        output.changes.append({number, args[0].raw, render(args.mid(1)).trimmed(), false});
                    else
                        output.scope[args[0].raw][number] = true;
                } else if (command == "undef") {
                    auto name = singleName(args);
                    macros.remove(name);
                    if (editing)
                        output.changes.append({number, name, {}, true});
                    else
                        output.scope[name][number] = false;
                } else if (command == "error" && !editing)
                    fail("#error " + render(args));
            }
        } catch (const Error &x) {
            if (!editing)
                fail(file + ":" + Str::number(number) + "  " + x.message);
            // Keep the surrounding branch and its line numbers while the
            // user is still typing an expression or a macro definition.
            if (command == "if" || command == "ifdef" || command == "ifndef")
                stack.append(Branch{number, enabled, false, false});
            else if (command == "elif" && !stack.isEmpty())
                stack.last().active = false;
            if (!compact && result.size() == before)
                result << (command.isEmpty() && enabled ? line : Str{});
        }
    }
    if (!stack.isEmpty() && !editing)
        fail(file + ":" + Str::number(stack.last().line) + "  缺少 #endif 或 #如果结束");
    output.text = result.join('\n');
    return output;
}
bool macroDefined(const Project &p, const Str &file, int line, const Str &name, const MacroTarget &target) {
    const auto scope = p.macroScopes.value(file);
    const auto history = scope.value(name);
    auto next = history.lowerBound(line);
    if (next != history.cbegin())
        return (--next).value();
    return target.builtins().contains(name);
}
Project preprocess(const Project &p, const MacroTarget &target, bool compact,
                   QMap<Str, QVector<int>> *originalLines) {
    if (originalLines)
        originalLines->clear();
    if (!usesMacros(p))
        return p;
    auto result = p;
    // Some Qt 5 builds mutate shared JSON data in take(). Inspecting one
    // target must leave the original definitions intact for the next one.
    const auto definitions = p.index.value("宏定义");
    result.index.remove("宏定义");
    require(definitions.isUndefined() || definitions.isObject(), "工程宏定义应按名称和值分列");
    const auto names = definitions.toObject().keys();
    for (const auto &file : p.editableSources()) {
        auto text = utf8(p.files.value(file));
        if (names.isEmpty() && !hasDirectives(text))
            continue;
        auto expanded = expandSource(text, file, definitions.toObject(), target, compact);
        for (const auto &name : names)
            expanded.scope[name][0] = true;
        result.macroScopes[file] = std::move(expanded.scope);
        result.files[file] = expanded.text.toUtf8();
        if (originalLines && compact)
            originalLines->insert(file, std::move(expanded.sourceLines));
    }
    return result;
}
} // namespace e
