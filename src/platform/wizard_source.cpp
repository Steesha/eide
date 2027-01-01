#include "wizard.hpp"
#include "../legacy.hpp"
#include "../libs/dates.hpp"
#include <cmath>

namespace e::wizard {
Str key(const Str &value) {
    return value.trimmed().toCaseFolded();
}
void checkName(const Str &value) {
    static const QRegularExpression identifier(R"(^[\p{L}_][\p{L}\p{N}_]*$)");
    require(value.size() <= 255 && identifier.match(value).hasMatch(), "程序项名称无效 " + value.left(80));
}
Str sourceField(const Str &v) {
    return legacy::field(v);
}
Str fieldValue(const Str &v) {
    return legacy::unfield(v);
}
Str expressionLiteral(const QVariant &value) {
    switch (value.type()) {
        case QVariant::String:
            require(!value.toString().contains(QChar::Null), "模板变量不能包含空字符");
            return quote(value.toString());
        case QVariant::ByteArray: {
            auto bytes = value.toByteArray();
            require(bytes.size() <= 1024 * 1024, "字节集参数过大，请改用资源");
            QStringList numbers;
            for (auto b : bytes)
                numbers << QString::number(uchar(b));
            return "{" + numbers.join(", ") + "}";
        }
        case QVariant::DateTime:
            require(value.toDateTime().isValid(), "无效模板日期");
            return "[" + rt::dateText(value.toDateTime()) + "]";
        case QVariant::Bool:
            return value.toBool() ? "真" : "假";
        default: {
            bool valid = false;
            auto n = value.toDouble(&valid);
            require(valid && std::isfinite(n), "模板变量需要有效的系统基本类型值");
            return value.type() == QVariant::Double ? Str::number(n, 'g', 15) : value.toString();
        }
    }
}

namespace {
int kindOf(const Str &tag, bool inDll = false) {
    static const QHash<Str, int> tags{{"程序集", Unit},     {"类", Unit},          {"子程序", Method},
                                      {"全局变量", Global}, {"程序集变量", Field}, {"类变量", Field},
                                      {"局部变量", Local},  {"参数", Parameter},   {"数据类型", Record},
                                      {"成员", Member},     {"DLL命令", Import},   {"常量", Constant},
                                      {"图片", Constant},   {"声音", Constant}};
    return inDll && tag == "参数" ? Argument : tags.value(tag);
}
int noteIndex(int kind) {
    switch (kind) {
        case Unit:
        case Method:
        case Constant:
        case Parameter:
        case Argument:
            return 3;
        case Record:
            return 2;
        case Import:
            return 5;
        default:
            return 4;
    }
}
Str indentation(const Str &raw) {
    int start = 0;
    while (start < raw.size() && raw.at(start).isSpace())
        ++start;
    return raw.left(start);
}
Str comment(const Str &raw, const Line &line, Str note) {
    auto text = indentation(raw) + line.text;
    if (!note.isEmpty())
        text += (line.text.isEmpty() ? "' " : "  ' ") + note;
    return text;
}
Str rewrite(const Str &raw, const Line &line, QStringList fields) {
    auto suffix = line.comment.isEmpty() ? Str() : "  ' " + line.comment;
    return indentation(raw) + declaration(line.directive, std::move(fields)) + suffix;
}
void update(QStringList &list, int index, const Str &value) {
    while (list.size() <= index)
        list << Str{};
    list[index] = value;
}
int boolIndex(int kind, int option) {
    switch (option) {
        case Public:
            if (kind == Record)
                return 1;
            if (kind == Import)
                return 4;
            if (kind == Global || kind == Unit || kind == Method || kind == Constant)
                return 2;
            break;
        case ByRef:
            if (kind == Parameter || kind == Member || kind == Argument)
                return 2;
            break;
        case Optional:
            if (kind == Parameter || kind == Argument)
                return 2;
            break;
        case Static:
            if (kind == Local || kind == Field)
                return 2;
            break;
        case Array:
            if (kind == Parameter || kind == Argument)
                return 2;
            break;
    }
    return -1;
}
// Whole-procedure folding is stored on the method record. A collapsed
// statement block has its own line attributes and must remain untouched.
void updateLayout(Project &project, const Item &item, int property, const QVariant &value) {
    if (item.kind != Unit && item.kind != Method)
        return;
    auto layout = project.index.value("原格式").toObject();
    auto units = layout.value("程序集").toArray();
    auto locate = [](const List &rows, const Str &name, const QSet<int> &reserved) {
        auto requested = key(name);
        for (int i = 0; i < rows.size(); ++i)
            if (!reserved.contains(i) && key(rows.at(i).toObject().value("名称").toString()) == requested)
                return i;
        return -1;
    };
    // An imported interface can use the same unit name as editable code.
    QSet<int> imported;
    for (auto ref : project.index.value("模块").toArray())
        for (auto row : ref.toObject().value("接口").toObject().value("程序集").toArray())
            imported.insert(row.toArray().at(0).toInt(-1));
    const auto unitName = item.kind == Unit ? item.name : item.scope;
    int u = locate(units, unitName, imported);
    bool create = property == Folded && value.toBool();
    if (u < 0 && !create)
        return;
    auto unit = u < 0 ? Json{{"名称", unitName}, {"文件", item.file}} : units.at(u).toObject();
    if (item.kind == Unit)
        unit["名称"] = value.toString();
    else {
        auto methods = unit.value("子程序").toArray();
        int i = locate(methods, item.name, {});
        if (i < 0 && !create)
            return;
        auto method = i < 0 ? Json{{"名称", item.name}} : methods.at(i).toObject();
        if (property == Name)
            method["名称"] = value.toString();
        else {
            constexpr int collapsed = 0x30;
            int flags = method.value("标志").toInt();
            method["标志"] = value.toBool() ? flags | collapsed : flags & ~collapsed;
        }
        if (i < 0)
            methods.append(method);
        else
            methods[i] = method;
        unit["子程序"] = methods;
    }
    if (u < 0)
        units.append(unit);
    else
        units[u] = unit;
    layout["程序集"] = units;
    project.index["原格式"] = layout;
}
Str typeName(const QVariant &value) {
    static const auto names =
        QStringList{"",       "字节型",     "短整数型", "整数型", "长整数型", "小数型", "双精度小数型",
                    "逻辑型", "日期时间型", "文本型",   "字节集"};
    if (value.type() == QVariant::String) {
        auto name = value.toString();
        checkName(name);
        return name == "字节集型" ? "字节集" : name;
    }
    bool ok = false;
    int i = value.toInt(&ok);
    require(ok && i >= 0 && i < names.size(), "数据类型应为程序项数据类型或类型名");
    return names.at(i);
}
bool inScope(const Item &item, const Item &parent) {
    return item.file == parent.file && item.start >= parent.start && item.end <= parent.end;
}
int scopedEnd(const Item &item, const QVector<Item> &list, int count, int &begin) {
    int parent = 0;
    if (item.kind == Local || item.kind == Parameter)
        parent = Method;
    if (item.kind == Field)
        parent = Unit;
    if (item.kind == Argument)
        parent = Import;
    for (const auto &entry : list)
        if (entry.kind == parent && inScope(item, entry)) {
            begin = entry.start;
            return entry.end;
        }
    return count;
}
const QRegularExpression &markerPattern() {
    static const QRegularExpression pattern(R"(\$\s*[(（]\s*(/?)\s*([^()/（）\r\n]+?)\s*(/?)\s*[)）])");
    return pattern;
}
QStringList marks(const Str &comment) {
    QStringList result;
    auto it = markerPattern().globalMatch(comment);
    while (it.hasNext()) {
        auto m = it.next();
        result << m.captured(1) + key(m.captured(2)) + m.captured(3);
    }
    return result;
}
Str cleanMarkers(Str note) {
    return note.remove(markerPattern()).trimmed();
}
struct Range {
    int first = 0, end = 0;
};
void checkBlock(const QStringList &lines, int first, int end, const Str &file) {
    static const QHash<Str, Str> open{{"如果", "如果结束"},         {"如果真", "如果真结束"},
                                      {"判断开始", "判断结束"},     {"判断循环首", "判断循环尾"},
                                      {"循环判断首", "循环判断尾"}, {"计次循环首", "计次循环尾"},
                                      {"变量循环首", "变量循环尾"}};
    QStringList expected;
    for (int i = first; i < end; ++i) {
        auto line = splitLine(lines.at(i), i + 1, file);
        auto tag = line.directive;
        if (tag.isEmpty())
            continue;
        if (kindOf(tag))
            line.error("程序段不能跨越声明");
        if (open.contains(tag))
            expected << open.value(tag);
        else if (open.values().contains(tag)) {
            if (expected.isEmpty() || expected.takeLast() != tag)
                line.error("程序段跨越了分支或循环");
        } else if ((tag == "否则" || tag == "判断" || tag == "默认") && expected.isEmpty())
            line.error("程序段不能跨越分支");
    }
    require(expected.isEmpty(), file + " 中的程序段没有包含完整分支或循环");
}
Range marked(const QStringList &lines, const Item &sub, const Str &name) {
    auto label = key(name);
    require(!label.isEmpty(), "程序段标记不能为空");
    int first = -1, end = -1;
    for (int i = sub.start + 1; i < sub.end; ++i) {
        auto line = splitLine(lines.at(i), i + 1, sub.file);
        if (kindOf(line.directive))
            continue;
        for (auto marker : marks(line.comment)) {
            if (marker == label || marker == label + "/") {
                require(first < 0, "程序段标记重复 " + name);
                first = i;
                if (marker == label)
                    end = i + 1;
            } else if (marker == "/" + label) {
                require(first >= 0 && end < 0, "程序段的结束标记不匹配 " + name);
                end = i + 1;
            }
        }
    }
    require(first >= 0 && end > first, "找不到完整程序段标记 " + name);
    checkBlock(lines, first, end, sub.file);
    return {first, end};
}
} // namespace

QVector<Item> Template::items() const {
    QVector<Item> list;
    for (auto it = code.cbegin(); it != code.cend(); ++it) {
        auto &lines = it.value();
        int unit = -1, method = -1, record = -1, dll = -1;
        auto close = [&](int &index, int row) {
            if (index >= 0)
                list[index].end = row;
            index = -1;
        };
        for (int i = 0; i < lines.size(); ++i) {
            auto raw = lines.at(i).trimmed();
            if (!raw.startsWith('.') && !raw.startsWith("．"))
                continue;
            auto line = splitLine(lines.at(i), i + 1, it.key());
            int kind = kindOf(line.directive, dll >= 0);
            if (!kind)
                continue;
            if (kind != Argument)
                close(dll, i);
            if (kind != Member)
                close(record, i);
            if (kind == Unit || kind == Global || kind == Import || kind == Constant || kind == Record) {
                close(method, i);
                close(unit, i);
            }
            Str scope;
            if (kind == Method || kind == Field) {
                require(unit >= 0, "成员缺少所属程序集");
                scope = list.at(unit).name;
            } else if (kind == Local || kind == Parameter) {
                require(method >= 0, "参数或变量缺少所属子程序");
                scope = list.at(method).qualified();
            } else if (kind == Member || kind == Argument) {
                int parent = kind == Member ? record : dll;
                require(parent >= 0, "成员缺少所属声明");
                scope = list.at(parent).name;
            }
            if (kind == Unit)
                unit = list.size();
            if (kind == Method) {
                close(method, i);
                method = list.size();
            }
            if (kind == Record)
                record = list.size();
            if (kind == Import)
                dll = list.size();
            list.append(Item{kind, i, i + 1, it.key(), scope, line.name()});
        }
        close(unit, lines.size());
        close(method, lines.size());
        close(record, lines.size());
        close(dll, lines.size());
    }
    return list;
}
Item Template::find(int kind, const Str &name) const {
    auto requested = key(name);
    require(!requested.isEmpty(), "程序项名称不能为空");
    Item result;
    for (auto &item : items()) {
        auto n = key(item.qualified());
        if (item.kind != kind || (n != requested && !n.endsWith("." + requested)))
            continue;
        require(!result.kind, "程序项名称不唯一，请指定所属名称 " + name);
        result = item;
    }
    require(result.kind, "找不到程序项 " + name);
    return result;
}
void Template::replaceUsages(const Item &item, const Str &name) {
    auto all = items();
    bool local =
        item.kind == Local || item.kind == Parameter || item.kind == Field || item.kind == Argument;
    bool unique = true;
    Item owner = item;
    for (const auto &candidate : all) {
        if (candidate.kind == item.kind && key(candidate.name) == key(item.name) &&
            candidate.scope != item.scope)
            unique = false;
        if (item.kind == Method && candidate.kind == Unit && inScope(item, candidate))
            owner = candidate;
    }
    if (item.kind == Argument)
        return;
    for (auto it = code.begin(); it != code.end(); ++it) {
        if (local && it.key() != item.file)
            continue;
        int first = 0;
        auto &lines = it.value();
        int last = local ? scopedEnd(item, all, lines.size(), first) : lines.size();
        for (int i = first; i < last; ++i) {
            auto line = splitLine(lines.at(i), i + 1, it.key());
            if (kindOf(line.directive)) {
                if ((item.kind == Record || item.kind == Unit || item.kind == Window) &&
                    line.fields.value(1) == item.name && line.directive != "常量" &&
                    line.directive != "数据类型") {
                    auto fields = line.fields;
                    fields[1] = name;
                    lines[i] = rewrite(lines.at(i), line, fields);
                }
                continue;
            }
            QVector<Token> tokens;
            for (const auto &t : line.tokens)
                if (!t.trivia())
                    tokens << t;
            for (int n = tokens.size() - 1; n >= 0; --n) {
                auto &t = tokens[n];
                if (t.kind != TokenKind::Identifier || key(t.raw) != key(item.name))
                    continue;
                bool qualified = n > 0 && tokens[n - 1].kind == TokenKind::Dot;
                bool constant = n > 0 && tokens[n - 1].kind == TokenKind::Hash;
                if ((item.kind == Constant) != constant)
                    continue;
                // A source file can contain more than one window assembly,
                // especially immediately after copying a form. Unqualified
                // controls in a different assembly have their own identity.
                bool within = it.key() == owner.file && i >= owner.start && i < owner.end;
                if (item.kind == Widget) {
                    if (!qualified && !within)
                        continue;
                    if (qualified && (n < 2 || (key(tokens[n - 2].raw) != key(item.scope) &&
                                                !(within && tokens[n - 2].raw == "本窗口"))))
                        continue;
                }
                if (item.kind == Member && !qualified)
                    continue;
                if (local && qualified)
                    continue;
                if (!unique && !local) {
                    if (qualified && (n < 2 || key(tokens[n - 2].raw) != key(item.scope)))
                        continue;
                    if (!qualified && !within)
                        continue;
                }
                if ((item.kind == Method || item.kind == Import) &&
                    (n + 1 >= tokens.size() || tokens[n + 1].kind != TokenKind::LeftParen) &&
                    (n == 0 || tokens[n - 1].kind != TokenKind::Ampersand))
                    continue;
                lines[i].replace(t.offset, t.length, name);
            }
        }
    }
}
void Template::rename(const Item &item, const Str &name) {
    checkName(name);
    if (item.name == name)
        return;
    for (const auto &candidate : items())
        if (candidate.kind == item.kind && candidate.scope == item.scope &&
            key(candidate.name) == key(name) &&
            (candidate.file != item.file || candidate.start != item.start))
            fail("程序项名称重复 " + name);
    replaceUsages(item, name);
    auto &raw = code[item.file][item.start];
    auto header = splitLine(raw, item.start + 1, item.file);
    auto fields = header.fields;
    update(fields, 0, name);
    raw = rewrite(raw, header, fields);
    updateLayout(project, item, Name, name);
    if (item.kind == Unit)
        for (auto &window : forms)
            if (window.value("程序集") == item.name)
                window["程序集"] = name;
}
void Template::changeField(const Item &item, int prop, const QVariant &value) {
    if (prop == Name) {
        rename(item, value.toString());
        return;
    }
    if (prop == Folded) {
        require(item.kind == Method && value.type() == QVariant::Bool,
                "收缩需要指定子程序和逻辑型的属性值");
        updateLayout(project, item, prop, value);
        return;
    }
    auto &raw = code[item.file][item.start];
    auto header = splitLine(raw, item.start + 1, item.file);
    auto fields = header.fields;
    auto kind = item.kind;
    if (prop == Note)
        update(fields, noteIndex(kind), sourceField(value.toString()));
    else if (prop == Type && kind != Unit && kind != Record && kind != Constant)
        update(fields, 1, typeName(value));
    else if (prop == Value && kind == Constant) {
        if (header.directive == "常量")
            update(fields, 1, expressionLiteral(value));
        else {
            require(value.type() == QVariant::ByteArray, "图片或声音资源需要字节集");
            auto path = fieldValue(fields.value(1));
            require(project.localResources().contains(path), "资源不属于当前模板 " + path);
            project.files[path] = value.toByteArray();
        }
    } else if ((prop == FunctionName || prop == LibraryName) && kind == Import) {
        require(value.type() == QVariant::String, "DLL 声明属性需要文本");
        update(fields, prop == LibraryName ? 2 : 3, quote(value.toString()));
    } else if (prop == Array && (kind == Field || kind == Global || kind == Local || kind == Member)) {
        auto shape = value.toString();
        static const QRegularExpression dimensions("^[0-9]+(,[0-9]+)*$");
        require(shape.isEmpty() || dimensions.match(shape).hasMatch(), "数组维度无效");
        update(fields, 3, shape.isEmpty() ? Str() : "\"" + shape + "\"");
    } else {
        auto index = boolIndex(kind, prop);
        require(index >= 0, "此程序项不支持指定属性 " + item.qualified());
        auto flag =
            QMap<int, Str>{
                {Array, "数组"}, {Static, "静态"}, {Optional, "可空"}, {ByRef, "参考"}, {Public, "公开"}}
                .value(prop);
        auto options = fields.value(index).split(' ', Qt::SkipEmptyParts);
        options.removeAll(flag);
        if (value.toBool())
            options << flag;
        update(fields, index, options.join(' '));
    }
    raw = rewrite(raw, header, fields);
}
void Template::source(const Operation &op) {
    auto item = find(op.kind, op.target);
    if (op.code == 5) {
        changeField(item, op.property, op.value);
        return;
    }
    auto &lines = code[item.file];
    if (op.code == 2) {
        lines.erase(lines.begin() + item.start, lines.begin() + item.end);
        return;
    }
    auto name = op.value.toString();
    checkName(name);
    for (const auto &candidate : items())
        require(candidate.kind != item.kind || key(candidate.name) != key(name) ||
                    candidate.scope != item.scope,
                "程序项名称重复 " + name);
    auto copied = lines.mid(item.start, item.end - item.start);
    auto header = splitLine(copied[0], item.start + 1, item.file);
    auto fields = header.fields;
    update(fields, 0, name);
    if (header.directive == "图片" || header.directive == "声音") {
        auto path = fieldValue(fields.value(1));
        require(project.localResources().contains(path), "资源不属于当前模板");
        auto dest = project.uniquePath("资源", name, "." + QFileInfo(path).suffix());
        project.add("资源", dest, project.files.value(path));
        update(fields, 1, quote(dest));
    }
    copied[0] = rewrite(copied[0], header, fields);
    require(lines.size() + copied.size() <= maxLines, "程序项复制超出容量限制");
    lines = lines.mid(0, item.end) + copied + lines.mid(item.end);
}
void Template::statement(const Operation &op) {
    auto item = find(Method, op.target);
    auto &lines = code[item.file];
    auto source = marked(lines, item, op.marker);
    if (op.code == 3) {
        lines.erase(lines.begin() + source.first, lines.begin() + source.end);
        return;
    }
    if (op.code == 7) {
        auto note = op.value.toString();
        require(!note.contains('\n') && !note.contains('\r') && !note.contains(QChar::Null),
                "语句备注只能包含一行");
        auto &raw = lines[source.first];
        auto line = splitLine(raw, source.first + 1, item.file);
        auto tags = markerPattern().globalMatch(line.comment);
        while (tags.hasNext())
            note += tags.next().captured(0);
        raw = comment(raw, line, note);
        return;
    }
    auto destination = marked(lines, item, op.value.toString());
    require(destination.end <= source.first || destination.first >= source.end, "复制位置与程序段重叠");
    auto copy = lines.mid(source.first, source.end - source.first);
    for (auto &raw : copy) {
        auto line = splitLine(raw, 1, item.file);
        if (line.comment.contains('$'))
            raw = comment(raw, line, cleanMarkers(line.comment));
    }
    require(lines.size() + copy.size() <= maxLines, "程序段复制超出容量限制");
    lines = lines.mid(0, destination.first) + copy + lines.mid(destination.first);
}

namespace {
// A template condition is a small closed expression language, not an E
// program. It has no function calls, file operations or nested expressions.
enum Directive { None, If, Else, End };
struct DirectiveGroup {
    Directive kind = None;
    QStringList conditions;
};
DirectiveGroup takeDirectives(Str &note) {
    static const QRegularExpression pattern(
        R"rx(\$\s*(如果|if\b|否则|else\b|结束|end\b)\s*(?:[(（]((?:"[^"]*"|“[^”]*”|[^()（）"“”])*)[)）])?)rx",
        QRegularExpression::CaseInsensitiveOption);
    DirectiveGroup group;
    auto all = pattern.globalMatch(note);
    while (all.hasNext()) {
        auto match = all.next();
        auto word = key(match.captured(1));
        auto next = (word == "如果" || word == "if") ? If : (word == "否则" || word == "else") ? Else : End;
        auto test = match.captured(2).trimmed();
        bool conditional = match.capturedStart(2) >= 0;
        require(!conditional || !test.isEmpty(), "模板条件不能为空");
        require(!(next == If && !conditional) && !(next == End && conditional), "模板条件格式有误");
        require(group.kind == None || (group.kind == next && conditional && !group.conditions.isEmpty()),
                "一行中只能包含同类模板条件");
        group.kind = next;
        if (conditional)
            group.conditions << test;
    }
    if (group.kind != None)
        note.remove(pattern);
    note = cleanMarkers(note);
    return group;
}
} // namespace
bool Template::condition(Str text) const {
    static const QRegularExpression expression(
        R"(^\s*([!！]?)\s*([\p{L}_][\p{L}\p{N}_]*)\s*(?:(<>|!=|≠|=|＝)\s*(.+?))?\s*$)");
    auto m = expression.match(text);
    require(m.hasMatch(), "无效的模板条件 " + text.left(80));
    auto left = variables.constFind(key(m.captured(2)));
    bool defined = left != variables.constEnd();
    if (m.captured(3).isEmpty())
        return m.captured(1).isEmpty() ? defined : !defined;
    require(m.captured(1).isEmpty(), "模板变量比较不能同时使用存在性判断");
    auto right = m.captured(4);
    QVariant value;
    if (right.startsWith('"') || right.startsWith("“"))
        value = unquote(right);
    else {
        bool numeric = false;
        auto number = right.toDouble(&numeric);
        if (numeric && std::isfinite(number))
            value = number;
        else {
            checkName(right);
            value = variables.value(key(right));
        }
    }
    if (!defined || !value.isValid())
        return false;
    bool equal = left.value() == value;
    return m.captured(3) == "=" || m.captured(3) == "＝" ? equal : !equal;
}
bool Template::keep(Str &note) const {
    if (!note.contains('$'))
        return true;
    for (const auto &marker : marks(note))
        if (removedMarkers.contains(marker))
            return false;
    auto tests = takeDirectives(note);
    require(tests.kind == If || tests.kind == None, "程序项备注只允许 $如果 条件");
    bool included = tests.kind == None;
    for (const auto &test : tests.conditions)
        included |= condition(test);
    return included;
}
Str Template::substitute(const Str &line) const {
    if (!line.contains('$') || variables.isEmpty())
        return line;
    Str result;
    int offset = 0;
    for (const auto &token : Lexer(line).all()) {
        if (token.kind != TokenKind::Text || !token.raw.contains('$'))
            continue;
        auto value = unquote(token.raw);
        auto match = markerPattern().match(value);
        if (!match.hasMatch() || match.capturedLength() != value.size() || !match.captured(1).isEmpty() ||
            !match.captured(3).isEmpty())
            continue;
        auto variable = variables.constFind(key(match.captured(2)));
        if (variable == variables.constEnd())
            continue;
        auto replacement = expressionLiteral(variable.value());
        require(result.size() + replacement.size() <= maxSource, "模板变量展开超出限制");
        result += line.mid(offset, token.offset - offset) + replacement;
        offset = token.offset + token.length;
    }
    return offset ? result + line.mid(offset) : line;
}
void Template::filterSource() {
    QMap<Str, QMap<int, Item>> headers;
    for (const auto &item : items())
        headers[item.file][item.start] = item;
    struct Frame {
        bool parent, taken, finalBranch;
        int first;
    };
    qint64 size = 0;
    for (auto it = code.begin(); it != code.end(); ++it) {
        auto &lines = it.value();
        const auto &decls = headers[it.key()];
        QVector<Frame> stack;
        bool active = true;
        QStringList output;
        auto append = [&](const Str &line) {
            size += line.size() + 1;
            require(size <= maxSource, "模板展开后的源码过大");
            output << line;
        };
        for (int i = 0; i < lines.size(); ++i) {
            auto raw = lines.at(i);
            auto item = decls.constFind(i);
            if (item != decls.constEnd()) {
                require(stack.isEmpty(), it.key() + " 中的模板条件跨越了声明");
                if (raw.contains('$')) {
                    auto line = splitLine(raw, i + 1, it.key());
                    int index = noteIndex(item->kind);
                    auto fields = line.fields;
                    auto note = fieldValue(fields.value(index));
                    if (!keep(note) || !keep(line.comment)) {
                        i = item->end - 1;
                        continue;
                    }
                    update(fields, index, sourceField(note));
                    raw = rewrite(raw, line, fields);
                }
                append(raw);
                continue;
            }
            if (!raw.contains('$')) {
                if (active)
                    append(raw);
                continue;
            }
            auto line = splitLine(raw, i + 1, it.key());
            auto note = line.comment;
            auto group = takeDirectives(note);
            if (group.kind != None) {
                if (!line.directive.isEmpty())
                    line.error("请将模板条件放在单独的备注行或普通语句上");
                bool satisfied = group.conditions.isEmpty();
                for (const auto &test : group.conditions)
                    satisfied |= condition(test);
                if (group.kind == If) {
                    if (stack.size() >= 128)
                        line.error("模板条件嵌套过深");
                    stack.append(Frame{active, satisfied, false, i + 1});
                    active = active && satisfied;
                } else {
                    if (stack.isEmpty())
                        line.error("模板条件缺少对应的 $如果");
                    auto &frame = stack.last();
                    checkBlock(lines, frame.first, i, it.key());
                    if (group.kind == End) {
                        active = frame.parent;
                        stack.removeLast();
                    } else {
                        if (frame.finalBranch)
                            line.error("无条件的 $否则 必须是最后一支");
                        active = frame.parent && !frame.taken && satisfied;
                        frame.taken |= satisfied;
                        frame.finalBranch = group.conditions.isEmpty();
                        frame.first = i + 1;
                    }
                }
            }
            if (!active)
                continue;
            if (line.comment != note) {
                if (line.text.isEmpty() && note.isEmpty())
                    continue;
                raw = comment(raw, line, note);
            }
            append(substitute(raw));
        }
        require(stack.isEmpty(), it.key() + " 中的模板条件缺少 $结束");
        lines = std::move(output);
    }
}
} // namespace e::wizard
