#include "bytecode.hpp"
#include "libs/dates.hpp"
#include "preprocessor.hpp"
#include <QDateTime>
#include <QRegularExpression>
#include <charconv>
#include <cmath>

namespace e {
using namespace wire;
namespace {
Str number(double x) {
    if (x >= -9223372036854775808.0 && x < 9223372036854775808.0 && std::trunc(x) == x)
        return Str::number(qint64(x));
    char text[64];
    auto out = std::to_chars(text, text + sizeof(text), x, std::chars_format::general);
    require(out.ec == std::errc() && std::isfinite(x), "无法表示的数值常量");
    return Str::fromLatin1(text, int(out.ptr - text));
}
bool matches(const Str &s, const Str &name) {
    return s.compare(name, Qt::CaseInsensitive) == 0;
}
int indexOf(const QStringList &list, const Str &name) {
    for (int i = 0; i < list.size(); ++i)
        if (matches(list[i], name))
            return i;
    return -1;
}
Id suffixId(const Str &s) {
    bool ok = false;
    Id v = s.section('_', -1).toUInt(&ok, 16);
    require(ok, "无效的编号 " + s);
    return v;
}
Bytes comment(const Str &s) {
    return blob(s.isEmpty() ? Bytes{} : zstr(s));
}
Str readNote(Reader &r) {
    auto s = r.blob();
    while (s.endsWith('\0'))
        s.chop(1);
    auto text = gb(s);
    if (text.contains('\n') || text.contains('\r') || text.contains(QChar::Null))
        return quote(text);
    return text;
}
} // namespace

static bool isObject(Id id) {
    switch (id >> 24) {
        case 0x05:
        case 0x15:
        case 0x25:
        case 0x35:
        case 0x45:
        case 0x16:
        case 0x26:
        case 0x52:
            return true;
        default:
            return false;
    }
}
Str Symbols::define(Id id, Str s, Id owner, Id tp) {
    if (s.isEmpty() || s.contains(QChar::Null) || s.contains('\n') || s.contains('\r'))
        s = symbolPlaceholder(id);
    if (!items.contains(id))
        items[id] = {s, owner, tp};
    else {
        scoped[{items[id].owner, id}] = items[id];
        scoped[{owner, id}] = {s, owner, tp};
    }
    lookup.insert(s.toCaseFolded(), id);
    return s;
}
Symbols::Item Symbols::item(Id id) const {
    if (!scoped.isEmpty()) {
        for (auto owner : {method, unit})
            if (auto it = scoped.constFind({owner, id}); it != scoped.cend())
                return it.value();
    }
    auto it = items.constFind(id);
    if (it != items.cend())
        return it.value();
    return (id >> 24) == 0x25 ? retired(id) : Item{};
}
Id Symbols::retiredTarget(Id id, Id tp, Id explicitWindow) const {
    auto kind = id >> 24;
    if (items.contains(id))
        return 0;
    auto old = retiredNames.value(id);
    if (old.isEmpty())
        return 0;
    Id owner = 0;
    switch (kind) {
        case 0x04:
        case 0x15:
            owner = unit;
            break;
        case 0x25:
            owner = method;
            break;
        case 0x05:
            break; // global
        case 0x06: {
            // 06 denotes the current form's own control. A named reference
            // to another window uses 52 instead. A stale pair can be rebound
            // only inside the owning window module, never by a nearby ID.
            if (old != "本窗口" || !unit || tp >> 24 != 0x52)
                return 0;
            const auto self = formOfUnit.value(unit);
            const auto form = item(self);
            if (self >> 24 != 0x06 || form.owner != unit || form.type >> 24 != 0x52 ||
                item(form.type).owner != unit || item(form.type).type != 0x10001)
                return 0;
            if (tp != form.type &&
                (formOfUnit.size() != 1 || items.contains(tp) || retiredNames.contains(tp)))
                return 0;
            return self;
        }
        case 0x52:
            // In the member instruction the window's own ID is its wire type.
            if (tp && tp != id)
                return 0;
            tp = 0x10001;
            break;
        case 0x16:
            if (explicitWindow) {
                if (explicitWindow >> 24 != 0x52 || !items.contains(explicitWindow))
                    return 0;
                owner = item(explicitWindow).owner;
                if (!owner)
                    owner = explicitWindow;
            } else {
                if (!tp || !formOfUnit.contains(unit))
                    return 0;
                owner = unit;
            }
            break;
        default:
            return 0;
    }
    if (!owner && kind != 0x05 && kind != 0x52)
        return 0;
    Id candidate = 0;
    for (auto n : lookup.values(old.toCaseFolded())) {
        if ((n >> 24) != kind || !items.contains(n))
            continue;
        auto value = item(n);
        if ((kind != 0x52 && value.owner != owner) || !matches(value.name, old))
            continue;
        if (candidate || (tp && value.type != tp))
            return 0;
        candidate = n;
    }
    // The same spelling must rebind to this exact declaration in the
    // current lexical context, including shadowing by a local variable.
    if (!candidate)
        return 0;
    auto rebound = explicitWindow ? find(old, owner, 0x16) : find(old, 0, kind == 4 ? 4 : 0);
    return rebound == candidate ? candidate : 0;
}
Symbols::Item Symbols::retired(Id id, Id tp) const {
    auto target = retiredTarget(id, tp);
    return target ? item(target) : Item{};
}
Id Symbols::retiredMember(Id id, Id owner) const {
    // A record member instruction carries the exact declaring record. A
    // method call instead needs the proven type of the receiving variable.
    const auto kind = id >> 24;
    if (!((kind == 0x35 && owner >> 24 == 0x41) || (kind == 4 && owner >> 24 == 0x49)) ||
        !items.contains(owner) || items.contains(id))
        return 0;
    auto old = retiredNames.value(id);
    if (old.isEmpty())
        return 0;
    Id candidate = 0;
    for (auto n : lookup.values(old.toCaseFolded())) {
        if ((n >> 24) != kind || item(n).owner != owner || !matches(item(n).name, old))
            continue;
        if (candidate || (owner != unit && privateMethods.contains(n)))
            return 0;
        candidate = n;
    }
    return candidate && find(old, owner, kind == 4 ? 4 : 0) == candidate ? candidate : 0;
}
Str Symbols::name(Id id) const {
    auto s = item(id).name;
    return s.isEmpty() ? symbolPlaceholder(id) : s;
}
Id Symbols::find(const Str &s, Id owner, int category) const {
    if (s.startsWith("_符号_")) {
        auto v = suffixId(s);
        return category && int(v >> 24) != category ? 0 : v;
    }
    if (s == "本窗口" && !category && !owner && formOfUnit.contains(unit))
        return formOfUnit[unit];
    // Bare member references follow the current class before considering
    // global names. An unrelated class may own a lower numeric method id.
    if (!owner && unit && baseClasses.contains(unit) && (category == 4 || !category)) {
        if (!category && method)
            if (auto n = find(s, method))
                return n;
        if (auto n = findInHierarchy(unit, s, category)) {
            // An inaccessible base field cannot shadow a real global.
            if ((n >> 24) == 0x15 && item(n).owner != unit)
                if (auto global = find(s, 0, 5))
                    return global;
            return n;
        }
    }
    int best = -1;
    Id match = 0;
    const auto candidates = lookup.equal_range(s.toCaseFolded());
    for (auto it = candidates.first; it != candidates.second; ++it) {
        const auto id = it.value();
        if (category && int(id >> 24) != category)
            continue;
        auto o = item(id).owner;
        if (owner && o != owner)
            continue;
        // A bare call can use this class and its bases (resolved above),
        // but a method on any other class requires an explicit instance.
        // Otherwise it can steal a core command's ordinal on .e/.ec export.
        if (!owner && category == 4 && o != unit && (o >> 24) == 0x49)
            continue;
        int score = o && o == method ? 4 : o && o == unit ? 3 : o == 0 ? 2 : 1;
        if (!category && isObject(id))
            score += 8;
        if (score > best || (score == best && id < match)) {
            best = score;
            match = id;
        }
    }
    return match;
}
Id Symbols::findInHierarchy(Id owner, const Str &s, int category) const {
    for (int depth = 0; depth <= baseClasses.size(); ++depth) {
        if (auto n = find(s, owner, category))
            return n;
        owner = baseClasses.value(owner);
        if (!owner)
            break;
    }
    return 0;
}
Str Symbols::type(Id id) const {
    if (!id)
        return {};
    auto s = basicType(id);
    if (!s.isEmpty())
        return s;
    if (items.contains(id)) {
        auto t = name(id);
        if (findType(t) == id)
            return t;
    }
    int lib = int(id >> 16) - 1;
    if (lib >= 0 && lib < libs.size()) {
        auto t = libs[lib].types.value(int(id & 65535) - 1);
        if (!t.isEmpty()) {
            used.insert(t);
            if (findType(t) == id)
                return t;
            auto qualified = libs[lib].name + "." + t;
            if (!libs[lib].name.isEmpty() && findType(qualified) == id)
                return qualified;
        }
    }
    return "_类型_" + hex(id);
}
Id Symbols::findType(const Str &s) const {
    if (s.startsWith("_类型_"))
        return suffixId(s);
    auto id = basicId(s);
    if (id != ~Id(0))
        return id;
    for (int k : {0x41, 0x49})
        if ((id = find(s, 0, k)))
            return id;
    int dot = s.indexOf('.');
    for (int i = 0; i < libs.size(); ++i) {
        if (dot >= 0 && !matches(s.left(dot), libs[i].name))
            continue;
        int j = indexOf(libs[i].types, s.mid(dot + 1));
        if (j >= 0)
            return (Id(i + 1) << 16) + j + 1;
    }
    fail("未找到类型 " + s);
}
Str Symbols::property(Id tp, Id prop) const {
    if (items.contains(prop))
        return name(prop);
    if (auto current = retiredMember(prop, tp))
        return name(current);
    int lib = int(tp >> 16) - 1;
    if ((tp >> 24) == 0x52) {
        lib = 0;
        tp = 0x10001;
    }
    if (lib >= 0 && lib < libs.size()) {
        auto s = libs[lib].property(tp & 65535, prop);
        if (!s.isEmpty()) {
            used.insert(s);
            return s;
        }
    }
    return "_属性_" + hex(tp) + "_" + hex(prop);
}
Id Symbols::propertyType(Id owner, Id member) const {
    if (items.contains(member))
        return item(member).type;
    int lib = int(owner >> 16) - 1;
    if (lib < 0 || lib >= libs.size() || !member)
        return 0;
    auto type = libs[lib].propTypes.value(owner & 65535).value(int(member - 1));
    if (type.endsWith("[]"))
        type.chop(2);
    if (type.isEmpty())
        return 0;
    if (type == "字体")
        return 0x10004;
    auto id = basicId(type);
    if (id != ~Id(0))
        return id;
    // A field can refer to another SDK record or object. Resolve it within
    // the declaring library so a type with the same name cannot shadow it.
    const int dot = type.indexOf('.');
    if (dot >= 0) {
        const auto library = type.left(dot);
        lib = -1;
        for (int i = 0; i < libs.size(); ++i)
            if (matches(libs[i].name, library)) {
                lib = i;
                break;
            }
        if (lib < 0)
            return 0;
    }
    const int index = indexOf(libs[lib].types, type.mid(dot + 1));
    return index < 0 ? 0 : (Id(lib + 1) << 16) + Id(index + 1);
}
Id Symbols::findProperty(Id tp, const Str &prop) const {
    used.insert(prop);
    if (prop.startsWith("_属性_"))
        return suffixId(prop);
    if ((tp >> 24) == 0x52) {
        auto owner = item(tp).owner;
        for (int kind : {0x16, 0x26, 0x15})
            if (auto child = find(prop, owner ? owner : tp, kind))
                return child;
        tp = 0x10001;
    }
    if (auto id = findInHierarchy(tp, prop)) {
        if ((tp >> 24) == 0x49 && (id >> 24) == 0x15 && item(id).owner != tp)
            fail("基类变量 " + prop + " 只能在声明它的类中直接使用，请通过基类方法访问");
        return id;
    }
    int lib = int(tp >> 16) - 1;
    if (lib >= 0 && lib < libs.size()) {
        int i = indexOf(libs[lib].props.value(tp & 65535), prop);
        if (i >= 0)
            return i + 1;
    }
    fail("无法确定成员 " + type(tp) + "." + prop);
}
Str Symbols::command(int lib, Id index) const {
    if (lib == -2 || lib == -3)
        return name(index);
    if (lib >= 0 && lib < libs.size()) {
        auto text = libs[lib].commands.value(int(index));
        if (!text.isEmpty()) {
            used.insert(text);
            return text;
        }
    }
    return commandPlaceholder(lib, index);
}
bool Symbols::legacyX86Command(int lib, Id index) const {
    // Negative library numbers denote user procedures, DLLs or empty calls.
    if (lib < 0 || lib >= libs.size())
        return false;
    // Zero-based SDK ordinals for embedded instructions and interfaces that
    // expose native addresses as 32-bit integers. Opaque handles and typed
    // procedure pointers alone do not imply a fixed-width address.
    struct Rule {
        Str name, guid;
        QSet<Id> commands;
    };
    static const Rule rules[]{
        {"krnln", "d09f2340818511d396f6aaf844c7e325", {207, 579, 580, 581, 625, 656, 663, 664, 665}},
        {"spec", "a512548e76954b6e92c21055517615b0", {0, 1, 2, 3, 6, 8, 9, 10, 11, 15}},
        {"BmpOperate", "4230593206e647a5ac798bdcdc58df61", {23}},            // Bitmap pointers
        {"commobj", "a068799b755146b98ca8eef8357afea4", {70, 71, 130, 131}}, // Acquire/release a raw buffer
        {"shellEx", "da19ac3add2f4121aad84ac5fbcafc71", {12}}                // Structure address
    };
    const auto &library = libs.at(lib);
    for (const auto &rule : rules) {
        if (!rule.commands.contains(index))
            continue;
        auto guid = library.guid.trimmed();
        if (guid.isEmpty()) {
            if (matches(library.name, rule.name))
                return true;
        } else if (matches(guid.remove('-').remove('{').remove('}'), rule.guid))
            return true;
    }
    return false;
}
QPair<int, Id> Symbols::findCommand(const Str &s, Id receiver) const {
    used.insert(s);
    if (s.startsWith("_命令_"))
        return {qint16(s.section('_', 2, 2).toUInt()), suffixId(s)};
    if (auto n = findInHierarchy(receiver, s, 4))
        return {-2, n};
    if (auto n = find(s, receiver, 10))
        return {-3, n};
    if ((receiver >> 24) == 0x52) {
        auto owner = item(receiver).owner;
        if (owner)
            if (auto n = find(s, owner, 4))
                return {-2, n};
        receiver = 0x10001;
    }
    QPair<int, Id> fallback{-1, 0};
    for (int i = 0; i < libs.size(); ++i) {
        if (receiver && int(receiver >> 16) != i + 1)
            continue;
        if (receiver) {
            // SDK constructors can have the same name as a callable
            // method (e.g. 创建). Prefer visible members over lifecycle
            // hooks. Older projects may only have the command names.
            for (auto cmd : libs[i].members.value(receiver & 65535)) {
                if (!matches(libs[i].commands.value(cmd), s))
                    continue;
                if (libs[i].group.value(cmd) != 0)
                    return {i, Id(cmd)};
                if (fallback.first < 0)
                    fallback = {i, Id(cmd)};
            }
            if (fallback.first >= 0)
                return fallback;
        }
        const auto &lib = libs[i];
        for (int ix = 0; ix < lib.commands.size(); ++ix) {
            if (!matches(lib.commands[ix], s))
                continue;
            if (fallback.first < 0)
                fallback = {i, Id(ix)};
            if (receiver)
                break;
            bool member = false;
            for (const auto &group : lib.members)
                if (group.contains(ix)) {
                    member = true;
                    break;
                }
            if (!member)
                return {i, Id(ix)};
        }
    }
    // All window components inherit the core window methods.
    if (receiver && !libs.isEmpty())
        for (int cmd : libs[0].members.value(1))
            if (matches(libs[0].commands.value(cmd), s))
                return {0, Id(cmd)};
    if (fallback.first >= 0)
        return fallback;
    if (!receiver && s == "调试输出")
        return {0, 197};
    fail("无法确定命令编号 " + s);
}
Str Symbols::constant(int lib, int index) const {
    if (lib >= 0 && lib < libs.size()) {
        auto s = libs[lib].constants.value(index);
        if (!s.isEmpty()) {
            used.insert(s);
            return s;
        }
    }
    return "_常量_" + hex((Id(index + 1) << 16) + lib + 1);
}
QPair<int, int> Symbols::findConstant(const Str &s) const {
    used.insert(s);
    if (s.startsWith("_常量_")) {
        auto n = suffixId(s);
        return {int(n & 65535) - 1, int(n >> 16) - 1};
    }
    for (int i = 0; i < libs.size(); ++i) {
        int j = indexOf(libs[i].constants, s);
        if (j >= 0)
            return {i, j};
    }
    fail("无法确定常量编号 " + s);
}
Code Code::read(Reader &r) {
    return {r.blob(), r.blob(), r.blob(), r.blob(), r.blob(), r.blob()};
}
Bytes Code::pack() const {
    return blob(lines) + blob(blocks) + blob(methods) + blob(vars) + blob(constants) + blob(data);
}
Str literal(Reader &r, int tag) {
    switch (tag) {
        case 22:
            return {};
        case 23:
            return number(r.f64());
        case 24:
            return r.u16() ? "真" : "假";
        case 25: {
            double d = r.f64();
            require(std::isfinite(d) && std::abs(d) < 3650000, "日期超出范围");
            auto t =
                QDateTime(QDate(1899, 12, 30), QTime(0, 0), Qt::UTC).addMSecs(qRound64(d * 86400000.0));
            return "[" + t.toString("yyyy年M月d日H时m分s秒") + "]";
        }
        case 26: {
            auto raw = r.blob();
            if (raw.endsWith('\0'))
                raw.chop(1);
            return quote(gb(raw));
        }
        default:
            fail("不支持的常量类型 " + hex(tag));
    }
}
// A legacy number occupies an IEEE double slot. Convert only integers that
// cannot be represented exactly. A fixed literal slot cannot contain a call.
static Str inexactInteger(const Expr &x) {
    Str literal;
    if (x.kind == Expr::Number)
        literal = x.text;
    else if (x.kind == Expr::Operator && x.text == "负" && x.args.size() == 1 &&
             x.args.first().kind == Expr::Number)
        literal = "-" + x.args.first().text;
    if (literal.size() < 16)
        return {};
    bool ok;
    auto n = literal.toLongLong(&ok);
    if (!ok)
        return {};
    auto value = double(n);
    if (value >= 9223372036854775808.0 || qint64(value) != n)
        return Str::number(n);
    return {};
}
Bytes encodeLiteral(const Expr &x) {
    auto integer = inexactInteger(x);
    require(integer.isEmpty(),
            "原版常量槽无法精确保存长整数 " + integer + "，请在代码中使用到长整数转换文本");
    switch (x.kind) {
        case Expr::Empty:
            return "\x16";
        case Expr::Number:
            return '\x17' + real(x.text.toDouble());
        case Expr::Boolean:
            return '\x18' + word(x.text == "真" ? 0xffff : 0);
        case Expr::Date: {
            auto t = rt::parseDate(x.text);
            require(t.isValid(), "日期格式错误 " + x.text);
            auto base = QDateTime(QDate(1899, 12, 30), QTime(0, 0), Qt::UTC);
            return '\x19' + real(base.msecsTo(t) / 86400000.);
        }
        case Expr::String:
            return '\x1a' + blob(zstr(x.text));
        case Expr::Operator:
            if (x.text == "负" && x.args[0].kind == Expr::Number)
                return '\x17' + real(-x.args[0].text.toDouble());
            break;
        default:
            break;
    }
    fail("需要常量值 " + x.format());
}
namespace {
struct Decoder {
    Reader r;
    const Symbols &symbols;
    bool x86Only = false;
    int depth = 0;
    QSet<Str> *outerNames;
    Code::ModuleRewrite *rewrite = nullptr;
    Decoder(const Bytes &data, const Symbols &s, QSet<Str> *outer)
        : r(data), symbols(s), outerNames(outer) {}
    // A bare control in a method call has no property instruction carrying
    // its type. Only a unique SDK receiver is sufficient evidence. Inherited
    // window methods are shared by every kind of component.
    Id controlType(int library, Id command) const {
        if (library < 0 || library >= symbols.libs.size())
            return 0;
        const auto &api = symbols.libs[library];
        if (command >= Id(api.commands.size()) || api.commands.at(int(command)).isEmpty())
            return 0;
        int owner = 0;
        for (auto it = api.members.cbegin(); it != api.members.cend(); ++it) {
            if (!it->contains(int(command)))
                continue;
            if (owner || it.key() < 1 || it.key() > api.types.size() ||
                api.types.at(it.key() - 1).isEmpty())
                return 0;
            owner = it.key();
        }
        if (!owner || (library == 0 && owner == 1))
            return 0;
        const Id type = (Id(library + 1) << 16) | Id(owner);
        if (symbols.findCommand(api.commands[int(command)], type) != qMakePair(library, command))
            return 0;
        return type;
    }
    Expr receiver(int library = -1, Id command = 0, Id *root = nullptr) {
        auto tag = r.u8();
        if (tag == 0x36)
            return {};
        require(tag == 0x38, "无效的对象引用");
        require(++depth <= 96, "对象引用过深");
        auto id = r.u32();
        if (rewrite) {
            const auto replacement = rewrite->variables.constFind(id);
            if (replacement != rewrite->variables.cend())
                rewrite->data.replace(r.pos - 4, 4, dword(replacement.value()));
        }
        if (root)
            *root = id;
        bool missing = !symbols.items.contains(id);
        Expr x{Expr::Name, missing ? symbolPlaceholder(id) : symbols.name(id)};
        if (id && symbols.formOfUnit.value(symbols.unit) == id)
            x.text = "本窗口";
        // Track real references, including array indices, rather than
        // scanning serialized data where strings can contain the same bytes.
        if (outerNames && !missing &&
            ((id >> 24) == 5 || ((id >> 24) == 0x15 && symbols.item(id).owner == symbols.unit)))
            outerNames->insert(x.text.toCaseFolded());
        if (missing && r.peek() != 0x39 && (id >> 24) != 4) {
            const Id type = (id >> 24) == 0x16 && r.peek() == 0x37 ? controlType(library, command) : 0;
            if (auto current = symbols.retiredTarget(id, type))
                x.text = symbols.name(current);
        }
        int count = 0;
        while (r.peek() != 0x37) {
            require(++count <= 256, "成员链过长");
            auto op = r.u8();
            if (op == 0x39) {
                auto member = r.u32(), tp = r.u32();
                auto property = symbols.property(tp, member);
                if (x.kind == Expr::Name && (id >> 24) == 0x52 && tp == id) {
                    auto window = missing ? symbols.retiredTarget(id, tp) : id;
                    if (window && (member >> 24) == 0x16) {
                        // A qualified reference supplies the window explicitly.
                        // If followed by a property it also supplies the
                        // component type, which must match the new control.
                        auto type = r.left() >= 9 && r.peek() == 0x39
                                        ? qFromLittleEndian<Id>(r.data.constData() + r.pos + 5)
                                    : r.peek() == 0x37 ? controlType(library, command)
                                                       : 0;
                        auto child = symbols.items.contains(member)
                                         ? member
                                         : symbols.retiredTarget(member, type, window);
                        auto owner = symbols.item(window).owner;
                        auto value = symbols.item(child);
                        if (!child || value.owner != (owner ? owner : window) ||
                            (type && value.type != type))
                            window = 0;
                        else
                            property = value.name;
                    } else if (member >> 24)
                        window = 0; // Other named members need their own scope proof.
                    if (window && !property.startsWith("_属性_"))
                        x.text = symbols.name(window);
                    else if (missing)
                        symbols.missingTypes[id] = tp;
                } else if (x.kind == Expr::Name && missing) {
                    auto target = (id >> 24) == 4 ? 0 : symbols.retiredTarget(id, tp);
                    if (target && (id >> 24) == 0x06) {
                        // Named controls and unresolved properties need their
                        // own owner evidence. Only bind a round-trippable
                        // built-in window property here.
                        if (!member || member >> 16 || symbols.items.contains(member) ||
                            property.startsWith("_属性_") ||
                            symbols.findProperty(symbols.item(target).type, property) != member)
                            target = 0;
                    }
                    if (target)
                        x.text = symbols.name(target);
                    else
                        symbols.missingTypes[id] = tp;
                }
                x = {Expr::Member, property, {x}};
            } else if (op == 0x3a) {
                Expr idx;
                if (r.peek() == 0x38)
                    idx = receiver();
                else if (r.peek() == 0x3b) {
                    r.skip(1);
                    idx = {Expr::Number, Str::number(qint32(r.u32()))};
                } else
                    idx = expr();
                if (id == callResultId && missing && count == 1 && idx.kind == Expr::Call)
                    x = std::move(idx);
                else
                    x = {Expr::Index, {}, {x, idx}};
            } else if (op == 0x21) {
                x = call(false);
            } else
                fail("未知成员标记 " + hex(op));
        }
        r.skip(1);
        --depth;
        return x;
    }
    Expr expr() {
        require(++depth <= 96, "表达式嵌套过深");
        int tag = r.u8();
        Expr x;
        switch (tag) {
            case 22:
                break;
            case 23:
                x = {Expr::Number, number(r.f64())};
                break;
            case 24:
                x = {Expr::Boolean, r.u16() ? "真" : "假"};
                break;
            case 25: {
                auto text = literal(r, tag);
                x = {Expr::Date, text.mid(1, text.size() - 2)};
                break;
            }
            case 26: {
                auto b = r.blob();
                if (b.endsWith('\0'))
                    b.chop(1);
                x = {Expr::String, gb(b)};
                break;
            }
            case 27:
                x = {Expr::Constant, symbols.name(r.u32())};
                break;
            case 28: {
                int lib = r.u16() - 1, index = r.u16() - 1;
                x = {Expr::Constant, symbols.constant(lib, index)};
                break;
            }
            case 29:
                x = receiver();
                break;
            case 30:
                x = {Expr::Pointer, symbols.name(r.u32())};
                break;
            case 31:
                x.kind = Expr::Array;
                while (r.peek() != 32)
                    x.args.append(expr());
                r.skip(1);
                break;
            case 33:
            case 34:
                x = call(false);
                break;
            case 35: {
                auto t = r.u32(), v = r.u32();
                int lib = int(t >> 16) - 1;
                if (lib >= 0 && lib < symbols.libs.size()) {
                    auto &api = symbols.libs.at(lib);
                    auto id = int(t & 65535);
                    auto names = api.enumOrder.value(id);
                    auto item =
                        names.isEmpty() ? api.enums.value(id).key(qint32(v)) : names.value(int(v - 1));
                    if (!item.isEmpty()) {
                        x = {Expr::Constant, symbols.type(t) + "." + item};
                        break;
                    }
                }
                x = {Expr::Constant, "_枚举_" + hex(t) + "_" + hex(v)};
                break;
            }
            default:
                fail("未知表达式 " + hex(tag));
        }
        --depth;
        return x;
    }
    Str note, source;
    int flags = 0, zeroComment = 0, foldEnd = -1;
    Expr call(bool statement) {
        auto cmd = r.u32();
        int lib = qint16(r.u16());
        // A nested call can require the guard for the entire statement.
        if (symbols.legacyX86Command(lib, cmd))
            x86Only = true;
        int state = r.u16();
        const int originalStart = r.pos;
        auto original = readNote(r);
        int start = r.pos;
        auto comment = readNote(r);
        int commentBytes = r.pos - start - 4;
        if (rewrite) {
            // Keep instruction offsets and recorded fold lengths intact.
            // A draft can also be an editor-only line of commented source.
            if (commentBytes)
                rewrite->data.replace(start + 4, commentBytes, Bytes(commentBytes, 0));
            if (statement && lib == -1 && original.trimmed().startsWith('\'')) {
                const int size = start - originalStart - 4;
                rewrite->data.replace(originalStart + 4, size, Bytes(size, 0));
            }
        }
        Id root = 0;
        auto object = receiver(lib, cmd, &root);
        QVector<Expr> args;
        while (r.peek() != 1)
            args.append(expr());
        r.skip(1);
        if (statement) {
            note = comment;
            source = original;
            flags = state;
            zeroComment = note.isEmpty() ? commentBytes : 0;
            // A folded selection is a comment record. In that one case
            // the command field stores the length of the following bytecode.
            foldEnd = (lib == -1 && (state & 8) && cmd && cmd <= Id(r.left())) ? r.pos + int(cmd) : -1;
        }
        if (lib == -1)
            return {};
        if (lib == 0 && object.empty()) {
            auto op = operatorName(cmd);
            if (cmd == 52 && statement)
                op = "＝";
            if (!op.isEmpty() && (args.size() >= 2 || (cmd == 21 && args.size() == 1)))
                return {Expr::Operator, op, args};
        }
        auto name = symbols.command(lib, cmd);
        if (lib == -2 && (cmd >> 24) == 4 && !symbols.items.contains(cmd)) {
            Id target = 0;
            if (object.empty())
                target = symbols.retiredTarget(cmd);
            else if (object.kind == Expr::Name && symbols.items.contains(root) && isObject(root) &&
                     symbols.find(object.text) == root)
                target = symbols.retiredMember(cmd, symbols.item(root).type);
            auto signature = symbols.optionalParameters.constFind(target);
            if (target && signature != symbols.optionalParameters.cend() &&
                args.size() <= signature->size()) {
                bool valid = true;
                for (int i = 0; i < signature->size(); ++i)
                    if (!signature->at(i) && (i >= args.size() || args[i].empty())) {
                        valid = false;
                        break;
                    }
                if (valid)
                    name = symbols.name(target);
            }
        }
        // A source declaration may shadow a core command. Preserve the
        // original library identity when emitting a bare call would rebind.
        if (lib == 0 && object.empty() && cmd >= 15 && !name.startsWith("_命令_") &&
            (symbols.find(name, 0, 4) || symbols.find(name, 0, 10))) {
            if (isObject(symbols.find("krnln")))
                name = commandPlaceholder(lib, cmd);
            else
                object = Expr{Expr::Name, "krnln"};
        }
        args.prepend(object);
        return {Expr::Call, name, args};
    }
};

// Follow the record boundaries, including drafts whose visible text does
// not start with the original control directive. A live condition requires
// its entire construct, whereas an ordinary call protects only its own row.
struct LegacyGuards {
    struct Frame {
        int first, end;
        bool disabled, protect;
    };
    QVector<Frame> flow;
    QMap<int, int> ranges;
    int hits = 0;
    void record(int op, int row, bool disabled = false, bool hit = false) {
        // The first case of .判断 starts with 0x6d, later cases use 0x6e.
        int end = op == 0x6b ? 0x72 : op == 0x6c ? 0x73 : op == 0x6d ? 0x74 : op == 0x70 ? 0x71 : 0;
        bool branch = op == 0x6e && !flow.isEmpty() && flow.last().end == 0x74;
        bool closing = !flow.isEmpty() && op == flow.last().end;
        // A disabled header leaves the body executable in source order.
        // Its unflagged alternatives and loop test are also inactive.
        if (disabled || ((branch || closing) && flow.last().disabled))
            hit = false;
        if (hit)
            ++hits;
        if (end)
            flow.append(Frame{row, end, disabled, hit});
        else if (branch)
            flow.last().protect |= hit;
        else if (closing) {
            auto block = flow.takeLast();
            if (block.protect || hit)
                ranges[block.first] = row;
        } else if (hit)
            ranges[row] = row;
    }
    void finish(int rows, QSet<int> &protectedRows) {
        for (const auto &block : flow)
            if (block.protect)
                ranges[block.first] = rows - 1;
        // Overlapping nested blocks only contribute their lines once.
        int next = 0;
        for (auto it = ranges.cbegin(); it != ranges.cend(); ++it) {
            next = qMax(next, it.key());
            while (next <= it.value())
                protectedRows.insert(next++);
        }
    }
};
} // namespace

void Code::rebuildEditorMaps(const Symbols &symbols) {
    Stats stats;
    List attributes;
    QSet<int> guards;
    Code maps;
    decode(symbols, stats, attributes, guards, nullptr, &maps);
    require(!stats.undecoded, "有未解码语句，无法安全重建原版行索引");
    lines = std::move(maps.lines);
    blocks = std::move(maps.blocks);
}
void Code::prepareModule(const Symbols &symbols, const QMap<Id, Id> &ids) {
    // A static local becomes a global in an .ec. An ID can also occur in a
    // literal, a comment, or an unrelated operand. Only touch actual variable
    // operands, including the ones nested in subscripts and method receivers.
    ModuleRewrite rewrite{data, ids};
    Stats stats;
    List attributes;
    QSet<int> guards;
    decode(symbols, stats, attributes, guards, nullptr, nullptr, &rewrite);
    require(!stats.undecoded || ids.isEmpty(), "子程序含未解码指令，无法转换静态局部变量");
    if (!stats.undecoded)
        data = std::move(rewrite.data);
    lines.clear();
    blocks.clear();
}
QVector<Str> Code::decode(const Symbols &symbols, Stats &stats, List &attributes, QSet<int> &x86Lines,
                          QSet<Str> *outerNames, Code *editorMaps, ModuleRewrite *rewrite) const {
    Decoder d(data, symbols, outerNames);
    d.rewrite = rewrite;
    QVector<int> openBlocks;
    LegacyGuards guards;
    QMap<int, QVector<int>> folded;
    auto offsets = numbers(lines);
    QVector<Str> out;
    int indent = 0;
    auto append = [&](const Str &s) {
        if (s.isEmpty())
            out.append(Str{});
        else
            out.append(Str(4 * qBound(0, indent, 96), ' ') + s);
    };
    // Store a source span only for an exact instruction boundary. The old
    // file's raw offsets remain recoverable by the normal bytecode patches.
    auto finishFolds = [&] {
        if (folded.isEmpty() || !folded.contains(d.r.pos))
            return;
        for (int index : folded.take(d.r.pos)) {
            auto attr = attributes.at(index).toArray();
            int count = out.size() - attr.at(0).toInt() - 1;
            if (count > 0) {
                attr.append(count);
                attributes[index] = attr;
            }
        }
    };
    while (d.r.left()) {
        finishFolds();
        int start = d.r.pos;
        int op = d.r.u8();
        // Derive editor offsets from the actual instruction stream. A
        // canonical re-encoding can have different comment and literal sizes.
        if (editorMaps) {
            int kind = op == 0x6b ? 1 : op == 0x6c ? 2 : op == 0x70 ? 3 : op == 0x6d ? 4 : 0;
            int end = op == 0x51 ? 1 : op == 0x52 ? 2 : op == 0x55 ? 3 : op == 0x54 ? 4 : 0;
            if (kind) {
                openBlocks.append(editorMaps->blocks.size());
                editorMaps->blocks += char(kind) + dword(start) + dword(0);
            }
            if (end) {
                require(!openBlocks.isEmpty() && editorMaps->blocks.at(openBlocks.last()) == end,
                        "易模块的控制块不匹配");
                editorMaps->blocks.replace(openBlocks.takeLast() + 5, 4, dword(d.r.pos));
            }
            if (op >= 0x6a && op <= 0x71 && op != 0x6d && op != 0x6f)
                editorMaps->lines += dword(start);
        }
        switch (op) {
            case 0x50:
                --indent;
                append(".否则");
                ++indent;
                continue;
            case 0x51:
            case 0x52:
            case 0x53:
            case 0x54:
            case 0x55:
                --indent;
                continue;
            case 0x72:
            case 0x73:
            case 0x74:
                guards.record(op, out.size());
                append(op == 0x72 ? ".如果结束" : op == 0x73 ? ".如果真结束" : ".判断结束");
                continue;
            case 0x6d:
                continue;
            case 0x6f:
                append(".默认");
                ++indent;
                continue;
            default:
                break;
        }
        ++stats.statements;
        auto it = std::upper_bound(offsets.begin(), offsets.end(), Id(start));
        int until = it == offsets.end() ? data.size() : qMin(int(*it), data.size());
        bool firstCase = op == 0x6e && start && uchar(data[start - 1]) == 0x6d;
        int flowOp = firstCase ? 0x6d : op;
        try {
            require(op >= 0x6a && op <= 0x71, "非法语句标记");
            d.x86Only = false;
            auto statement = d.call(true);
            auto extra = d.flags & ~32;
            if (d.foldEnd >= 0 && op == 0x6a)
                folded[d.foldEnd].append(attributes.size());
            if (extra || d.zeroComment)
                attributes.append(List{out.size(), extra, d.zeroComment});
            Str line = statement.format();
            if (!d.source.isEmpty()) {
                auto flow = op == 0x6a   ? Str{}
                            : op == 0x6c ? Str("如果真")
                            : op == 0x6b ? Str("如果")
                                         : statement.text;
                line = ".草稿 " + (flow.isEmpty() ? Str{} : flow + ", ") + quote(d.source);
            } else if (op == 0x6e) {
                if (firstCase)
                    line = ".判断开始" + line.mid(2);
                else
                    line = "." + line;
            } else if (op != 0x6a)
                line = "." + line;
            if (d.flags & 0x20)
                line = ".禁用 " + line;
            if (!d.note.isEmpty())
                line += (line.isEmpty() ? "' " : "  ' ") + d.note;
            guards.record(flowOp, out.size(), d.flags & 0x20, d.x86Only && d.source.isEmpty());
            append(line);
            if (op == 0x6b || op == 0x6c || op == 0x6e || op == 0x70)
                ++indent;
        } catch (const Error &err) {
            ++stats.undecoded;
            guards.record(flowOp, out.size());
            append(".未解码 " + hex(start) + "  ' " + err.message);
            d.depth = 0;
            d.r.pos = until > start ? until : data.size();
        }
    }
    finishFolds();
    require(openBlocks.isEmpty(), "易模块包含未闭合的控制块");
    guards.finish(out.size(), x86Lines);
    stats.x86Statements += guards.hits;
    return out;
}

namespace {
struct Encoder {
    const Symbols &s;
    Code code;
    Bytes &b = code.data;
    struct Block {
        int type, offset, cmd;
        bool mid = false;
    };
    QVector<Block> stack;
    const Line *current = nullptr;
    explicit Encoder(const Symbols &symbols) : s(symbols) {}
    int padding = 0;
    Bytes noteBytes(const Str &note) const {
        return padding && note.isEmpty() ? blob(Bytes(padding, 0)) : comment(note);
    }
    void mark(Bytes &a) { a += dword(b.size()); }
    void start(int kind, int cmd) {
        require(stack.size() < 128, "嵌套层级过多");
        stack.append({kind, code.blocks.size(), cmd});
        code.blocks += char(kind) + dword(b.size()) + dword(0);
    }
    Block &top(int kind) {
        require(!stack.isEmpty() && stack.last().type == kind, "语句块不匹配");
        return stack.last();
    }
    void close(int kind) {
        auto a = top(kind);
        code.blocks.replace(a.offset + 5, 4, dword(b.size()));
        stack.removeLast();
    }
    Id receiver(const Expr &x) {
        if (x.legacyCallResult() && !s.items.contains(callResultId))
            return receiver(x.args[1]);
        switch (x.kind) {
            case Expr::Call:
                b += '\x38' + dword(callResultId) + '\x3a';
                expr(x);
                return objectType(x);
            case Expr::Name: {
                auto v = s.find(x.text);
                require(v, "未声明的对象 " + x.text);
                if ((v >> 24) == 0x15 && (s.item(v).owner >> 24) == 0x49 && s.item(v).owner != s.unit)
                    fail("基类变量 " + x.text + " 只能在声明它的类中直接使用，请通过基类方法访问");
                b += '\x38' + dword(v);
                return (v >> 24) == 0x52 ? v : s.missingTypes.value(v, s.item(v).type);
            }
            case Expr::Member: {
                auto tp = receiver(x.args[0]);
                if (x.text.startsWith("_属性_"))
                    tp = x.text.section('_', 2, 2).toUInt(nullptr, 16);
                auto member = s.findProperty(tp, x.text);
                b += '\x39' + dword(member) + dword(tp);
                return s.propertyType(tp, member);
            }
            case Expr::Index: {
                auto tp = receiver(x.args[0]);
                auto &idx = x.args[1];
                b += '\x3a';
                if (idx.kind == Expr::Number && !idx.text.contains('.') && idx.text.toUInt() > 0)
                    b += '\x3b' + dword(idx.text.toUInt());
                else if (idx.kind == Expr::Name || idx.kind == Expr::Member || idx.kind == Expr::Index) {
                    receiver(idx);
                    b += '\x37';
                } else if (idx.kind == Expr::Call || idx.kind == Expr::Operator)
                    expr(idx);
                else
                    fail("下标表达式格式不支持");
                return tp;
            }
            default:
                fail("需要变量或组件");
        }
    }
    void expr(const Expr &x) {
        if (auto integer = inexactInteger(x); !integer.isEmpty()) {
            call({Expr::Call, "到长整数", {{Expr::Name, "krnln"}, {Expr::String, integer}}}, 0x21, {});
            return;
        }
        switch (x.kind) {
            case Expr::Array:
                b += '\x1f';
                for (auto &v : x.args)
                    expr(v);
                b += '\x20';
                break;
            case Expr::Name:
            case Expr::Member:
            case Expr::Index:
                mark(code.vars);
                b += '\x1d';
                receiver(x);
                b += '\x37';
                break;
            case Expr::Constant: {
                if (x.text.startsWith("_枚举_")) {
                    b += '\x23' + dword(x.text.section('_', 2, 2).toUInt(nullptr, 16)) +
                         dword(suffixId(x.text));
                } else if (x.text.contains('.')) {
                    auto t = s.findType(x.text.section('.', 0, 0));
                    int lib = int(t >> 16) - 1;
                    auto name = x.text.section('.', 1);
                    require(lib >= 0 && lib < s.libs.size() &&
                                s.libs[lib].enums.value(t & 65535).contains(name),
                            "未知枚举项 " + x.text);
                    auto &library = s.libs[lib];
                    auto order = library.enumOrder.value(t & 65535);
                    int ordinal = order.indexOf(name) + 1;
                    require(ordinal || order.isEmpty(), "枚举顺序缺少 " + x.text);
                    b += '\x23' + dword(t) +
                         dword(ordinal ? ordinal : library.enums.value(t & 65535).value(name));
                } else if (auto n = constantId(x.text)) {
                    mark(code.constants);
                    b += '\x1b' + dword(n);
                } else {
                    auto k = s.findConstant(x.text);
                    b += '\x1c' + word(k.first + 1) + word(k.second + 1);
                }
                break;
            }
            case Expr::Pointer: {
                auto id = s.find(x.text, 0, 4);
                require(id, "未声明的子程序 " + x.text);
                mark(code.methods);
                b += '\x1e' + dword(id);
                break;
            }
            case Expr::Operator:
                if (x.text == "负" && x.args.size() == 1 && x.args[0].kind == Expr::Number) {
                    b += encodeLiteral(x);
                    break;
                }
                [[fallthrough]];
            case Expr::Call:
                call(x, 0x21, {});
                break;
            default:
                b += encodeLiteral(x);
        }
    }
    Id constantId(const Str &name) const {
        for (int category : {0x18, 0x28, 0x38})
            if (auto id = s.find(name, 0, category))
                return id;
        return 0;
    }
    Id objectType(const Expr &e) const {
        if (e.legacyCallResult() && !s.items.contains(callResultId))
            return objectType(e.args[1]);
        if (e.kind == Expr::Call) {
            auto pair = s.findCommand(e.text, objectType(e.args[0]));
            if (pair.first < 0)
                return s.item(pair.second).type;
            if (pair.first >= s.libs.size())
                return 0;
            auto &api = s.libs[pair.first];
            const auto result = api.signatures.value(int(pair.second)).result;
            auto index = indexOf(api.types, result);
            if (index >= 0)
                return (Id(pair.first + 1) << 16) + Id(index + 1);
            return result.isEmpty() ? 0 : s.findType(result);
        }
        if (e.kind == Expr::Name) {
            auto id = s.find(e.text);
            return (id >> 24) == 0x52 ? id : s.missingTypes.value(id, s.item(id).type);
        }
        if (e.kind == Expr::Index)
            return objectType(e.args[0]);
        if (e.kind == Expr::Member) {
            auto owner = objectType(e.args[0]);
            auto member = s.findProperty(owner, e.text);
            return s.propertyType(owner, member);
        }
        return 0;
    }
    void call(const Expr &x, int op, const Str &note, int flags = 0) {
        int lib = 0, index = 0, first = 0;
        Expr object;
        if (x.kind == Expr::Empty)
            lib = -1;
        else if (x.kind == Expr::Operator) {
            index = operatorId(x.text);
            if (op == 0x6a && index == 38)
                index = 52;
            require(index >= 0, "无效的运算符 " + x.text);
        } else {
            require(x.kind == Expr::Call, "需要命令调用或赋值");
            object = x.args[0];
            first = 1;
            int core = object.kind == Expr::Name && matches(object.text, "krnln") &&
                               !isObject(s.find(object.text)) && !s.libs.isEmpty()
                           ? indexOf(s.libs.first().commands, x.text)
                           : -1;
            if (core >= 0) {
                object = Expr{};
                index = core;
                s.used.insert(x.text);
            } else {
                auto pair = s.findCommand(x.text, objectType(object));
                lib = pair.first;
                index = pair.second;
                if (lib == -2 && !object.empty() && s.privateMethods.contains(index))
                    fail("不能访问未公开的方法 " + x.text);
            }
        }
        if (op == 0x21 && lib == 0 && index == 685 && object.empty() && s.conditionalProject) {
            // Resolve the command first: an identically named user method
            // must remain a call. The Windows IDE does not know our #defines.
            require(current && x.args.size() == 2, "条件宏是否存在需要一个文本常量");
            const auto &arg = x.args.at(1);
            auto id = arg.kind == Expr::Constant ? constantId(arg.text) : 0;
            require(arg.kind == Expr::String || s.textConstants.contains(id), "条件宏是否存在需要文本常量");
            auto name = id ? s.textConstants.value(id) : arg.text;
            auto value = macroDefined(*s.conditionalProject, current->file, current->number, name,
                                      MacroTarget::original());
            b += encodeLiteral({Expr::Boolean, value ? "真" : "假"});
            return;
        }
        if (lib == -2 || lib == -3)
            mark(code.methods);
        if (!object.empty())
            mark(code.vars);
        b += char(op) + dword(index) + word(quint16(lib)) + word(flags) + dword(0) +
             (op == 0x21 ? comment(note) : noteBytes(note));
        if (object.empty())
            b += '\x36';
        else {
            receiver(object);
            b += '\x37';
        }
        static const QSet<int> optionalSingle{13,  36,  134, 135, 136, 153, 228, 296, 297, 298, 324, 325,
                                              344, 362, 376, 383, 386, 387, 389, 402, 458, 462, 464, 505,
                                              547, 568, 578, 612, 613, 614, 615, 616, 617, 628, 642, 648};
        if (first == 1 && x.args.size() == 1 && lib == 0 && optionalSingle.contains(index))
            b += '\x16';
        QMap<int, QJsonValue> defaults;
        if (first == 1 && lib >= 0 && lib < s.libs.size()) {
            auto &signatures = s.libs[lib].signatures;
            auto found = signatures.constFind(index);
            if (found != signatures.cend())
                defaults = found->defaults;
        }
        const int count = qMax(x.args.size() - first, defaults.isEmpty() ? 0 : defaults.lastKey() + 1);
        for (int i = 0; i < count; ++i) {
            if (i + first < x.args.size() && !x.args[i + first].empty()) {
                expr(x.args[i + first]);
                continue;
            }
            auto initial = defaults.value(i);
            if (initial.isBool())
                expr({Expr::Boolean, initial.toBool() ? "真" : "假"});
            else if (initial.isDouble())
                expr({Expr::Number, number(initial.toDouble())});
            else if (initial.isString())
                expr({Expr::String, initial.toString()});
            else
                expr({});
        }
        b += '\x01';
    }
    void statement(Line line, int flags) {
        if (line.directive == "禁用") {
            auto saved = line.comment;
            line = splitLine(line.text.mid(3), line.number, line.file);
            line.comment = saved;
            flags |= 32;
        }
        auto tag = line.directive;
        if (tag == "草稿") {
            require(!line.fields.isEmpty() && line.fields.size() <= 2, "草稿需要原文");
            int op = 0x6a, command = 0, lib = 0xffff;
            if (line.fields.size() == 2) {
                lib = 0;
                if (line.fields[0] == "如果真") {
                    op = 0x6c;
                    command = 1;
                    start(2, 1);
                } else if (line.fields[0] == "如果") {
                    op = 0x6b;
                    start(1, 0);
                } else
                    fail("未知的草稿语句类型");
            }
            mark(code.lines);
            auto original = unquote(line.fields.last());
            b += char(op) + dword(command) + word(lib) + word(flags) + blob(zstr(original)) +
                 noteBytes(line.comment) + "\x36\x01";
        } else if (tag == "否则") {
            auto &a = top(1);
            require(!a.mid, "多个 .否则");
            a.mid = true;
            b += '\x50';
        } else if (tag == "如果结束") {
            if (!top(1).mid)
                b += '\x50';
            b += '\x51';
            close(1);
            b += '\x72';
        } else if (tag == "如果真结束") {
            b += '\x52';
            close(2);
            b += '\x73';
        } else if (tag == "默认") {
            auto &a = top(4);
            require(!a.mid, "多个 .默认");
            a.mid = true;
            b += "\x53\x6f";
        } else if (tag == "判断结束") {
            if (!top(4).mid)
                b += "\x53\x6f";
            b += '\x54';
            close(4);
            b += '\x74';
        } else {
            int op = 0x6a;
            if (tag == "如果") {
                start(1, 0);
                op = 0x6b;
            } else if (tag == "如果真") {
                start(2, 1);
                op = 0x6c;
            } else if (tag == "判断开始") {
                start(4, 2);
                b += '\x6d';
                op = 0x6e;
            } else if (tag == "判断") {
                require(!top(4).mid, "默认分支后有判断");
                b += '\x53';
                op = 0x6e;
            } else if (!tag.isEmpty()) {
                auto cmd = s.findCommand(tag, 0);
                require(cmd.first == 0 && cmd.second >= 3 && cmd.second <= 10, "未知控制指令 " + tag);
                if (cmd.second & 1) {
                    start(3, cmd.second);
                    op = 0x70;
                } else {
                    require(top(3).cmd + 1 == int(cmd.second), "循环首尾不匹配");
                    b += '\x55';
                    close(3);
                    op = 0x71;
                }
            }
            mark(code.lines);
            auto stmt = line.text.isEmpty() ? Expr{} : line.parse();
            if (tag == "判断开始")
                stmt.text = "判断";
            call(stmt, op, line.comment, flags);
        }
    }
};
} // namespace
Code Code::encode(const QVector<Line> &lines, const Symbols &symbols, const List &attributes) {
    Encoder enc(symbols);
    int next = 0;
    qint64 total = 0;
    struct Selection {
        int command, begin;
    };
    QMap<int, QVector<Selection>> selections;
    for (int i = 0; i < lines.size(); ++i) {
        const auto &line = lines[i];
        int flags = 0, count = 0;
        enc.padding = 0;
        if (next < attributes.size() && attributes.at(next).toArray().at(0).toInt(-1) == i) {
            auto data = attributes.at(next++).toArray();
            flags = data.at(1).toInt() & 0xffdf;
            enc.padding = data.at(2).toInt();
            if ((flags & 8) && data.size() > 3) {
                count = data.at(3).toInt();
                require(line.commentOnly() && count > 0 && count < lines.size() - i, "缩略程序块范围无效");
            }
            total += enc.padding;
            require(enc.padding >= 0 && total <= 64 * 1024 * 1024, "原备注占位长度无效");
        }
        const int offset = enc.code.data.size();
        enc.current = &line;
        try {
            enc.statement(line, flags);
        } catch (const Error &err) {
            if (err.message.startsWith(line.location() + " "))
                throw;
            line.error(err.message);
        }
        // A folded range can contain flow markers without a line index and
        // can nest inside another folded selection. Resolve offsets only when
        // the final source line (including its closing marker) has been emitted.
        if (count)
            selections[i + count].append(Selection{offset + 1, enc.code.data.size()});
        if (!selections.isEmpty() && selections.firstKey() == i) {
            for (auto span : selections.take(i))
                enc.code.data.replace(span.command, 4, dword(enc.code.data.size() - span.begin));
        }
    }
    require(enc.stack.isEmpty(), "缺少语句块结束命令");
    return enc.code;
}
} // namespace e
