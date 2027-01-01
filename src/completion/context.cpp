#include "libs/pinyin.hpp"
#include "query.hpp"
namespace e::ide {
using namespace completion;
using K = TokenKind;
bool CompletionIndex::Query::completePreprocessor(const Str &first) {
    auto fileMacros = index.macros(file, line);
    auto head = Lexer(first).next();
    int start = column, end = column;
    auto letter = [](QChar c) {
        return c.isLetterOrNumber() || c == '_';
    };
    while (start > 0 && letter(text[start - 1]))
        --start;
    while (end < text.size() && letter(text[end]))
        ++end;
    auto prefix = text.mid(start, (definition ? end : column) - start);
    auto leading = text.left(start).trimmed();
    bool keyword = leading == "#" || leading == "＃";
    if (keyword && !prefix.isEmpty() && !definition) {
        for (auto it = preprocessorKeywords().cbegin(); it != preprocessorKeywords().cend(); ++it) {
            if (!it.key().startsWith(prefix, Qt::CaseInsensitive))
                continue;
            auto s = make(it.key(), "预处理指令");
            s.help = "#" + it.value();
            if (s.name == prefix)
                out.entries.prepend(s);
            else
                out.entries << s;
        }
    } else if (!keyword && head.kind == K::Preprocessor) {
        // Space accepts the first suggestion in the classic editor. A
        // delimiter in a complete condition must stay a delimiter.
        if (!force && !definition && !exact && prefix.isEmpty())
            return true;
        for (const auto &token : Lexer(text).all()) {
            if (token.offset >= column)
                break;
            if (token.kind == K::Comment || token.kind == K::Invalid ||
                (token.kind == K::Text && column < token.offset + token.length))
                return true;
        }
        if (head.spelling == "#if" || head.spelling == "#elif" || head.spelling == "#ifdef" ||
            head.spelling == "#ifndef" || head.spelling == "#undef") {
            auto active = index.target.builtins();
            auto names = builtinMacros().values();
            names.sort();
            for (auto &name : names) {
                if ((name == "defined" || name == "已定义" || name == "是否定义") &&
                    head.spelling != "#if" && head.spelling != "#elif")
                    continue;
                auto s = make(name, "预定义宏");
                s.help = active.contains(name) ? "本机定义为 " + active[name] : "本机未定义";
                if (name == "defined" || name == "已定义" || name == "是否定义")
                    s.help = "判断括号内的宏是否已定义";
                fileMacros[name] = s;
            }
            if (!force && !exact && !definition && fileMacros.contains(prefix))
                return true;
            for (const auto &s : fileMacros) {
                if (!s.name.startsWith(prefix, Qt::CaseInsensitive))
                    continue;
                if (s.name == prefix)
                    out.entries.prepend(s);
                else if (!definition && !exact)
                    out.entries << s;
            }
        }
        if (out.entries.isEmpty())
            return true;
    }
    if (!out.entries.isEmpty()) {
        out.start = start;
        out.end = end;
        out.prefix = prefix;
        return true;
    }
    return false;
}

bool CompletionIndex::Query::completeLibrary(const Str &first) {
    if (!first.startsWith(".支持库") && !first.startsWith("．支持库"))
        return false;
    int start = text.indexOf("支持库") + 3;
    if (start >= text.size() || !text.at(start).isSpace())
        return false;
    while (start < text.size() && text.at(start).isSpace())
        ++start;
    if (column < start)
        return false;
    int end = start;
    while (end < text.size() && !text.at(end).isSpace() && !Str("'＇,，").contains(text.at(end)))
        ++end;
    if (column > end)
        return true;
    out.start = start;
    out.end = end;
    out.prefix = text.mid(start, column - start);
    const auto code = out.prefix.toCaseFolded();
    for (const auto &entry : index.available)
        if (entry.name.startsWith(code, Qt::CaseInsensitive) || entry.initials.startsWith(code) ||
            entry.help.contains(code, Qt::CaseInsensitive) || pinyin::completion(code, entry.help))
            out.entries << entry;
    return true;
}

bool CompletionIndex::Query::readTokens() {
    const auto tokens = Lexer(text).all();
    for (int i = 0; i < tokens.size(); ++i) {
        const auto &t = tokens[i];
        if (t.kind == K::End || t.offset > column)
            break;
        int last = t.offset + t.length;
        if ((t.kind == K::Comment || t.kind == K::Invalid) && column > t.offset)
            return false;
        if ((t.kind == K::Text || t.kind == K::Date) && column > t.offset && column < last)
            return false;
        if (t.trivia())
            continue;
        if ((t.kind == K::Identifier || t.kind == K::Directive || t.kind == K::Boolean) && column <= last &&
            (definition || column > t.offset)) {
            out.directive = t.kind == K::Directive;
            out.start = t.offset + int(out.directive);
            out.end = last;
            out.prefix = text.mid(out.start, (definition ? last : column) - out.start);
            int next = i + 1;
            while (next < tokens.size() && tokens[next].kind == K::Space)
                ++next;
            explicitCall = next < tokens.size() && tokens[next].kind == K::LeftParen;
            break;
        }
        if (t.offset >= column)
            break;
        before << t;
    }
    if (definition && out.prefix.isEmpty())
        return false;
    if (before.size() == 1 && before.front().kind == K::Dot) {
        out.directive = true;
        before.clear();
    }
    auto previous = before.isEmpty() ? K::End : before.last().kind;
    member = out.member = previous == K::Dot;
    constant = previous == K::Hash;
    pointer = previous == K::Ampersand;
    return true;
}
bool CompletionIndex::Query::insideClass() const {
    bool result = false;
    if (current)
        for (int id : current->boundaries) {
            auto &entry = current->items.at(id);
            if (entry.line > line)
                break;
            if (!entry.callable)
                result = entry.category == "类";
        }
    return result;
}
bool CompletionIndex::Query::completeDeclaration() {
    if (before.isEmpty() || before.first().kind != K::Directive)
        return false;
    const auto tag = before.first().spelling.mid(1);
    if (!declarations.contains(tag))
        return false;
    int commas = 0;
    for (auto &t : before)
        if (t.kind == K::Comma)
            ++commas;
    if (commas == 0 && !definition && tag != "版本") {
        if (out.prefix.isEmpty() && !force)
            return true;
        auto code = out.prefix.toCaseFolded();
        for (const auto &word : index.settings.phrases) {
            auto entry = make(word, "名称词组");
            if (spellingRank(code, entry, exact, index.settings) >= 0)
                out.entries << entry;
        }
        std::stable_sort(out.entries.begin(), out.entries.end(),
                         [](const Symbol &a, const Symbol &b) { return a.name.size() < b.name.size(); });
        return true;
    }
    typed = commas == 1 && typeFields.contains(tag);
    parameterType = typed && tag == "参数";
    baseField = typed && tag == "类";
    if (baseField && before.value(1).kind == K::Identifier)
        declaringClass = before[1].spelling.toCaseFolded();
    if (commas == 2) {
        if (tag == "参数")
            permittedFlags = QStringList{"参考", "可空", "数组", "传址"};
        if (tag == "程序集变量" || tag == "局部变量")
            permittedFlags << "静态";
        if (tag == "成员")
            permittedFlags << "参考";
        if (tag == "子程序" && insideClass())
            permittedFlags << "重写" << "终结";
        if (tag == "类")
            permittedFlags << "终结";
        if (tag == "全局变量" || tag == "常量" || tag == "类" || tag == "子程序")
            permittedFlags << "公开";
    }
    if ((tag == "DLL命令" && commas == 4) || (tag == "外部命令" && commas == 5) ||
        (tag == "数据类型" && commas == 1))
        permittedFlags << "公开";
    if (tag == "外部命令" && commas == 4)
        permittedFlags = QStringList{"Windows", "Linux", "macOS"};
    flags = !permittedFlags.isEmpty();
    if (!typed && !flags && !definition && tag != "常量")
        return true;
    return false;
}
} // namespace e::ide
