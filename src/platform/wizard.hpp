#pragma once
#include "../project.hpp"
#include "../syntax.hpp"
#include <QtCore>

namespace e::wizard {
constexpr int maxInput = 64 * 1024 * 1024, maxSource = 16 * 1024 * 1024, maxLines = 200000;
enum Kind {
    Unit = 1,
    Method = 2,
    Global = 4,
    Field = 8,
    Local = 16,
    Parameter = 32,
    Record = 64,
    Member = 128,
    Import = 256,
    Argument = 512,
    Window = 1024,
    Widget = 2048,
    Constant = 4096
};
enum Property {
    Name = 1,
    Note = 2,
    Value = 3,
    Type = 4,
    Array = 5,
    Static = 6,
    ByRef = 7,
    Optional = 8,
    Public = 9,
    Folded = 10,
    LibraryName = 11,
    FunctionName = 12
};
struct Operation {
    int code = 0, kind = 0, property = 0;
    Str target, marker;
    QVariant value;
};
struct Plan {
    Str path, error;
    QVector<Operation> actions;
    qint64 size = 0;
    void add(Operation op);
};
struct Item {
    int kind = 0, start = 0, end = 0;
    Str file, scope, name;
    Str qualified() const { return scope.isEmpty() ? name : scope + "." + name; }
};
Str key(const Str &value);
void checkName(const Str &name);
Str expressionLiteral(const QVariant &value);
Str sourceField(const Str &text);
Str fieldValue(const Str &field);
bool localPath(const Str &input);
void removeFile(Project &p, const Str &group, const Str &name);

// Edits are kept in memory and only the finished project is published.
// No command is evaluated and none of the template's external modules,
// build files, programs or scripts are resolved.
class Template {
    Project &project;
    QMap<Str, QStringList> code;
    QMap<Str, Json> forms;
    QHash<Str, QVariant> variables;
    QSet<Str> removedMarkers;
    QSet<Str> explicitMethods;
    bool legacyOutput;
    QVector<Item> items() const;
    Item find(int kind, const Str &name) const;
    void source(const Operation &op);
    void changeField(const Item &item, int prop, const QVariant &value);
    void statement(const Operation &op);
    void rename(const Item &item, const Str &name);
    void replaceUsages(const Item &item, const Str &name);
    void form(const Operation &op);
    void updateControl(Json &object, const Str &prop, const QVariant &value, bool window);
    void filterForms();
    void filterSource();
    bool condition(Str text) const;
    bool keep(Str &note) const;
    Str substitute(const Str &line) const;
    void information(const Operation &op);
    void module(const Operation &op);
    void checkSize() const;

public:
    Template(Project &p, bool legacy);
    void apply(const QVector<Operation> &edits);
};
} // namespace e::wizard
