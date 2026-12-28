#pragma once
#include "syntax.hpp"

namespace e::ide {
struct Symbol {
    Str name,category,type,owner,scope,unit,file,help,initials;
    int line=0;
    bool callable=false,visible=true,variadic=false;
    QStringList args;
    Str description() const;
};
struct Suggestions {
    QVector<Symbol> entries;
    Str prefix,signature;
    int start=0,end=0;
    bool directive=false;
};
class CompletionIndex {
    QVector<Symbol> sdk,forms,available;
    QMap<Str,QVector<Symbol>> sources;
    QMap<Str,Str> windowUnits;
    QSet<Str> windowTypes,libraryCommands;
    static QVector<Symbol> parse(const Str &file,const Str &text);
public:
    void reset(const Project &p,const QVector<Library> &libs);
    void update(const Str &file,const Str &text);
    void updateForms(const Project &p);
    void addModule(const Project &p,const Str &module);
    Suggestions lookup(const Str &file,int line,const Str &text,int column,bool force=false,bool definition=false) const;
    bool isCommand(const Str &name) const {return libraryCommands.contains(name.toCaseFolded());}
    static Str initials(const Str &name);
};
} // namespace e::ide
