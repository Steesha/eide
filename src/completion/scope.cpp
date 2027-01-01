#include "query.hpp"
namespace e::ide {
using namespace completion;
using K = TokenKind;
void CompletionIndex::Query::findScope() {
    if (current) {
        const auto &markers = current->boundaries;
        const auto end =
            std::upper_bound(markers.cbegin(), markers.cend(), line, [&](int cursorLine, int id) {
                return cursorLine < current->items.at(id).line;
            });
        if (end != markers.cbegin()) {
            const auto &entry = current->items.at(*(end - 1));
            unit = entry.unit;
            if (entry.callable)
                scope = entry.name;
        }
    }
    for (const auto &source : index.sources)
        for (int id : source.hierarchy) {
            const auto &s = source.items.at(id);
            if (s.category == "类" || s.category == "数据类型")
                localTypes.insert(s.name.toCaseFolded());
            if (s.category == "类" && !s.type.isEmpty())
                bases[s.name.toCaseFolded()] = s.type.toCaseFolded();
            if (s.category == "子程序" && !s.owner.isEmpty())
                methods[s.owner.toCaseFolded()].insert(s.name.toCaseFolded());
        }
    for (const auto &name : index.windowUnits)
        bases[name.toCaseFolded()] = "窗口";
    inClass = derive(unit);
}

QStringList CompletionIndex::Query::derive(Str type) const {
    QStringList chain;
    if (type.endsWith("[]"))
        type.chop(2);
    type = type.toCaseFolded();
    while (!type.isEmpty() && !chain.contains(type)) {
        chain << type;
        type = bases.value(type);
    }
    return chain;
}

int CompletionIndex::Query::rank(const Symbol &s, const QStringList &chain) const {
    auto owner = s.owner.toCaseFolded();
    if (!s.qualifiedOwner.isEmpty()) {
        int level = chain.indexOf(s.qualifiedOwner);
        if (level >= 0)
            return level;
        if (localTypes.contains(owner))
            return 100;
    }
    if (s.category == "子程序" && !owner.isEmpty()) {
        // Resolve the nearest override before testing its visibility.
        // Even a distant inherited method precedes a free function.
        const auto &owners = chain.isEmpty() ? inClass : chain;
        int level = owners.indexOf(owner);
        if (level < 0 || (!s.visible && !chain.isEmpty()))
            return 100;
        auto name = s.name.toCaseFolded();
        for (int i = 0; i < level; ++i)
            if (methods.value(owners[i]).contains(name))
                return 100;
        return chain.isEmpty() ? 1 : 0;
    }
    if ((s.category == "类变量" || s.category == "程序集变量") && !owner.isEmpty()) {
        if (chain.isEmpty())
            return eq(s.unit, unit) ? 1 : 100;
        if (chain.first() != owner)
            return 100;
    }
    if (!chain.isEmpty()) {
        if (owner.isEmpty())
            return 100;
        if (!s.visible && !inClass.contains(owner))
            return 100;
        int level = chain.indexOf(owner);
        if (level >= 0)
            return level;
        if (owner == "窗口" && s.callable && index.windowTypes.contains(chain.first()))
            return 20;
        return 100;
    }
    if (!s.scope.isEmpty())
        return s.file == file && eq(s.unit, unit) && eq(s.scope, scope) ? 0 : 100;
    if (!owner.isEmpty()) {
        if (s.category == "组件")
            return eq(s.unit, unit) ? 2 : 100;
        int level = inClass.indexOf(owner);
        if (level < 0)
            return 100;
        return level + 1;
    }
    if (s.category == "类变量" || s.category == "程序集变量")
        return eq(s.unit, unit) ? 1 : 100;
    if (s.category == "窗口" && !s.visible && !eq(s.unit, unit))
        return 100;
    if (s.library.isEmpty() && !unit.isEmpty() && eq(s.unit, unit))
        return 2;
    if (s.library.isEmpty() && s.file == file)
        return 3;
    if (s.library.isEmpty() && !s.file.isEmpty())
        return 4;
    return 5;
}

const Symbol *CompletionIndex::Query::resolve(const Str &name, const QStringList &chain, bool call,
                                              bool objectOnly) const {
    const Symbol *best = nullptr;
    int score = INT_MAX;
    auto code = name.toCaseFolded();
    each(chain, [&](const Symbol &s) {
        if (call && !s.callable)
            return;
        if (objectOnly && (!eq(s.name, name) || !(s.category.endsWith("变量") || s.category == "参数" ||
                                                  s.category == "窗口" || s.category == "组件")))
            return;
        int distance = rank(s, chain);
        if (distance >= 100)
            return;
        int word = spellingRank(code, s, true, index.settings);
        if (word < 0)
            return;
        int candidate = priority(s, word, distance);
        if (candidate < score) {
            score = candidate;
            best = &s;
        }
    });
    return best;
}

// Walk backwards through a receiver, skipping balanced calls and
// subscripts. A name to the right of '.' is resolved only on that type.
QStringList CompletionIndex::Query::receiver(int dot) const {
    if (typed && dot > 0 && before[dot - 1].kind == K::Identifier)
        return QStringList{"." + before[dot - 1].spelling.toCaseFolded()};
    QVector<QPair<Str, bool>> parts;
    for (int i = dot - 1; i >= 0 && parts.size() < 32;) {
        bool call = false;
        while (i >= 0 && (before[i].kind == K::RightParen || before[i].kind == K::RightBracket)) {
            auto end = before[i].kind;
            auto open = end == K::RightParen ? K::LeftParen : K::LeftBracket;
            if (end == K::RightParen)
                call = true;
            int depth = 1;
            while (--i >= 0) {
                if (before[i].kind == end)
                    ++depth;
                if (before[i].kind == open && !--depth)
                    break;
            }
            --i;
        }
        if (i < 0 || before[i].kind != K::Identifier)
            return QStringList{};
        parts.prepend({before[i--].spelling, call});
        if (i < 0 || before[i].kind != K::Dot)
            break;
        --i;
    }
    QStringList chain;
    for (auto &part : parts) {
        bool core = chain.isEmpty() && !part.second && eq(part.first, "krnln");
        auto found = resolve(part.first, chain, part.second, core);
        if (core && !found) {
            chain << ".krnln";
            continue;
        }
        if (!found || found->type.isEmpty())
            return QStringList{};
        auto type = found->type;
        // A field or result can be another type from the same SDK.
        // Resolve it there before considering any caller-visible names.
        auto library = found->library;
        if (library.isEmpty())
            library = found->qualifiedOwner.section('.', 0, -2);
        if (!library.isEmpty()) {
            if (type.endsWith("[]"))
                type.chop(2);
            auto qualified = (library + "." + type).toCaseFolded();
            if (index.byOwner.contains(qualified))
                type = qualified;
        }
        chain = derive(type);
    }
    return chain;
}

Str CompletionIndex::Query::argumentHelp() {
    QVector<QPair<int, int>> calls;
    for (int i = 0; i < before.size(); ++i) {
        auto k = before[i].kind;
        if (k == K::LeftParen || k == K::LeftBracket || k == K::LeftBrace)
            calls.append({i, 0});
        if ((k == K::RightParen || k == K::RightBracket || k == K::RightBrace) && !calls.isEmpty())
            calls.removeLast();
        if (k == K::Comma && !calls.isEmpty())
            ++calls.last().second;
    }
    Str result;
    for (int ix = calls.size() - 1; ix >= 0; --ix) {
        int pos = calls[ix].first;
        if (!pos || before[pos].kind != K::LeftParen)
            continue;
        auto &id = before[pos - 1];
        if (id.kind != K::Identifier && id.kind != K::Directive)
            continue;
        QStringList chain;
        if (pos > 1 && before[pos - 2].kind == K::Dot) {
            chain = receiver(pos - 2);
            if (chain.isEmpty())
                break;
        }
        auto sym = resolve(id.kind == K::Directive ? id.spelling.mid(1) : id.spelling, chain, true);
        if (sym && (!sym->args.isEmpty() || sym->variadic)) {
            int arg = calls[ix].second;
            out.signature = Str("第 %1 个参数    ").arg(arg + 1) +
                            signature(*sym, sym->variadic ? qMin(arg, sym->args.size()) : arg);
            result = sym->parameter(arg).section(' ', 1, 1).remove(']');
            out.parameterHelp = sym->parameterHelp(arg);
        }
        break;
    }
    return result;
}
} // namespace e::ide
