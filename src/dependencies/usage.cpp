#include "dependencies/usage.hpp"
#include "dependencies/lookup.hpp"
#include "preprocessor.hpp"

namespace e::resolution {

LibraryUse::LibraryUse(const Project &p) {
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
                        if (previous.kind == TokenKind::Dot && before.spelling.toCaseFolded() == "krnln" &&
                            qualifiedCom.isEmpty())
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
void LibraryUse::restrictTargets(Dependency &dependency, const Library &port) const {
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
Str LibraryUse::unsupported(const Library &lib, const Library &port) const {
    QStringList missing;
    for (const auto &name : lib.types) {
        if (!name.isEmpty() && types.contains(name.toCaseFolded()) && !nativeWidgets().contains(name) &&
            !port.enums.contains(port.types.indexOf(name) + 1) &&
            !port.nativeRecords.contains(port.types.indexOf(name) + 1) &&
            !port.nativeTypes.contains(port.types.indexOf(name) + 1))
            missing << ("类型 " + name + " " + port.unavailableTypes.value(port.types.indexOf(name) + 1))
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
QVector<LibraryRef> activeLibraries(const Project &p, const QVector<Line> &declarations) {
    QSet<Str> selected;
    for (const auto &l : declarations)
        if (l.directive == "支持库")
            selected.insert(libraryName(l).toCaseFolded());
    QVector<LibraryRef> result;
    for (const auto &path : p.paths("支持库")) {
        const auto ref = json(p.files.value(path));
        if (!ref["按源码引用"].toBool() || selected.contains(ref["名称"].toString().toCaseFolded()))
            result.append(LibraryRef{path, ref});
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
QStringList libraryDirectives(const Str &text, const Str &file, const Json &definitions,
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
} // namespace e::resolution
