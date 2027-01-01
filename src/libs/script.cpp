#include "script.hpp"
#include "script_values.hpp"

namespace e::rt {
namespace script {
struct Variables {
    QMap<QString, Value> items;
    QSet<QString> constants;
    int characters = 0;
    void set(int line, const QString &name, const Value &v, bool constant = false) {
        if (constants.contains(name))
            fail(line, "不能更改常量 " + name);
        if (items.size() >= maxNames && !items.contains(name))
            fail(line, "变量过多");
        auto size = [](const Value &x) {
            return text(x) ? x.toString().size() : 0;
        };
        characters += size(v) - size(items.value(name));
        if (characters > 8 * maxText)
            fail(line, "变量超过容量限制");
        items.insert(name, v);
        if (constant)
            constants.insert(name);
    }
};
struct Session {
    Variables globals;
    QMap<QString, Code> functions;
    Code last;
    bool explicitNames = false;
    void install(const Code &code) {
        for (auto it = code->functions.cbegin(); it != code->functions.cend(); ++it)
            functions.insert(it.key(), code);
        if (functions.size() > maxNames)
            fail(1, "保留的函数过多");
        // A single function can retain its entire defining syntax tree.
        QSet<const Program *> retained;
        int nodes = 0, chars = 0;
        auto account = [&](const Code &program) {
            if (retained.contains(program.get()))
                return;
            retained.insert(program.get());
            nodes += program->nodes.size();
            chars += program->chars;
            if (nodes > maxTokens * 4 || chars > maxText * 4)
                fail(1, "脚本累计容量超限，请先清除");
        };
        account(code);
        for (auto &fn : functions)
            account(fn);
        last = code;
        explicitNames |= code->explicitNames;
    }
};
struct Frame {
    enum Flow { Normal, Return, Exit, Break, Continue };
    const Program &code;
    Variables *locals = nullptr;
    Flow flow = Normal;
    Value returned;
    explicit Frame(const Program &program, Variables *scope = nullptr) : code(program), locals(scope) {}
};
class Evaluator final : public Scalars {
    Session &session;
    int depth = 0;
    Variables &target(Frame &frame, const QString &name) {
        if (frame.locals && frame.locals->items.contains(name))
            return *frame.locals;
        if (!session.globals.items.contains(name) && vb) {
            if (session.explicitNames)
                error("变量未声明 " + name);
            if (frame.locals)
                return *frame.locals;
        }
        return session.globals;
    }
    Value variable(Frame &frame, const QString &name) {
        if (frame.locals && frame.locals->items.contains(name))
            return frame.locals->items.value(name);
        if (session.globals.items.contains(name))
            return session.globals.items.value(name);
        if (vb) {
            if (name == "vbcrlf" || name == "vbnewline")
                return "\r\n";
            if (name == "vbcr")
                return "\r";
            if (name == "vblf")
                return "\n";
            if (name == "vbtab")
                return "\t";
            if (name == "vbnullstring")
                return "";
            if (session.functions.contains(name))
                return call(name, {});
            if (!session.explicitNames)
                return {};
        } else {
            if (name == "NaN")
                return qQNaN();
            if (name == "Infinity")
                return qInf();
        }
        error("变量未定义 " + name);
    }
    Value call(const QString &name, const Args &args) {
        auto code = session.functions.value(name);
        if (!code)
            return vb ? vbBuiltin(name, args) : jsBuiltin(name, args);
        auto f = code->functions.value(name);
        if (vb && f.params.size() != args.size())
            error("函数参数数量不匹配 " + name);
        Variables local;
        if (vb && !f.sub)
            local.set(line, name, {});
        for (int i = 0; i < f.params.size(); ++i)
            local.set(line, f.params[i], args.value(i));
        Frame frame(*code, &local);
        eval(frame, f.body);
        if (vb)
            return f.sub ? Value{} : local.items.value(name);
        return frame.returned;
    }
    Value invoke(Frame &frame, const Node &n) {
        Args args;
        bool direct = n.op == Op::Call, isMath = false, fromChar = false;
        Value receiver;
        if (!direct) {
            auto &base = frame.code.nodes.at(n.args.first());
            if (base.op == Op::Variable && base.name == "Math")
                isMath = true;
            else if (base.op == Op::Variable && base.name == "String" && n.name == "fromCharCode")
                fromChar = true;
            else
                receiver = eval(frame, n.args.first());
            if (n.op == Op::Property) {
                if (isMath)
                    return mathConstant(n.name);
                if (n.name == "length" && text(receiver))
                    return double(receiver.toString().size());
                error("不支持此属性 " + n.name);
            }
        }
        for (int i = direct ? 0 : 1; i < n.args.size(); ++i)
            args.append(eval(frame, n.args.at(i)));
        if (direct)
            return call(n.name, args);
        if (isMath)
            return math(n.name, args);
        if (fromChar) {
            QString s;
            for (auto &v : args)
                s += QChar(ushort(bits(number(v))));
            return s;
        }
        return method(receiver, n.name, args);
    }
    Value assign(Frame &frame, const Node &n) {
        auto op = n.literal.toString();
        Value old, value;
        if (op != "=")
            old = variable(frame, n.name);
        if (op == "++" || op == "--")
            value = number(old) + (op == "++" ? 1. : -1.);
        else {
            value = eval(frame, n.args.first());
            if (op != "=")
                value = binary(op.left(1), old, value);
        }
        target(frame, n.name).set(line, n.name, value);
        return n.op == Op::Postfix ? Value(number(old)) : value;
    }
    void loop(Frame &frame, const Node &n) {
        int test = n.args[0], body = n.args[1], inc = -1;
        double stop = 0, step = 0;
        if (n.op == Op::For || n.op == Op::Count) {
            auto start = eval(frame, n.args[0]);
            body = n.args[3];
            if (n.op == Op::For) {
                test = n.args[1];
                inc = n.args[2];
            } else {
                stop = number(eval(frame, n.args[1]));
                step = n.args[2] < 0 ? 1. : number(eval(frame, n.args[2]));
                target(frame, n.name).set(line, n.name, number(start));
            }
        }
        bool first = true;
        while (true) {
            budget.tick(line);
            if (n.op == Op::Count) {
                auto i = number(variable(frame, n.name));
                if (step < 0 ? i < stop : i > stop)
                    return;
            } else if (test >= 0 && (!first || n.op != Op::Do)) {
                bool yes = truth(eval(frame, test));
                if (yes == (n.name == "until"))
                    return;
            }
            first = false;
            eval(frame, body);
            if (frame.flow == Frame::Return || frame.flow == Frame::Exit)
                return;
            bool stopLoop = frame.flow == Frame::Break;
            frame.flow = Frame::Normal;
            if (stopLoop)
                return;
            if (n.op == Op::Count) {
                auto next = number(variable(frame, n.name)) + step;
                target(frame, n.name).set(line, n.name, next);
            } else if (inc >= 0)
                eval(frame, inc);
        }
    }
    Value eval(Frame &frame, int id) {
        if (id < 0)
            return {};
        auto &n = frame.code.nodes.at(id);
        Depth guard(depth, n.line);
        QScopedValueRollback<int> location(line, n.line);
        budget.tick(line);
        auto arg = [&](int i) {
            return eval(frame, n.args.at(i));
        };
        switch (n.op) {
            case Op::Literal:
                return n.literal;
            case Op::Variable:
                return variable(frame, n.name);
            case Op::Unary:
                if (n.name == "typeof") {
                    auto &x = frame.code.nodes.at(n.args.first());
                    if (x.op == Op::Variable && !(frame.locals && frame.locals->items.contains(x.name)) &&
                        !session.globals.items.contains(x.name)) {
                        if (session.functions.contains(x.name))
                            return "function";
                        if (x.name != "NaN" && x.name != "Infinity")
                            return "undefined";
                    }
                }
                return unary(n.name, arg(0));
            case Op::Binary: {
                auto left = arg(0);
                if (n.name == "&&")
                    return truth(left) ? arg(1) : left;
                if (n.name == "||")
                    return truth(left) ? left : arg(1);
                return binary(n.name, left, arg(1));
            }
            case Op::Ternary:
            case Op::If:
                return truth(arg(0)) ? arg(1) : arg(2);
            case Op::Property:
            case Op::Call:
            case Op::Method:
                return invoke(frame, n);
            case Op::Assign:
            case Op::Postfix:
                return assign(frame, n);
            case Op::Declare:
            case Op::Const: {
                auto &vars = frame.locals ? *frame.locals : session.globals;
                if (n.args.first() >= 0 || !vars.items.contains(n.name))
                    vars.set(line, n.name, arg(0), n.op == Op::Const);
                break;
            }
            case Op::Block:
                for (auto child : n.args) {
                    eval(frame, child);
                    if (frame.flow != Frame::Normal)
                        break;
                }
                break;
            case Op::While:
            case Op::Do:
            case Op::For:
            case Op::Count:
                loop(frame, n);
                break;
            case Op::Return:
                frame.returned = arg(0);
                frame.flow = Frame::Return;
                break;
            case Op::Break:
                frame.flow = Frame::Break;
                break;
            case Op::Continue:
                frame.flow = Frame::Continue;
                break;
            case Op::Exit:
                frame.flow = Frame::Exit;
                break;
        }
        return {};
    }

public:
    Evaluator(Session &session, Budget &budget, bool vb) : Scalars(budget, vb), session(session) {}
    Value run(const QString &name, const Args &input) {
        if (name.isEmpty() || name.size() > 128)
            error("过程或函数名无效");
        auto key = vb ? name.toCaseFolded() : name;
        if (!session.functions.contains(key))
            error("未定义的过程或函数 " + name);
        // A variadic component with no supplied arguments receives one
        // invalid QVariant for the optional final SDK parameter.
        if (input.size() == 1 && !input.first().isValid() &&
            session.functions.value(key)->functions.value(key).params.isEmpty())
            return call(key, {});
        if (input.size() > maxParameters)
            error("参数过多");
        Args args;
        for (auto &item : input) {
            switch (item.userType()) {
                case QMetaType::UnknownType:
                case QMetaType::Bool:
                    args << item;
                    break;
                case QMetaType::QString:
                    args << checked(item.toString());
                    break;
                case QMetaType::Int:
                case QMetaType::UInt:
                case QMetaType::LongLong:
                case QMetaType::ULongLong:
                case QMetaType::Double:
                case QMetaType::Float:
                case QMetaType::UChar:
                case QMetaType::Short:
                    args << item.toDouble();
                    break;
                default:
                    error("脚本参数仅支持数值、逻辑和文本");
            }
        }
        return call(key, args);
    }
    Value execute(const QString &source, bool single) {
        auto code = source.isEmpty() && !single ? session.last : Parser(source, vb, budget).parse(single);
        if (!code)
            return {};
        if (!single)
            session.install(code);
        Frame frame(*code);
        return eval(frame, code->main);
    }
};
constexpr auto success = "Error: , ; in line 0";
class Component final : public QWidget {
    Session session;

public:
    QString language = "JScript", error = success;
    int timeout = -1;
    Component(const QJsonObject &settings, QWidget *parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setLanguage(settings["语言"].toString("JScript"));
        timeout = qMax(-1, settings["超时"].toInt(-1));
    }
    void setLanguage(const QString &value) {
        QString name = value.trimmed();
        if (name.compare("VBScript", Qt::CaseInsensitive) == 0)
            name = "VBScript";
        else if (name.compare("JScript", Qt::CaseInsensitive) == 0 ||
                 name.compare("JavaScript", Qt::CaseInsensitive) == 0)
            name = "JScript";
        if (name != language) {
            session = {};
            language = name.left(128);
        }
        error = language == "JScript" || language == "VBScript" ? success : "仅支持 JScript 与 VBScript";
    }
    Value command(int op, const Args &args) {
        error = success;
        if (op == 2) {
            session = {};
            return {};
        }
        try {
            if (language != "JScript" && language != "VBScript")
                fail(1, "仅支持 JScript 与 VBScript");
            Budget budget(timeout);
            // Copy-on-write state. A failed parse, exception or interrupted
            // loop never leaves a half-updated global scope or syntax tree.
            Session work = session;
            Evaluator evaluator(work, budget, language == "VBScript");
            auto source = args.value(0).toString();
            Value value;
            switch (op) {
                case 0:
                    value = evaluator.execute(source, false);
                    break;
                case 1:
                    value = evaluator.execute(source, true);
                    break;
                case 3:
                    if (args.size() > maxParameters + 1)
                        fail(1, "参数过多");
                    value = evaluator.run(source, args.mid(1));
                    break;
                default:
                    fail(1, "未知脚本命令");
            }
            budget.tick(1);
            session = std::move(work);
            return op == 0 ? Value(true) : Value(result(value));
        } catch (const Failure &problem) {
            error =
                "Error: " + language + ", " + problem.reason + "; in line " + QString::number(problem.line);
            return op == 0 ? Value(false) : Value(QString{});
        }
    }
};
} // namespace script

QWidget *makeScript(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind != "脚本组件")
        return nullptr;
    return new script::Component(settings, parent);
}
bool bindScript(QObject *, const QString &, EventHandler) {
    return false;
}
std::optional<QString> readScript(QObject *object, const QString &key) {
    if (auto c = dynamic_cast<script::Component *>(object)) {
        if (key == "语言")
            return c->language;
        if (key == "超时")
            return QString::number(c->timeout);
        if (key == "错误信息")
            return c->error;
    }
    return {};
}
bool writeScript(QObject *object, const QString &key, const QString &value) {
    auto c = dynamic_cast<script::Component *>(object);
    if (!c)
        return false;
    if (key == "语言")
        c->setLanguage(value);
    else if (key == "超时")
        c->timeout = qMax(-1, value.toInt());
    else
        return false;
    return true;
}
std::optional<QVariant> scriptCommand(QObject *object, int op, const QVariantList &args) {
    if (op >= 0 && op <= 3)
        if (auto c = dynamic_cast<script::Component *>(object))
            return c->command(op, args);
    return {};
}
} // namespace e::rt
