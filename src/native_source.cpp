#include "native_source.hpp"
#include "native_dispatch.hpp"
#include "dependencies.hpp"
#include "libs/catalog.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>

namespace e::ide {
namespace {
bool compilerSource(const Str &key) {
    return key == "expressions.cpp" || key == "flow.cpp" ||
           (key.startsWith("ir/builtin") && key.endsWith(".cpp"));
}
const QRegularExpression &definitionPattern() {
    // Match a C entry point's definition, excluding prototypes, calls,
    // macros and references in the catalog. The argument list may span lines.
    static const QRegularExpression re(
        R"rx(^[ \t]*(?:extern[ \t]+"C"[ \t]+)?(?:inline[ \t]+)?(?:const[ \t]+)?[A-Za-z_][A-Za-z_0-9:]*[ \t*&]+(e_[a-zA-Z_0-9]+)[ \t]*\([^{};]*\)\s*(?:noexcept\s*)?\{)rx",
        QRegularExpression::MultilineOption);
    return re;
}
const QRegularExpression &includePattern() {
    static const QRegularExpression re(
        R"rx(^[ \t]*#[ \t]*include[ \t]+"((?:\.\./)?(?:libs/|platform/|runtime/|ir/)?[a-zA-Z_0-9]+\.hpp)")rx",
        QRegularExpression::MultilineOption);
    return re;
}
struct RuntimeSources {
    QHash<Str, NativeDefinition> symbols;
    QSet<Str> files;
    QHash<Str, Str> anchors;
    QHash<Str, Str> keys;
    QHash<Str, QHash<Str, Str>> includes;
    QHash<Str, QSet<Str>> namespaces;
    void indexHeaders(const QDir &root, const QSet<Str> &packaged, const Str &path, const Str &key,
                      const Str &source) {
        keys.insert(path, key);
        if (key.endsWith(".hpp"))
            anchor(path, key, 1, source.section('\n', 0, 0));
        const auto directory = QFileInfo(key).path();
        auto headers = includePattern().globalMatch(source);
        while (headers.hasNext()) {
            const auto name = headers.next().captured(1);
            // Follow the compiler's local-then-root search order, but only
            // for headers explicitly included in the developer kit.
            auto target = QDir::cleanPath(directory + "/" + name);
            if (!packaged.contains(target))
                target = name;
            if (packaged.contains(target))
                includes[path].insert(name, root.absoluteFilePath(target));
        }
        static const QRegularExpression scope(R"rx(^namespace +([A-Za-z_][A-Za-z_0-9:]*) *\{)rx",
                                              QRegularExpression::MultilineOption);
        auto scopes = scope.globalMatch(source);
        while (scopes.hasNext()) {
            auto name = scopes.next().captured(1);
            do {
                namespaces[path].insert(name);
                name = name.section("::", 1);
            } while (!name.isEmpty());
        }
    }
    NativeDefinition helper(const Str &file, const Str &qualified) const {
        // Follow only literal, project-local includes recorded when indexing
        // this build. Never open a path supplied by the call site or an SDK.
        auto name = qualified.section("::", -1);
        auto scope = qualified.section("::", 0, -2);
        if (!scope.isEmpty()) {
            auto local = symbols.constFind(keys.value(file) + "::" + qualified);
            if (local != symbols.cend())
                return *local;
        }
        QSet<Str> visited;
        QVector<Str> pending{file};
        NativeDefinition found;
        while (!pending.isEmpty()) {
            auto path = pending.takeLast();
            if (visited.contains(path) || !keys.contains(path))
                continue;
            visited.insert(path);
            if (scope.isEmpty() || namespaces.value(path).contains(scope)) {
                auto it = symbols.constFind(keys[path] + "::" + name);
                if (it != symbols.cend()) {
                    if (it->file.isEmpty() || !found.file.isEmpty())
                        return {};
                    if (path == file)
                        return *it;
                    found = *it;
                }
            }
            for (const auto &header : includes.value(path))
                pending.append(header);
        }
        return found;
    }
    void anchor(const Str &path, const Str &symbol, int line, const Str &text) {
        // A duplicate definition (platform branches or overloaded helpers)
        // cannot be resolved by a textual call alone.
        if (symbols.contains(symbol)) {
            symbols[symbol] = {};
            return;
        }
        symbols.insert(symbol, {path, symbol, line});
        anchors.insert(symbol, text.trimmed());
        files.insert(path);
    }
    void indexHelpers(const QFileInfo &file, const Str &source) {
        // File-scope functions and out-of-class definitions. Keep the latter
        // qualified so a bare call cannot resolve to another type's method.
        static const QRegularExpression helper(
            R"rx(^(?:(?:inline|static|constexpr|const) +)*[A-Za-z_][A-Za-z_0-9:]*(?:<[\w:, ]+>)?[ \t*&]+([A-Za-z_][A-Za-z_0-9:]*) *\([^{};()]*\)\s*(?:const\s*)?(?:noexcept\s*)?\{)rx",
            QRegularExpression::MultilineOption);
        const auto path = QDir::cleanPath(file.absoluteFilePath());
        auto matches = helper.globalMatch(source);
        int offset = 0, line = 1;
        while (matches.hasNext()) {
            const auto match = matches.next();
            auto name = match.captured(1);
            if (name.startsWith("e_"))
                continue;
            int start = match.capturedStart();
            line += source.midRef(offset, start - offset).count('\n');
            offset = start;
            auto end = source.indexOf('\n', start);
            anchor(path, keys.value(path) + "::" + name, line,
                   source.mid(start, end < 0 ? -1 : end - start));
        }
    }
    // Qt components route many methods through one switch. Index its actual
    // branches by the original command number. Only runtime units that use
    // SDK ordinals directly belong here (e.g. drawing uses remapped numbers).
    void indexDispatch(const QFileInfo &file, const Str &source) {
        static const QHash<Str, Str> units{
            {"accordion", "iext3"},   {"advancedtabs", "iext3"}, {"items", "iext"},
            {"extra", "iext"},        {"richedit", "iext2"},     {"animation", "iext2"},
            {"iext5", "iext5"},       {"grid", "eGrid"},         {"codeedit", "CodeStyleEdit"},
            {"figures", "Figures"},   {"jedi", "jedi"},          {"vclbase", "vclbase"},
            {"htmlview", "HtmlView"}, {"logo", "ELogoPanel"},    {"vectorframe", "EVectorAFrame"},
            {"oa", "eOALib"},         {"capture", "twain"},      {"extmenu", "ExtMenu"},
            {"script", "script"},     {"endpoints", "krnln"},    {"datasource", "krnln"},
            {"lists", "krnln"},       {"files", "krnln"},        {"canvas", "krnln"},
            {"printer", "krnln"},     {"drawing", "iext2"}};
        const auto lib = units.value(file.baseName());
        if (lib.isEmpty() || file.suffix() != "cpp")
            return;
        // Ignore comments, strings, nested switches on other values, and
        // cases belonging to unrelated functions in the same source file.
        static const QRegularExpression tokens(
            R"rx(//[^\n]*|/\*[\s\S]*?\*/|R"(?<raw>[\w]{0,16})\([\s\S]*?\)\k<raw>"|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|)rx"
            R"rx(\bswitch\s*\(\s*(?<selector>op)\s*\)\s*\{|[{}]|\bcase\s+(?<ordinal>\d+)\s*:|)rx"
            R"rx(^[ \t]*(?:else\s+)?if\s*\(\s*(?:type\s*==\s*\d+\s*&&\s*)?(?<test>op\s*==\s*\d+(?:\s*\|\|\s*op\s*==\s*\d+)*)\s*\))rx",
            QRegularExpression::MultilineOption);
        static const QRegularExpression number(R"(\d+)");
        auto matches = tokens.globalMatch(source);
        const auto path = QDir::cleanPath(file.absoluteFilePath());
        int offset = 0, line = 1, depth = 0;
        QVector<int> switches;
        QHash<int, int> guards, cases;
        while (matches.hasNext()) {
            auto token = matches.next();
            if (token.capturedStart("selector") >= 0) {
                switches.append(++depth);
                continue;
            }
            if (token.capturedLength() == 1) {
                if (source.at(token.capturedStart()) == '{')
                    ++depth;
                else {
                    if (!switches.isEmpty() && switches.last() == depth)
                        switches.removeLast();
                    --depth;
                }
                continue;
            }
            bool label = token.capturedStart("ordinal") >= 0;
            if (label ? (switches.isEmpty() || switches.last() != depth)
                      : (token.capturedStart("test") < 0 || !switches.isEmpty()))
                continue;
            const int start = token.capturedStart();
            line += source.midRef(offset, start - offset).count('\n');
            offset = start;
            auto &table = label ? cases : guards;
            auto ordinals = number.globalMatch(token.captured(label ? "ordinal" : "test"));
            while (ordinals.hasNext()) {
                auto ordinal = ordinals.next().captured().toInt();
                table[ordinal] = table.contains(ordinal) ? 0 : line;
            }
        }
        for (auto it = cases.cbegin(); it != cases.cend(); ++it)
            guards[it.key()] = it.value();
        if (guards.isEmpty())
            return;
        auto lines = source.split('\n');
        for (auto it = guards.cbegin(); it != guards.cend(); ++it) {
            if (!it.value())
                continue;
            auto symbol = lib + " [" + Str::number(it.key()) + "]";
            anchor(path, symbol, it.value(), lines.at(it.value() - 1));
        }
    }
    RuntimeSources() {
        QDir root(QCoreApplication::applicationDirPath() + "/support/runtime");
        if (!root.exists())
            root = QDir(ECC_RUNTIME_ROOT);
        if (QFileInfo(root.path()).isSymLink())
            return;
        const auto buildFiles = Str::fromLatin1(ECC_RUNTIME_FILES).split(',', Qt::SkipEmptyParts);
        const QSet<Str> packaged(buildFiles.cbegin(), buildFiles.cend());
        for (const auto &key : buildFiles) {
            const auto path = QDir::cleanPath(root.absoluteFilePath(key));
            const QFileInfo file(path);
            if (!file.isFile() || file.isSymLink() || QFileInfo(file.absolutePath()).isSymLink() ||
                file.size() > 8 * 1024 * 1024 || file.fileName().endsWith("_catalog.cpp"))
                continue;
            QFile input(path);
            if (!input.open(QIODevice::ReadOnly))
                continue;
            const auto text = Str::fromUtf8(input.readAll());
            indexHeaders(root, packaged, path, key, text);
            if (compilerSource(key)) {
                const auto lines = text.split('\n');
                const auto branches = commandBranches(text);
                for (const auto &branch : branches)
                    anchor(path, "krnln." + branch.command, branch.line, lines.at(branch.line - 1));
            }
            indexHelpers(file, text);
            indexDispatch(file, text);
            auto matches = definitionPattern().globalMatch(text);
            int offset = 0, line = 1;
            while (matches.hasNext()) {
                auto match = matches.next();
                auto name = match.captured(1);
                int start = match.capturedStart(1);
                line += text.midRef(offset, start - offset).count('\n');
                offset = start;
                // Multiple platform-specific definitions are ambiguous.
                if (symbols.contains(name)) {
                    symbols[name] = {};
                    continue;
                }
                symbols.insert(name, {path, name, line});
                files.insert(path);
            }
        }
    }
};
const RuntimeSources &sources() {
    static const RuntimeSources index;
    return index;
}
// A few SDKs give multiple ordinals to the same implementation. The aliases
// refer to entry points (or source-qualified methods), never line numbers.
Str sharedHandler(const Str &name, int op) {
    if (name == "CnCalendar") {
        if ((op >= 30 && op <= 34) || (op >= 50 && op <= 52))
            return "e_calendar_cmd";
    } else if (name == "EChartBar") {
        if (op <= 2)
            return "libs/chart.cpp::chartCommand";
    } else if (name == "EVectorAFrame") {
        if (op >= 34 && op <= 39)
            return "libs/vectorframe.cpp::VectorFrame::command";
    } else if (name == "iext2") {
        if (op == 33 || op == 34)
            return "libs/animation.cpp::animationCommand";
        if (op >= 110 && op <= 114)
            return "libs/drawing.cpp::Drawing::paint";
    } else if (name == "krnln") {
        if ((op >= 15 && op <= 20) || (op >= 38 && op <= 46))
            return "expressions.cpp::Generator::binary";
        if (op == 21)
            return "expressions.cpp::Generator::operation";
        if ((op >= 216 && op <= 228) || op == 230 || op == 232 || op == 432)
            return "e_widget";
        if (op >= 281 && op <= 305)
            return "libs/canvas.cpp::Canvas::invoke";
        if (op >= 312 && op <= 329)
            return "libs/printer.cpp::Printer::invoke";
        // A combo box, a list box and a check list share the list dispatcher.
        if (op == 234 || op == 235)
            op += 12;
        else if (op >= 248 && op <= 252)
            op -= 12;
        else if (op >= 259 && op <= 262)
            op -= 18;
        else if (op == 264 || op == 265)
            op -= 18;
        else if (op >= 266 && op <= 274)
            op -= 30;
        if (op >= 236 && op <= 247)
            return op == 239 ? "e_list_text" : "krnln [" + Str::number(op) + "]";
    }
    return {};
}
} // namespace
NativeDefinition nativeDefinition(const Library &lib, int ordinal) {
    if (lib.name.isEmpty() || ordinal < 0 || lib.implementations.contains(ordinal))
        return {};
    // Only the compiled-in ABI catalog is trusted. In particular an .elib
    // with the correct ordinal but a different command name cannot redirect.
    static const auto database = catalog::wedbLibrary();
    bool core = !lib.name.compare("krnln", Qt::CaseInsensitive) &&
                !lib.guid.compare(database.guid, Qt::CaseInsensitive);
    static const auto sdk = Library::load({}, "krnln");
    const auto port = core ? sdk : nativeLibrary(lib.name, lib.guid);
    if ((!port.sourceProject.isEmpty() && !port.compiledCompanion(ordinal)) ||
        port.unavailableCommands.contains(ordinal) ||
        port.commands.value(ordinal) != lib.commands.value(ordinal))
        return {};
    if (port.commands.value(ordinal).isEmpty())
        return {};
    // SDK snapshots can have the same spelling at the same index but a
    // different receiver, signature or version. Check both the original
    // widget declarations and native ABI entries before exposing a location.
    const auto &prototype = core && database.signatures.contains(ordinal) ? database : port;
    if (prototype.unavailableCommands.contains(ordinal) || !matchesNativeCommand(lib, prototype, ordinal))
        return {};
    auto symbol = (core ? database : port).nativeSymbols.value(ordinal);
    if (core && symbol.isEmpty()) {
        static const QHash<int, Str> handlers{{134, "e_file_action"},
                                              {135, "e_file_action"},
                                              {136, "e_volume"},
                                              {148, "e_find_file"},
                                              {149, "e_file_time"},
                                              {153, "e_temp_name"},
                                              {156, "e_open"},
                                              {157, "e_open"},
                                              {165, "e_stream_read"},
                                              {166, "e_stream_write"},
                                              {167, "e_stream_read"},
                                              {168, "e_stream_write"},
                                              {169, "e_stream_read"},
                                              {170, "e_stream_write"},
                                              {171, "e_stream_value"},
                                              {172, "e_stream_value"},
                                              {186, "e_pref_read"},
                                              {187, "e_pref_number"},
                                              {188, "e_pref_read"},
                                              {189, "e_pref_write"},
                                              {190, "e_pref_remove"},
                                              {215, "e_control_handle"},
                                              {229, "e_popup"},
                                              {231, "e_tab_text"},
                                              {233, "e_dialog"},
                                              {332, "e_command"},
                                              {333, "e_window_message"},
                                              {334, "e_window_message"},
                                              {418, "e_stream_insert"},
                                              {419, "e_stream_insert"},
                                              {420, "e_stream_insert"},
                                              {421, "e_stream_remove"},
                                              {422, "e_setting_read"},
                                              {423, "e_setting_number"},
                                              {424, "e_setting_read"},
                                              {425, "e_setting_write"},
                                              {426, "e_setting_remove"},
                                              {427, "e_setting_exists"},
                                              {428, "e_find_widget"},
                                              {429, "e_visit"},
                                              {430, "e_window_shape"},
                                              {434, "e_host_name"},
                                              {450, "e_tray_icon"},
                                              {451, "e_popup"},
                                              {455, "e_window_snapshot"},
                                              {565, "e_platform_version"},
                                              {623, "e_feedback"},
                                              {647, "e_open_files"},
                                              {674, "e_platform_version"}};
        symbol = handlers.value(ordinal);
    }
    // A method such as 变体型.赋值 can have the same name as a global
    // compiler builtin. Only unqualified commands use the source name index.
    if (core && symbol.isEmpty() && port.group.value(ordinal) >= 0) {
        const auto direct = sources().symbols.value("krnln." + port.commands.value(ordinal));
        if (!direct.file.isEmpty())
            return direct;
    }
    if (!symbol.isEmpty())
        return symbol.startsWith("e_") ? sources().symbols.value(symbol) : NativeDefinition{};
    auto direct = sources().symbols.value(port.name + " [" + Str::number(ordinal) + "]");
    if (!direct.file.isEmpty())
        return direct;
    return sources().symbols.value(sharedHandler(port.name, ordinal));
}
NativeDefinition nativeReference(const Str &file, const Str &text, int column) {
    if (!nativeSourceFile(file) || column < 0 || column > text.size())
        return {};
    const auto header = includePattern().match(text);
    if (header.hasMatch() && column >= header.capturedStart(1) && column <= header.capturedEnd(1)) {
        const auto path = sources().includes.value(file).value(header.captured(1));
        return sources().symbols.value(sources().keys.value(path));
    }
    // Quoted e_* names in the LLVM emitter refer to runtime entry points.
    // Ignore unrelated strings, comments, field access and external methods.
    static const QRegularExpression tokens(
        R"rx(//.*|/\*.*?(?:\*/|$)|'[^']*'|"(e_[A-Za-z_0-9]+)"|"(?:\\.|[^"\\])*"|(?<![\w.>:])\b((?:[A-Za-z_][A-Za-z_0-9]*::)*[A-Za-z_][A-Za-z_0-9]*)\s*(?=\())rx");
    auto matches = tokens.globalMatch(text);
    while (matches.hasNext()) {
        const auto token = matches.next();
        const int group = token.capturedStart(1) >= 0 ? 1 : 2;
        if (token.capturedStart(group) < 0 || column < token.capturedStart(group) ||
            column > token.capturedEnd(group))
            continue;
        auto name = token.captured(group);
        if (name.startsWith("e_")) {
            if (group == 1 && !compilerSource(sources().keys.value(file)))
                return {};
            return sources().symbols.value(name);
        }
        return sources().helper(file, name);
    }
    return {};
}
bool nativeSourceFile(const Str &file) {
    if (!file.endsWith(".cpp") && !file.endsWith(".hpp") && !file.endsWith(".mm"))
        return false;
    return sources().files.contains(file) && QFileInfo(file).isFile() && !QFileInfo(file).isSymLink();
}
bool nativeDefinitionMatches(const Str &file, const Str &source, const Str &symbol, int line) {
    const auto def = sources().symbols.value(symbol);
    if (def.line != line || def.file != file || line < 1 || !nativeSourceFile(file))
        return false;
    int start = 0;
    for (int n = 1; n < line; ++n) {
        auto next = source.indexOf('\n', start);
        if (next < 0)
            return false;
        start = next + 1;
    }
    auto anchor = sources().anchors.constFind(symbol);
    if (anchor != sources().anchors.cend()) {
        auto end = source.indexOf('\n', start);
        return source.mid(start, end < 0 ? -1 : end - start).trimmed() == *anchor;
    }
    auto match = definitionPattern().match(source, start, QRegularExpression::NormalMatch,
                                           QRegularExpression::AnchoredMatchOption);
    return match.hasMatch() && match.captured(1) == symbol;
}
} // namespace e::ide
