#include "edit_language.hpp"

namespace e::ide {
namespace {
using K = TokenKind;
const QMap<Str, Str> pairs{{"如果", "如果结束"},         {"如果真", "如果真结束"},
                           {"判断开始", "判断结束"},     {"计次循环首", "计次循环尾"},
                           {"变量循环首", "变量循环尾"}, {"作用域", "作用域结束"},
                           {"判断循环首", "判断循环尾"}, {"循环判断首", "循环判断尾"}};
bool isSimple(const Str &name) {
    return name == "作用域" || name == "作用域结束" || name == "否则" || name == "默认" ||
           name == "判断结束" || name == "如果结束" || name == "如果真结束";
}
void fill(Expr &x, const EditLanguage &language, const Str &source, int depth = 0) {
    require(depth < 128, "命令嵌套过深");
    for (auto &part : x.args)
        fill(part, language, source, depth + 1);
    if (x.kind != Expr::Call || !language.index)
        return;
    auto cmd = language.index->resolve(language.file, language.number, source, x.commandEnd, true);
    if (!cmd)
        return;
    while (x.args.size() < cmd->args.size() + 1)
        x.args.append(Expr{});
    for (auto it = cmd->defaults.cbegin(); it != cmd->defaults.cend(); ++it) {
        if (it.key() < 0 || it.key() + 1 >= x.args.size())
            continue;
        auto &arg = x.args[it.key() + 1];
        if (arg.empty())
            arg = expression(*it);
    }
}
} // namespace
Str EditLanguage::closing(const Str &tag) {
    return pairs.value(tag);
}
bool EditLanguage::flow(const Str &tag) {
    return tag == "自动释放" || tag.compare("RAII", Qt::CaseInsensitive) == 0 || pairs.contains(tag) ||
           pairs.values().contains(tag) || tag == "判断" || tag == "否则" || tag == "默认";
}

FormattedLine EditLanguage::format(const Str &input, bool fragment, int precedence) const {
    FormattedLine result{input, {}, {}};
    if (input.trimmed().isEmpty() || !index)
        return result;
    try {
        // Rewrite only complete identifier tokens. The original spelling stays
        // available while resolving a.b.c, nested receivers and array elements.
        auto tokens = Lexer(input).all();
        Str code, comment, indent;
        bool first = true;
        for (int i = 0; i < tokens.size(); ++i) {
            const auto &t = tokens[i];
            if (t.kind == K::End)
                break;
            if (t.kind == K::Preprocessor)
                return result;
            if (t.kind == K::Newline || t.kind == K::Invalid) {
                result.error = "语句未完成，请检查括号或引号。";
                return result;
            }
            if (t.kind == K::Space && first) {
                indent += t.raw;
                continue;
            }
            if (t.kind == K::Comment) {
                comment = t.raw;
                break;
            }
            if (t.kind == K::Identifier || t.kind == K::Directive) {
                int j = i + 1;
                while (j < tokens.size() && tokens[j].kind == K::Space)
                    ++j;
                bool call = j < tokens.size() && tokens[j].kind == K::LeftParen;
                bool directive = t.kind == K::Directive;
                auto name = directive ? t.spelling.mid(1) : t.spelling;
                bool latin = false;
                for (auto ch : name)
                    if (ch.unicode() < 128 && ch.isLetter()) {
                        latin = true;
                        break;
                    }
                if (latin) {
                    auto found = index->resolve(file, number, input, t.offset + t.length, call);
                    if (found)
                        name = found->name;
                }
                if (first && !fragment && flow(name)) {
                    if (!directive && name == "判断")
                        name = "判断开始";
                    result.tag = name;
                    code += ".";
                } else if (directive)
                    return result;
                code += name;
            } else
                code += t.raw;
            first = false;
        }
        if (first || (fragment && !comment.isEmpty()))
            return result;
        code = code.trimmed();
        if (isSimple(result.tag)) {
            if (code != "." + result.tag)
                return result;
        } else {
            Expr root = fragment ? expression(code) : statement(code);
            if (root.kind == Expr::Name || root.kind == Expr::Member) {
                auto command = index->resolve(file, number, code, root.end, true);
                if (command) {
                    code += " ()";
                    root = expression(code);
                }
            }
            fill(root, *this, code);
            code = (result.tag.isEmpty() ? Str{} : Str(".")) + root.format(precedence);
        }
        result.text = (fragment ? Str{} : indent) + code + (comment.isEmpty() ? Str{} : "  " + comment);
    } catch (const Error &e) {
        result.error = e.message;
        result.tag.clear();
    }
    return result;
}

QVector<Argument> EditLanguage::arguments(const Str &text, bool statement) const {
    QVector<Argument> list;
    if (!index || text.isEmpty())
        return list;
    try {
        auto root = statement ? e::statement(text) : expression(text);
        Symbol command;
        int first = 0;
        if (root.kind == Expr::Call) {
            auto s = index->resolve(file, number, text, root.commandEnd, true);
            if (s)
                command = *s;
            else
                command.name = root.text;
            first = 1;
        } else if (root.kind == Expr::Operator) {
            command = index->operation(statement && root.text == "＝" ? 52 : operatorId(root.text));
        } else if (root.kind == Expr::Array) {
            command.name = "数组";
            command.variadic = true;
        } else
            return list;
        int size = root.args.size() - first;
        int count = qMax(size, command.args.size());
        for (int i = 0; i < count; ++i) {
            Argument arg;
            arg.precedence = root.argumentPrecedence(i);
            if (i < size) {
                const auto &value = root.args.at(first + i);
                arg.begin = value.begin;
                arg.end = value.end;
            } else {
                // A short call can omit trailing arguments. Their editable
                // slots remain virtual until the user actually fills one.
                arg.begin = arg.end = root.end - 1;
                arg.prefix = Str(", ").repeated(i - qMax(0, size - 1));
            }
            if (arg.begin < 0 || arg.end < arg.begin || arg.end > text.size())
                return {};
            auto parameter = command.parameter(i);
            arg.name = parameter.section(' ', 0, 0).remove('[').remove(']');
            if (arg.name.isEmpty())
                arg.name = (root.kind == Expr::Array ? "成员" : "参数") + Str::number(i + 1);
            arg.hint = command.name + "    第 " + Str::number(i + 1) + " 个参数    " + parameter;
            auto note = command.parameterHelp(i);
            if (!note.isEmpty())
                arg.hint += "\n" + note;
            if (command.variadic && i >= command.args.size() - 1) {
                arg.minimum = qMax(1, command.args.size());
                arg.separator = root.kind == Expr::Operator ? " " + root.text + " " : Str(", ");
            }
            list.append(arg);
        }
    } catch (const Error &) {
        // Keep the parent editable while the user is midway through a token.
    }
    return list;
}
} // namespace e::ide
