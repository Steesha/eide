#include "completion/common.hpp"
#include "dependencies.hpp"
#include <algorithm>

namespace e::ide {
namespace completion {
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
} // namespace completion
using namespace completion;

// Store indices rather than pointers so a copied index remains valid if a
// library or a single source file is subsequently replaced.
CompletionIndex::Source::Source(QVector<Symbol> symbols) : items(std::move(symbols)) {
    for (int i = 0; i < items.size(); ++i) {
        const auto &entry = items.at(i);
        if (entry.scope.isEmpty())
            unscoped.append(i);
        else
            locals[entry.scope.toCaseFolded()].append(i);
        if (!entry.owner.isEmpty())
            members[entry.owner.toCaseFolded()].append(i);
        const bool unit = entry.category == "类" || entry.category == "程序集";
        if (unit || entry.callable)
            boundaries.append(i);
        if (unit || entry.category == "数据类型" || (entry.category == "子程序" && !entry.owner.isEmpty()))
            hierarchy.append(i);
    }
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
            sources.insert(file, Source(parse(file, active.text)));
            inactive[file] = std::move(active.inactive);
            macroChanges[file] = std::move(active.changes);
            return previous != inactive[file];
        } catch (const Error &) {
            // An incomplete directive must not make the document uneditable.
        }
    }
    sources.insert(file, Source(parse(file, text)));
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
    sources.insert("#" + module, Source(exports));
    return exports;
}
QVector<Symbol> CompletionIndex::classDeclarations() const {
    QVector<Symbol> out;
    // A local wrapper can share a short name with a qualified SDK type.
    for (const auto &source : sources)
        for (int id : source.hierarchy)
            out << source.items.at(id);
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

} // namespace e::ide
