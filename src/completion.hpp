#pragma once
#include "syntax.hpp"
#include "preprocessor.hpp"

namespace e::ide {
struct EditorSettings {
    enum Input { Pinyin, DoublePinyin, English };
    Input mode = Pinyin;
    bool classicShortcuts = true;
    bool southern = true, automatic = true, syntax = true;
    bool lineNumbers = true, flowLines = true, argumentLines = true, argumentNames = true;
    int lineGap = 4, clipboardLimit = 6;
    QStringList phrases;
    static QStringList parsePhrases(const Str &text);
    static QStringList defaultPhrases();
    static EditorSettings load();
    void save() const;
};
struct Symbol {
    Str name, category, type, owner, scope, unit, file, help, initials, english, qualifiedOwner, library;
    Str sourceProject, sourceName, nativeName, currentHelp;
    int line = 0;
    bool callable = false, visible = true, variadic = false, imported = false;
    QStringList args, notes;
    Str modifiers;
    QStringList paramDeclarations;
    QMap<int, Str> defaults;
    std::optional<Library::Signature::Abi> abi;
    static Symbol command(const Library &library, int id, const Str &owner = {});
    static Symbol record(const Library &library, int id);
    static Symbol field(const Library &library, int id, int index);
    static Symbol constant(const Library &library, int index);
    bool isFinal() const;
    Str parameter(int index) const;
    Str parameterHelp(int index) const;
    Str description() const;
};
struct Suggestions {
    QVector<Symbol> entries;
    Str prefix, signature, parameterHelp;
    int start = 0, end = 0;
    bool directive = false, member = false;
};
class CompletionIndex {
    QVector<Symbol> sdk, forms, available;
    QHash<Str, QVector<int>> byOwner;
    struct Source {
        QVector<Symbol> items;
        QVector<int> unscoped, hierarchy, boundaries;
        QHash<Str, QVector<int>> locals, members;
        explicit Source(QVector<Symbol> symbols = {});
    };
    QMap<Str, Source> sources;
    class Query;
    Json definitions;
    QMap<Str, QSet<int>> inactive;
    QMap<Str, QVector<MacroChange>> macroChanges;
    QMap<Str, Symbol> macros(const Str &file, int line) const;
    QMap<Str, Str> windowUnits;
    QSet<Str> windowTypes, libraryCommands;
    QMap<int, Symbol> operators;
    static QVector<Symbol> parse(const Str &file, const Str &text);

public:
    EditorSettings settings;
    MacroTarget target = MacroTarget::host();
    void reset(const Project &p, const QVector<Library> &libs, bool external = false);
    CompletionIndex forLibrary(const Str &file, const Str &source) const;
    bool update(const Str &file, const Str &text);
    bool excluded(const Str &file, int line) const {
        auto it = inactive.constFind(file);
        return it != inactive.cend() && it->contains(line);
    }
    bool conditional(const Str &file) const { return inactive.contains(file); }
    QVector<Symbol> fileSymbols(const Str &file) const { return sources.value(file).items; }
    QVector<Symbol> classDeclarations() const;
    void updateForms(const Project &p);
    QVector<Symbol> addModule(const Project &p, const Str &module, bool savedInterface = false);
    Suggestions lookup(const Str &file, int line, const Str &text, int column, bool force = false,
                       bool definition = false, bool exact = false) const;
    std::optional<Symbol> resolve(const Str &file, int line, const Str &text, int end,
                                  bool call = false) const;
    Symbol operation(int command) const { return operators.value(command); }
    bool isCommand(const Str &name) const { return libraryCommands.contains(name.toCaseFolded()); }
    static Str initials(const Str &name);
};
} // namespace e::ide
