#pragma once
#include "common.hpp"
#include <algorithm>

namespace e::ide {
class CompletionIndex::Query {
    const CompletionIndex &index;
    const Str &file, &text;
    const int line, column;
    const bool force, definition, exact;
    const Source *current = nullptr;
    Suggestions out;
    QVector<Token> before;
    bool explicitCall = false, member = false, constant = false, pointer = false;
    bool typed = false, flags = false, baseField = false, parameterType = false;
    Str declaringClass;
    QStringList permittedFlags;
    bool completePreprocessor(const Str &first);
    bool completeLibrary(const Str &first);
    bool readTokens();
    bool completeDeclaration();
    bool insideClass() const;

    Str unit, scope;
    QMap<Str, Str> bases;
    QHash<Str, QSet<Str>> methods;
    QSet<Str> localTypes;
    QStringList inClass;
    void findScope();
    QStringList derive(Str type) const;
    int rank(const Symbol &symbol, const QStringList &chain) const;
    const Symbol *resolve(const Str &name, const QStringList &chain, bool call,
                          bool objectOnly = false) const;
    QStringList receiver(int dot) const;
    Str argumentHelp();
    template <class Visitor> void each(const QStringList &chain, Visitor visit) const;

    struct Match {
        int score;
        Symbol symbol;
    };
    Str expected, prefix;
    QStringList chain;
    QHash<Str, int> matches;
    QVector<Match> sorted;
    bool accepts(const Symbol &symbol) const;
    void collect(const Symbol &symbol);
    void complete();

public:
    Query(const CompletionIndex &index, const Str &file, int line, const Str &text, int column, bool force,
          bool definition, bool exact);
    Suggestions run();
};

template <class Visitor> void CompletionIndex::Query::each(const QStringList &chain, Visitor visit) const {
    auto owners = chain;
    if (!owners.isEmpty() && index.windowTypes.contains(owners.first()) && !owners.contains("窗口"))
        owners << "窗口";
    for (const auto &source : index.sources) {
        const auto emitGroup = [&](const QVector<int> &ids) {
            for (int id : ids)
                visit(source.items.at(id));
        };
        if (owners.isEmpty()) {
            emitGroup(source.unscoped);
            if (&source == current && !scope.isEmpty())
                emitGroup(source.locals.value(scope.toCaseFolded()));
        } else if (owners.size() == 1) {
            emitGroup(source.members.value(owners.first()));
        } else {
            // Keep declaration order for tied matches inherited from different types.
            QVector<int> ids;
            for (const auto &owner : owners)
                ids += source.members.value(owner);
            std::sort(ids.begin(), ids.end());
            emitGroup(ids);
        }
    }
    for (const auto &symbol : index.forms)
        visit(symbol);
    const auto group = [&](const Str &owner) {
        auto it = index.byOwner.constFind(owner);
        if (it != index.byOwner.cend())
            for (auto id : *it)
                visit(index.sdk.at(id));
    };
    if (owners.isEmpty()) {
        group({});
        owners = inClass;
    }
    for (const auto &owner : owners)
        group(owner);
}
} // namespace e::ide
