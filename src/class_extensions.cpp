#include "syntax.hpp"
#include <QRegularExpression>
#include <algorithm>

namespace e {
Str lifecycleName(const Str &directive) {
    if (directive == "构造" || directive == "构造函数")
        return "_初始化";
    if (directive == "析构" || directive == "析构函数")
        return "_销毁";
    return {};
}
namespace {
struct Modifiers {
    bool overrides = false, sealed = false;
};
// The third column is the attribute column. In particular a word like
// "final" in a method name or a remark has no effect on its declaration.
Modifiers modifiers(Line &head) {
    Modifiers flags;
    auto attrs = head.fields.value(2);
    if (attrs.isEmpty() || attrs == "公开")
        return flags;
    static const QRegularExpression separators("[\\s|、]+", QRegularExpression::UseUnicodePropertiesOption);
    QStringList ordinary;
    for (const auto &word : attrs.split(separators, Qt::SkipEmptyParts)) {
        if (word == "重写" || word == "覆盖" || word.compare("override", Qt::CaseInsensitive) == 0) {
            if (flags.overrides)
                head.error("重复的重写标志");
            flags.overrides = true;
        } else if (word == "终结" || word == "密封" || word.compare("final", Qt::CaseInsensitive) == 0) {
            if (flags.sealed)
                head.error("重复的终结标志");
            flags.sealed = true;
        } else
            ordinary << word;
    }
    if (flags.overrides || flags.sealed) {
        head.fields[2] = ordinary.join(' ');
        auto text = declaration(head.directive, head.fields);
        auto result = splitLine(text, head.number, head.file);
        result.comment = head.comment;
        head = std::move(result);
    }
    return flags;
}

void emptyArguments(const Line &line) {
    if (line.fields.size() == 1 && line.fields.first().isEmpty())
        return;
    auto expr = line.parse();
    if (expr.kind != Expr::Call || expr.text != line.directive || expr.args.size() != 1 ||
        !expr.args.first().empty())
        line.error("." + line.directive + " 不接受参数");
}

Str typeKey(const Str &name) {
    if (name == "子程序指针型")
        return "子程序指针";
    auto id = basicId(name);
    return id == ~Id(0) ? name.toCaseFolded() : basicType(id);
}
bool sameSignature(const Method &a, const Method &b) {
    if (typeKey(a.head.fields.value(1)) != typeKey(b.head.fields.value(1)) ||
        a.params.size() != b.params.size())
        return false;
    auto type = [](const Line &line) {
        auto name = line.fields.value(1);
        return name.isEmpty() ? Str("整数型") : typeKey(name);
    };
    auto shape = [](const Line &line) {
        auto flags = line.fields.value(2);
        return int(flags.contains("参考")) | int(flags.contains("数组")) << 1 |
               int(flags.contains("可空")) << 2;
    };
    for (int i = 0; i < a.params.size(); ++i)
        if (type(a.params[i]) != type(b.params[i]) || shape(a.params[i]) != shape(b.params[i]))
            return false;
    return true;
}
bool cleanupDirective(const Str &tag) {
    return tag == "自动释放" || tag.compare("RAII", Qt::CaseInsensitive) == 0;
}
Str controlTag(const Line &line) {
    // Draft conditions retain their opening opcode in the old format.
    if (line.directive == "草稿" && line.fields.size() == 2 &&
        (line.fields[0] == "如果" || line.fields[0] == "如果真"))
        return line.fields[0];
    return line.directive;
}
bool scopeDirective(const Line &line) {
    auto tag = line.directive;
    if (tag == "禁用") {
        auto inner = Lexer(line.text.mid(3).trimmed()).next();
        if (inner.kind != TokenKind::Directive)
            return false;
        tag = inner.spelling.mid(1);
    }
    return tag == "作用域" || tag == "作用域结束" || cleanupDirective(tag);
}

// Lower lexical cleanup to statements shared by both the LLVM emitter and
// the original E bytecode writer. A branch owns only its own registrations,
// and a loop owns the ones executed during a single iteration.
class ScopeLowering {
    struct Scope {
        const Line *opening;
        Str end;
        QVector<Line> actions;
        bool stopped = false, allStopped = true, fallback = false, disabled = false;
        bool loop() const { return !disabled && (end.endsWith("循环尾") || end == "循环判断尾"); }
    };
    Method &method;
    QVector<Scope> scopes;
    QVector<Line> result;
    int remaining = 65536;
    Str savedResult;
    bool arrayResult = false;

