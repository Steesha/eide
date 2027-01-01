#include "dependencies.hpp"
#include "libs/catalog.hpp"
#include "preprocessor.hpp"
#include "support.hpp"
#include "wire.hpp"
#include <QRegularExpression>
#include <functional>

namespace e {
Str hostPlatform() {
#ifdef Q_OS_WIN
    return "Windows";
#elif defined(Q_OS_MACOS)
    return "macOS";
#else
    return "Linux";
#endif
}
QStringList allPlatforms() {
    return {"Windows", "Linux", "macOS"};
}
namespace {
Str cleanPlatform(const Str &s) {
    for (auto &target : allPlatforms())
        if (!target.compare(s.trimmed(), Qt::CaseInsensitive))
            return target;
    return {};
}
Str nativeTargetName(const Str &target, bool splitByArchitecture) {
    if (target.isEmpty())
        return {};
    auto os = cleanPlatform(target);
    if (!os.isEmpty())
        return os;
    auto parsed = MacroTarget::parse(target);
    return splitByArchitecture ? parsed.name() : parsed.system;
}
Str unquoted(const Str &s) {
    return (s.startsWith('"') || s.startsWith("“")) ? unquote(s) : s;
}
Str guid(Str g) {
    return g.remove(QRegularExpression("[-{}]")).toLower();
}
Str normalized(Str s) {
    return s.replace('\\', '/').normalized(Str::NormalizationForm_C);
}
Str basename(Str path) {
    path = normalized(path).section('/', -1);
    if (path.startsWith('$'))
        path.remove(0, 1);
    return path;
}
bool moduleFile(const Str &path) {
    return path.endsWith(".ec", Qt::CaseInsensitive) || path.endsWith(".eproj", Qt::CaseInsensitive);
}
Json moduleRef(QJsonValue value) {
    Json ref = value.isString() ? Json{{"路径", value}} : value.toObject();
    auto path = ref["路径"].toString();
    require(moduleFile(path), "易模块引用需要指定 .eproj 或 .ec 路径");
    if (ref["名称"].toString().isEmpty())
        ref["名称"] = QFileInfo(basename(path)).completeBaseName();
    return ref;
}
Str relative(const Project &p, const Str &filename) {
    auto path = QFileInfo(filename).absoluteFilePath();
    return p.root.isEmpty() ? path : QDir(p.root).relativeFilePath(path);
}
void rememberSelection(Project &p, const Str &filename) {
    auto path = normalized(QFileInfo(filename).absoluteFilePath());
    if (path.startsWith("//"))
        p.selectedShareFiles.insert(path);
}
void intersect(QStringList &available, const QStringList &wanted) {
    for (int i = available.size() - 1; i >= 0; --i)
        if (!wanted.contains(available[i]))
            available.removeAt(i);
}
Str libraryFile(Str name) {
    return name.endsWith(".npk", Qt::CaseInsensitive) ? name : name + ".fne";
}
Str actualFile(const Str &dir, const Str &name) {
    if (dir.isEmpty() || name.isEmpty())
        return {};
    QDir folder(dir);
    auto path = folder.filePath(name);
    if (QFileInfo(path).isFile())
        return QFileInfo(path).canonicalFilePath();
    if (!folder.exists())
        return {};
    for (auto &entry : folder.entryList(QDir::Files))
        if (!normalized(entry).compare(normalized(name), Qt::CaseInsensitive))
            return QFileInfo(folder.filePath(entry)).canonicalFilePath();
    return {};
}
Str installed(const Project &p) {
    return libraryPath(p.root.isEmpty() ? Str{} : QDir(p.root).filePath("工程.eproj"));
}
QStringList searchFolders(const Project &p, bool module) {
    QStringList folders;
    if (!p.root.isEmpty())
        folders << p.root << p.root + (module ? "/模块" : "/支持库")
                << p.root + (module ? "/ecom" : "/lib");
    if (!module && !p.root.isEmpty())
        folders << p.root + "/NPK" << p.root + "/npk";
    auto env = qEnvironmentVariable(module ? "ECC_MODULE_PATH" : "ECC_LIB_PATH");
    folders << env.split(QDir::listSeparator(), Qt::SkipEmptyParts);
    Str folder = installed(p);
    if (!folder.isEmpty())
        folders << (module ? QDir(folder).absoluteFilePath("../ecom") : folder);
    folders.removeDuplicates();
    return folders;
}
Str findFile(const Project &p, Str request, const Str &fallback, bool module) {
    if (!request.isEmpty()) {
        auto path = normalized(request);
        if (path.startsWith('$'))
            path.remove(0, 1);
        // Old projects can contain absolute DOS paths from another machine.
        // Never discover UNC servers automatically. A CLI --module or file
        // picker selection authorizes only the exact file for this session.
        if ((!path.startsWith("//") || p.selectedShareFiles.contains(path)) &&
            !path.contains(QChar::Null) && (!path.contains(':') || QDir::isAbsolutePath(path))) {
            auto name = QDir(p.root).absoluteFilePath(path);
            if (QFileInfo(name).isFile())
                return QFileInfo(name).canonicalFilePath();
        }
    }
    // A subproject selects a specific source tree. A library search path
    // containing a same-named project must never silently replace it.
    if (module && request.endsWith(".eproj", Qt::CaseInsensitive))
        return {};
    auto folders = searchFolders(p, module);
    for (auto &dir : folders) {
        for (auto name : {basename(request), basename(fallback)}) {
            auto path = actualFile(dir, name);
            if (!path.isEmpty())
                return path;
        }
    }
    return {};
}
bool core(const Json &ref) {
    auto g = guid(ref["标识"].toString());
    return ref["名称"].toString().compare("krnln", Qt::CaseInsensitive) == 0 &&
           (g.isEmpty() || g == "d09f2340818511d396f6aaf844c7e325");
}
bool builtin(const Json &ref) {
    if (core(ref))
        return true;
    auto port = nativeLibrary(ref["名称"].toString(), ref["标识"].toString());
    if (!port.name.isEmpty()) {
        auto v = ref["版本"].toString().split('.');
        int major = v.value(0).toInt();
        return major < port.major || (major == port.major && v.value(1).toInt() <= port.minor);
    }
    return false;
}
// .elib contains an interface snapshot, often of the *entire* library.
// Only declared types, controls and actual calls constrain a partial port.
struct LibraryUse {
    QSet<Str> types, calls, constants, members, declaredTypes;
    Str comIssue;
    explicit LibraryUse(const Project &p) {
        QMap<Str, QSet<Str>> methods, requests;
        QMap<Str, Str> bases;
        QMap<Str, QSet<Str>> variables, memberUses;
        QSet<Str> ownConstants, ownTypes;
        Str qualifiedCom, shortCom;
        for (const auto &file : p.paths("窗口"))
            for (auto item : json(p.files.value(file))["组件"].toArray()) {
                auto control = item.toObject();
                auto kind = control["类型"].toString().toCaseFolded();
                types.insert(kind);
                variables[control["名称"].toString().toCaseFolded()].insert(kind);
            }
        for (const auto &file : p.editableSources()) {
            Lexer lexer(utf8(p.files.value(file)));
            Token previous, before, receiver;
            Str owner, declarationName, tagName;
            bool classHead = false;
            bool declaration = false, disabled = false;
            int field = 0;
            for (;;) {
                auto token = lexer.next();
                if (token.kind == TokenKind::End)
                    break;
                if (token.kind == TokenKind::Newline) {
                    previous = before = receiver = {};
                    declarationName.clear();
                    field = 0;
                    declaration = false;
                    disabled = false;
                    classHead = false;
                }
                if (token.trivia() || disabled)
                    continue;
                if (token.kind == TokenKind::Directive) {
                    if (token.spelling == ".禁用") {
                        disabled = true;
                        continue;
                    }
                    if (token.spelling == ".程序集" || token.spelling == ".类")
                        owner.clear();
                    classHead = token.spelling == ".类";
                    tagName = token.spelling;
                    declaration = true;
                }
                if (token.kind == TokenKind::Identifier && previous.kind == TokenKind::Directive) {
                    const auto &tag = previous.spelling;
                    declarationName = token.spelling.toCaseFolded();
                    if (tag == ".类" || tag == ".数据类型")
                        ownTypes.insert(declarationName);
                    if (tag == ".类")
                        owner = token.spelling.toCaseFolded();
                    else if (tag == ".子程序")
                        methods[owner].insert(token.spelling.toCaseFolded());
                    else if (tag == ".常量" || tag == ".长文本" || tag == ".图片" || tag == ".声音")
                        ownConstants.insert(token.spelling.toCaseFolded());
                }
                if (classHead && field == 1 && previous.kind == TokenKind::Comma &&
                    token.kind == TokenKind::Identifier && !owner.isEmpty())
                    bases[owner] = token.spelling.toCaseFolded();
                if (token.kind == TokenKind::Identifier && previous.kind == TokenKind::Ampersand)
                    requests[owner].insert(token.spelling.toCaseFolded());
                if (token.kind == TokenKind::Identifier && previous.kind == TokenKind::Hash)
                    constants.insert(token.spelling.toCaseFolded());
                if (token.kind == TokenKind::Comma)
                    ++field;
                if (declaration && field == 1 && token.kind == TokenKind::Identifier) {
                    types.insert(token.spelling.toCaseFolded());
                    variables[declarationName].insert(token.spelling.toCaseFolded());
                    if (tagName == ".参数" || tagName == ".局部变量" || tagName == ".程序集变量" ||
                        tagName == ".全局变量" || tagName == ".类变量" || tagName == ".成员" ||
                        tagName == ".子程序" || tagName == ".DLL命令" || tagName == ".外部命令") {
                        if (previous.kind == TokenKind::Comma)
                            declaredTypes.insert(token.spelling.toCaseFolded());
                        if (previous.kind == TokenKind::Dot && before.kind == TokenKind::Identifier)
                            declaredTypes.insert((before.spelling + "." + token.spelling).toCaseFolded());
                        if (token.spelling == "对象") {
                            const auto place = file + ":" + Str::number(token.line);
                            if (previous.kind == TokenKind::Comma && shortCom.isEmpty())
                                shortCom = place;
                            if (previous.kind == TokenKind::Dot &&
                                before.spelling.toCaseFolded() == "krnln" && qualifiedCom.isEmpty())
                                qualifiedCom = place;
                        }
                    }
                }
                if (token.kind == TokenKind::LeftParen && previous.kind == TokenKind::Identifier &&
                    before.kind == TokenKind::Dot)
                    memberUses[previous.spelling.toCaseFolded()].insert(
                        receiver.kind == TokenKind::Identifier ? receiver.spelling.toCaseFolded() : Str{});
                if (token.kind == TokenKind::LeftParen && previous.kind == TokenKind::Identifier &&
                    before.kind != TokenKind::Dot)
                    requests[owner].insert(previous.spelling.toCaseFolded());
                receiver = before;
                before = previous;
                previous = token;
            }
        }
        for (auto it = memberUses.cbegin(); it != memberUses.cend(); ++it)
            for (const auto &object : *it) {
                auto owners = variables.value(object);
                if (it.key() == "取对象" && owners.size() == 1 && owners.contains("变体型") &&
                    !ownTypes.contains("变体型"))
                    comIssue = "变体型.取对象";
                // An indexed or returned object needs the full type checker.
                // Only consider types that appear in this project.
                if (owners.isEmpty())
                    owners = types;
                for (const auto &kind : owners)
                    members.insert(kind + "." + it.key());
            }
        if (!qualifiedCom.isEmpty())
            comIssue = qualifiedCom + "  krnln.对象";
        else if (!shortCom.isEmpty() && !ownTypes.contains("对象"))
            comIssue = shortCom + "  对象";
        // Generator::function resolves the current class and its ancestors,
        // then top-level procedures, before considering support libraries.
        // A same-named method in an unrelated class must not hide a real call.
        constants.subtract(ownConstants);
        declaredTypes.subtract(ownTypes);
        for (auto it = requests.begin(); it != requests.end(); ++it) {
            auto owner = it.key();
            auto &names = it.value();
            names.subtract(methods.value(Str{}));
            QSet<Str> seen;
            while (!owner.isEmpty() && !seen.contains(owner) && !names.isEmpty()) {
                seen.insert(owner);
                names.subtract(methods.value(owner));
                owner = bases.value(owner);
            }
            calls.unite(names);
        }
    }
    bool referenced(const Str &name) const { return calls.contains(name) || members.contains(name); }
    void restrictTargets(Dependency &dependency, const Library &port) const {
        auto limit = [&](const Str &label, const QStringList &platforms) {
            intersect(dependency.platforms, platforms);
            dependency.restrictions << label + " 需要 " + platforms.join("、");
        };
        for (auto rule = port.commandPlatforms.cbegin(); rule != port.commandPlatforms.cend(); ++rule) {
            const auto id = rule.key();
            const auto name = port.commands.value(id);
            if (port.group.value(id) > 0) {
                if (calls.contains(name.toCaseFolded()))
                    limit(name, *rule);
            } else {
                // Resolve method names against the receiver. A homonym on a
                // different type must not restrict the whole project's target.
                for (auto it = port.members.cbegin(); it != port.members.cend(); ++it) {
                    if (!it->contains(id))
                        continue;
                    const auto label = port.types.value(it.key() - 1) + "." + name;
                    if (members.contains(label.toCaseFolded()))
                        limit(label, *rule);
                }
            }
        }
        for (auto rule = port.constantPlatforms.cbegin(); rule != port.constantPlatforms.cend(); ++rule) {
            const auto name = port.constants.value(rule.key());
            if (constants.contains(name.toCaseFolded()))
                limit("#" + name, *rule);
        }
        for (auto rule = port.typePlatforms.cbegin(); rule != port.typePlatforms.cend(); ++rule) {
            const auto name = port.types.value(rule.key() - 1);
            if (declaredTypes.contains(name.toCaseFolded()) ||
                declaredTypes.contains((port.name + "." + name).toCaseFolded()))
                limit(name, *rule);
        }
    }
    Str unsupported(const Library &lib, const Library &port) const {
        QStringList missing;
        for (const auto &name : lib.types) {
            if (!name.isEmpty() && types.contains(name.toCaseFolded()) && !nativeWidgets().contains(name) &&
                !port.enums.contains(port.types.indexOf(name) + 1) &&
                !port.nativeRecords.contains(port.types.indexOf(name) + 1) &&
                !port.nativeTypes.contains(port.types.indexOf(name) + 1))
                missing << ("类型 " + name + " " +
                            port.unavailableTypes.value(port.types.indexOf(name) + 1))
                               .trimmed();
        }
        for (auto it = port.unavailableCommands.cbegin(); it != port.unavailableCommands.cend(); ++it) {
            auto name = port.commands.value(it.key());
            if (name.isEmpty())
                continue;
            if (port.group.value(it.key()) > 0) {
                if (calls.contains(name.toCaseFolded()))
                    missing << name + " " + it.value();
            } else
                for (auto owner = port.members.cbegin(); owner != port.members.cend(); ++owner) {
                    if (!owner->contains(it.key()))
                        continue;
                    auto qualified = port.types.value(owner.key() - 1) + "." + name;
                    if (members.contains(qualified.toCaseFolded()))
                        missing << qualified + " " + it.value();
                }
        }
        for (int i = 0; i < lib.commands.size(); ++i) {
            auto name = lib.commands.at(i);
            if (!port.unavailableCommands.contains(i) && lib.group.value(i) > 0 &&
                calls.contains(name.toCaseFolded()) &&
                (port.nativeSymbols.value(i).isEmpty() || port.commands.value(i) != name))
                missing << "命令 " + name;
        }
        return missing.isEmpty() ? Str{} : "缺少 64 位原生实现    " + missing.join("、");
    }
};
Library verifyLibrary(const Json &ref, const Str &path) {
    auto lib = Library::fromFile(path);
    auto id = guid(ref["标识"].toString());
    if (!id.isEmpty())
        require(guid(lib.guid) == id, "支持库标识不匹配，期望 " + id + "，实际 " + lib.guid);
    else
        require(!lib.name.compare(ref["名称"].toString(), Qt::CaseInsensitive),
                "支持库名称不匹配，实际 " + lib.name);
    auto version = ref["版本"].toString().split('.');
    if (version.value(0).toInt() > 0)
        require(lib.major > version.value(0).toInt() ||
                    (lib.major == version.value(0).toInt() && lib.minor >= version.value(1).toInt()),
                Str("支持库版本不兼容，需要 %1，实际 %2.%3")
                    .arg(ref["版本"].toString())
                    .arg(lib.major)
                    .arg(lib.minor));
    auto snapshot = ref["引用"].toObject();
    for (auto kind : {"命令", "类型", "常量"}) {
        auto recorded = snapshot[kind].toObject();
        auto &current = Str(kind) == "命令"   ? lib.commands
                        : Str(kind) == "类型" ? lib.types
                                              : lib.constants;
        for (auto it = recorded.begin(); it != recorded.end(); ++it) {
            auto actual = current.value(it.key().toInt());
            if (!actual.isEmpty() && !it.value().toString().isEmpty())
                require(actual == it.value().toString(), Str(kind) + "编号 " + it.key() +
                                                             " 的名称不匹配，需要 " +
                                                             it.value().toString() + "，实际 " + actual);
        }
    }
    return lib;
}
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
Json describeLibrary(const Library &lib, const Str &path) {
    Json ref{{"名称", lib.name},
             {"说明", lib.caption},
             {"标识", lib.guid},
             {"版本", Str("%1.%2").arg(lib.major).arg(lib.minor)}};
    if (!path.isEmpty())
        ref["路径"] = path;
    if (!lib.interfaceData.isEmpty())
        ref["附加信息"] = lib.interfaceData;
    QSet<Str> all;
    for (auto &list : {lib.commands, lib.constants, lib.types})
        for (auto &s : list)
            if (!s.isEmpty())
                all.insert(s);
    for (auto &props : lib.props)
        for (auto &s : props)
            if (!s.isEmpty())
                all.insert(s);
    ref["引用"] = lib.references(all);
    return ref;
}
} // namespace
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
        const auto path = findFile(p, ref["路径"].toString(), libraryFile(name), false);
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
Str Dependency::label() const {
    return kind == DependencyKind::Library  ? "支持库"
           : kind == DependencyKind::Module ? "易模块"
                                            : "外部命令";
}

// E 5 stores ranges of imported object IDs in section 12. Earlier releases
// leave forwarding declarations in an assembly whose note names the .ec.
void readModuleReferences(Project &p, const Json &layout, const Bytes &data, Stats *stats) {
    using namespace wire;
    List refs;
    auto units = layout["程序集"].toArray();
    QSet<Id> hidden;
    for (auto row : layout["段序"].toArray()) {
        auto entry = row.toObject();
        if (entry["段"] != 11)
            continue;
        Reader flags(bytes(entry["内容"]));
        while (flags.left() >= 8) {
            Id n = flags.u32();
            if (flags.u32() & 2)
                hidden.insert(n);
        }
    }
    if (!data.isEmpty()) {
        try {
            Reader r(data);
            auto count = r.u32();
            require(count <= 4096, "易模块引用数无效");
            for (Id i = 0; i < count; ++i) {
                auto version = r.u32();
                require(version == 2, "未知易模块记录版本");
                r.skip(16);
                auto name = r.text();
                auto path = r.text();
                auto first = numbers(r.blob());
                auto sizes = numbers(r.blob());
                require(first.size() == sizes.size(), "易模块引用范围无效");
                Json ref{{"名称", name}, {"路径", basename(path)}, {"原路径", path}, {"记录", int(i)}};
                auto contains = [&](Id number) {
                    for (int j = 0; j < first.size(); ++j)
                        if (number >= first[j] && number - first[j] < sizes[j])
                            return true;
                    return false;
                };
                List files;
                for (auto value : units) {
                    auto unit = value.toObject();
                    auto number = id(unit["编号"]);
                    bool owned = contains(number);
                    // Some writers include a non-class forwarding assembly
                    // (09xxxxxx) in the same 49xxxxxx range as their classes.
                    // Require the independent "imported" bit or the reserved
                    // name plus matching procedure IDs. Never mask all IDs.
                    if (!owned && (hidden.contains(number) || unit["名称"] == "__HIDDEN_TEMP_MOD__")) {
                        if (hidden.contains(number) && (number >> 24) == 9)
                            owned = contains(number | 0x40000000u);
                        auto methods = unit["子程序"].toArray();
                        if (!owned && !methods.isEmpty()) {
                            owned = true;
                            for (auto method : methods)
                                if (!contains(id(method.toObject()["编号"]))) {
                                    owned = false;
                                    break;
                                }
                        }
                    }
                    if (owned)
                        files.append(unit["文件"]);
                }
                if (!files.isEmpty())
                    ref["接口源码"] = files;
                List ids;
                for (auto field : {"全局变量", "数据类型", "DLL命令", "常量资源"}) {
                    for (auto it : layout[field].toArray()) {
                        auto number = id(it.toObject()["编号"]);
                        if (contains(number))
                            ids.append(double(number));
                    }
                }
                if (!ids.isEmpty())
                    ref["接口编号"] = ids;
                refs.append(ref);
            }
            r.done();
        } catch (const Error &) {
            // Preserve unknown records verbatim for round trips. The compiler
            // must not silently substitute the forwarding declarations.
            refs = List{};
            p.index["模块记录未识别"] = true;
        }
    }
    for (auto item : units) {
        auto unit = item.toObject();
        auto name = unit["名称"].toString();
        if (!name.startsWith("_模块_"))
            continue;
        auto file = unit["文件"].toString();
        if (!p.files.contains(file))
            continue;
        auto line = utf8(p.files.value(file)).section('\n', 1, 1);
        auto note = unquoted(splitLine(line, 2, file).fields.value(3));
        Str marker = "** 不要更改此处 ";
        if (!note.startsWith(marker) || !note.endsWith(".ec", Qt::CaseInsensitive))
            continue;
        auto path = note.mid(marker.size());
        Json ref{{"名称", name.mid(4)},
                 {"路径", basename(path)},
                 {"原路径", path},
                 {"占位程序集", name},
                 {"接口源码", List{file}}};
        refs.append(ref);
    }
    if (!refs.isEmpty()) {
        p.index["模块"] = refs;
        detachModuleInterfaces(p, layout, stats);
    }
    if (p.index["类型"] == "易模块") {
        auto cfg = bytes(layout["程序配置"]);
        if (cfg.size() < 8)
            return;
        Reader r(cfg);
        r.skip(4);
        auto entry = r.u32();
        if (!entry)
            return;
        for (auto unit : units)
            for (auto proc : unit.toObject()["子程序"].toArray()) {
                auto s = proc.toObject();
                if (id(s["编号"]) == entry)
                    p.index["初始化子程序"] = s["名称"];
            }
    }
}
namespace {
QVector<Line> imports(const Project &p) {
    QVector<Line> result;
    for (auto &file : p.editableSources()) {
        auto lines = utf8(p.files.value(file)).split('\n');
        int number = 0;
        for (auto &str : lines) {
            ++number;
            auto s = str.trimmed();
            if (!s.startsWith('.') && !s.startsWith("．"))
                continue;
            auto initial = Lexer(s).next().spelling;
            if (initial == ".DLL命令" || initial == ".外部命令" || initial == ".支持库")
                result.append(splitLine(str, number, file));
        }
    }
    return result;
}
Str libraryName(const Line &line) {
    auto name = unquoted(line.name());
    if (name.endsWith(".fne", Qt::CaseInsensitive))
        name.chop(4);
    return name;
}
// A library added explicitly in the project is always required. A snapshot
// saved while resolving a source directive belongs only to its active arms.
// Keep its relative path, GUID and command numbers available for the next
// time that arm is selected, even while the SDK itself is not installed.
QStringList activeLibraries(const Project &p, const QVector<Line> &declarations) {
    QSet<Str> selected;
    for (const auto &l : declarations)
        if (l.directive == "支持库")
            selected.insert(libraryName(l).toCaseFolded());
    QStringList result;
    for (const auto &path : p.paths("支持库")) {
        const auto ref = json(p.files.value(path));
        if (!ref["按源码引用"].toBool() || selected.contains(ref["名称"].toString().toCaseFolded()))
            result << path;
    }
    return result;
}
void externalItems(Dependencies &deps, const Project &p, const Str &owner, QVector<Line> &libraries,
                   std::optional<LibraryUse> &use) {
    QMap<Str, int> groups;
    QMap<Str, QSet<Str>> seen;
    auto entries = imports(p);
    QMap<Str, int> declarations;
    for (const auto &l : entries)
        if (l.directive != "支持库")
            ++declarations[l.name().toCaseFolded()];
    for (auto &l : entries) {
        if (l.directive == "支持库") {
            libraries << l;
            continue;
        }
        auto name = l.name().toCaseFolded();
        // Legacy templates often ship an entire private Win32 declaration
        // table. Keep it for editing and export, but only link referenced
        // entries. Public declarations can be called from another module.
        if (p.index.contains("原格式") && declarations.value(name) == 1 && l.directive == "DLL命令" &&
            !l.fields.value(4).contains("公开")) {
            if (!use)
                use.emplace(p);
            if (!use->calls.contains(name))
                continue;
        }
        auto target = externalPlatform(l);
        if (l.directive == "外部命令")
            deps.legacyErrors << l.location() + "  .外部命令 " + l.name() + " 无法写入传统 .e 或 .ec";
        if (!groups.contains(name)) {
            deps.items.append(Dependency{});
            auto &d = deps.items.last();
            d.kind = DependencyKind::External;
            d.owner = owner;
            d.name = l.name();
            d.key = l.location();
            groups[name] = deps.items.size() - 1;
        }
        auto &d = deps.items[groups[name]];
        // A declaration conflict must still block compilation, but must
        // not hide other libraries or prevent the missing-module prompt.
        if (seen[name].contains(target)) {
            d.platforms.removeAll(target);
            d.restrictions << l.location() + "  同一目标平台重复声明外部命令 " + l.name() + "  " + target;
        } else {
            seen[name].insert(target);
            d.platforms << target;
        }
        auto lib = unquoted(l.fields.value(2));
        auto entry = unquoted(l.fields.value(3));
        if (entry.isEmpty())
            entry = l.name();
        if (!d.description.isEmpty())
            d.description += "  ";
        d.description += target + "  " + lib + " · " + entry;
        d.requested = lib;
    }
    for (auto i : groups)
        intersect(deps.targets, deps.items[i].platforms);
}
} // namespace
QStringList Dependencies::availableLibraries(const Project &p) {
    auto result = nativeLibraryNames();
    for (auto &folder : searchFolders(p, false))
        for (auto &file : QDir(folder).entryList({"*.fne"}, QDir::Files)) {
            auto name = QFileInfo(file).completeBaseName();
            if (!result.contains(name, Qt::CaseInsensitive))
                result << name;
        }
    return result;
}
// A source dependency is a separate compilation unit. Track its availability
// recursively without leaking its private imports into the caller's namespace.
struct SourceGraph {
    QSet<Str> active;
    QMap<Str, Str> paths;
    QMap<Str, Dependency> resolved;
    QMap<Str, Project> *cache = nullptr;
    Project open(const Str &file) {
        if (!cache)
            return e::open(file);
        auto entry = cache->constFind(file);
        if (entry != cache->cend())
            return *entry;
        auto project = e::open(file);
        cache->insert(file, project);
        return project;
    }
};
static Dependencies inspectGraph(const Project &p, const MacroTarget &target, SourceGraph &graph) {
    Dependencies deps;
    deps.targets = allPlatforms();
    deps.selectedTarget = target.name();
    QMap<Str, QStringList> done;
    QSet<Str> active;
    if (!p.entryPath.isEmpty())
        active.insert(QFileInfo(p.entryPath).canonicalFilePath());
    auto overrides = p.index.value("依赖位置").toObject();
    auto overridePath = [&](const Str &key) {
        auto s = overrides[key].toString();
        return s.isEmpty() ? Str{} : QDir(p.root).absoluteFilePath(s);
    };
    std::function<void(const Project &, const Str &)> visit = [&](const Project &project,
                                                                  const Str &owner) {
        require(active.size() < 32 && done.size() < 512, "易模块嵌套或引用数量过多");
        auto folder = installed(project);
        if (project.index["模块记录未识别"].toBool()) {
            Dependency d;
            d.kind = DependencyKind::Module;
            d.owner = owner;
            d.name = project.index["名称"].toString();
            d.problem = "尚未识别易模块记录，无法解析接口";
            deps.items << d;
        }
        QVector<Line> declared;
        std::optional<LibraryUse> use;
        externalItems(deps, project, owner, declared, use);
        if (owner.isEmpty())
            for (const auto &l : declared)
                deps.declaredLibraries << unquoted(l.name());
        auto paths = activeLibraries(project, declared);
        QSet<Str> seen;
        auto addLib = [&](Json ref, Str key) {
            Dependency d;
            d.owner = owner;
            d.key = key;
            d.kind = DependencyKind::Library;
            d.name = ref["名称"].toString();
            seen.insert(d.name.toCaseFolded());
            d.description = ref["说明"].toString();
            d.requested = ref["路径"].toString();
            d.builtin = builtin(ref);
            d.platforms = libraryTargets(ref);
            if (d.builtin) {
                // Keep an explicitly located SDK as an interface/build input.
                // The native implementation remains available after a move.
                if (!d.requested.isEmpty())
                    d.path = findFile(project, d.requested, libraryFile(d.name), false);
                const auto sdk = d.path.isEmpty() ? folder : QFileInfo(d.path).absolutePath();
                d.library = Library::load(sdk, d.name, ref["标识"].toString());
            } else {
                try {
                    if (!owner.isEmpty())
                        d.path = overridePath(libraryFile(d.name));
                    if (d.path.isEmpty())
                        d.path = findFile(project, d.requested, libraryFile(d.name), false);
                    require(!d.path.isEmpty(), "未找到 " + libraryFile(d.name));
                    d.library = verifyLibrary(ref, d.path);
                } catch (const Error &error) {
                    d.problem = error.message;
                    d.library.name = d.name;
                }
            }
            d.library.applyReferences(ref["引用"].toObject());
            if (core(ref)) {
                // Saved SDK snapshots usually contain every command. Determine
                // portability from calls in active sources, not the snapshot.
                for (const auto &file : project.editableSources()) {
                    const auto &bytes = project.files.value(file);
                    if (!bytes.contains("易包") && !bytes.contains("对象") && !bytes.contains("注册表项") &&
                        !bytes.contains("注册项") && !bytes.contains("快照"))
                        continue;
                    if (!use)
                        use.emplace(project);
                    for (auto cmd : {"载入易包文件", "载入易包数据", "卸载易包", "易包是否被载入"})
                        if (use->calls.contains(cmd)) {
                            d.nativeIssue =
                                Str(cmd) +
                                " 依赖包含 x86 机器码的 .epk 易包，需要提供可重新编译的易语言源码";
                            break;
                        }
                    if (!use->comIssue.isEmpty()) {
                        intersect(d.platforms, {"Windows"});
                        d.restrictions << use->comIssue + "  COM 自动化需要 Windows";
                    }
                    if (use->calls.contains("快照"))
                        d.restrictions
                            << "快照仅绘制本程序中可见的窗口或组件，省略句柄时取本程序活动窗口或启动窗口";
                    const auto settings = [&](int first, int last) {
                        for (int id = first; id <= last; ++id)
                            if (use->calls.contains(d.library.commands.value(id)))
                                return true;
                        return false;
                    };
                    const bool fullPath = settings(422, 427);
                    if (fullPath || settings(186, 190))
                        d.restrictions
                            << "程序设置在 Windows 使用当前用户注册表，在 macOS 和 Linux 使用用户配置目录下的 ecc";
                    if (fullPath)
                        d.restrictions
                            << "注册项只支持 #现行用户 的 Software\\应用\\节\\项，末尾反斜杠表示节的默认值";
                    break;
                }
            } else if (d.builtin) {
                if (!use)
                    use.emplace(project);
                const auto port = nativeLibrary(d.name, d.library.guid);
                if (!port.sourceProject.isEmpty() || !port.extensionCommands.isEmpty()) {
                    // Keep SDK-only ordinals for reading old projects, and
                    // supplement the interface with source-defined additions.
                    if (d.library.categories.isEmpty())
                        d.library.categories = port.categories;
                    d.library.nativeWidgetCommands = port.nativeWidgetCommands;
                    d.library.compilerCommands = port.compilerCommands;
                    d.library.implementations = port.implementations;
                    d.library.constantDefinitions = port.constantDefinitions;
                    d.library.recordDefinitions = port.recordDefinitions;
                    d.library.memberDefinitions = port.memberDefinitions;
                    d.library.commandPlatforms = port.commandPlatforms;
                    d.library.constantPlatforms = port.constantPlatforms;
                    d.library.typePlatforms = port.typePlatforms;
                    d.library.unavailableCommands = port.unavailableCommands;
                    d.library.unavailableTypes = port.unavailableTypes;
                    d.library.sourceProject = port.sourceProject;
                    d.library.sourceModule = port.sourceModule;
                    d.library.sourceCommands = port.sourceCommands;
                    d.library.sourceOwners = port.sourceOwners;
                    d.library.extensionCommands = port.extensionCommands;
                    for (auto it = port.members.cbegin(); it != port.members.cend(); ++it)
                        for (auto ordinal : *it)
                            if (!d.library.members[it.key()].contains(ordinal))
                                d.library.members[it.key()].append(ordinal);
                    for (int i = 0; i < port.commands.size(); ++i) {
                        if (port.commands[i].isEmpty())
                            continue;
                        while (d.library.commands.size() <= i)
                            d.library.commands << Str{};
                        if (!d.library.commands[i].isEmpty() && d.library.commands[i] != port.commands[i]) {
                            // A matching library name does not make a different
                            // command at the same ordinal a valid navigation target.
                            d.library.implementations.remove(i);
                            d.library.commandPlatforms.remove(i);
                            d.library.unavailableCommands.remove(i);
                            continue;
                        }
                        d.library.commands[i] = port.commands[i];
                        if (d.library.group.size() <= i)
                            d.library.group.resize(i + 1);
                        // An installed SDK may have different headings. Retain
                        // its existing global group where the command matches.
                        const auto group = d.library.group.at(i);
                        if (port.group.at(i) <= 0 || group <= 0 || group > d.library.categories.size())
                            d.library.group[i] = port.group.at(i);
                        while (d.library.help.size() <= i)
                            d.library.help << Str{};
                        if (d.library.help.at(i).isEmpty())
                            d.library.help[i] = port.help.value(i);
                        auto signature = port.signatures.value(i);
                        const auto original = d.library.signatures.value(i);
                        if (signature.notes.isEmpty() && original.args.size() == signature.args.size())
                            signature.notes = original.notes;
                        d.library.signatures[i] = std::move(signature);
                        d.library.nativeSymbols[i] = port.nativeSymbols.value(i);
                    }
                    for (auto it = port.constantValues.begin(); it != port.constantValues.end(); ++it)
                        d.library.constantValues[it.key()] = it.value();
                    for (auto &name : port.extensionCommands)
                        if (use->referenced(name))
                            deps.legacyErrors << "原版支持库不含扩展命令 " + name;
                }
                if (port.name == "ePlatform")
                    deps.legacyErrors << "跨平台系统接口 ePlatform 不能导出到原格式";
                d.nativeIssue = use->unsupported(d.library, port);
                use->restrictTargets(d, port);
            } else if (!d.builtin && !d.missing()) {
                d.nativeIssue =
                    d.name.endsWith(".npk", Qt::CaseInsensitive)
                        ? "仅可读取原版 COM 包接口和导出原格式，Windows 原生编译可改用对象的 COM 自动化接口。"
                        : "仅可读取原版支持库接口，缺少 64 位原生实现";
            }
            if (!d.nativeIssue.isEmpty() && !ref.contains("平台"))
                d.platforms = QStringList{"Windows"};
            intersect(deps.targets, d.platforms);
            if (!d.platforms.contains("Windows"))
                deps.legacyErrors << "支持库 " + d.name + " 缺少 Windows 版本";
            else if (d.missing() && key.isEmpty())
                deps.legacyErrors << d.problem;
            deps.items << d;
        };
        bool hasCore = false;
        for (auto &file : paths)
            if (core(json(project.files[file])))
                hasCore = true;
        if (!hasCore)
            addLib(Json{{"名称", "krnln"}}, {});
        for (auto &file : paths)
            addLib(json(project.files[file]), file);
        auto supports = project.index["源码支持库"].toArray();
        for (int i = 0; i < supports.size(); ++i) {
            Dependency d;
            d.kind = DependencyKind::Library;
            d.owner = owner;
            d.requested = supports[i].toString();
            d.name = QFileInfo(d.requested).completeBaseName();
            d.key = "@support/" + Str::number(i);
            d.platforms = allPlatforms();
            try {
                auto file = QFileInfo(QDir(project.root), d.requested);
                auto canonical = file.canonicalFilePath();
                require(file.isFile() && d.requested.endsWith(".eproj", Qt::CaseInsensitive),
                        "找不到源码支持库工程 " + file.absoluteFilePath());
                require(graph.active.size() < 32 && graph.resolved.size() < 512 &&
                            !graph.active.contains(canonical),
                        "源码支持库循环引用或嵌套过深 " + canonical);
                // Re-evaluate across architectures, even when the client is
                // unconditional. Its library may hide a #ifdef in a child.
                deps.conditionalModules = true;
                if (!graph.resolved.contains(canonical)) {
                    graph.active.insert(canonical);
                    try {
                        auto original = graph.open(canonical);
                        deps.x86Blocks += legacyX86Blocks(original);
                        auto child = preprocess(original, target);
                        Dependency details;
                        details.library = sourceInterface(child, canonical);
                        auto key = details.library.name.toCaseFolded();
                        require(!graph.paths.contains(key) || graph.paths.value(key) == canonical,
                                "存在同名的源码支持库 " + details.library.name);
                        graph.paths[key] = canonical;
                        auto nested = inspectGraph(child, target, graph);
                        deps.x86Blocks += nested.x86Blocks;
                        details.platforms = nested.targets;
                        details.problem = nested.problems().join("，");
                        for (const auto &item : nested.items) {
                            if (!item.nativeIssue.isEmpty())
                                details.nativeIssue += item.name + " " + item.nativeIssue + " ";
                            if (item.platforms != allPlatforms())
                                details.restrictions << item.name + " 需要 " + item.platforms.join("、");
                        }
                        graph.resolved.insert(canonical, std::move(details));
                    } catch (const Error &) {
                        graph.active.remove(canonical);
                        throw;
                    }
                    graph.active.remove(canonical);
                }
                const auto &details = graph.resolved[canonical];
                d.library = details.library;
                d.name = d.library.name;
                d.path = d.library.sourceProject;
                d.description = d.library.caption;
                d.platforms = details.platforms;
                d.problem = details.problem;
                d.nativeIssue = details.nativeIssue;
                if (!d.library.unavailableCommands.isEmpty() || !d.library.unavailableTypes.isEmpty()) {
                    if (!use)
                        use.emplace(project);
                    auto issue = use->unsupported(d.library, d.library);
                    if (!issue.isEmpty())
                        d.nativeIssue += issue;
                }
                d.restrictions = details.restrictions;
                if (!d.library.commandPlatforms.isEmpty() || !d.library.constantPlatforms.isEmpty() ||
                    !d.library.typePlatforms.isEmpty()) {
                    if (!use)
                        use.emplace(project);
                    use->restrictTargets(d, d.library);
                }
                intersect(deps.targets, d.platforms);
                require(!seen.contains(d.name.toCaseFolded()), "支持库重复 " + d.name);
                require(d.name.compare("krnln", Qt::CaseInsensitive) &&
                            d.name.compare("ePlatform", Qt::CaseInsensitive),
                        "不可替换系统接口 " + d.name);
            } catch (const Error &error) {
                d.problem = error.message;
            }
            seen.insert(d.name.toCaseFolded());
            deps.legacyErrors << "源码支持库 " + d.name + " 没有原版支持库接口";
            deps.items << d;
        }
        for (auto &line : declared) {
            auto name = libraryName(line);
            if (!name.isEmpty() && !seen.contains(name.toCaseFolded()))
                addLib(Json{{"名称", name}}, {});
        }
        auto refs = project.index.value("模块").toArray();
        for (int i = 0; i < refs.size(); ++i) {
            auto ref = moduleRef(refs[i]);
            Dependency d;
            d.kind = DependencyKind::Module;
            d.owner = owner;
            d.key = Str::number(i);
            d.name = ref["名称"].toString();
            d.requested = ref["路径"].toString();
            if (!ref["接口"].toObject().isEmpty())
                d.description = "已保存模块接口，可在缺少 .ec 时查看声明和补全。编译需要模块文件。";
            if (!owner.isEmpty())
                d.path = overridePath(basename(d.requested));
            if (d.path.isEmpty())
                d.path = findFile(project, d.requested, ref["原路径"].toString(), true);
            if (!d.path.isEmpty())
                d.path = QFileInfo(d.path).canonicalFilePath();
            d.platforms = allPlatforms();
            try {
                require(!d.path.isEmpty(), "未找到 " + basename(d.requested));
                require(!active.contains(d.path), "循环引用 " + d.path);
                if (!done.contains(d.path)) {
                    auto original = graph.open(d.path);
                    deps.x86Blocks += legacyX86Blocks(original);
                    if (usesMacros(original))
                        deps.conditionalModules = true;
                    auto module = preprocess(original, target);
                    require(module.index["类型"] == "易模块",
                            "请引用类型为“易模块”的 .eproj 或 .ec，当前文件为 " + d.path);
                    active.insert(d.path);
                    int start = deps.items.size();
                    try {
                        visit(module, d.path);
                    } catch (...) {
                        active.remove(d.path);
                        throw;
                    }
                    for (int k = start; k < deps.items.size(); ++k)
                        intersect(d.platforms, deps.items[k].platforms);
                    active.remove(d.path);
                    done.insert(d.path, d.platforms);
                    deps.modules.append({d.path, std::move(module)});
                } else
                    d.platforms = done.value(d.path);
            } catch (const Error &error) {
                d.problem = error.message;
            }
            deps.items << d;
        }
    };
    visit(p, {});
    return deps;
}

static Dependencies inspectResolved(const Project &p, const MacroTarget &target = MacroTarget::host(),
                                    QMap<Str, Project> *cache = nullptr) {
    SourceGraph graph;
    graph.cache = cache;
    return inspectGraph(p, target, graph);
}

static Dependencies inspectForEditor(const Project &p, const MacroTarget &target, bool conditional,
                                     Project &local, QMap<Str, Project> *cache = nullptr) {
    Dependencies deps;
    try {
        local = conditional ? preprocess(p, target) : p;
        deps = inspectResolved(local, target, cache);
    } catch (const Error &error) {
        if (!conditional)
            throw;
        // A #error for this machine should not prevent evaluating Windows
        // export or a different native build. Keep project-level references.
        local = p;
        local.index.remove("宏定义");
        for (const auto &file : p.editableSources())
            local.files[file].clear();
        deps = inspectResolved(local, target, cache);
        deps.preprocessingError = error.message;
    }
    if (conditional)
        deps.x86Blocks += legacyX86Blocks(p);
    return deps;
}
Dependencies Dependencies::inspectTarget(const Project &p, const MacroTarget &target) {
    Project local;
    return inspectForEditor(p, target, usesMacros(p), local);
}
Dependencies Dependencies::inspect(const Project &p) {
    return inspect(p, MacroTarget::host());
}
Dependencies Dependencies::inspect(const Project &p, const MacroTarget &selected) {
    bool conditional = usesMacros(p);
    Project local;
    // Share parsed inputs only for this inspection. An edit saved between
    // builds must be visible even if it keeps the same size and timestamp.
    QMap<Str, Project> cache;
    auto deps = inspectForEditor(p, selected, conditional, local, &cache);
    if (!conditional && !deps.conditionalModules)
        return deps;
    const auto baseline = deps;
    // Classify the whole input graph once. Imported x86 guards split the
    // native targets into two groups. Original-format export is a third
    // group if any source explicitly selects a native replacement.
    bool separateFormat = false;
    auto grouped = [&](const Project &source) {
        return onlyLegacyGuards(source, &separateFormat);
    };
    const bool simple = deps.preprocessingError.isEmpty() && (!conditional || grouped(p)) &&
                        std::all_of(cache.cbegin(), cache.cend(), grouped) &&
                        !(separateFormat && selected.originalFormat);
    const auto legacy = MacroTarget::legacy();
    std::optional<Dependencies> alternate;
    deps.targets.clear();
    for (const auto &os : allPlatforms()) {
        bool enabled = false;
        QStringList processors{"x86_64", "arm64"};
        if (os != "macOS")
            processors << "x86" << "arm";
        if (os == selected.system && !processors.contains(selected.cpu))
            processors << selected.cpu;
        for (const auto &cpu : processors) {
            MacroTarget target{os, cpu};
            try {
                const bool selectedCpu = target.name() == selected.name();
                const bool current = selectedCpu && !selected.originalFormat;
                if (current && !deps.preprocessingError.isEmpty()) {
                    deps.variants[target.name()] = QStringList{deps.preprocessingError};
                    continue;
                }
                auto inspect = [&]() {
                    if (current)
                        return baseline;
                    if (simple) {
                        if ((target.name() == legacy.name()) == (selected.name() == legacy.name()))
                            return baseline;
                        if (!alternate)
                            alternate = inspectResolved(preprocess(p, target), target, &cache);
                        return *alternate;
                    }
                    auto other = preprocess(p, target);
                    if (!deps.conditionalModules && deps.preprocessingError.isEmpty() &&
                        other.files == local.files)
                        return baseline;
                    return inspectResolved(other, target, &cache);
                };
                auto variant = inspect();
                if (target.name() == legacy.name())
                    deps.legacyErrors = variant.legacyErrors;
                auto issues = variant.problems(os);
                if (!variant.targets.contains(os) && issues.isEmpty())
                    issues << "没有共同的目标平台";
                deps.variants[target.name()] = issues;
                if (variant.targets.contains(os) && (os != selected.system || selectedCpu))
                    enabled = true;
            } catch (const Error &error) {
                deps.variants[target.name()] = QStringList{error.message};
                if (target.name() == legacy.name())
                    deps.legacyErrors = QStringList{error.message};
            }
        }
        if (enabled)
            deps.targets << os;
    }
    // Native Win32 code may use the portable runtime. Exporting .e/.ec
    // follows its own branch, including inside a referenced source project.
    if (!simple || separateFormat) {
        const auto original = MacroTarget::original();
        try {
            deps.legacyErrors = inspectResolved(preprocess(p, original), original, &cache).legacyErrors;
        } catch (const Error &error) {
            deps.legacyErrors = QStringList{error.message};
        }
    }
    return deps;
}
static QStringList libraryDirectives(const Str &text, const Str &file, const Json &definitions,
                                     const QVector<MacroTarget> &targets) {
    QStringList declarations;
    auto collect = [&](const Str &source) {
        for (const auto &line : source.split('\n')) {
            auto s = line.trimmed();
            if ((s.startsWith('.') || s.startsWith("．")) && Lexer(s).next().spelling == ".支持库")
                declarations << s;
        }
    };
    collect(text);
    for (const auto &target : targets) {
        try {
            collect(expandSource(text, file, definitions, target, false, true).text);
        } catch (const Error &) {
            // The build checks the selected source with its final definitions.
        }
    }
    declarations.removeDuplicates();
    return declarations;
}
QStringList Dependencies::supportProjects(const Project &p, bool transitive) const {
    auto result = sourceProjects(p, transitive);
    for (const auto &module : modules)
        result << sourceProjects(module.project, transitive);
    result.removeDuplicates();
    return result;
}
QStringList Dependencies::buildInputs(const Project &p, const Str &entry, const MacroTarget &target,
                                      bool scan, QStringList *supports) {
    auto collect = [&](const Project &active) {
        auto deps = inspectResolved(active, target);
        if (supports)
            *supports = deps.supportProjects(active, false);
        return deps.inputs(active, entry);
    };
    if (!scan || !usesMacros(p)) {
        auto active = preprocess(p, target);
        return collect(active);
    }
    // CMake runs this before target_compile_definitions and configuration
    // generator expressions are known. Watch literal libraries in every
    // branch as well as any that the known definitions already resolve.
    Project index = p;
    const auto definitions = p.index.value("宏定义").toObject();
    index.index.remove("宏定义");
    for (const auto &file : p.editableSources()) {
        auto declarations = libraryDirectives(utf8(p.files.value(file)), file, definitions, {target});
        index.files[file] = declarations.join('\n').toUtf8();
    }
    return collect(index);
}

QStringList Dependencies::inputs(const Project &p, const Str &entry) const {
    QStringList result{QFileInfo(entry).absoluteFilePath()};
    auto members = [&](const Str &path, const Project &project) {
        if (!path.endsWith(".eproj", Qt::CaseInsensitive))
            return;
        // Use the on-disk index. Legacy interface migration can remove
        // members from the in-memory project while they remain build inputs.
        auto index = readProjectIndex(readFile(path));
        for (auto kind : {"源码", "窗口", "支持库", "资源"})
            for (auto member : index[kind].toArray())
                result << QDir(project.root).absoluteFilePath(member.toString());
    };
    members(entry, p);
    for (const auto &module : modules)
        members(module.path, module.project);
    for (auto &file : supportProjects(p, true)) {
        result << file;
        const auto lib = Project::read(file);
        for (auto category : {"源码", "资源", "支持库"})
            for (auto &member : lib.paths(category))
                result << QDir(lib.root).absoluteFilePath(member);
    }
    for (const auto &item : items) {
        if (item.kind == DependencyKind::External)
            continue;
        auto file = item.path;
        if (file.isEmpty() && item.builtin && safeName(item.name) == item.name) {
            auto owner = item.owner.isEmpty() ? entry : item.owner;
            file = actualFile(libraryPath(owner), libraryFile(item.name));
        }
        if (!file.isEmpty() && QFileInfo(file).isFile())
            result << file;
    }
    result.removeDuplicates();
    return result;
}

QStringList Dependencies::problems(const Str &requestedTarget) const {
    Str target;
    try {
        target = nativeTargetName(requestedTarget, !variants.isEmpty());
    } catch (const Error &error) {
        return {error.message};
    }
    QStringList result;
    if (!target.isEmpty() && variants.isEmpty() && !preprocessingError.isEmpty())
        result << preprocessingError;
    if (!target.isEmpty() && !variants.isEmpty()) {
        if (variants.contains(target))
            return variants.value(target);
        if (selectedTarget.startsWith(target + "-"))
            return variants.value(selectedTarget);
        for (auto it = variants.cbegin(); it != variants.cend(); ++it) {
            if (!it.key().startsWith(target + "-"))
                continue;
            if (it.value().isEmpty())
                return {};
            for (const auto &message : it.value())
                result << it.key() + "  " + message;
        }
        if (!result.isEmpty())
            return result;
    }
    for (auto &d : items) {
        auto where = d.owner.isEmpty() ? Str{} : QFileInfo(d.owner).fileName() + " 引用的";
        auto label = where + d.label() + " " + d.name;
        if (d.missing())
            result << label + "  " + d.problem;
        if (!target.isEmpty() && !d.nativeIssue.isEmpty())
            result << label + "  " + d.nativeIssue;
        if (!target.isEmpty() && !d.platforms.contains(target) &&
            (!d.platforms.isEmpty() || !d.restrictions.isEmpty())) {
            auto location =
                d.kind == DependencyKind::External ? "  " + d.key + "  " + d.description : Str{};
            if (!d.restrictions.isEmpty())
                location += "  " + d.restrictions.join("，");
            result << label +
                          (d.platforms.isEmpty() ? Str("  缺少共同平台")
                                                 : "  仅支持 " + d.platforms.join("、")) +
                          "，当前目标为 " + target + location;
        }
    }
    result.removeDuplicates();
    return result;
}
QStringList Dependencies::nativeTargets() const {
    if (!variants.isEmpty()) {
        QStringList result;
        for (auto &os : targets)
            for (auto it = variants.cbegin(); it != variants.cend(); ++it) {
                if (!it.value().isEmpty() || !it.key().startsWith(os + "-"))
                    continue;
                if (selectedTarget.startsWith(os + "-") && it.key() != selectedTarget)
                    continue;
                result << os;
                break;
            }
        return result;
    }
    for (const auto &d : items)
        if (d.missing() || !d.nativeIssue.isEmpty())
            return {};
    return targets;
}
Str Dependency::implementation() const {
    if (missing())
        return problem;
    if (!nativeIssue.isEmpty())
        return nativeIssue;
    if (!library.sourceProject.isEmpty())
        return "易语言源码    " + QDir::toNativeSeparators(library.sourceProject) +
               (restrictions.isEmpty() ? Str{} : "    " + restrictions.join("，"));
    if (builtin)
        return restrictions.isEmpty() ? Str("内置原生实现") : "内置原生实现    " + restrictions.join("，");
    return path.isEmpty() ? description : QDir::toNativeSeparators(path);
}
void Dependencies::check(const Str &target) const {
    auto errors = problems(target);
    require(errors.isEmpty(), errors.join("\n"));
    const auto name = nativeTargetName(target, !variants.isEmpty());
    require(variants.contains(name) || targets.contains(name), "引用的支持库或外部命令没有共同的目标平台");
}
Str Dependencies::architectureNotice() const {
    if (!x86Blocks)
        return {};
    return Str("含 %1 处原版 x86 条件块。其他架构跳过原实现，请在 #否则 分支补充对应实现。").arg(x86Blocks);
}
Str Dependencies::summary() const {
    QStringList lines;
    lines << "当前目标    " + (selectedTarget.isEmpty() ? MacroTarget::host().name() : selectedTarget);
    if (x86Blocks)
        lines << architectureNotice();
    if (!preprocessingError.isEmpty())
        lines << "当前目标预处理失败    " + preprocessingError;
    bool missing = !problems().isEmpty();
    auto native = nativeTargets();
    lines << Str("依赖声明的平台    ") + (targets.isEmpty() ? "无共同目标" : targets.join("、"));
    lines << Str("原生目标    ") + (missing && variants.isEmpty() ? "依赖未齐，待核实"
                                    : native.isEmpty()            ? "暂无可用目标"
                                                                  : native.join("、"));
    lines << (legacyErrors.isEmpty() ? "原格式    Windows 版易语言，导出时检查格式兼容性"
                                     : "无法导出原格式    " + legacyErrors.join("\n"));
    for (auto &d : items) {
        auto label = d.label() + "    " + d.name;
        auto status = d.implementation();
        if (!d.path.isEmpty() && !d.nativeIssue.isEmpty())
            status += "    " + QDir::toNativeSeparators(d.path);
        if (!d.owner.isEmpty())
            label = QFileInfo(d.owner).fileName() + " → " + label;
        lines << label + "    " + d.platforms.join("、") + "    " + status;
    }
    for (auto it = variants.cbegin(); it != variants.cend(); ++it)
        lines << it.key() + "    " + (it.value().isEmpty() ? Str("依赖可用") : it.value().join("，"));
    lines << "平台筛选仅检查依赖。使用“检查程序”验证 LLVM 前端是否支持所用命令。";
    return lines.join("\n");
}
void prepareLegacyTarget(Project &p, const Source &source) {
    require(!isSupport(p), "源码支持库请通过 CMake 构建，不能导出成原格式程序");
    for (const auto &unit : source.units)
        for (const auto &method : unit.methods)
            if (method.head.fields.value(1).endsWith("[]"))
                method.head.error("原版不支持子程序直接返回数组，请使用参考数组参数");
    require(p.index["源码支持库"].toArray().isEmpty(), "源码支持库依赖没有原版接口，不能导出为 .e 或 .ec");
    Dependencies::materializeLibraries(p);
    std::optional<LibraryUse> use;
    for (auto &l : source.declarations)
        if (l.directive == "外部命令")
            l.error(".外部命令 " + l.name() + " 不能导出到 .e 或 .ec，原格式仅支持 Windows 的 .DLL命令");
    for (auto &file : p.paths("支持库")) {
        auto ref = json(p.files.value(file));
        auto port = nativeLibrary(ref["名称"].toString(), ref["标识"].toString());
        require(port.name != "ePlatform", "跨平台系统接口 ePlatform 不能导出为 .e 或 .ec");
        if (!port.extensionCommands.isEmpty()) {
            if (!use)
                use.emplace(p);
            for (const auto &name : port.extensionCommands)
                if (use->referenced(name))
                    fail("原版支持库 " + port.name + " 不含扩展命令 " + name);
        }
        require(libraryTargets(ref).contains("Windows"),
                "支持库 " + ref["名称"].toString() + " 缺少 Windows 实现，不能导出到原格式");
    }
}
static void saveLibrary(Project &p, const Library &lib, const Str &file, bool fromSource) {
    for (auto &f : p.paths("支持库")) {
        auto ref = json(p.files[f]);
        require(guid(ref["标识"].toString()) != guid(lib.guid) &&
                    ref["名称"].toString().compare(lib.name, Qt::CaseInsensitive),
                "已经引入这个支持库");
    }
    auto full = describeLibrary(lib, relative(p, file));
    if (fromSource)
        full["按源码引用"] = true;
    p.add("支持库", p.uniquePath("支持库", lib.name, ".elib"), dump(full));
    rememberSelection(p, file);
}
void Dependencies::addLibrary(Project &p, const Str &file) {
    if (file.endsWith(".eproj", Qt::CaseInsensitive))
        return addSupport(p, file);
    saveLibrary(p, Library::fromFile(file), file, false);
}
void Dependencies::addNativeLibrary(Project &p, const Str &name) {
    auto lib = nativeLibrary(name);
    require(!lib.name.isEmpty(), "没有内置支持库 " + name);
    for (const auto &path : p.paths("支持库")) {
        auto ref = json(p.files.value(path));
        require(ref["名称"].toString().compare(lib.name, Qt::CaseInsensitive) &&
                    guid(ref["标识"].toString()) != guid(lib.guid),
                "已经引入这个支持库");
    }
    p.add("支持库", p.uniquePath("支持库", lib.name, ".elib"), dump(describeLibrary(lib, {})));
}
void Dependencies::materializeLibraries(Project &p) {
    auto declarations = imports(p);
    auto paths = activeLibraries(p, declarations);
    auto saved = p.paths("支持库");
    if (saved != paths) {
        for (const auto &name : saved)
            if (!paths.contains(name))
                p.files.remove(name);
        p.index["支持库"] = List::fromStringList(paths);
    }
    QSet<Str> existing;
    for (const auto &file : paths)
        existing.insert(json(p.files.value(file))["名称"].toString().toCaseFolded());
    if (!p.index.contains("原格式") && !existing.contains("krnln")) {
        auto core = Project::create("核心", false);
        auto file = p.uniquePath("支持库", "krnln", ".elib");
        p.files[file] = core.files[core.paths("支持库").first()];
        paths.prepend(file);
        p.index["支持库"] = List::fromStringList(paths);
        existing.insert("krnln");
    }
    // In standalone .ecc files the directive is the only record of a reference.
    // Append new libraries, preserving the numeric indices of imported ones.
    for (auto &l : declarations)
        if (l.directive == "支持库") {
            auto name = libraryName(l);
            if (existing.contains(name.toCaseFolded()))
                continue;
            if (name.isEmpty())
                l.error("请输入支持库名称");
            auto lib = nativeLibrary(name);
            if (lib.name.isEmpty()) {
                auto path = findFile(p, {}, libraryFile(name), false);
                if (path.isEmpty())
                    l.error("未找到 " + libraryFile(name));
                addLibrary(p, path);
            } else
                addNativeLibrary(p, name);
            existing.insert(name.toCaseFolded());
        }
}
static void checkSourceCycle(const Project &client, const Project &child) {
    if (!child.entryPath.endsWith(".eproj", Qt::CaseInsensitive))
        return;
    QSet<Str> active, done;
    if (!client.entryPath.isEmpty())
        active.insert(QFileInfo(client.entryPath).canonicalFilePath());
    std::function<void(const Project &)> visit = [&](const Project &p) {
        const auto path = QFileInfo(p.entryPath).canonicalFilePath();
        require(!active.contains(path), "循环引用 " + path);
        require(active.size() < 32 && done.size() < 512, "易模块嵌套或引用数量过多");
        active.insert(path);
        for (auto item : p.index.value("模块").toArray()) {
            auto ref = moduleRef(item);
            auto name = ref["路径"].toString();
            if (!name.endsWith(".eproj", Qt::CaseInsensitive))
                continue;
            auto target = findFile(p, name, {}, true);
            if (target.isEmpty() || done.contains(target))
                continue;
            require(!active.contains(target), "循环引用 " + target);
            visit(Project::read(target));
        }
        active.remove(path);
        done.insert(path);
    };
    visit(child);
}
void Dependencies::addModule(Project &p, const Str &file, bool buildOverride) {
    require(moduleFile(file), "请选择易模块工程 .eproj 或 .ec");
    QFileInfo info(file);
    require(info.isFile(), "找不到易模块 " + file);
    const auto canonical = info.canonicalFilePath();
    if (!p.entryPath.isEmpty())
        require(QFileInfo(p.entryPath).canonicalFilePath() != canonical, "易模块不能引用自身 " + file);
    auto refs = p.index.value("模块").toArray();
    int replace = -1;
    for (int i = 0; i < refs.size(); ++i) {
        auto ref = moduleRef(refs.at(i));
        auto path = ref["路径"].toString();
        auto name = basename(path);
        bool sameFile = QFileInfo(QDir(p.root), path).canonicalFilePath() == canonical;
        if (sameFile && buildOverride) {
            rememberSelection(p, file);
            return;
        }
        bool sameName = !name.compare(info.fileName(), Qt::CaseInsensitive);
        bool migrate =
            name.endsWith(".ec", Qt::CaseInsensitive) && file.endsWith(".eproj", Qt::CaseInsensitive) &&
            !QFileInfo(name).completeBaseName().compare(info.completeBaseName(), Qt::CaseInsensitive);
        if (migrate || (buildOverride && sameName)) {
            require(replace < 0, "同名易模块引用不唯一，请在依赖配置中选择要替换的文件 " + name);
            replace = i;
        } else
            require(!sameFile && !sameName, "易模块已存在 " + file);
    }
    auto module = e::open(file);
    require(module.index["类型"] == "易模块", "文件不是易模块 " + file);
    checkSourceCycle(p, module);
    rememberSelection(p, file);
    if (replace < 0)
        refs.append(Json{{"名称", info.completeBaseName()}, {"路径", relative(p, file)}});
    else {
        // Retain the original interface and its numeric IDs for .e export.
        auto ref = moduleRef(refs.at(replace));
        ref["路径"] = relative(p, file);
        refs[replace] = ref;
    }
    p.index["模块"] = refs;
}
void Dependencies::locate(Project &p, int index, const Str &file) const {
    require(index >= 0 && index < items.size(), "请选择要定位的依赖");
    auto &d = items[index];
    require(QFileInfo(file).isFile(), "找不到文件 " + file);
    if (d.kind == DependencyKind::Module) {
        auto module = e::open(file);
        require(moduleFile(file) && module.index["类型"] == "易模块", "需要易模块工程 .eproj 或 .ec");
        checkSourceCycle(p, module);
        rememberSelection(p, file);
        if (!d.owner.isEmpty()) {
            auto overrides = p.index.value("依赖位置").toObject();
            overrides[basename(d.requested)] = relative(p, file);
            p.index["依赖位置"] = overrides;
            return;
        }
        auto refs = p.index.value("模块").toArray();
        int i = d.key.toInt();
        auto ref = moduleRef(refs.at(i));
        ref["路径"] = relative(p, file);
        refs[i] = ref;
        p.index["模块"] = refs;
    } else if (d.kind == DependencyKind::Library) {
        if (d.key.startsWith("@support/")) {
            auto lib = loadSupport(file, MacroTarget::host());
            if (!d.missing())
                require(!lib.name.compare(d.name, Qt::CaseInsensitive), "支持库名称不匹配 " + lib.name);
            auto refs = p.index["源码支持库"].toArray();
            refs[d.key.section('/', 1).toInt()] = relative(p, file);
            p.index["源码支持库"] = refs;
            return;
        }
        if (!d.owner.isEmpty() || d.key.isEmpty()) {
            Json ref{{"名称", d.name}};
            if (!d.owner.isEmpty() && !d.key.isEmpty())
                for (auto &m : modules)
                    if (m.path == d.owner && m.project.files.contains(d.key))
                        ref = json(m.project.files[d.key]);
            auto lib = verifyLibrary(ref, file);
            if (d.owner.isEmpty())
                saveLibrary(p, lib, file, true);
            else {
                auto overrides = p.index.value("依赖位置").toObject();
                overrides[libraryFile(d.name)] = relative(p, file);
                p.index["依赖位置"] = overrides;
            }
        } else {
            auto ref = json(p.files[d.key]);
            auto lib = verifyLibrary(ref, file);
            ref["路径"] = relative(p, file);
            rememberSelection(p, file);
            ref["引用"] = describeLibrary(lib, {})["引用"];
            p.files[d.key] = dump(ref);
        }
    } else
        fail("外部命令在源码中指定库名");
}
// Saving a standalone source as a project can move it away from a local
// SDK. Remember only discoveries that the new search path would lose or
// shadow. Keep them conditional even when the current OS skips that branch.
static void rememberLocalLibraries(Project &p, const Project &destination) {
    QSet<Str> known;
    for (const auto &file : p.paths("支持库"))
        known.insert(json(p.files.value(file))["名称"].toString().toCaseFolded());
    const auto definitions = p.index.value("宏定义").toObject();
    QVector<MacroTarget> targets{MacroTarget::legacy(), MacroTarget::original()};
    for (const auto &os : allPlatforms())
        targets << MacroTarget{os, "x86_64"} << MacroTarget{os, "arm64"};
    for (const auto &file : p.editableSources()) {
        auto source = p.files.value(file);
        if (!source.contains("支持库"))
            continue;
        auto text = utf8(source);
        auto expand = !definitions.isEmpty() || hasDirectives(text);
        auto lines = libraryDirectives(text, file, definitions, expand ? targets : QVector<MacroTarget>{});
        for (const auto &line : lines) {
            try {
                auto name = libraryName(splitLine(line, 0, file));
                if (name.isEmpty() || known.contains(name.toCaseFolded()))
                    continue;
                known.insert(name.toCaseFolded());
                Json ref{{"名称", name}};
                if (builtin(ref))
                    continue;
                auto request = libraryFile(name);
                auto found = findFile(p, {}, request, false);
                if (found.isEmpty() || found == findFile(destination, {}, request, false))
                    continue;
                saveLibrary(p, verifyLibrary(ref, found), found, true);
            } catch (const Error &) {
                // An unfinished directive or an unreadable SDK must not block
                // saving. The IDE diagnoses it when its branch is selected.
            }
        }
    }
}
void Dependencies::rebase(Project &p, const Str &directory) {
    QDir root(directory);
    Project destination;
    destination.root = root.absolutePath();
    rememberLocalLibraries(p, destination);
    auto support = p.index.value("源码支持库").toArray();
    for (int i = 0; i < support.size(); ++i)
        support[i] = root.relativeFilePath(QDir(p.root).absoluteFilePath(support.at(i).toString()));
    if (!support.isEmpty())
        p.index["源码支持库"] = support;
    auto move = [&](const Str &path, const Str &fallback, bool module) {
        auto loc = findFile(p, path, fallback, module);
        if (loc.isEmpty())
            return path;
        if ((path.isEmpty() || path.startsWith('$')) &&
            loc == findFile(destination, path, fallback, module))
            return path;
        return root.relativeFilePath(loc);
    };
    for (auto &file : p.paths("支持库")) {
        auto ref = json(p.files.value(file));
        auto path = ref.value("路径").toString();
        if (path.isEmpty() && builtin(ref))
            continue;
        auto next = move(path, libraryFile(ref.value("名称").toString()), false);
        if (path != next) {
            ref["路径"] = next;
            p.files[file] = dump(ref);
        }
    }
    auto refs = p.index.value("模块").toArray();
    for (int i = 0; i < refs.size(); ++i) {
        auto ref = moduleRef(refs[i]);
        ref["路径"] = move(ref.value("路径").toString(), ref.value("原路径").toString(), true);
        refs[i] = ref;
    }
    if (!refs.isEmpty())
        p.index["模块"] = refs;
    auto overrides = p.index.value("依赖位置").toObject();
    for (auto it = overrides.begin(); it != overrides.end(); ++it)
        it.value() = move(it.value().toString(), it.key(), moduleFile(it.key()));
    if (!overrides.isEmpty())
        p.index["依赖位置"] = overrides;
    p.root = destination.root;
}

namespace {
void stripInterfaces(Project &p) {
    // Copied module assets are needed to reconstruct .e. At link time the
    // actual module supplies its own assets under the module directory.
    auto local = p.localResources();
    for (const auto &file : p.paths("资源"))
        if (!local.contains(file))
            p.files.remove(file);
    p.index["资源"] = List::fromStringList(local);
    QSet<Str> skip, types;
    for (auto item : p.index.value("模块").toArray()) {
        auto ref = moduleRef(item);
        for (auto text : ref["接口源码"].toArray())
            skip.insert(text.toString());
        for (auto type : ref["接口类型"].toArray())
            types.insert(type.toString());
    }
    auto files = p.paths("源码");
    for (auto &file : skip) {
        p.files.remove(file);
        files.removeAll(file);
    }
    p.index["源码"] = List::fromStringList(files);
    if (types.isEmpty())
        return;
    for (auto &f : files) {
        auto data = p.files[f];
        if (!data.contains(".数据类型"))
            continue;
        QStringList output;
        bool skipping = false;
        for (auto &s : utf8(data).split('\n')) {
            auto l = splitLine(s, 0, f);
            if (l.directive == "数据类型")
                skipping = types.contains(l.name());
            else if (!l.directive.isEmpty() && l.directive != "成员")
                skipping = false;
            if (!skipping)
                output << s;
        }
        p.files[f] = output.join('\n').toUtf8();
    }
}
QJsonValue renamed(const QJsonValue &v, const QMap<Str, Str> &names, const Str &prefix) {
    if (v.isObject()) {
        auto j = v.toObject();
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it.key() == "原格式")
                continue;
            if (it.key() == "图片" || it.key() == "资源" || it.key() == "底图" || it.key() == "图标") {
                if (it.value().isString() && !it.value().toString().isEmpty())
                    it.value() = prefix + "/" + it.value().toString();
            } else if (it.key() == "名称" || it.key() == "程序集" || it.key() == "父组件")
                it.value() = names.value(it.value().toString(), it.value().toString());
            else if (it.value().isArray() || it.value().isObject())
                it.value() = renamed(it.value(), names, prefix);
        }
        return j;
    }
    if (v.isArray()) {
        List a;
        for (auto item : v.toArray())
            a.append(renamed(item, names, prefix));
        return a;
    }
    return v;
}
void merge(Project &dest, Project src, const Str &folder, const Str &prefix, List &init) {
    stripInterfaces(src);
    // Legacy modules omit private names. Their replacement IDs are local to
    // the file, so qualify them before sharing the main program's namespace.
    auto source = Source::parse(src);
    QMap<Str, Str> names;
    auto qualify = [&](Str name) {
        if (!name.isEmpty())
            names[name] = prefix + name;
    };
    auto start = src.index.value("初始化子程序").toString();
    for (auto &u : source.units) {
        auto isClass = u.head.directive == "类";
        if (!isClass || !u.head.fields.value(2).contains("公开") || u.name().startsWith("_符号_"))
            qualify(u.name());
        for (auto &m : u.methods) {
            if (isClass)
                continue;
            if (m.name() == "_启动子程序" && start.isEmpty())
                start = m.name();
            if (!m.head.fields.value(2).contains("公开") || m.name() == "_启动子程序" ||
                m.name() == "_临时子程序")
                qualify(m.name());
        }
    }
    for (auto &l : source.declarations) {
        auto d = l.directive;
        if (d == "成员" || d == "参数")
            continue;
        if (!l.fields.value(d == "数据类型"   ? 1
                            : d == "DLL命令"  ? 4
                            : d == "外部命令" ? 5
                                              : 2)
                 .contains("公开"))
            qualify(l.name());
    }
    for (auto &name : src.paths("窗口")) {
        auto form = json(src.files[name]);
        qualify(form["名称"].toString());
        for (auto control : form["组件"].toArray()) {
            auto obj = control.toObject()["名称"].toString();
            if (obj.startsWith("_符号_"))
                qualify(obj);
        }
    }
    if (!start.isEmpty())
        init.append(names.value(start, start));
    for (auto name = names.cbegin(); name != names.cend(); ++name)
        dest.linkedOriginalNames.insert(name.value().toCaseFolded(), name.key());
    for (auto &file : src.paths("资源"))
        dest.add("资源", folder + "/" + file, src.files[file]);
    for (auto &file : src.paths("源码")) {
        Str text;
        for (auto &line : utf8(src.files[file]).split('\n')) {
            auto tokens = Lexer(line).all();
            bool asset = false;
            for (auto &t : tokens) {
                if (t.kind == TokenKind::Directive)
                    asset = t.spelling == ".图片" || t.spelling == ".声音" || t.spelling == ".外部文件";
                if (t.kind == TokenKind::Identifier) {
                    if (t.raw.startsWith("_符号_") && !names.contains(t.raw) && !callResultName(t.raw))
                        qualify(t.raw);
                    text += names.value(t.raw, t.raw);
                } else if (asset && t.kind == TokenKind::Text && src.paths("资源").contains(unquote(t.raw)))
                    text += quote(folder + "/" + unquote(t.raw));
                else
                    text += t.raw;
            }
            text += '\n';
        }
        text.chop(1);
        auto path = folder + "/" + file;
        dest.add("源码", path, text.toUtf8());
        dest.linkedSources.insert(path);
        if (src.macroScopes.contains(file))
            dest.macroScopes[path] = src.macroScopes.value(file);
    }
    for (auto &file : src.paths("窗口"))
        dest.add("窗口", folder + "/" + file,
                 dump(renamed(json(src.files[file]), names, folder).toObject()));
}
} // namespace
QStringList Dependencies::embedSourceModules(Project &p) {
    const auto refs = p.index.value("模块").toArray();
    List keep;
    QSet<Str> external;
    for (auto item : refs) {
        const auto ref = moduleRef(item);
        auto path = ref["路径"].toString();
        if (path.endsWith(".eproj", Qt::CaseInsensitive)) {
            require(!ref.contains("原路径"),
                    "原版工程的已保存接口指向 .ec，请先将该源码工程编译为 .ec 并重新定位 " + path);
            continue;
        }
        keep.append(item);
        external.insert(findFile(p, path, ref["原路径"].toString(), true));
    }
    if (keep.size() == refs.size())
        return {};
    // The original IDE has no concept of a source project reference. Flatten
    // only source modules, in dependency order, retaining actual .ec imports.
    auto graph = inspectTarget(p, MacroTarget::original());
    require(graph.preprocessingError.isEmpty(), graph.preprocessingError);
    const auto issues = graph.problems();
    require(issues.isEmpty(), issues.join("\n"));
    require(graph.legacyErrors.isEmpty(), graph.legacyErrors.join("\n"));
    if (keep.isEmpty())
        p.index.remove("模块");
    else
        p.index["模块"] = keep;
    materializeLibraries(p);
    QMap<Str, Json> libraries;
    for (const auto &file : p.paths("支持库")) {
        auto ref = json(p.files.value(file));
        libraries[ref["名称"].toString().toCaseFolded()] = ref;
    }
    for (const auto &d : graph.items) {
        if (d.kind != DependencyKind::Module || !d.owner.endsWith(".eproj", Qt::CaseInsensitive) ||
            !d.path.endsWith(".ec", Qt::CaseInsensitive) || external.contains(d.path))
            continue;
        addModule(p, d.path);
        external.insert(d.path);
    }
    List init;
    int number = 0;
    for (const auto &m : graph.modules) {
        if (!m.path.endsWith(".eproj", Qt::CaseInsensitive))
            continue;
        auto child = m.project;
        materializeLibraries(child);
        for (const auto &file : child.paths("支持库")) {
            auto ref = json(child.files.value(file));
            auto name = ref["名称"].toString();
            auto key = name.toCaseFolded();
            if (libraries.contains(key)) {
                const auto saved = libraries.value(key);
                require((core(saved) && core(ref)) ||
                            guid(saved["标识"].toString()) == guid(ref["标识"].toString()),
                        "同名支持库的标识不一致 " + name);
                continue;
            }
            auto found = findFile(child, ref["路径"].toString(), libraryFile(name), false);
            if (!found.isEmpty())
                ref["路径"] = relative(p, found);
            ref.remove("按源码引用");
            p.add("支持库", p.uniquePath("支持库", name, ".elib"), dump(ref));
            libraries.insert(key, ref);
        }
        ++number;
        auto dir = Str("模块/%1_").arg(number) + safeName(QFileInfo(m.path).fileName());
        merge(p, child, dir, Str("_易模块%1_").arg(number), init);
    }
    QStringList names;
    for (auto value : init)
        names << value.toString();
    return names;
}
Project Dependencies::link(const Project &p, const Str &target) const {
    check(target.isEmpty() ? MacroTarget::host().name() : target);
    if (modules.isEmpty())
        return p;
    Project result = p;
    stripInterfaces(result);
    List init;
    for (int i = 0; i < modules.size(); ++i) {
        auto &m = modules[i];
        auto dir = Str("模块/%1_").arg(i + 1) + safeName(QFileInfo(m.path).fileName());
        merge(result, m.project, dir, Str("_易模块%1_").arg(i + 1), init);
    }
    result.index.remove("模块");
    result.index["模块初始化"] = init;
    return result;
}
} // namespace e
