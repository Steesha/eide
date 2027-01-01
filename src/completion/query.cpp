#include "libs/pinyin.hpp"
#include "query.hpp"
namespace e::ide {
using namespace completion;
using K = TokenKind;
namespace completion {
// Only a complete spelling may change the source automatically. Prefixes
// and substring matches are useful in the list but require a selection.
int spellingRank(const Str &code, const Symbol &s, bool exact, const EditorSettings &settings) {
    if (code.isEmpty())
        return exact ? -1 : 0;
    auto &name = s.name;
    if (eq(code, name))
        return 0;
    bool latin = code.front().unicode() < 128 ||
                 std::any_of(code.cbegin(), code.cend(), [](QChar c) { return c >= 'a' && c <= 'z'; });
    bool pinyinMode = settings.mode == EditorSettings::Pinyin;
    bool doubleMode = settings.mode == EditorSettings::DoublePinyin;
    // Complete English SDK spellings work in either pinyin mode too.
    // Exact source identifiers above always take precedence.
    if (latin && !s.english.isEmpty() && eq(code, s.english))
        return 1;
    if (latin && pinyinMode && (s.initials == code || pinyin::spelling(code, name)))
        return 1;
    if (latin && doubleMode && pinyin::doubleInput(code, name, settings.southern, false))
        return 1;
    if (latin && pinyinMode && settings.southern && code.size() > 1 && pinyin::spelling(code, name, true))
        return 2;
    if (exact)
        return -1;
    if (name.startsWith(code, Qt::CaseInsensitive))
        return 2;
    if (pinyinMode && (s.initials.startsWith(code) || (latin && pinyin::completion(code, name))))
        return 3;
    if (latin && doubleMode && pinyin::doubleInput(code, name, settings.southern, true))
        return 3;
    if (latin && s.english.startsWith(code, Qt::CaseInsensitive))
        return settings.mode == EditorSettings::English ? 3 : 4;
    if (latin && pinyinMode && settings.southern && pinyin::completion(code, name, true))
        return 4;
    if (name.contains(code, Qt::CaseInsensitive))
        return 4;
    if (pinyinMode && code.size() > 1 && s.initials.contains(code))
        return 5;
    return -1;
}
int priority(const Symbol &s, int spelling, int distance) {
    int score = spelling * 10000 + distance * 100;
    if ((spelling == 1 || spelling == 2) && (s.category == "逻辑值" || s.category == "流程控制"))
        score -= 1000;
    return score;
}
} // namespace completion
CompletionIndex::Query::Query(const CompletionIndex &index, const Str &file, int line, const Str &text,
                              int column, bool force, bool definition, bool exact)
    : index(index), file(file), text(text), line(line), column(qBound(0, column, text.size())),
      force(force), definition(definition), exact(exact) {
    out.start = out.end = this->column;
    const auto it = index.sources.constFind(file);
    if (it != index.sources.cend())
        current = &it.value();
}

Suggestions CompletionIndex::Query::run() {
    const auto first = text.trimmed();
    if ((first.startsWith('#') || first.startsWith("＃")) && completePreprocessor(first))
        return out;
    if (!definition && completeLibrary(first))
        return out;
    if (!readTokens() || completeDeclaration())
        return out;

    findScope();
    expected = argumentHelp();
    if (!force && !member && !constant && !pointer && !out.directive && out.prefix.isEmpty())
        return out;
    if (member) {
        chain = receiver(before.size() - 1);
        if (chain.isEmpty())
            return out;
    }
    prefix = out.prefix.toCaseFolded();
    complete();
    return out;
}

bool CompletionIndex::Query::accepts(const Symbol &s) const {
    if (s.name.isEmpty())
        return false;
    // A variable and a command can have the same spelling on either side
    // of an assignment. Filter before merging names, but keep ordinary
    // value completion and bare identifiers in their lexical scope.
    if (explicitCall && !s.callable)
        return false;
    if (out.directive && s.category != "声明" && s.category != "流程控制")
        return false;
    if (!out.directive && s.category == "声明")
        return false;
    if (!out.directive && s.category == "流程控制" && (!before.isEmpty() || s.name.endsWith("结束")))
        return false;
    if (flags && s.category != "标志" && !definition)
        return false;
    if (typed && s.category != "数据类型" && s.category != "类")
        return false;
    if (baseField &&
        (s.category != "类" || (!definition && (s.isFinal() || derive(s.name).contains(declaringClass)))))
        return false;
    if (!typed && !definition && (s.category == "数据类型" || s.category == "类" || s.category == "程序集"))
        return false;
    if (!out.directive && !typed && !flags && (!definition || constant) &&
        constant != constants.contains(s.category))
        return false;
    if (pointer && (!s.callable || !s.owner.isEmpty()))
        return false;
    return true;
}

void CompletionIndex::Query::collect(const Symbol &s) {
    if (!accepts(s))
        return;
    int distance = rank(s, chain);
    if (distance >= 100)
        return;
    int match = spellingRank(prefix, s, exact || definition, index.settings);
    if (match < 0)
        return;
    auto name = s.name.toCaseFolded();
    int score = priority(s, match, distance);
    if (!expected.isEmpty() && eq(s.type, expected))
        score -= 20;
    if (!prefix.isEmpty())
        score += qMin(50, s.name.size());
    if (member && s.category == "属性")
        score -= 20;
    if (!matches.contains(name)) {
        matches.insert(name, sorted.size());
        sorted.append({score, s});
    } else {
        auto &chosen = sorted[matches[name]];
        // SDK constants prefer the exact spelling, then the last import.
        // Local definitions and built-in constants keep their precedence.
        bool prefer = constant && chosen.score == score && s.category == "常量" &&
                      chosen.symbol.category == "常量" && !s.library.isEmpty() &&
                      !chosen.symbol.library.isEmpty() && !eq(chosen.symbol.library, "krnln") &&
                      (eq(s.library, "krnln") || s.name == out.prefix || chosen.symbol.name != out.prefix);
        if (chosen.score > score || prefer)
            chosen = {score, s};
    }
}

void CompletionIndex::Query::complete() {
    if (!flags && !member && !constant && !pointer && !out.directive && !typed) {
        const auto fileMacros = index.macros(file, line);
        auto it = fileMacros.constFind(out.prefix);
        if (it != fileMacros.cend()) {
            if (force || definition || exact)
                out.entries << it.value();
            return;
        }
        if (!exact && !definition)
            for (const auto &s : fileMacros)
                collect(s);
    }
    if (parameterType && !member && !definition) {
        auto item = make("无参回调", "数据类型");
        item.help = "使用 &子程序名 传入无参数、无返回值的普通子程序。";
        collect(item);
    }
    if (flags && !definition)
        for (auto &name : permittedFlags) {
            auto item = make(name, "标志");
            if (name == "重写") {
                item.english = "override";
                item.help = "要求基类中有同名且签名匹配的方法。";
            }
            if (name == "终结") {
                item.english = "final";
                item.help = "阻止继承此类或继续重写此方法。";
            }
            collect(item);
        }
    else
        each(chain, [this](const Symbol &symbol) { collect(symbol); });
    std::stable_sort(sorted.begin(), sorted.end(), [](auto &x, auto &y) { return x.score < y.score; });
    for (auto &m : sorted) {
        if (!force && sorted.size() == 1 && m.symbol.name == out.prefix && !m.symbol.callable)
            break;
        if (pointer)
            m.symbol.callable = false;
        out.entries << m.symbol;
    }
}

Suggestions CompletionIndex::lookup(const Str &file, int line, const Str &text, int column, bool force,
                                    bool definition, bool exact) const {
    return Query(*this, file, line, text, column, force, definition, exact).run();
}
std::optional<Symbol> CompletionIndex::resolve(const Str &file, int line, const Str &text, int end,
                                               bool call) const {
    if (end <= 0)
        return {};
    auto match = lookup(file, line, text, end, true, false, true);
    for (auto &s : match.entries)
        if (!call || s.callable)
            return s;
    return {};
}
} // namespace e::ide