    static Line replacement(const Line &from, const Str &text) {
        auto line = splitLine(text, from.number, from.file);
        line.comment = from.comment;
        return line;
    }
    void unwind(int first) {
        for (int n = scopes.size() - 1; n >= first; --n) {
            auto &scope = scopes[n];
            for (auto it = scope.actions.crbegin(); it != scope.actions.crend(); ++it) {
                if (!remaining--)
                    scope.opening->error("作用域清理语句展开过多");
                result.append(*it);
            }
        }
    }
    void begin(const Line &line, const Str &end, bool disabled = false) {
        scopes.append(Scope{&line, end, {}, false, true, false, disabled});
    }
    Scope &active() {
        // A disabled header leaves its body executable, but no branch or
        // iteration is entered. The procedure scope is always active.
        int i = scopes.size() - 1;
        while (scopes[i].disabled)
            --i;
        return scopes[i];
    }
    void checkScope(const Line &line, const Str &end) {
        if (scopes.size() < 2 || scopes.last().end != end)
            line.error("." + line.directive + " 与作用域或流程块不匹配");
    }
    void finishScope(const Line &line, const Line *original = nullptr) {
        checkScope(line, line.directive);
        auto &scope = scopes.last();
        bool lexical = scope.end == "作用域结束";
        if (!scope.stopped)
            unwind(scopes.size() - 1);
        bool exits = scope.stopped && (lexical || (scope.allStopped && scope.fallback));
        scopes.removeLast();
        if (exits)
            active().stopped = true;
        if (!lexical)
            result << (original ? *original : line);
        else if (!line.comment.isEmpty())
            result << replacement(line, {});
    }
    void nextBranch(const Line &line) {
        checkScope(line, line.directive == "否则" ? "如果结束" : "判断结束");
        auto &scope = scopes.last();
        if (scope.disabled) {
            result << line;
            return;
        }
        if (scope.fallback)
            line.error("分支重复或错位");
        if (!scope.stopped)
            unwind(scopes.size() - 1);
        scope.allStopped &= scope.stopped;
        scope.stopped = false;
        scope.actions.clear();
        scope.fallback = line.directive != "判断";
        result << line;
    }
    static bool jump(const Expr &x) {
        return x.kind == Expr::Call && x.args.first().empty() &&
               (x.text == "返回" || x.text == "到循环尾" || x.text == "跳出循环");
    }
    void registerAction(const Line &line) {
        auto x = line.parse();
        if (x.kind != Expr::Call || x.text != line.directive || x.args.size() < 2 || x.args.size() > 3 ||
            !x.args[0].empty())
            line.error("自动释放需要一个清理调用，或获取与清理两个参数");
        const auto &release = x.args.last();
        if (release.kind != Expr::Call || jump(release))
            line.error("自动释放的最后一个参数必须是清理调用");
        if (x.args.size() == 3) {
            auto &acquire = x.args[1];
            if ((acquire.kind != Expr::Call || jump(acquire)) &&
                !(acquire.kind == Expr::Operator && acquire.text == "＝"))
                line.error("自动释放的首个参数必须是获取调用或赋值");
            result << splitLine(acquire.format(), line.number, line.file);
        }
        active().actions << replacement(line, release.format());
    }
    void resultSlot(const Line &line) {
        if (!savedResult.isEmpty())
            return;
        auto type = method.head.fields.value(1);
        if (type.isEmpty())
            line.error("该子程序未声明返回值类型");
        QSet<Str> used;
        for (auto &p : method.params)
            used << p.name().toCaseFolded();
        for (auto &l : method.locals)
            used << l.name().toCaseFolded();
        for (auto &l : method.body)
            for (auto &t : l.tokens)
                if (t.kind == TokenKind::Identifier)
                    used << t.raw.toCaseFolded();
        int serial = 0;
        do {
            savedResult = "__ecc_返回值" + Str::number(++serial);
        } while (used.contains(savedResult));
        // A scalar local of class type would construct an extra instance on
        // entry. An initially empty typed array holds the actual result only.
        arrayResult = basicId(typeKey(type)) == ~Id(0);
        auto local = declaration("局部变量", {savedResult, type, {}, arrayResult ? Str("\"0\"") : Str{}});
        method.locals.append(splitLine(local, line.number, line.file));
        method.locals.last().synthetic = true;
    }
    void statement(const Line &line) {
        if (!line.directive.isEmpty() || line.text.isEmpty()) {
            result << line;
            return;
        }
        auto x = line.parse();
        if (!jump(x)) {
            result << line;
            return;
        }
        int first = 0;
        if (x.text != "返回") {
            first = scopes.size() - 1;
            while (first > 0 && !scopes[first].loop())
                --first;
            if (!first)
                line.error(x.text + " 必须在循环内使用");
            if (x.args.size() != 1)
                line.error(x.text + " 不接受参数");
        } else if (x.args.size() > 2)
            line.error("返回只能有一个参数");
        bool pending = false;
        for (int i = first; i < scopes.size(); ++i)
            pending |= !scopes[i].actions.isEmpty();
        // Evaluate the return expression exactly once, before any cleanup
        // mutates objects or variables used by the expression.
        if (pending && x.text == "返回" && x.args.size() == 2 && !x.args[1].empty()) {
            resultSlot(line);
            Expr slot{Expr::Name, savedResult};
            // Resolve through the core library even when a class or module
            // declares an unrelated procedure named 加入成员.
            constexpr Id appendMember = 59;
            auto save =
                arrayResult
                    ? Expr{Expr::Call, commandPlaceholder(0, appendMember), {Expr{}, slot, x.args[1]}}
                    : Expr{Expr::Operator, "＝", {slot, x.args[1]}};
            result << splitLine(save.format(), line.number, line.file);
            unwind(first);
            result << replacement(line, "返回 (" + savedResult + (arrayResult ? "[1]" : "") + ")");
            // The evaluation above already owns the user's return breakpoint.
            result.last().synthetic = true;
        } else {
            unwind(first);
            result << line;
        }
        active().stopped = true;
    }

public:
    explicit ScopeLowering(Method &m) : method(m) {}
    void apply() {
        static const QMap<Str, Str> ends{{"如果", "如果结束"},         {"如果真", "如果真结束"},
                                         {"判断开始", "判断结束"},     {"判断循环首", "判断循环尾"},
                                         {"循环判断首", "循环判断尾"}, {"变量循环首", "变量循环尾"},
                                         {"计次循环首", "计次循环尾"}};
        static const auto closings = ends.values();
        begin(method.head, {});
        for (auto &line : method.body) {
            auto tag = controlTag(line);
            if (cleanupDirective(tag))
                registerAction(line);
            else if (tag == "作用域" || tag == "作用域结束") {
                emptyArguments(line);
                if (tag == "作用域") {
                    if (!line.comment.isEmpty())
                        result << replacement(line, {});
                    begin(line, "作用域结束");
                } else
                    finishScope(line);
            } else if (ends.contains(tag)) {
                result << line;
                begin(line, ends.value(tag));
            } else if (closings.contains(tag))
                finishScope(line);
            else if (tag == "否则" || tag == "判断" || tag == "默认")
                nextBranch(line);
            else if (tag == "禁用") {
                auto inner = splitLine(line.text.mid(3), line.number, line.file);
                if (cleanupDirective(inner.directive)) {
                    if (!line.comment.isEmpty())
                        result << replacement(line, {});
                    continue;
                }
                if (inner.directive == "作用域") {
                    begin(line, "作用域结束", true);
                    continue;
                }
                if (inner.directive == "作用域结束") {
                    finishScope(inner);
                    continue;
                }
                if (closings.contains(inner.directive) && scopes.last().disabled) {
                    finishScope(inner, &line);
                    continue;
                }
                auto opening = ends.constFind(controlTag(inner));
                if (opening != ends.cend())
                    begin(line, *opening, true);
                result << line;
            } else
                statement(line);
        }
        if (scopes.size() != 1)
            scopes.last().opening->error("缺少 ." + scopes.last().end);
        if (!scopes.first().stopped)
            unwind(0);
        method.body = std::move(result);
    }
};
} // namespace

void Source::lowerClassExtensions() {
    for (auto &unit : units) {
        bool cls = unit.head.directive == "类";
        auto attrs = modifiers(unit.head);
        if (attrs.overrides)
            unit.head.error("重写标志只能用于类方法");
        if (attrs.sealed && !cls)
            unit.head.error("终结标志只能用于类或类方法");
        unit.sealed = attrs.sealed;
        for (auto &method : unit.methods) {
            auto &head = method.head;
            auto name = lifecycleName(head.directive);
            if (!name.isEmpty()) {
                if (!cls)
                    head.error("构造和析构只能用于类");
                emptyArguments(head);
                if (!method.params.isEmpty())
                    method.params.first().error("构造和析构不接受参数");
                for (auto &other : unit.methods)
                    if (&other != &method && other.name() == name)
                        head.error("重复的生命周期方法 " + name);
                auto note = head.comment.isEmpty() ? Str{} : quote(head.comment);
                head = splitLine(declaration("子程序", {name, {}, {}, note}), head.number, head.file);
            }
            auto flags = modifiers(head);
            if (flags.overrides || flags.sealed) {
                if (!cls)
                    head.error("重写和终结标志只能用于类方法");
                if (method.name() == "_初始化" || method.name() == "_销毁")
                    head.error("生命周期方法不能重写或终结");
                method.explicitOverride = flags.overrides;
                method.sealed = flags.sealed;
            }
            if (std::any_of(method.body.cbegin(), method.body.cend(), scopeDirective))
                ScopeLowering(method).apply();
        }
    }
}

void Source::checkClassContracts(bool allowMissingBase) const {
    // Programs imported from the original IDE do not carry the new
    // modifiers; leave their implicit overrides and stored interfaces alone.
    bool contracts = false;
    for (auto &u : units) {
        contracts |= u.sealed;
        for (auto &m : u.methods)
            contracts |= m.explicitOverride || m.sealed;
    }
    if (!contracts)
        return;
    QMap<Str, const Unit *> classes;
    QMap<Str, QMap<Str, const Method *>> methods;
    for (auto &u : units)
        if (u.head.directive == "类") {
            auto name = u.name().toCaseFolded();
            classes[name] = &u;
            for (auto &m : u.methods)
                methods[name][m.name().toCaseFolded()] = &m;
        }
    for (auto &u : units)
        if (u.head.directive == "类") {
            auto base = u.head.fields.value(1).toCaseFolded();
            QSet<Str> visited{u.name().toCaseFolded()};
            QStringList chain;
            while (!base.isEmpty()) {
                if (visited.contains(base))
                    u.head.error("类循环继承 " + u.name());
                auto parent = classes.value(base);
                if (!parent)
                    break;
                if (parent->sealed)
                    u.head.error("不能继承终结类 " + parent->name());
                visited << base;
                chain << base;
                base = parent->head.fields.value(1).toCaseFolded();
            }
            for (auto &m : u.methods) {
                const Method *prior = nullptr;
                auto name = m.name().toCaseFolded();
                for (auto &type : chain) {
                    prior = methods.value(type).value(name);
                    if (prior)
                        break;
                }
                if (!prior) {
                    if (m.explicitOverride && !(allowMissingBase && !base.isEmpty()))
                        m.head.error("重写方法未找到基类的同名方法 " + m.name());
                    continue;
                }
                if (prior->sealed)
                    m.head.error("不能覆盖终结方法 " + prior->name());
                if ((m.explicitOverride || m.sealed) && !sameSignature(m, *prior))
                    m.head.error("重写方法与基类签名不一致 " + prior->name());
            }
        }
}
} // namespace e
