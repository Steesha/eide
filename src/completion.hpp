#pragma once
#include "syntax.hpp"

namespace e::ide {
struct EditorSettings {
    enum Input {Pinyin,DoublePinyin,English};
    Input mode=Pinyin;
    bool southern=true,automatic=true,syntax=true;
    bool lineNumbers=true,flowLines=true,argumentLines=true,argumentNames=true;
    int lineGap=4,clipboardLimit=6;
    QStringList phrases;
    static QStringList defaultPhrases();
    static EditorSettings load();
    void save() const;
};
struct Symbol {
    Str name,category,type,owner,scope,unit,file,help,initials,english,qualifiedOwner;
    int line=0;
    bool callable=false,visible=true,variadic=false,imported=false;
    QStringList args,notes;
    QMap<int,Str> defaults;
    Str parameter(int index) const;
    Str description() const;
};
struct Suggestions {
    QVector<Symbol> entries;
    Str prefix,signature,parameterHelp;
    int start=0,end=0;
    bool directive=false,member=false;
};
class CompletionIndex {
    QVector<Symbol> sdk,forms,available;
    QHash<Str,QVector<int>> byOwner;
    QMap<Str,QVector<Symbol>> sources;
    QMap<Str,Str> windowUnits;
    QSet<Str> windowTypes,libraryCommands;
    QMap<int,Symbol> operators;
    static QVector<Symbol> parse(const Str &file,const Str &text);
public:
    EditorSettings settings;
    void reset(const Project &p,const QVector<Library> &libs);
    void update(const Str &file,const Str &text);
    QVector<Symbol> fileSymbols(const Str &file) const {return sources.value(file);}
    void updateForms(const Project &p);
    QVector<Symbol> addModule(const Project &p,const Str &module,bool savedInterface=false);
    Suggestions lookup(const Str &file,int line,const Str &text,int column,bool force=false,
                       bool definition=false,bool exact=false) const;
    std::optional<Symbol> resolve(const Str &file,int line,const Str &text,int end,bool call=false) const;
    Symbol operation(int command) const {return operators.value(command);}
    bool isCommand(const Str &name) const {return libraryCommands.contains(name.toCaseFolded());}
    static Str initials(const Str &name);
};
} // namespace e::ide
