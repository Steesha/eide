#pragma once
#include "bytecode.hpp"

namespace e::legacy {
using namespace wire;
struct State {
    Json layout;
    Symbols names;
    Stats stats;
    LegacyFormat conversion = LegacyFormat::Preserve;
    QSet<Id> moduleInterfaces;
    QMap<Id, QMap<Id, Id>> staticLocals;
    QSet<Str> referencedPlaceholders;
    bool keepPlaceholders = false;
    bool strips(Id n) const { return conversion == LegacyFormat::Module && !moduleInterfaces.contains(n); }
    Id entry = 0;
    Id next = 0x10000;
    Id allocate(int kind) {
        require(next < 0xffffff, "对象编号已用完");
        return (Id(kind) << 24) | ++next;
    }
};
struct ModuleImports {
    struct Pending {
        Str title, path;
        QByteArray stamp;
        QVector<int> units;
        QMap<Str, QVector<int>> declarations;
    };
    QVector<Pending> added;
    QSet<int> stubs;
    // Per table, bind a restored interface row to its original record even
    // when a homonymous local declaration has been deleted or renamed.
    QMap<Str, QMap<int, int>> positions;
    void restore(const Project &p, Source &src);
    void declare(Project &p, Source &src);
    void markDeclarations(Json &layout) const;
    void sections(List &order, const Source &src, const State &st, const List &originalUnits) const;
};
Str declarationTable(const Str &tag);
Str field(const Str &value);
Str unfield(const Str &value);
Str physicalName(const Str &name, Id id);
void readExtended(Json &, const Bytes &, const Project &, const List &);
Bytes writeExtended(const Json &, const Project &, const Bytes &);
void readForms(State &, Project &, Reader &);
void registerForms(State &, Project &);
Bytes writeForms(State &, const Project &);
Str addResource(Project &, const Str &name, const Bytes &data);
} // namespace e::legacy
