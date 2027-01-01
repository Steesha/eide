#include "dependencies/native.hpp"
#include "dependencies/lookup.hpp"
#include "libs/catalog.hpp"

namespace e {
using namespace resolution;

namespace {
// SDK declarations remain authoritative for .e import, signatures, defaults
// and parameter notes. Match a compiled implementation only for display.
const Library *compiledHelp(const Library &lib) {
    static const auto catalogs = [] {
        LocalCatalogScope scope;
        QHash<Str, Library> list;
        for (const auto &name : nativeLibraryNames())
            list.insert(name.toCaseFolded(),
                        name == "krnln" ? catalog::wedbLibrary() : nativeLibrary(name));
        return list;
    }();
    auto found = catalogs.constFind(lib.name.toCaseFolded());
    return found == catalogs.cend() ? nullptr : &found.value();
}

} // namespace
void resolution::mergeNativeInterface(Library &lib, const Library &port) {
    // Keep SDK-only ordinals for reading old projects, and
    // supplement the interface with source-defined additions.
    if (lib.categories.isEmpty())
        lib.categories = port.categories;
    lib.nativeWidgetCommands = port.nativeWidgetCommands;
    lib.compilerCommands = port.compilerCommands;
    lib.implementations = port.implementations;
    lib.constantDefinitions = port.constantDefinitions;
    lib.recordDefinitions = port.recordDefinitions;
    lib.memberDefinitions = port.memberDefinitions;
    lib.commandPlatforms = port.commandPlatforms;
    lib.constantPlatforms = port.constantPlatforms;
    lib.typePlatforms = port.typePlatforms;
    lib.unavailableCommands = port.unavailableCommands;
    lib.unavailableTypes = port.unavailableTypes;
    lib.sourceProject = port.sourceProject;
    lib.sourceModule = port.sourceModule;
    lib.sourceCommands = port.sourceCommands;
    lib.sourceOwners = port.sourceOwners;
    lib.extensionCommands = port.extensionCommands;
    for (auto it = port.members.cbegin(); it != port.members.cend(); ++it)
        for (auto ordinal : *it)
            if (!lib.members[it.key()].contains(ordinal))
                lib.members[it.key()].append(ordinal);
    for (int i = 0; i < port.commands.size(); ++i) {
        if (port.commands[i].isEmpty())
            continue;
        while (lib.commands.size() <= i)
            lib.commands << Str{};
        if (!lib.commands[i].isEmpty() && lib.commands[i] != port.commands[i]) {
            // A matching library name does not make a different
            // command at the same ordinal a valid navigation target.
            lib.implementations.remove(i);
            lib.commandPlatforms.remove(i);
            lib.unavailableCommands.remove(i);
            continue;
        }
        lib.commands[i] = port.commands[i];
        if (lib.group.size() <= i)
            lib.group.resize(i + 1);
        // An installed SDK may have different headings. Retain
        // its existing global group where the command matches.
        const auto group = lib.group.at(i);
        if (port.group.at(i) <= 0 || group <= 0 || group > lib.categories.size())
            lib.group[i] = port.group.at(i);
        while (lib.help.size() <= i)
            lib.help << Str{};
        if (lib.help.at(i).isEmpty())
            lib.help[i] = port.help.value(i);
        auto signature = port.signatures.value(i);
        const auto original = lib.signatures.value(i);
        if (signature.notes.isEmpty() && original.args.size() == signature.args.size())
            signature.notes = original.notes;
        lib.signatures[i] = std::move(signature);
        lib.nativeSymbols[i] = port.nativeSymbols.value(i);
    }
    for (auto it = port.constantValues.begin(); it != port.constantValues.end(); ++it)
        lib.constantValues[it.key()] = it.value();
}

bool matchesNativeCommand(const Library &lib, const Library &port, int id, const Str &owner) {
    if (id < 0 || lib.guid.isEmpty() || port.guid.isEmpty() || lib.name.isEmpty() ||
        lib.name.compare(port.name, Qt::CaseInsensitive) || lib.major > port.major ||
        (lib.major == port.major && lib.minor > port.minor))
        return false;
    if (port.compiledCompanion(id)) {
        if ((!lib.sourceProject.isEmpty() && lib.sourceProject != port.sourceProject) ||
            lib.implementations.contains(id) || lib.sourceOwners.contains(id) ||
            port.implementations.contains(id) ||
            port.nativeSymbols.contains(id) != port.compilerCommands.contains(id))
            return false;
    } else if (!lib.sourceProject.isEmpty() || !lib.sourceCommands.isEmpty() ||
               !lib.sourceOwners.isEmpty() || !lib.implementations.isEmpty() ||
               !port.sourceProject.isEmpty())
        return false;
    // SDKs use both 32-digit and braced GUIDs. Avoid parsing identical IDs
    // when completion builds hundreds of symbols from the same library.
    if (port.guid.compare(lib.guid, Qt::CaseInsensitive)) {
        static const QRegularExpression layout(
            "^(?:[0-9a-f]{32}|[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12})$",
            QRegularExpression::CaseInsensitiveOption);
        auto key = lib.guid;
        if (key.startsWith('{') && key.endsWith('}'))
            key = key.mid(1, key.size() - 2);
        if (!layout.match(key).hasMatch() || guid(key) != guid(port.guid))
            return false;
    }
    if (lib.commands.value(id).isEmpty() || lib.commands.at(id) != port.commands.value(id) ||
        id >= lib.group.size() || id >= port.group.size())
        return false;
    // A hidden SDK method has group zero. The member table still gives
    // the exact receiver type and ordinal without making the method public.
    bool member = false, matched = false;
    for (auto it = lib.members.cbegin(); it != lib.members.cend(); ++it) {
        if (!it->contains(id))
            continue;
        member = true;
        auto type = lib.types.value(it.key() - 1);
        if (!owner.isNull() && type != owner)
            continue;
        if (type.isEmpty() || type != port.types.value(it.key() - 1) ||
            !port.members.value(it.key()).contains(id))
            return false;
        matched = true;
    }
    if (member) {
        if (!matched || lib.group.at(id) > 0 || port.group.at(id) > 0)
            return false;
    } else {
        // The SDK hides loop tails and the older three-part settings
        // names. Both still have exact signatures and native implementations.
        const bool hidden = owner.isNull() && port.name == "krnln" && !lib.group.at(id) &&
                            !port.group.at(id) &&
                            (id == 4 || id == 6 || id == 8 || id == 10 || (id >= 186 && id <= 190));
        if (!hidden && (!owner.isEmpty() || lib.group.at(id) <= 0 || port.group.at(id) <= 0))
            return false;
    }
    auto a = lib.signatures.constFind(id), b = port.signatures.constFind(id);
    if (a == lib.signatures.cend() || b == port.signatures.cend() || a->result != b->result ||
        a->args.size() != b->args.size() || a->variadic != b->variadic)
        return false;
    // Some built-in controls publish only a normalized prototype. In this
    // case match every argument, including names, brackets and modifiers.
    if (!b->abi) {
        for (int i = 0; i < a->args.size(); ++i) {
            auto expected = b->args.at(i).simplified();
            if (expected.isEmpty() || a->args.at(i).simplified() != expected)
                return false;
        }
        return true;
    }
    // The built-in krnln fallback provides normalized declarations without
    // the original FNE binary type table.
    if (!a->abi)
        return port.name == "krnln" && a->args == b->args;
    auto sameType = [&](Id actual, Id reference) {
        // Within krnln the SDK can qualify its own record types with the
        // core-library prefix. External libraries must keep this distinction.
        if (port.name == "krnln") {
            if (actual > 0x10000 && actual < 0x20000)
                actual -= 0x10000;
            if (reference > 0x10000 && reference < 0x20000)
                reference -= 0x10000;
        }
        if (actual != reference)
            return false;
        if (!actual || actual >= 0x10000)
            return true;
        auto name = lib.types.value(int(actual) - 1);
        return !name.isEmpty() && name == port.types.value(int(actual) - 1);
    };
    auto shownType = [](Str arg) {
        if (arg.startsWith('[') && arg.endsWith(']'))
            arg = arg.mid(1, arg.size() - 2);
        auto words = arg.split(' ', Qt::SkipEmptyParts);
        while (!words.isEmpty() && (words.last() == "参考" || words.last() == "数组"))
            words.removeLast();
        return words.value(words.size() - 1);
    };
    const auto &sdk = *a->abi, &native = *b->abi;
    if (!sameType(sdk.result, native.result) || ((sdk.flags ^ native.flags) & 64) ||
        sdk.parameters.size() != a->args.size() || native.parameters.size() != b->args.size())
        return false;
    // Disregard native-only calling conventions (tagged values, presence)
    // and SDK operating-system flags. Compare user-visible parameter kinds.
    for (int i = 0; i < sdk.parameters.size(); ++i) {
        auto &x = sdk.parameters.at(i), &y = native.parameters.at(i);
        if (!sameType(x.type, y.type) || shownType(a->args.at(i)) != shownType(b->args.at(i)) ||
            bool(x.flags & 3) != bool(y.flags & 3) || bool(x.flags & 16) != bool(y.flags & 16) ||
            bool(x.flags & 12) != bool(y.flags & 12) || bool(x.flags & 40) != bool(y.flags & 40))
            return false;
    }
    return true;
}

Str libraryCommandHelp(const Library &lib, int id, const Str &owner, Str *current) {
    if (current)
        current->clear();
    const auto description = lib.help.value(id);
    auto note = lib.unavailableCommands.value(id).trimmed();
    if (note.isEmpty() && !lib.sourceProject.isEmpty())
        note = lib.implementations.value(id).note.trimmed();
    if (note.isEmpty()) {
        const auto *port = compiledHelp(lib);
        if (!port)
            return description;
        note = port->unavailableCommands.value(id, port->help.value(id)).trimmed();
        if (note.isEmpty() || !matchesNativeCommand(lib, *port, id, owner))
            return description;
    }
    if (description.simplified().contains(note.simplified()))
        return description;
    auto addition = "当前实现    " + note;
    if (current)
        *current = addition;
    return (description.isEmpty() ? Str{} : description + "\n") + addition;
}
Library legacyLibrary(const Project &p, const Json &ref, const Str &folder) {
    auto name = ref["名称"].toString(), id = ref["标识"].toString();
    if (!p.root.isEmpty() && !builtin(ref)) {
        // Resolve the interface before decoding command and type ordinals.
        // Inspecting the whole dependency tree here would reopen .ec files.
        const auto path = findFile(p, ref["路径"].toString(), libraryFile(name), FileKind::Library);
        if (!path.isEmpty()) {
            try {
                auto lib = verifyLibrary(ref, path);
                lib.name = name;
                return lib;
            } catch (const Error &) {
                // Keep the wire identity and numeric placeholders. The
                // dependency dialog reports why this interface was rejected.
                Library missing;
                missing.name = name;
                missing.guid = id;
                return missing;
            }
        }
    }
    return Library::load(folder, name, id);
}
QStringList libraryTargets(const Json &ref) {
    if (!ref.contains("平台"))
        return builtin(ref) ? allPlatforms() : QStringList{"Windows"};
    QStringList targets;
    auto data = ref["平台"];
    auto list = data.isArray() ? data.toArray() : List{data};
    for (auto t : list) {
        auto target = cleanPlatform(t.toString());
        require(!target.isEmpty(), "未知支持库平台 " + t.toString());
        if (!targets.contains(target))
            targets << target;
    }
    require(!targets.isEmpty(), "支持库平台不能为空");
    return targets;
}
Str externalPlatform(const Line &l) {
    if (l.directive == "DLL命令")
        return "Windows";
    auto name = cleanPlatform(unquoted(l.fields.value(4)));
    if (name.isEmpty())
        l.error("外部命令的第五列需要指定 Windows、Linux 或 macOS");
    return name;
}
} // namespace e
