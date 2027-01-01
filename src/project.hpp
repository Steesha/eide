#pragma once

#include <QByteArray>
#include <QDir>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QVector>
#include <stdexcept>
#include <optional>

namespace e {
using Json = QJsonObject;
using List = QJsonArray;
using Bytes = QByteArray;
using Str = QString;
using Id = quint32;

class BuildDirectory : public QTemporaryDir {
public:
    using QTemporaryDir::QTemporaryDir;
    ~BuildDirectory();
};

struct Error : std::runtime_error {
    Str message;
    explicit Error(const Str &s) : std::runtime_error(s.toStdString()), message(s) {}
};
[[noreturn]] inline void fail(const Str &s) {
    throw Error(s);
}
inline void require(bool ok, const Str &s) {
    if (!ok)
        fail(s);
}

Bytes readFile(const Str &path);
void saveFile(const Str &path, const Bytes &bytes);
Str utf8(const Bytes &bytes);
Json json(const Bytes &bytes);
Bytes dump(const Json &j);
inline constexpr int projectVersion = 3;
Json readProjectIndex(const Bytes &bytes);
Bytes projectText(const Json &index);
Str safeName(const Str &s);
Str hex(Id v);
inline Str symbolPlaceholder(Id id) {
    return "_符号_" + hex(id);
}
Str quote(Str s);
Str unquote(const Str &s);
Str gb(const Bytes &s);
Bytes toGb(const Str &s);
Str basicType(Id type);
Id basicId(const Str &name);

struct Project {
    Json index{{"格式", "易工程"}, {"版本", projectVersion}, {"类型", "程序"}};
    QMap<Str, Bytes> files;
    Str root;      // Local base directory for external references, never serialized.
    Str entryPath; // Open document path for 取程序名称 (3/4). Never written to the project.
    // Active definitions by file, macro name and original line. Project
    // definitions start at line zero. Like root, this is transient state.
    using MacroScope = QMap<Str, QMap<int, bool>>;
    QMap<Str, MacroScope> macroScopes;
    // Populated only by the module linker. A path supplied in an .eproj
    // must never opt a local source file out of compiler diagnostics.
    QSet<Str> linkedSources;
    // Maps qualified private names back to their original spelling for
    // diagnostics. This map is never read from or written to disk.
    QHash<Str, Str> linkedOriginalNames;
    // Explicitly selected share paths for this open document only. A path
    // from a project file cannot authorize its own network lookup.
    QSet<Str> selectedShareFiles;

    void add(const Str &kind, const Str &file, const Bytes &data);
    Str uniquePath(const Str &dir, const Str &stem, const Str &ext) const;
    QStringList paths(const Str &kind) const;
    QStringList editableSources() const;
    QStringList localResources() const;
    static Project read(const Str &path);
    void write(const Str &path, bool overwrite = false) const;
    void validate() const;
    Str writeCMake(const Str &path) const;
    static Project create(const Str &name, bool window = true);
    static Project createModule(const Str &name);
    static Project createSupport(const Str &name);
};

struct Stats {
    int units = 0, methods = 0, windows = 0, controls = 0, resources = 0;
    int statements = 0, undecoded = 0, preserved = 0;
    int interfaceUnits = 0, interfaceMethods = 0, x86Statements = 0;
    Str summary() const;
};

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
Project decodeLegacy(const Bytes &, const Str &libDir, Stats *stats = nullptr,
                     const QMap<Str, Library> &libraries = {}, const Str &root = {});
enum class LegacyFormat { Preserve, Program, Module };
LegacyFormat originalFormat(const Project &);
Bytes encodeLegacy(const Project &, const Str &libDir, LegacyFormat format = LegacyFormat::Preserve);
QStringList saveLegacy(const Project &, const Str &file, const Str &libDir, LegacyFormat format,
                       bool replace = false);
Stats checkLegacy(const Project &, const Str &libDir);
// One-based source line -> inclusive last line. Zero selects the whole method.
QMap<int, int> legacyFolds(const Project &project, const Str &file);
Project open(const Str &path, Stats *stats = nullptr);
} // namespace e
