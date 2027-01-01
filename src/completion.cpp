#include "completion.hpp"
#include "native_source.hpp"
#include "dependencies.hpp"
#include "libs/pinyin.hpp"
#include <QRegularExpression>
#include <algorithm>

namespace e::ide {
namespace {
using K = TokenKind;
const QStringList declarations =
    Str("版本 支持库 程序集 类 程序集变量 类变量 子程序 构造 析构 参数 局部变量 全局变量 数据类型 成员 DLL命令 外部命令 常量 图片 声音 长文本 外部文件")
        .split(' ');
const QStringList controlFlow =
    Str("如果 如果真 如果结束 如果真结束 否则 判断开始 判断 默认 判断结束 计次循环首 计次循环尾 变量循环首 变量循环尾 判断循环首 判断循环尾 循环判断首 循环判断尾 作用域 作用域结束 自动释放")
        .split(' ');
const QStringList typeFields =
    Str("参数 成员 程序集变量 类变量 子程序 DLL命令 外部命令 局部变量 全局变量 类").split(' ');
const QStringList primitives =
    Str("整数型 字节型 短整数型 长整数型 小数型 双精度小数型 逻辑型 文本型 字节集 日期时间型 子程序指针")
        .split(' ');
const QStringList constants = Str("常量 图片 声音 外部文件 长文本").split(' ');
bool eq(const Str &a, const Str &b) {
    return !a.compare(b, Qt::CaseInsensitive);
}
Symbol make(Str name, Str kind, Str type = {}, Str owner = {}) {
    Symbol s;
    s.name = name;
    s.category = kind;
    s.owner = owner;
    s.type = type;
    s.initials = CompletionIndex::initials(name);
    return s;
}
// Only a complete spelling may change the source automatically. Prefixes
// and substring matches are useful in the list but require a selection.
int spellingRank(const Str &code, const Symbol &s, bool exact, const EditorSettings &settings) {
    if (code.isEmpty())
        return exact ? -1 : 0;
    auto &name = s.name;
    if (eq(code, name))
        return 0;
    bool latin = code.front().unicode() < 128 ||
                 std::any_of(code.cbegin(), code.cend(), [](QChar c) { return c >= 'a' && c <= 'z'; });
    bool pinyinMode = settings.mode == EditorSettings::Pinyin;
    bool doubleMode = settings.mode == EditorSettings::DoublePinyin;
    // Complete English SDK spellings work in either pinyin mode too.
    // Exact source identifiers above always take precedence.
    if (latin && !s.english.isEmpty() && eq(code, s.english))
        return 1;
    if (latin && pinyinMode && (s.initials == code || pinyin::spelling(code, name)))
        return 1;
    if (latin && doubleMode && pinyin::doubleInput(code, name, settings.southern, false))
        return 1;
    if (latin && pinyinMode && settings.southern && code.size() > 1 && pinyin::spelling(code, name, true))
        return 2;
    if (exact)
        return -1;
    if (name.startsWith(code, Qt::CaseInsensitive))
        return 2;
    if (pinyinMode && (s.initials.startsWith(code) || (latin && pinyin::completion(code, name))))
        return 3;
    if (latin && doubleMode && pinyin::doubleInput(code, name, settings.southern, true))
        return 3;
    if (latin && s.english.startsWith(code, Qt::CaseInsensitive))
        return settings.mode == EditorSettings::English ? 3 : 4;
    if (latin && pinyinMode && settings.southern && pinyin::completion(code, name, true))
        return 4;
    if (name.contains(code, Qt::CaseInsensitive))
        return 4;
    if (pinyinMode && code.size() > 1 && s.initials.contains(code))
        return 5;
    return -1;
}
int priority(const Symbol &s, int spelling, int distance) {
    int score = spelling * 10000 + distance * 100;
    if ((spelling == 1 || spelling == 2) && (s.category == "逻辑值" || s.category == "流程控制"))
        score -= 1000;
    return score;
}
bool isCommand(const Symbol &s) {
    return s.category == "命令" || (s.category == "流程控制" && s.callable && !s.unit.isEmpty());
}
// Keep the short completion signature separately. The library pane, F1 and
// expanded arguments share the SDK's parameter and platform descriptions.
Str commandHelp(const Symbol &s, int active = -1) {
    static const QMap<Str, Str> aliases{
        {"通用型", "all"},     {"字节型", "byte"},         {"短整数型", "short"},      {"整数型", "int"},
        {"长整数型", "int64"}, {"小数型", "float"},        {"双精度小数型", "double"}, {"逻辑型", "bool"},
        {"文本型", "text"},    {"日期时间型", "DateTime"}, {"子程序指针", "SubPtr"}};
    QStringList args, details;
    int start = active < 0 ? 0 : s.variadic ? qMin(active, s.args.size() - 1) : active;
    for (int i = qMax(start, 0); i < s.args.size(); ++i) {
        auto arg = s.args.at(i);
        bool optional = arg.startsWith('[') && arg.endsWith(']');
        if (optional)
            arg = arg.mid(1, arg.size() - 2);
        auto fields = arg.section(" ＝ ", 0, 0).split(' ');
        auto name = fields.value(0), type = fields.value(1);
        // ARG_INFO.m_dwState distinguishes a writable array from array data.
        // Native signatures and saved interfaces can lack this SDK metadata.
        Str mode;
        Id flags = 0;
        if (s.abi && i < s.abi->parameters.size()) {
            flags = s.abi->parameters[i].flags;
            if (flags & 16)
                mode = "变量/变量数组";
            else if (flags & 8)
                mode = "变量数组";
            else if (flags & 4)
                mode = "变量";
            else if (flags & 32)
                mode = "数组";
        } else {
            if (fields.contains("参考"))
                mode = "变量";
            if (fields.contains("数组"))
                mode += "数组";
        }
        if (active < 0) {
            auto label = type + mode + " " + name;
            if (s.defaults.contains(i))
                label += " ＝ " + s.defaults.value(i);
            args << (optional ? "[" + label + "]" : label);
        }
        auto alias = aliases.value(type);
        if (!alias.isEmpty())
            type += " (" + alias + ")";
        Str text = "参数<" + Str::number(active < 0 ? i + 1 : active + 1) + ">的名称为“" + name + "”";
        if (!type.isEmpty())
            text += "，类型为“" + type + "”";
        if (!mode.isEmpty())
            text += "，要求提供" + mode.replace('/', "或");
        else if (flags & 64)
            text += "，可以提供数组或非数组数据";
        else if (flags & 512)
            text += "，可以提供单一变量、立即数或命令返回值";
        if (s.defaults.contains(i))
            text += "，默认值为" + s.defaults.value(i);
        else if (optional)
            text += "，可以省略";
        if (s.variadic && i == s.args.size() - 1)
            text += "，可重复提供";
        text += "。";
        auto note = s.notes.value(i).trimmed();
        if (!note.isEmpty()) {
            text += note;
            if (active >= 0 && !s.currentHelp.isEmpty())
                text += "\n" + s.currentHelp;
        } else if (active >= 0 && !s.help.isEmpty())
            text += "\n" + s.help.trimmed();
        if (active >= 0)
            return text;
        details << text;
    }
    if (active >= 0)
        return s.help;
    if (s.variadic)
        args << "…";
    Str doc = s.name + " （" + args.join("，") + "）";
    if (!s.type.isEmpty())
        doc += "    返回" + s.type;
    if (!s.english.isEmpty())
        doc += "    " + s.english;
    if (!s.owner.isEmpty())
        doc += "    " + s.owner;
    if (!s.unit.isEmpty())
        doc += "    " + s.unit;
    if (!s.nativeName.isEmpty())
        doc += "\n原生实现    " + s.nativeName + "    " + QFileInfo(s.file).fileName() + "    第 " +
               Str::number(s.line) + " 行    Ctrl+B 查看实现";
    else if (!s.library.isEmpty() && !s.file.isEmpty())
        doc += "\n支持库源码    " + s.library + "    " + QFileInfo(s.file).fileName() + "    第 " +
               Str::number(s.line) + " 行    Ctrl+B 查看实现";
    if (!s.help.isEmpty())
        details.prepend(s.help.trimmed());
    if (!details.isEmpty())
        doc += "\n\n" + details.join('\n');
    if (s.abi) {
        // CMD_INFO describes the original library, not the native port.
        QStringList platforms;
        if (s.abi->flags & 0x8000)
            platforms << "Windows";
        if (s.abi->flags & 0x4000)
            platforms << "Linux";
        if (s.abi->flags & 0x2000)
            platforms << "Unix";
        if (!platforms.isEmpty())
            doc += "\n\n原版适用系统    " + platforms.join("、");
    }
    return doc;
}
} // namespace
namespace {
void locateSource(Symbol &symbol, const Library &lib, const Library::Implementation &definition) {
    if (lib.sourceProject.isEmpty() || definition.line < 1 || definition.file.isEmpty())
        return;
    symbol.file = definition.file;
    symbol.line = definition.line;
    symbol.sourceProject = lib.sourceProject;
    symbol.library = lib.name;
    symbol.unit = lib.caption;
}
} // namespace
Symbol Symbol::record(const Library &lib, int id) {
    auto item = make(lib.types.value(id - 1), "数据类型");
    item.english = lib.typeEnglish.value(id - 1);
    item.help = lib.unavailableTypes.value(id);
    if (item.help.isEmpty() && lib.typePlatforms.contains(id))
        item.help = "本机实现仅支持 " + lib.typePlatforms.value(id).join("、");
    locateSource(item, lib, lib.recordDefinitions.value(id));
    return item;
}
Symbol Symbol::field(const Library &lib, int id, int index) {
    auto name = lib.props.value(id).value(index);
    auto kind = lib.propTypes.value(id).value(index);
    if (kind.isEmpty()) {
        if (QStringList{"左边", "顶边", "宽度", "高度", "颜色", "位置", "现行选中项"}.contains(name))
            kind = "整数型";
        if (QStringList{"标题", "内容", "标记", "被选择文本"}.contains(name))
            kind = "文本型";
        if (QStringList{"禁止", "可视", "选中"}.contains(name))
            kind = "逻辑型";
    }
    auto item = make(name, "属性", kind, lib.types.value(id - 1));
    item.english = lib.memberEnglish.value(id).value(name);
    locateSource(item, lib, lib.memberDefinitions.value(id).value(name));
    return item;
}
Symbol Symbol::constant(const Library &lib, int index) {
    auto item = make(lib.constants.value(index), "常量");
    item.english = lib.constantEnglish.value(index);
    if (lib.constantPlatforms.contains(index))
        item.help = "本机实现仅支持 " + lib.constantPlatforms.value(index).join("、");
    locateSource(item, lib, lib.constantDefinitions.value(item.name));
    return item;
}
Symbol Symbol::command(const Library &lib, int id, const Str &owner) {
    auto sig = lib.signatures.value(id);
    auto s = make(lib.commands.value(id), "命令", sig.result, owner);
    s.english = sig.english;
    s.notes = sig.notes;
    s.abi = sig.abi;
    s.callable = true;
    s.args = sig.args;
    s.variadic = sig.variadic;
    for (auto it = sig.defaults.cbegin(); it != sig.defaults.cend(); ++it) {
        if (it.key() < 0 || it.key() >= s.args.size())
            continue;
        auto &arg = s.args[it.key()];
        Str value = it->isString() ? quote(it->toString())
                    : it->isBool() ? Str(it->toBool() ? "真" : "假")
                                   : Str::number(it->toDouble(), 'g', 15);
        s.defaults[it.key()] = value;
        arg.insert(arg.endsWith(']') ? arg.size() - 1 : arg.size(), " ＝ " + value);
    }
    s.help = libraryCommandHelp(lib, id, owner, &s.currentHelp);
    s.unit = lib.caption;
    s.library = lib.name;
    if (lib.commandPlatforms.contains(id)) {
        const auto restriction = "本机实现仅支持 " + lib.commandPlatforms.value(id).join("、");
        for (auto target : {&s.help, &s.currentHelp})
            *target += (target->isEmpty() ? Str{} : "\n") + restriction;
    }
    auto implementation = lib.implementations.constFind(id);
    if (implementation != lib.implementations.cend() && implementation->line > 0) {
        s.file = implementation->file;
        s.line = implementation->line;
        s.sourceProject = lib.sourceProject;
        s.sourceName = lib.sourceCommands.key(id, s.name);
    } else if (!lib.unavailableCommands.contains(id)) {
        auto native = nativeDefinition(lib, id);
        s.file = native.file;
        s.line = native.line;
        s.nativeName = native.symbol;
    }
    return s;
}
namespace {
Str signature(const Symbol &s, int active = -1) {
    auto args = s.args;
    if (s.variadic)
        args << "…";
    if (active >= 0 && active < args.size())
        args[active] = "【" + args[active] + "】";
    Str result = s.name;
    if (s.callable)
        result += " (" + args.join(", ") + ")";
    if (!s.type.isEmpty())
        result += "  →  " + s.type;
    return result;
}
} // namespace
bool Symbol::isFinal() const {
    static const QRegularExpression finalPattern("(?:^|[\\s|、])(?:终结|密封|final)(?=$|[\\s|、])",
                                                 QRegularExpression::CaseInsensitiveOption |
                                                     QRegularExpression::UseUnicodePropertiesOption);
    return modifiers.contains(finalPattern);
}
Str Symbol::parameter(int index) const {
    if (variadic && !args.isEmpty())
        index = qMin(index, args.size() - 1);
    return args.value(index);
}
Str Symbol::parameterHelp(int index) const {
    if (isCommand(*this))
        return commandHelp(*this, index);
    if (variadic && !args.isEmpty())
        index = qMin(index, args.size() - 1);
    auto note = notes.value(index);
    return note.isEmpty() ? help : note;
}
Str Symbol::description() const {
    if (isCommand(*this))
        return commandHelp(*this);
    auto where = owner.isEmpty() ? unit : owner;
    if (imported && !owner.isEmpty())
        where += "    " + unit;
    auto desc = category + "    " + signature(*this);
    if (!english.isEmpty())
        desc += "    " + english;
    if (!where.isEmpty())
        desc += "    " + where;
    if (!file.isEmpty())
        desc += "    " + file + (line > 0 ? " (" + Str::number(line) + ")" : "");
    if (!help.isEmpty())
        desc += "\n" + help;
    return desc;
}
Str CompletionIndex::initials(const Str &name) {
    return pinyin::initials(name);
}
QVector<Symbol> CompletionIndex::parse(const Str &file, const Str &text) {
    QVector<Symbol> result;
    Str unit, owner, record, scope;
    int method = -1, n = 0;
    for (auto line : text.split('\n')) {
        ++n;
        auto trimmed = line.trimmed();
        if (!trimmed.startsWith('.') && !trimmed.startsWith("．"))
            continue;
        Line l;
        try {
            l = splitLine(line, n, file);
        } catch (const Error &) {
            continue;
        }
        auto methodName = lifecycleName(l.directive);
        if (!methodName.isEmpty()) {
            l.directive = "子程序";
            l.fields = QStringList{methodName};
        }
        auto &tag = l.directive;
        if (!declarations.contains(tag) || l.name().isEmpty())
            continue;
        auto &f = l.fields;
        auto sym = make(l.name(), tag, f.value(1));
        sym.file = file;
        sym.line = n;
        sym.help = l.comment;
        if (tag == "类" || (tag == "子程序" && !owner.isEmpty()))
            sym.modifiers = f.value(2);
        bool saved = false;
        if (tag == "程序集" || tag == "类") {
            unit = sym.name;
            owner = tag == "类" ? unit : Str{};
            method = -1;
            scope.clear();
            record.clear();
            sym.visible = f.value(2).contains("公开");
            sym.unit = unit;
        } else if (tag == "子程序" || tag == "DLL命令" || tag == "外部命令") {
            sym.unit = unit;
            sym.owner = tag == "子程序" ? owner : Str{};
            sym.callable = true;
            sym.visible = f.value(tag == "子程序" ? 2 : tag == "外部命令" ? 5 : 4).contains("公开");
            if (sym.help.isEmpty())
                sym.help = f.value(tag == "子程序" ? 3 : tag == "外部命令" ? 6 : 5);
            scope = sym.name;
            method = result.size();
        } else if (tag == "参数" || tag == "局部变量" || tag == "类变量" || tag == "程序集变量" ||
                   tag == "全局变量" || tag == "成员") {
            if (sym.type.isEmpty())
                sym.type = "整数型";
            auto flags = f.value(2);
            if (tag == "参数" || tag == "局部变量") {
                if (method < 0)
                    continue;
                sym.scope = scope;
                sym.unit = unit;
                if (tag == "参数") {
                    Str arg = sym.name + " " + sym.type;
                    if (flags.contains("参考") || flags.contains("传址"))
                        arg += " 参考";
                    if (flags.contains("数组"))
                        arg += " 数组";
                    if (flags.contains("可空"))
                        arg = "[" + arg + "]";
                    result[method].args << arg;
                    result[method].notes << f.value(3);
                    if (!result[method].owner.isEmpty())
                        result[method].paramDeclarations
                            << l.text.mid(l.directive.size() + 1).trimmed() +
                                   (l.comment.isEmpty() ? "" : "  ' " + l.comment);
                }
            } else if (tag == "成员")
                sym.owner = record;
            else if (tag != "全局变量") {
                sym.unit = unit;
                sym.owner = owner;
            }
            sym.visible = tag == "成员" || flags.contains("公开");
            if (tag == "参数" ? flags.contains("数组") : !f.value(3).isEmpty())
                sym.type += "[]";
            if (sym.help.isEmpty())
                sym.help = f.value(tag == "参数" ? 3 : 4);
        } else if (tag == "数据类型") {
            record = sym.name;
            sym.type.clear();
            sym.visible = f.value(1).contains("公开");
            if (sym.help.isEmpty())
                sym.help = f.value(2);
        } else if (constants.contains(tag)) {
            sym.visible = f.value(2).contains("公开");
            sym.type = l.longText ? "文本型" : tag == "常量" ? f.value(1).left(48) : "字节集";
        } else
            saved = true;
        if (!saved)
            result.append(sym);
    }
    return result;
}
bool CompletionIndex::update(const Str &file, const Str &text) {
    auto previous = inactive.take(file);
    macroChanges.remove(file);
    if (!definitions.isEmpty() || hasDirectives(text)) {
        try {
            auto active = expandSource(text, file, definitions, target, false, true);
            sources[file] = parse(file, active.text);
            inactive[file] = std::move(active.inactive);
            macroChanges[file] = std::move(active.changes);
            return previous != inactive[file];
        } catch (const Error &) {
            // An incomplete directive must not make the document uneditable.
        }
    }
    sources[file] = parse(file, text);
    return !previous.isEmpty();
}
CompletionIndex CompletionIndex::forLibrary(const Str &file, const Str &source) const {
    // Fallback for standalone source locations without a project entry.
    CompletionIndex result = *this;
    result.sources.clear();
    result.definitions = Json{};
    result.forms.clear();
    result.windowUnits.clear();
    result.inactive.clear();
    result.macroChanges.clear();
    result.update(file, source);
    return result;
}
QMap<Str, Symbol> CompletionIndex::macros(const Str &file, int line) const {
    QMap<Str, Symbol> result;
    for (auto it = definitions.constBegin(); it != definitions.constEnd(); ++it) {
        auto item = make(it.key(), "工程宏");
        item.help = macroValueText(it.value());
        result.insert(it.key(), item);
    }
    for (const auto &change : macroChanges.value(file)) {
        if (change.line >= line)
            break;
        if (change.removed)
            result.remove(change.name);
        else {
            auto item = make(change.name, "宏");
            item.file = file;
            item.line = change.line;
            item.help = change.replacement;
            result.insert(change.name, item);
        }
    }
    return result;
}
QVector<Symbol> CompletionIndex::addModule(const Project &p, const Str &module, bool savedInterface) {
    QVector<Symbol> exports;
    for (const auto &file : p.editableSources()) {
        auto list = parse(file, utf8(p.files.value(file)));
        QSet<Str> types;
        for (auto &s : list) {
            if (!s.scope.isEmpty() || s.category == "程序集")
                continue;
            // A client stores its module's public API as forwarders. The
            // public bit is deliberately cleared for imported declarations.
            if (savedInterface) {
                if (s.category == "类变量" || s.category == "程序集变量")
                    continue;
                s.visible = true;
            }
            if (!s.visible)
                continue;
            if (s.category == "类" || s.category == "数据类型")
                types.insert(s.name);
            if (!s.owner.isEmpty() && !types.contains(s.owner))
                continue;
            s.unit = module;
            s.imported = true;
            if (!savedInterface && p.entryPath.endsWith(".eproj", Qt::CaseInsensitive)) {
                s.library = p.index.value("名称").toString();
                s.sourceProject = p.entryPath;
                s.file = QDir(p.root).absoluteFilePath(file);
            } else {
                s.file.clear();
                s.line = 0;
            }
            exports << s;
        }
    }
    sources["#" + module] = exports;
    return exports;
}
QVector<Symbol> CompletionIndex::classDeclarations() const {
    QVector<Symbol> out;
    // A local wrapper can share a short name with a qualified SDK type.
    for (const auto &list : sources)
        for (const auto &s : list) {
            if (s.category == "类" || s.category == "程序集" || s.category == "数据类型" ||
                (s.category == "子程序" && !s.owner.isEmpty()))
                out << s;
        }
    return out;
}
void CompletionIndex::updateForms(const Project &p) {
    forms.clear();
    windowUnits.clear();
    for (auto &file : p.paths("窗口")) {
        auto form = json(p.files.value(file));
        auto name = form["名称"].toString();
        auto unit = form["程序集"].toString();
        windowUnits[unit] = name;
        auto window = make(name, "窗口", name);
        window.file = file;
        window.unit = unit;
        forms << window;
        auto self = make("本窗口", "窗口", name);
        self.file = file;
        self.unit = unit;
        self.visible = false;
        forms << self;
        for (auto c : form["组件"].toArray()) {
            auto ctrl = c.toObject();
            auto sym = make(ctrl["名称"].toString(), "组件", ctrl["类型"].toString(), name);
            sym.unit = unit;
            sym.file = file;
            forms << sym;
        }
    }
}
void CompletionIndex::reset(const Project &p, const QVector<Library> &libs, bool external) {
    sources.clear();
    sdk.clear();
    windowTypes.clear();
    libraryCommands.clear();
    definitions = p.index.value("宏定义").toObject();
    inactive.clear();
    macroChanges.clear();
    auto native = nativeLibraryNames();
    available.clear();
    for (const auto &name : Dependencies::availableLibraries(p)) {
        auto item = make(name, native.contains(name, Qt::CaseInsensitive) ? "原生支持库" : "原版接口");
        if (item.category == "原生支持库")
            item.help = name == "krnln" ? "系统核心支持库" : nativeLibrary(name).caption;
        else
            item.help = "可读取原版接口用于补全，64 位编译需要原生移植。";
        available << item;
    }
    for (auto &file : p.editableSources())
        update(external ? QDir(p.root).absoluteFilePath(file) : file, utf8(p.files.value(file)));
    updateForms(p);
    for (auto &t : primitives)
        sdk << make(t, "数据类型");
    for (auto &t : declarations)
        sdk << make(t, "声明");
    auto isCore = [](const Library &lib) {
        return lib.commands.value(52) == "赋值" && lib.commands.value(0) == "如果";
    };
    const auto loaded = std::find_if(libs.cbegin(), libs.cend(), isCore);
    Library fallback;
    if (loaded == libs.cend())
        coreSymbols(fallback);
    const auto &core = loaded == libs.cend() ? fallback : *loaded;
    operators.clear();
    for (int id = 15; id <= 52; ++id)
        if (id == 52 || !operatorName(id).isEmpty())
            operators[id] = Symbol::command(core, id);
    for (auto &t : controlFlow) {
        int id = core.commands.indexOf(t == "判断开始" ? Str("判断") : t);
        auto s = id < 0 ? make(t, "流程控制") : Symbol::command(core, id);
        s.name = t;
        s.initials = initials(t);
        s.category = "流程控制";
        s.callable = t != "否则" && t != "默认" && t != "作用域" && !t.endsWith("结束");
        if (t == "自动释放") {
            s.english = "RAII";
            s.help = "退出当前作用域、分支或循环时逆序执行。可在清理调用前加一个获取调用。";
            s.args = QStringList{"清理调用"};
        } else if (t == "作用域") {
            s.english = "scope";
            s.help = "在此块结束时执行本层的自动释放。";
        }
        sdk << s;
    }
    for (Str name : {"真", "假"}) {
        auto s = make(name, "逻辑值", "逻辑型");
        s.english = name == "真" ? "true" : "false";
        sdk << s;
    }
    // Keep the import order used by Generator::addLibrary. A short record
    // name binds to its first provider, even if a later record has extra fields.
    const bool legacy = p.index.contains("原格式");
    auto hiddenType = [&](const Library &lib, int id) {
        return !legacy && eq(lib.name, "krnln") && id == 48 && lib.unavailableTypes.contains(id);
    };
    QHash<Str, QStringList> typeSources, constantSources, commandSources;
    for (const auto &lib : libs) {
        if (lib.name.isEmpty())
            continue;
        for (int i = 0; i < lib.types.size(); ++i)
            if (!lib.types[i].isEmpty() && !lib.enums.contains(i + 1) && !hiddenType(lib, i + 1))
                typeSources[lib.types[i].toCaseFolded()] << lib.name;
        for (const auto &name : lib.constants)
            if (!name.isEmpty())
                constantSources[name.toCaseFolded()] << lib.name;
        for (auto it = lib.nativeSymbols.cbegin(); it != lib.nativeSymbols.cend(); ++it) {
            const auto name = lib.commands.value(it.key());
            if (!name.isEmpty() && !it->isEmpty() && lib.group.value(it.key()) > 0)
                commandSources[name.toCaseFolded()] << lib.name;
        }
    }
    byOwner.clear();
    for (auto &lib : libs) {
        bool coreLibrary = isCore(lib) || eq(lib.name, "krnln");
        auto addSymbol = [&](Symbol s) {
            if (!s.owner.isEmpty() && !lib.name.isEmpty())
                s.qualifiedOwner = (lib.name + "." + s.owner).toCaseFolded();
            else if (coreLibrary && s.owner.isEmpty() && s.category == "命令")
                s.qualifiedOwner = ".krnln";
            sdk << s;
        };
        auto command = [&](int id, Str owner = {}) {
            auto name = lib.commands.value(id);
            if (name.isEmpty() || name == "构造函数" || name == "析构函数" || name == "复制构造函数" ||
                name == "构造" || name == "析构" || name == "复制构造")
                return;
            const auto &sig = lib.signatures.value(id);
            if (lib.group.value(id, 1) == 0 || (sig.abi && (sig.abi->flags & 12)))
                return;
            if (!legacy && sig.result == "对象" && lib.unavailableCommands.contains(id))
                return;
            libraryCommands.insert(name.toCaseFolded());
            auto entry = Symbol::command(lib, id, owner);
            const auto providers = commandSources.value(name.toCaseFolded());
            if (owner.isEmpty() && providers.size() > 1 && providers.contains(lib.name)) {
                // Expected argument types affect suggestions, never which
                // global command is called. The compiler binds the first.
                if (providers.first() != lib.name)
                    return;
                entry.help += (entry.help.isEmpty() ? "" : "\n") + Str("同名命令来自 ") +
                              providers.join("、") + "。按引用顺序使用 " + lib.name + " 中的定义。";
            }
            addSymbol(entry);
        };
        for (auto &name : lib.completions) {
            auto s = make(name.name, name.owner.isEmpty() ? "数据类型" : "COM 成员", {}, name.owner);
            s.help = name.help;
            s.unit = lib.caption;
            sdk << s;
        }
        QSet<int> members;
        for (int i = 0; i < lib.types.size(); ++i) {
            auto type = lib.types[i];
            if (type.isEmpty() || hiddenType(lib, i + 1))
                continue;
            auto memberAliases = lib.memberEnglish.value(i + 1);
            if (lib.enums.contains(i + 1)) {
                auto group = make(type, "常量", type);
                group.english = lib.typeEnglish.value(i);
                sdk << group;
                auto values = lib.enums.value(i + 1);
                for (auto e = values.cbegin(); e != values.cend(); ++e) {
                    if (!legacy && coreLibrary && i + 1 == 50 && (e.value() == 5 || e.value() == 11))
                        continue;
                    auto item = make(e.key(), "枚举项", "整数型", type);
                    item.english = memberAliases.value(e.key());
                    item.help = type + "." + e.key() + " ＝ " + Str::number(e.value());
                    sdk << item;
                }
                continue;
            }
            auto dataType = Symbol::record(lib, i + 1);
            const auto key = type.toCaseFolded();
            const auto qualified = (lib.name + "." + type).toCaseFolded();
            const auto providers = typeSources.value(key);
            if (providers.size() < 2)
                sdk << dataType;
            else if (providers.first() == lib.name) {
                auto shortName = dataType;
                shortName.help += (shortName.help.isEmpty() ? "" : "\n") + Str("同名类型来自 ") +
                                  providers.join("、") + "。未限定时使用 " + lib.name + "." + type +
                                  "。可用支持库名限定类型。";
                sdk << shortName;
            }
            if (!lib.name.isEmpty()) {
                dataType.owner = "." + lib.name.toCaseFolded();
                sdk << dataType;
                byOwner.insert(qualified, {}); // An empty record still owns its type.
            }
            auto props = lib.props.value(i + 1);
            if (props.contains("左边") && props.contains("顶边")) {
                windowTypes.insert(key);
                windowTypes.insert(qualified);
            }
            for (int j = 0; j < props.size(); ++j) {
                auto name = props[j];
                if (name.isEmpty())
                    continue;
                addSymbol(Symbol::field(lib, i + 1, j));
            }
            for (int id : lib.members.value(i + 1)) {
                members.insert(id);
                command(id, type);
            }
        }
        for (int i = 0; i < lib.commands.size(); ++i)
            if (lib.group.value(i, 1) > 0 && !members.contains(i) && !controlFlow.contains(lib.commands[i]))
                command(i);
        for (int i = 0; i < lib.constants.size(); ++i)
            if (!lib.constants[i].isEmpty()) {
                auto item = Symbol::constant(lib, i);
                const auto providers = constantSources.value(item.name.toCaseFolded());
                if (providers.size() > 1) {
                    item.library = lib.name;
                    item.help += (item.help.isEmpty() ? "" : "\n") + Str("同名常量来自 ") +
                                 providers.join("、") + "。当前使用 " + lib.name + " 中的定义。";
                }
                sdk << item;
            }
    }
    for (int i = 0; i < sdk.size(); ++i) {
        auto &s = sdk.at(i);
        auto owner = s.owner.toCaseFolded();
        const auto providers = typeSources.value(owner);
        if (providers.size() < 2 || s.qualifiedOwner.isEmpty() ||
            s.qualifiedOwner == providers.first().toCaseFolded() + "." + owner)
            byOwner[owner].append(i);
        if (!s.qualifiedOwner.isEmpty())
            byOwner[s.qualifiedOwner].append(i);
    }
}

Suggestions CompletionIndex::lookup(const Str &file, int line, const Str &text, int column, bool force,
                                    bool definition, bool exact) const {
    Suggestions out;
    column = qBound(0, column, text.size());
    out.start = out.end = column;
    QVector<Token> before;
    auto fileMacros = macros(file, line);
    auto first = text.trimmed();
    if (first.startsWith('#') || first.startsWith("＃")) {
        auto head = Lexer(first).next();
        int start = column, end = column;
        auto letter = [](QChar c) {
            return c.isLetterOrNumber() || c == '_';
        };
        while (start > 0 && letter(text[start - 1]))
            --start;
        while (end < text.size() && letter(text[end]))
            ++end;
        auto prefix = text.mid(start, (definition ? end : column) - start);
        auto leading = text.left(start).trimmed();
        bool keyword = leading == "#" || leading == "＃";
        if (keyword && !prefix.isEmpty() && !definition) {
            for (auto it = preprocessorKeywords().cbegin(); it != preprocessorKeywords().cend(); ++it) {
                if (!it.key().startsWith(prefix, Qt::CaseInsensitive))
                    continue;
                auto s = make(it.key(), "预处理指令");
                s.help = "#" + it.value();
                if (s.name == prefix)
                    out.entries.prepend(s);
                else
                    out.entries << s;
            }
        } else if (!keyword && head.kind == K::Preprocessor) {
            // Space accepts the first suggestion in the classic editor. A
            // delimiter in a complete condition must stay a delimiter.
            if (!force && !definition && !exact && prefix.isEmpty())
                return out;
            for (const auto &token : Lexer(text).all()) {
                if (token.offset >= column)
                    break;
                if (token.kind == K::Comment || token.kind == K::Invalid ||
                    (token.kind == K::Text && column < token.offset + token.length))
                    return out;
            }
            if (head.spelling == "#if" || head.spelling == "#elif" || head.spelling == "#ifdef" ||
                head.spelling == "#ifndef" || head.spelling == "#undef") {
                auto active = target.builtins();
                auto names = builtinMacros().values();
                names.sort();
                for (auto &name : names) {
                    if ((name == "defined" || name == "已定义" || name == "是否定义") &&
                        head.spelling != "#if" && head.spelling != "#elif")
                        continue;
                    auto s = make(name, "预定义宏");
                    s.help = active.contains(name) ? "本机定义为 " + active[name] : "本机未定义";
                    if (name == "defined" || name == "已定义" || name == "是否定义")
                        s.help = "判断括号内的宏是否已定义";
                    fileMacros[name] = s;
                }
                if (!force && !exact && !definition && fileMacros.contains(prefix))
                    return out;
                for (const auto &s : fileMacros) {
                    if (!s.name.startsWith(prefix, Qt::CaseInsensitive))
                        continue;
                    if (s.name == prefix)
                        out.entries.prepend(s);
                    else if (!definition && !exact)
                        out.entries << s;
                }
            }
            if (out.entries.isEmpty())
                return out;
        }
        if (!out.entries.isEmpty()) {
            out.start = start;
            out.end = end;
            out.prefix = prefix;
            return out;
        }
    }
    if (!definition && text.contains("支持库")) {
        auto first = text.trimmed();
        if (first.startsWith(".支持库") || first.startsWith("．支持库")) {
            int start = text.indexOf("支持库") + 3;
            if (start < text.size() && text.at(start).isSpace()) {
                while (start < text.size() && text.at(start).isSpace())
                    ++start;
                if (column >= start) {
                    int end = start;
                    while (end < text.size() && !text.at(end).isSpace() &&
                           !Str("'＇,，").contains(text.at(end)))
                        ++end;
                    if (column > end)
                        return out;
                    out.start = start;
                    out.end = end;
                    out.prefix = text.mid(start, column - start);
                    auto prefix = out.prefix.toCaseFolded();
                    for (auto &s : available)
                        if (s.name.startsWith(prefix, Qt::CaseInsensitive) ||
                            s.initials.startsWith(prefix) || s.help.contains(prefix, Qt::CaseInsensitive) ||
                            pinyin::completion(prefix, s.help))
                            out.entries << s;
                    return out;
                }
            }
        }
    }
    const auto tokens = Lexer(text).all();
    bool explicitCall = false;
    for (int i = 0; i < tokens.size(); ++i) {
        const auto &t = tokens[i];
        if (t.kind == K::End || t.offset > column)
            break;
        int last = t.offset + t.length;
        if ((t.kind == K::Comment || t.kind == K::Invalid) && column > t.offset)
            return out;
        if ((t.kind == K::Text || t.kind == K::Date) && column > t.offset && column < last)
            return out;
        if (t.trivia())
            continue;
        if ((t.kind == K::Identifier || t.kind == K::Directive || t.kind == K::Boolean) && column <= last &&
            (definition || column > t.offset)) {
            out.directive = t.kind == K::Directive;
            out.start = t.offset + int(out.directive);
            out.end = last;
            out.prefix = text.mid(out.start, (definition ? last : column) - out.start);
            int next = i + 1;
            while (next < tokens.size() && tokens[next].kind == K::Space)
                ++next;
            explicitCall = next < tokens.size() && tokens[next].kind == K::LeftParen;
            break;
        }
        if (t.offset >= column)
            break;
        before << t;
    }
    if (definition && out.prefix.isEmpty())
        return out;
    if (before.size() == 1 && before.front().kind == K::Dot) {
        out.directive = true;
        before.clear();
    }
    auto previous = before.isEmpty() ? K::End : before.last().kind;
    bool member = out.member = previous == K::Dot;
    bool constant = previous == K::Hash;
    bool pointer = previous == K::Ampersand;
    bool typed = false, flags = false, baseField = false, parameterType = false;
    Str declaringClass;
    QStringList permittedFlags;
    if (!before.isEmpty() && before.first().kind == K::Directive) {
        auto tag = before.first().spelling.mid(1);
        if (declarations.contains(tag)) {
            int commas = 0;
            for (auto &t : before)
                if (t.kind == K::Comma)
                    ++commas;
            if (commas == 0 && !definition && tag != "版本") {
                if (out.prefix.isEmpty() && !force)
                    return out;
                auto code = out.prefix.toCaseFolded();
                for (const auto &word : settings.phrases) {
                    auto entry = make(word, "名称词组");
                    if (spellingRank(code, entry, exact, settings) >= 0)
                        out.entries << entry;
                }
                std::stable_sort(
                    out.entries.begin(), out.entries.end(),
                    [](const Symbol &a, const Symbol &b) { return a.name.size() < b.name.size(); });
                return out;
            }
            typed = commas == 1 && typeFields.contains(tag);
            parameterType = typed && tag == "参数";
            baseField = typed && tag == "类";
            if (baseField && before.value(1).kind == K::Identifier)
                declaringClass = before[1].spelling.toCaseFolded();
            if (commas == 2) {
                if (tag == "参数")
                    permittedFlags = QStringList{"参考", "可空", "数组", "传址"};
                if (tag == "程序集变量" || tag == "局部变量")
                    permittedFlags << "静态";
                if (tag == "成员")
                    permittedFlags << "参考";
                if (tag == "子程序") {
                    bool inClass = false;
                    for (auto &s : sources.value(file)) {
                        if (s.line > line)
                            break;
                        if (s.category == "类" || s.category == "程序集")
                            inClass = s.category == "类";
                    }
                    if (inClass)
                        permittedFlags << "重写" << "终结";
                }
                if (tag == "类")
                    permittedFlags << "终结";
                if (tag == "全局变量" || tag == "常量" || tag == "类" || tag == "子程序")
                    permittedFlags << "公开";
            }
            if ((tag == "DLL命令" && commas == 4) || (tag == "外部命令" && commas == 5) ||
                (tag == "数据类型" && commas == 1))
                permittedFlags << "公开";
            if (tag == "外部命令" && commas == 4)
                permittedFlags = QStringList{"Windows", "Linux", "macOS"};
            flags = !permittedFlags.isEmpty();
            if (!typed && !flags && !definition && tag != "常量")
                return out;
        }
    }
    Str unit, scope;
    QMap<Str, Str> bases;
    QHash<Str, QSet<Str>> methods;
    QSet<Str> localTypes;
    for (auto it = sources.cbegin(); it != sources.cend(); ++it)
        for (auto &s : it.value()) {
            if (s.category == "类" || s.category == "数据类型")
                localTypes.insert(s.name.toCaseFolded());
            if (s.category == "类" && !s.type.isEmpty())
                bases[s.name.toCaseFolded()] = s.type.toCaseFolded();
            if (s.category == "子程序" && !s.owner.isEmpty())
                methods[s.owner.toCaseFolded()].insert(s.name.toCaseFolded());
            if (it.key() != file || s.line > line)
                continue;
            if (s.category == "程序集" || s.category == "类") {
                unit = s.name;
                scope.clear();
            }
            if (s.callable)
                scope = s.name;
        }
    for (auto &name : windowUnits)
        bases[name.toCaseFolded()] = "窗口";
    auto derive = [&](Str type) {
        QStringList chain;
        if (type.endsWith("[]"))
            type.chop(2);
        type = type.toCaseFolded();
        while (!type.isEmpty() && !chain.contains(type)) {
            chain << type;
            type = bases.value(type);
        }
        return chain;
    };
    auto inClass = derive(unit);
    auto each = [&](const QStringList &chain, auto visit) {
        for (auto it = sources.cbegin(); it != sources.cend(); ++it)
            for (auto &s : it.value())
                visit(s);
        for (auto &s : forms)
            visit(s);
        // A property lookup should not scan every other component's SDK.
        auto group = [&](const Str &owner) {
            auto it = byOwner.constFind(owner);
            if (it != byOwner.cend())
                for (auto id : *it)
                    visit(sdk.at(id));
        };
        if (chain.isEmpty()) {
            group({});
            for (const auto &type : inClass)
                group(type);
        } else {
            for (const auto &type : chain)
                group(type);
            if (windowTypes.contains(chain.first()) && !chain.contains("窗口"))
                group("窗口");
        }
    };
    auto rank = [&](const Symbol &s, const QStringList &chain) {
        auto owner = s.owner.toCaseFolded();
        if (!s.qualifiedOwner.isEmpty()) {
            int level = chain.indexOf(s.qualifiedOwner);
            if (level >= 0)
                return level;
            if (localTypes.contains(owner))
                return 100;
        }
        if (s.category == "子程序" && !owner.isEmpty()) {
            // Resolve the nearest override before testing its visibility.
            // Even a distant inherited method precedes a free function.
            const auto &owners = chain.isEmpty() ? inClass : chain;
            int level = owners.indexOf(owner);
            if (level < 0 || (!s.visible && !chain.isEmpty()))
                return 100;
            auto name = s.name.toCaseFolded();
            for (int i = 0; i < level; ++i)
                if (methods.value(owners[i]).contains(name))
                    return 100;
            return chain.isEmpty() ? 1 : 0;
        }
        if ((s.category == "类变量" || s.category == "程序集变量") && !owner.isEmpty()) {
            if (chain.isEmpty())
                return eq(s.unit, unit) ? 1 : 100;
            if (chain.first() != owner)
                return 100;
        }
        if (!chain.isEmpty()) {
            if (owner.isEmpty())
                return 100;
            if (!s.visible && !inClass.contains(owner))
                return 100;
            int level = chain.indexOf(owner);
            if (level >= 0)
                return level;
            if (owner == "窗口" && s.callable && windowTypes.contains(chain.first()))
                return 20;
            return 100;
        }
        if (!s.scope.isEmpty())
            return s.file == file && eq(s.unit, unit) && eq(s.scope, scope) ? 0 : 100;
        if (!owner.isEmpty()) {
            if (s.category == "组件")
                return eq(s.unit, unit) ? 2 : 100;
            int level = inClass.indexOf(owner);
            if (level < 0)
                return 100;
            return level + 1;
        }
        if (s.category == "类变量" || s.category == "程序集变量")
            return eq(s.unit, unit) ? 1 : 100;
        if (s.category == "窗口" && !s.visible && !eq(s.unit, unit))
            return 100;
        if (s.library.isEmpty() && !unit.isEmpty() && eq(s.unit, unit))
            return 2;
        if (s.library.isEmpty() && s.file == file)
            return 3;
        if (s.library.isEmpty() && !s.file.isEmpty())
            return 4;
        return 5;
    };
    auto resolve = [&](const Str &name, const QStringList &chain, bool call, bool objectOnly = false) {
        const Symbol *best = nullptr;
        int score = INT_MAX;
        auto code = name.toCaseFolded();
        each(chain, [&](const Symbol &s) {
            if (call && !s.callable)
                return;
            if (objectOnly && (!eq(s.name, name) || !(s.category.endsWith("变量") || s.category == "参数" ||
                                                      s.category == "窗口" || s.category == "组件")))
                return;
            int distance = rank(s, chain);
            if (distance >= 100)
                return;
            int word = spellingRank(code, s, true, settings);
            if (word < 0)
                return;
            int candidate = priority(s, word, distance);
            if (candidate < score) {
                score = candidate;
                best = &s;
            }
        });
        return best;
    };
    // Walk backwards through a receiver, skipping balanced calls and
    // subscripts. A name to the right of '.' is resolved only on that type.
    auto receiver = [&](int dot) {
        if (typed && dot > 0 && before[dot - 1].kind == K::Identifier)
            return QStringList{"." + before[dot - 1].spelling.toCaseFolded()};
        QVector<QPair<Str, bool>> parts;
        for (int i = dot - 1; i >= 0 && parts.size() < 32;) {
            bool call = false;
            while (i >= 0 && (before[i].kind == K::RightParen || before[i].kind == K::RightBracket)) {
                auto end = before[i].kind;
                auto open = end == K::RightParen ? K::LeftParen : K::LeftBracket;
                if (end == K::RightParen)
                    call = true;
                int depth = 1;
                while (--i >= 0) {
                    if (before[i].kind == end)
                        ++depth;
                    if (before[i].kind == open && !--depth)
                        break;
                }
                --i;
            }
            if (i < 0 || before[i].kind != K::Identifier)
                return QStringList{};
            parts.prepend({before[i--].spelling, call});
            if (i < 0 || before[i].kind != K::Dot)
                break;
            --i;
        }
        QStringList chain;
        for (auto &part : parts) {
            bool core = chain.isEmpty() && !part.second && eq(part.first, "krnln");
            auto found = resolve(part.first, chain, part.second, core);
            if (core && !found) {
                chain << ".krnln";
                continue;
            }
            if (!found || found->type.isEmpty())
                return QStringList{};
            auto type = found->type;
            // A field or result can be another type from the same SDK.
            // Resolve it there before considering any caller-visible names.
            auto library = found->library;
            if (library.isEmpty())
                library = found->qualifiedOwner.section('.', 0, -2);
            if (!library.isEmpty()) {
                if (type.endsWith("[]"))
                    type.chop(2);
                auto qualified = (library + "." + type).toCaseFolded();
                if (byOwner.contains(qualified))
                    type = qualified;
            }
            chain = derive(type);
        }
        return chain;
    };
    QVector<QPair<int, int>> calls;
    for (int i = 0; i < before.size(); ++i) {
        auto k = before[i].kind;
        if (k == K::LeftParen || k == K::LeftBracket || k == K::LeftBrace)
            calls.append({i, 0});
        if ((k == K::RightParen || k == K::RightBracket || k == K::RightBrace) && !calls.isEmpty())
            calls.removeLast();
        if (k == K::Comma && !calls.isEmpty())
            ++calls.last().second;
    }
    Str expected;
    for (int ix = calls.size() - 1; ix >= 0; --ix) {
        int pos = calls[ix].first;
        if (!pos || before[pos].kind != K::LeftParen)
            continue;
        auto &id = before[pos - 1];
        if (id.kind != K::Identifier && id.kind != K::Directive)
            continue;
        QStringList chain;
        if (pos > 1 && before[pos - 2].kind == K::Dot) {
            chain = receiver(pos - 2);
            if (chain.isEmpty())
                break;
        }
        auto sym = resolve(id.kind == K::Directive ? id.spelling.mid(1) : id.spelling, chain, true);
        if (sym && (!sym->args.isEmpty() || sym->variadic)) {
            int arg = calls[ix].second;
            out.signature = Str("第 %1 个参数    ").arg(arg + 1) +
                            signature(*sym, sym->variadic ? qMin(arg, sym->args.size()) : arg);
            expected = sym->parameter(arg).section(' ', 1, 1).remove(']');
            out.parameterHelp = sym->parameterHelp(arg);
        }
        break;
    }
    if (!force && !member && !constant && !pointer && !out.directive && out.prefix.isEmpty())
        return out;
    auto chain = member ? receiver(before.size() - 1) : QStringList{};
    if (member && chain.isEmpty())
        return out;
    auto prefix = out.prefix.toCaseFolded();
    struct Match {
        int score;
        Symbol s;
    };
    QHash<Str, int> matches;
    QVector<Match> sorted;
    auto collect = [&](const Symbol &s) {
        if (s.name.isEmpty())
            return;
        // A variable and a command can have the same spelling on either side
        // of an assignment. Filter before merging names, but keep ordinary
        // value completion and bare identifiers in their lexical scope.
        if (explicitCall && !s.callable)
            return;
        if (out.directive && s.category != "声明" && s.category != "流程控制")
            return;
        if (!out.directive && s.category == "声明")
            return;
        if (!out.directive && s.category == "流程控制" && (!before.isEmpty() || s.name.endsWith("结束")))
            return;
        if (flags && s.category != "标志" && !definition)
            return;
        if (typed && s.category != "数据类型" && s.category != "类")
            return;
        if (baseField && (s.category != "类" ||
                          (!definition && (s.isFinal() || derive(s.name).contains(declaringClass)))))
            return;
        if (!typed && !definition &&
            (s.category == "数据类型" || s.category == "类" || s.category == "程序集"))
            return;
        if (!out.directive && !typed && !flags && (!definition || constant) &&
            constant != constants.contains(s.category))
            return;
        if (pointer && (!s.callable || !s.owner.isEmpty()))
            return;
        int distance = rank(s, chain);
        if (distance >= 100)
            return;
        int match = spellingRank(prefix, s, exact || definition, settings);
        if (match < 0)
            return;
        auto name = s.name.toCaseFolded();
        int score = priority(s, match, distance);
        if (!expected.isEmpty() && eq(s.type, expected))
            score -= 20;
        if (!prefix.isEmpty())
            score += qMin(50, s.name.size());
        if (member && s.category == "属性")
            score -= 20;
        if (!matches.contains(name)) {
            matches.insert(name, sorted.size());
            sorted.append({score, s});
        } else {
            auto &chosen = sorted[matches[name]];
            // SDK constants prefer the exact spelling, then the last import.
            // Local definitions and built-in constants keep their precedence.
            bool prefer = constant && chosen.score == score && s.category == "常量" &&
                          chosen.s.category == "常量" && !s.library.isEmpty() &&
                          !chosen.s.library.isEmpty() && !eq(chosen.s.library, "krnln") &&
                          (eq(s.library, "krnln") || s.name == out.prefix || chosen.s.name != out.prefix);
            if (chosen.score > score || prefer)
                chosen = {score, s};
        }
    };
    if (!flags && !member && !constant && !pointer && !out.directive && !typed) {
        auto it = fileMacros.constFind(out.prefix);
        if (it != fileMacros.cend()) {
            if (force || definition || exact)
                out.entries << it.value();
            return out;
        }
        if (!exact && !definition)
            for (const auto &s : fileMacros)
                collect(s);
    }
    if (parameterType && !member && !definition) {
        auto item = make("无参回调", "数据类型");
        item.help = "使用 &子程序名 传入无参数、无返回值的普通子程序。";
        collect(item);
    }
    if (flags && !definition)
        for (auto &name : permittedFlags) {
            auto item = make(name, "标志");
            if (name == "重写") {
                item.english = "override";
                item.help = "要求基类中有同名且签名匹配的方法。";
            }
            if (name == "终结") {
                item.english = "final";
                item.help = "阻止继承此类或继续重写此方法。";
            }
            collect(item);
        }
    else
        each(chain, collect);
    std::stable_sort(sorted.begin(), sorted.end(), [](auto &x, auto &y) { return x.score < y.score; });
    for (auto &m : sorted) {
        if (!force && sorted.size() == 1 && m.s.name == out.prefix && !m.s.callable)
            break;
        if (pointer)
            m.s.callable = false;
        out.entries << m.s;
    }
    return out;
}
std::optional<Symbol> CompletionIndex::resolve(const Str &file, int line, const Str &text, int end,
                                               bool call) const {
    if (end <= 0)
        return {};
    auto match = lookup(file, line, text, end, true, false, true);
    for (auto &s : match.entries)
        if (!call || s.callable)
            return s;
    return {};
}
} // namespace e::ide
