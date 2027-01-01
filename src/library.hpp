#pragma once
#include "base.hpp"

namespace e {
struct Library {
    Str name, guid, caption;
    int major = 0, minor = 0;
    QStringList commands, constants, types, categories, help;
    QVector<int> group;
    struct Signature {
        Str result;
        QStringList args;
        Str english;
        QStringList notes;
        bool variadic = false;
        QMap<int, QJsonValue> defaults;
        // The typed interface is read from the SDK or the native implementation.
        // A project only stores an editing snapshot.
        struct Parameter {
            Id type, flags;
            int initial = 0;
            QVector<Id> acceptedObjects{};
        };
        struct Abi {
            Id result = 0, flags = 0;
            QVector<Parameter> parameters;
        };
        std::optional<Abi> abi;
        Signature() = default;
        Signature(Str result, QStringList args, bool variadic = false)
            : result(std::move(result)), args(std::move(args)), variadic(variadic) {}
    };
    QMap<int, Signature> signatures;
    // SDK aliases follow ordinals, not translated names. The same alias
    // can belong to unrelated component types in the same library.
    QMap<int, Str> typeEnglish, constantEnglish;
    QMap<int, QMap<Str, Str>> memberEnglish;
    QMap<int, Str> nativeSymbols, unavailableCommands, unavailableTypes;
    // Native restrictions apply only to active declarations and calls.
    // A type with a native constructor can require a platform on its own.
    QMap<int, QStringList> commandPlatforms, constantPlatforms, typePlatforms;
    // One-based SDK type ordinal -> trusted, zero-argument native constructor.
    QMap<int, Str> nativeTypes;
    // Only the platform backend can declare object types with a shared ABI.
    QMap<Str, Str> objectFamilies;
    // Plain SDK records have a declared layout, with no native constructor.
    QSet<int> nativeRecords, nativeComponents;
    // Qt controls with an SDK-driven command table and native widget factory.
    QSet<int> widgetTypes;
    // Only trusted compiled control declarations can populate these slots
    // alongside the .ecc commands of a bundled library.
    QSet<int> nativeWidgetCommands;
    // Variadic commands implemented by the compiler for an installed SDK.
    // These ordinals cannot be set by a project or an editing snapshot.
    QSet<int> compilerCommands;
    bool compiledCompanion(int id) const {
        return nativeWidgetCommands.contains(id) || compilerCommands.contains(id);
    }
    // Resolved from an actual source library, never copied from an .elib snapshot.
    struct Implementation {
        Str file;
        int line = 0;
        Str note{};
    };
    QMap<int, Implementation> implementations;
    QMap<Str, Implementation> constantDefinitions;
    QMap<int, Implementation> recordDefinitions;
    QMap<int, QMap<Str, Implementation>> memberDefinitions;
    // Set only by the .ecc support library loader. Imported FNEs and editing
    // snapshots cannot supply native entry points or link options.
    Str sourceProject;
    Str sourceModule;              // Compatibility names share initialization and exported symbols.
    QMap<Str, int> sourceCommands; // Internal .ecc procedure -> public ordinal.
    QMap<int, int> sourceOwners;   // Public method ordinal -> one-based receiver type.
    QSet<Str> extensionCommands;
    QMap<int, QSet<Str>> writableProperties;
    QMap<Str, QJsonValue> constantValues;
    QMap<int, QMap<Str, int>> enums;
    // .e stores one-based entry ordinals, not the enum's numeric values.
    QMap<int, QStringList> enumOrder;
    struct Translation {
        Str name, owner, help;
    };
    QVector<Translation> completions;
    Str interfaceData;
    QMap<int, QStringList> props, propTypes, events;
    QMap<int, QMap<Str, Signature>> eventSignatures;
    QMap<int, QVector<int>> members;
    struct CommandGroup {
        Str name;
        QVector<int> ordinals;
    };
    QVector<CommandGroup> commandGroups() const;
    static const QStringList &commonEvents();
    static Str primaryEvent(const Str &type);
    Signature eventSignature(int type, const Str &name) const;
    int eventIndex(int type, const Str &name) const;
    QStringList eventNames(int type) const;
    Json references(const QSet<Str> &used) const;
    void applyReferences(const Json &reference);
    Str property(int type, int index) const;
    static Library fromFile(const Str &path);
    static Library load(const Str &folder, const Str &name, const Str &guid = {});
};
// Template transformations run in user programs too. Restrict those reads
// to compiled-in interfaces, even when the developer kit is installed.
class LocalCatalogScope {
public:
    LocalCatalogScope();
    ~LocalCatalogScope();
    LocalCatalogScope(const LocalCatalogScope &) = delete;
    LocalCatalogScope &operator=(const LocalCatalogScope &) = delete;
};
Library nativeLibrary(const Str &name, const Str &guid = {});
QStringList nativeLibraryNames();
const QSet<Str> &nativeWidgets();
void coreSymbols(Library &lib);
const QMap<Str, double> &coreNumbers();
Str libraryPath(const Str &input = {});
} // namespace e
