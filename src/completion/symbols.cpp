#include "common.hpp"
#include "native_source.hpp"
#include "dependencies.hpp"
#include "libs/pinyin.hpp"
#include <QRegularExpression>

namespace e::ide {
namespace completion {
bool eq(const Str &a, const Str &b) {
    return !a.compare(b, Qt::CaseInsensitive);
}
Symbol make(Str name, Str kind, Str type, Str owner) {
    Symbol s;
    s.name = name;
    s.category = kind;
    s.owner = owner;
    s.type = type;
    s.initials = CompletionIndex::initials(name);
    return s;
}
Str signature(const Symbol &s, int active) {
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
} // namespace completion
using namespace completion;

namespace {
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
} // namespace e::ide
