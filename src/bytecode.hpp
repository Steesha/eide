#pragma once
#include "syntax.hpp"
#include "wire.hpp"
#include <QHash>

namespace e {
struct Symbols {
    struct Item {
        Str name;
        Id owner, type;
    };
    QHash<Id, Item> items;
    QMap<QPair<Id, Id>, Item> scoped;
    Item item(Id id) const;
    QMultiHash<Str, Id> lookup;
    QMap<Id, Id> formOfUnit, baseClasses;
    QSet<Id> privateMethods;
    // Old projects sometimes still reference deleted components. The member
    // instruction carries the missing control's type even in stripped modules.
    mutable QMap<Id, Id> missingTypes;
    // Historical names are evidence for individual instructions only.
    // Keep them out of the lookup used for encoding edited source.
    QMap<Id, Str> retiredNames;
    QMap<Id, QVector<bool>> optionalParameters;
    Id retiredTarget(Id id, Id type = 0, Id explicitWindow = 0) const;
    Item retired(Id id, Id type = 0) const;
    Id retiredMember(Id id, Id owner) const;
    QVector<Library> libs;
    mutable QSet<Str> used;
    // For folding source-level macro queries on Win32 export only. An
    // untouched legacy project has no macro context and retains its calls.
    const Project *conditionalProject = nullptr;
    QMap<Id, Str> textConstants;
    Id unit = 0, method = 0;

    Str define(Id id, Str name, Id owner = 0, Id type = 0);
    Id find(const Str &name, Id owner = 0, int category = 0) const;
    Id findInHierarchy(Id owner, const Str &name, int category = 0) const;
    Str name(Id id) const;
    Str type(Id id) const;
    Id findType(const Str &type) const;
    Str property(Id type, Id member) const;
    Id propertyType(Id owner, Id member) const;
    Id findProperty(Id type, const Str &prop) const;
    Str command(int lib, Id index) const;
    bool legacyX86Command(int lib, Id index) const;
    QPair<int, Id> findCommand(const Str &name, Id receiver) const;
    Str constant(int lib, int index) const;
    QPair<int, int> findConstant(const Str &name) const;
};
struct Code {
    Bytes lines, blocks, methods, vars, constants, data;
    struct ModuleRewrite {
        Bytes data;
        const QMap<Id, Id> &variables;
    };
    static Code read(wire::Reader &r);
    Bytes pack() const;
    QVector<Str> decode(const Symbols &, Stats &, List &attributes, QSet<int> &x86Lines,
                        QSet<Str> *outerNames = nullptr, Code *editorMaps = nullptr,
                        ModuleRewrite *rewrite = nullptr) const;
    void prepareModule(const Symbols &, const QMap<Id, Id> &ids);
    void rebuildEditorMaps(const Symbols &symbols);
    static Code encode(const QVector<Line> &lines, const Symbols &, const List &attributes = {});
};
Str literal(wire::Reader &r, int tag);
Bytes encodeLiteral(const Expr &expr);
} // namespace e
