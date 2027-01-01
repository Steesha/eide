#include "support.hpp"
#include "dependencies.hpp"
#include "libs/catalog.hpp"
#include "preprocessor.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <algorithm>
#include <functional>

namespace e {
bool isSupport(const Project &p) {
    return p.index["类型"] == "支持库";
}

Str supportPrefix(const Str &name) {
    // Export a stable, portable symbol without relying on the toolchain's
    // handling of non-ASCII object names. Never accept a symbol from a file.
    return "ecc_lib_v1_" + Str::fromLatin1(name.toCaseFolded().toUtf8().toHex()) + "_";
}
namespace {
Id publicType(const Library &lib, const QMap<int, Str> &receivers, const Line &line, bool result) {
    auto spelling = line.fields.value(1);
    if (result && spelling.endsWith("[]")) {
        spelling.chop(2);
        if (spelling.isEmpty())
            line.error("返回数组需要指定成员类型");
    }
    if (spelling.isEmpty())
        return result ? 0 : basicId("整数型");
    if (spelling == "通用型")
        return 0x80000000;
    if (spelling == "字体")
        return 0x10004;
    if (spelling == "标签" && !result && line.directive == "参数")
        return 0x1000a;
    auto record = lib.types.indexOf(spelling) + 1;
    if (lib.nativeRecords.contains(record) || lib.enums.contains(record))
        return Id(record);
    for (auto it = receivers.cbegin(); it != receivers.cend(); ++it)
        if (it.value() == spelling)
            return Id(it.key());
    auto id = basicId(spelling);
    if (id == ~Id(0) || (id == 0x80000006 && result) || !id)
        line.error("支持库公开接口需要基本类型、字体或公开数据类型，当前类型为 " + spelling);
    return id;
}
QJsonValue literalConstant(const Line &line) {
    const auto value = expression(line.fields.value(1));
    if (value.kind == Expr::String)
        return value.text;
    if (value.kind == Expr::Boolean)
        return value.text == "真";
    bool valid = false;
    double number = line.fields.value(1).toDouble(&valid);
    if (valid && qIsFinite(number))
        return number;
    line.error("支持库的公开常量需要数值、逻辑值或文本");
}
QStringList readList(const Json &index, const Str &key) {
    require(!index.contains(key) || index[key].isArray(), key + " 必须是数组");
    QStringList result;
    for (auto entry : index[key].toArray()) {
        auto path = entry.toString().trimmed();
        require(!path.isEmpty(), key + " 不能有空白项");
        result.append(path);
    }
    return result;
}
void commandCategories(Library &lib, const QJsonValue &value) {
    if (value.isUndefined())
        return;
    const auto groups = value.toArray();
    require(!groups.isEmpty(), "命令分类必须是非空数组");
    QMap<Str, int> globals;
    for (int id = 0; id < lib.commands.size(); ++id)
        if (lib.group.value(id) > 0)
            globals.insert(lib.commands[id], id);
    lib.categories.clear();
    for (auto group : groups) {
        const auto item = group.toObject();
        const auto label = item["名称"].toString().trimmed();
        require(!label.isEmpty() && !lib.categories.contains(label, Qt::CaseInsensitive),
                "命令分类名称无效或重复 " + label);
        lib.categories << label;
        // Unlisted global commands keep their default of group 1. Methods,
        // lifecycle slots and reserved ordinal holes are not globals.
        for (const auto &name : readList(item, "命令")) {
            const int id = globals.value(name, -1);
            require(id >= 0, "命令分类包含重复或未知的全局命令 " + name);
            globals.remove(name);
            lib.group[id] = lib.categories.size();
        }
    }
}

void supportIdentity(Library &lib, const Json &spec) {
    lib.name = spec["名称"].toString().trimmed();
    require(!lib.name.isEmpty() && lib.name.size() <= 128 && safeName(lib.name) == lib.name &&
                !lib.name.contains(QRegularExpression("[,，\\s]")),
            "支持库名称无效 " + lib.name);
    lib.caption = spec["说明"].toString(lib.name);
    lib.guid = spec["标识"].toString("ecc-" + Str::fromLatin1(lib.name.toCaseFolded().toUtf8().toHex()));
    const auto version = spec["库版本"].toString("1.0").split('.');
    bool major = false, minor = false;
    lib.major = version.value(0).toInt(&major);
    lib.minor = version.value(1).toInt(&minor);
    require(version.size() == 2 && major && minor && lib.major >= 0 && lib.minor >= 0,
            "支持库版本应为 主版本.次版本");
    lib.categories = QStringList{lib.caption};
}
} // namespace

static Library buildSourceInterface(const Project &p, const Str &entry, Library lib) {
    require(isSupport(p), "需要支持库工程 " + entry);
    require(p.paths("窗口").isEmpty(), "支持库工程不支持启动窗口");
    lib.sourceProject = entry;
    QSet<int> reserved;
    if (!lib.name.isEmpty()) {
        // Only a compiled companion can register a widget dispatcher or
        // a compiler intrinsic. A project never supplies a C symbol.
        Library identity;
        supportIdentity(identity, p.index);
        require(lib.name == identity.name && lib.guid == identity.guid && lib.major == identity.major &&
                    lib.minor == identity.minor &&
                    lib.nativeSymbols.size() == lib.compilerCommands.size() && lib.nativeTypes.isEmpty(),
                "内置接口与支持库工程不一致 " + entry);
        for (int i : lib.compilerCommands) {
            require(!lib.nativeSymbols.value(i).isEmpty() && lib.group.value(i) > 0,
                    "内建命令缺少原生实现 " + entry);
            reserved.insert(i);
        }
        for (auto it = lib.members.cbegin(); it != lib.members.cend(); ++it)
            for (int i : *it) {
                // Reserved SDK slots must not get an implementation or be
                // reused when source commands receive automatic ordinals.
                reserved.insert(i);
                const auto name = lib.commands.value(i);
                if (!name.isEmpty() && name != "???")
                    lib.nativeWidgetCommands.insert(i);
            }
    }
    supportIdentity(lib, p.index);
    const auto ordinals = p.index["命令编号"].toObject();
    const auto aliases = p.index["英文名"].toObject();
    for (auto it = lib.members.cbegin(); it != lib.members.cend(); ++it) {
        const auto type = lib.types.value(it.key() - 1);
        for (int id : *it)
            if (lib.nativeWidgetCommands.contains(id)) {
                const auto command = type + "." + lib.commands.at(id);
                if (aliases.contains(command))
                    lib.signatures[id].english = aliases.value(command).toString();
            }
    }
    const auto defaults = p.index["默认值"].toObject();
    const auto labels = p.index["参数名"].toObject();
    const auto flexible = p.index["值或数组"].toObject();
    const auto implicitRefs = p.index["隐式参考"].toObject();
    require(!p.index.contains("隐式参考") || p.index["隐式参考"].isObject(),
            "隐式参考必须是命令名和参数下标的映射");
    const auto intCallbacks = p.index["整数回调"].toObject();
    require(!p.index.contains("线程入口") || p.index["线程入口"].isObject(),
            "线程入口必须是命令名和参数下标的映射");
    auto threadEntries = p.index["线程入口"].toObject();
    const auto selectors = p.index["名称或索引"].toObject();
    require(!p.index.contains("文本或字节集") || p.index["文本或字节集"].isObject(),
            "文本或字节集必须是命令名和参数下标的映射");
    auto blobs = p.index["文本或字节集"].toObject();
    require(!p.index.contains("通用对象") || p.index["通用对象"].isObject(),
            "通用对象必须是命令名和参数的映射");
    auto acceptedObjects = p.index["通用对象"].toObject();
    const auto objectTypes = p.index["对象类型"].toObject();
    auto methods = p.index["成员命令"].toObject();
    require(!p.index.contains("共享成员命令") || p.index["共享成员命令"].isObject(),
            "共享成员命令应为命令名和类型的映射");
    auto sharedMethods = p.index["共享成员命令"].toObject();
    require(!p.index.contains("枚举") || p.index["枚举"].isArray(), "枚举必须为数组");
    for (auto value : p.index["枚举"].toArray()) {
        auto type = value.toObject();
        int id = type["编号"].toInt();
        auto name = type["名称"].toString();
        require(id > 0 && id <= 65535 && !name.isEmpty() && lib.types.value(id - 1).isEmpty() &&
                    !lib.types.contains(name, Qt::CaseInsensitive),
                "支持库枚举类型或编号无效 " + name);
        while (lib.types.size() < id)
            lib.types << Str{};
        lib.types[id - 1] = name;
        if (type["英文名"].isString())
            lib.typeEnglish[id - 1] = type["英文名"].toString();
        for (auto member : type["成员"].toArray()) {
            const auto pair = member.toArray();
            auto field = pair.at(0).toString();
            if (pair.size() == 2 && pair[0].isString() && field.isEmpty() && pair[1].isNull()) {
                lib.enumOrder[id] << Str{};
                continue;
            }
            require(pair.size() == 2 && !field.isEmpty() &&
                        (!lib.enums[id].contains(field) || type["保留同名成员"].toBool()) &&
                        pair[1].isDouble() && pair[1].toDouble() == pair[1].toInt(),
                    "枚举成员无效 " + name + "." + field);
            lib.enums[id][field] = pair[1].toInt();
            lib.enumOrder[id] << field;
        }
        if (type["保留空枚举"].toBool() && type["成员"].isArray() && type["成员"].toArray().isEmpty()) {
            // Some SDK types are reserved with an explicit empty enum table.
            lib.enums.insert(id, {});
            lib.enumOrder.insert(id, {});
        } else
            require(!lib.enums.value(id).isEmpty(), "枚举缺少成员 " + name);
    }
    auto variadic = readList(p.index, "可变参数");
    auto hiddenMethods = readList(p.index, "隐藏成员命令");
    auto extensions = readList(p.index, "扩展命令");
    for (auto it = ordinals.constBegin(); it != ordinals.constEnd(); ++it) {
        int ordinal = it.value().toInt(-1);
        require(ordinal >= 0 && ordinal < 65536 && !reserved.contains(ordinal),
                "命令编号无效或重复 " + it.key());
        reserved.insert(ordinal);
    }
    require(!p.index.contains("不可用命令") || p.index["不可用命令"].isArray(), "不可用命令必须是数组");
    const auto unavailable = p.index["不可用命令"].toArray();
    for (const auto &value : unavailable) {
        int i = value.toObject()["编号"].toInt(-1);
        require(i >= 0 && i < 65536 && !reserved.contains(i), "不可用命令编号无效或重复 " + Str::number(i));
        reserved.insert(i);
    }
    // A sparse SDK may include empty blocks between or after its named
    // commands. Keep those ordinals out of automatic method allocation.
    require(!p.index.contains("保留命令区间") || p.index["保留命令区间"].isArray(),
            "保留命令区间必须是数组");
    const auto holes = p.index["保留命令区间"].toArray();
    for (auto range : holes) {
        const auto entry = range.toObject();
        const int start = entry["起始编号"].toInt(-1), count = entry["数量"].toInt();
        const int owner = entry["所属类型"].toInt();
        require(start >= 0 && start < 65536 && count > 0 && count <= 65536 - start &&
                    (!entry.contains("所属类型") || owner > 0),
                "保留命令区间的编号、数量或所属类型无效");
        for (int i = start; i < start + count; ++i) {
            require(!reserved.contains(i), "保留命令区间与已有编号重叠 " + Str::number(i));
            reserved.insert(i);
        }
    }
    const auto source = Source::parse(p);
    const auto typeIds = p.index["类型编号"].toObject();
    const auto typeAliases = p.index["类型英文名"].toObject();
    const auto memberAliases = p.index["成员英文名"].toObject();
    const auto constantAliases = p.index["常量英文名"].toObject();
    for (int i = 0; i < lib.types.size(); ++i) {
        const auto &name = lib.types.at(i);
        if (name.isEmpty())
            continue;
        if (typeAliases.contains(name))
            lib.typeEnglish[i] = typeAliases.value(name).toString();
        auto properties = memberAliases.value(name).toObject();
        for (auto it = properties.begin(); it != properties.end(); ++it)
            if (lib.props.value(i + 1).contains(it.key()))
                lib.memberEnglish[i + 1][it.key()] = it->toString();
    }
    require(!p.index.contains("不可用类型") || p.index["不可用类型"].isObject(),
            "不可用类型必须是名称和声明的映射");
    const auto missingTypes = p.index["不可用类型"].toObject();
    for (auto it = missingTypes.constBegin(); it != missingTypes.constEnd(); ++it) {
        const auto spec = it.value().toObject();
        const auto name = it.key().trimmed(), reason = spec["说明"].toString().trimmed();
        const int id = spec["编号"].toInt();
        const int hidden = spec.contains("隐藏成员数") ? spec["隐藏成员数"].toInt(-1) : 0;
        require(id > 0 && id <= 65535 && !name.isEmpty() && !name.contains('.') && !reason.isEmpty() &&
                    lib.types.value(id - 1).isEmpty() && !lib.types.contains(name, Qt::CaseInsensitive) &&
                    hidden >= 0 && hidden <= 4096,
                "不可用类型名称、编号、说明或隐藏成员数无效 " + name);
        while (lib.types.size() < id)
            lib.types << Str{};
        lib.types[id - 1] = name;
        lib.unavailableTypes[id] = reason;
        if (typeAliases.contains(name))
            lib.typeEnglish[id - 1] = typeAliases.value(name).toString();
        for (int j = 0; j < hidden; ++j) {
            lib.props[id] << Str{};
            lib.propTypes[id] << Str{};
        }
    }
    // Only constructors registered by the platform layer are callable.
    // A source project may wrap such a type but cannot supply a C symbol.
    QMap<int, Str> receivers;
    static const auto platform = catalog::platformLibrary();
    if (!objectTypes.isEmpty()) {
        for (auto it = objectTypes.begin(); it != objectTypes.end(); ++it) {
            const auto type = it.value().toObject();
            const auto name = it.key();
            auto id = type["编号"].toInt();
            auto actual = type["平台类型"].toString();
            auto factory = platform.nativeTypes.value(platform.types.indexOf(actual) + 1);
            require(id > 0 && id <= 65535 && !name.isEmpty() && !factory.isEmpty() &&
                        lib.types.value(id - 1).isEmpty() && !lib.types.contains(name, Qt::CaseInsensitive),
                    "支持库对象名称、编号或平台类型无效 " + name);
            while (lib.types.size() < id)
                lib.types << Str{};
            lib.types[id - 1] = name;
            lib.nativeTypes[id] = factory;
            require(!receivers.values().contains(actual), "平台对象类型重复 " + actual);
            receivers[id] = actual;
            int platformId = platform.types.indexOf(actual) + 1;
            if (platform.typePlatforms.contains(platformId))
                lib.typePlatforms[id] = platform.typePlatforms.value(platformId);
            if (type["组件"].toBool())
                lib.nativeComponents.insert(id);
            for (const auto &event : type["事件"].toArray()) {
                auto declaration = event.toObject();
                auto label = declaration["名称"].toString();
                require(!label.isEmpty() && !lib.events[id].contains(label, Qt::CaseInsensitive),
                        "对象事件名称无效或重复 " + name);
                Library::Signature signature;
                signature.result = declaration["返回"].toString();
                signature.args = readList(declaration, "参数");
                lib.eventSignatures[id][label] = signature;
                lib.events[id].append(label);
            }
            // The property implementation and write permissions come only
            // from the trusted platform object behind this wrapper.
            lib.props[id] = platform.props.value(platformId);
            lib.propTypes[id] = platform.propTypes.value(platformId);
            lib.writableProperties[id] = platform.writableProperties.value(platformId);
            auto propAliases = memberAliases.value(name).toObject();
            for (auto field = propAliases.begin(); field != propAliases.end(); ++field)
                if (lib.props[id].contains(field.key()))
                    lib.memberEnglish[id][field.key()] = field->toString();
            if (typeAliases.contains(name))
                lib.typeEnglish[id - 1] = typeAliases.value(name).toString();
        }
    }
    for (auto it = lib.enums.cbegin(); it != lib.enums.cend(); ++it) {
        auto labels = memberAliases.value(lib.types.value(it.key() - 1)).toObject();
        for (auto field = labels.begin(); field != labels.end(); ++field)
            if (it->contains(field.key()))
                lib.memberEnglish[it.key()][field.key()] = field->toString();
    }
    int current = 0;
    for (const auto &line : source.declarations) {
        if (line.directive != "成员")
            current = 0;
        if (line.directive == "数据类型" && line.fields.value(1).contains("公开")) {
            auto name = line.name();
            current = typeIds.value(name).toInt(lib.types.size() + 1);
            if (name.isEmpty() || lib.types.contains(name, Qt::CaseInsensitive) || current <= 0 ||
                current > 65535 || !lib.types.value(current - 1).isEmpty())
                line.error("公开数据类型名称或编号重复 " + name);
            while (lib.types.size() < current)
                lib.types << Str{};
            lib.types[current - 1] = name;
            lib.nativeRecords.insert(current);
            lib.recordDefinitions[current] = {QDir(p.root).absoluteFilePath(line.file), line.number};
            if (typeAliases.contains(name))
                lib.typeEnglish[current - 1] = typeAliases.value(name).toString();
        }
    }
    // All exported record names must be registered before resolving fields.
    // A record can refer to a later declaration or a platform-backed object.
    current = 0;
    struct Field {
        Id type;
        bool array;
    };
    QMap<int, QVector<Field>> fields;
    for (const auto &line : source.declarations) {
        if (line.directive != "成员")
            current = 0;
        if (line.directive == "数据类型" && line.fields.value(1).contains("公开"))
            current = lib.types.indexOf(line.name()) + 1;
        if (line.directive == "成员" && current) {
            const auto name = line.name();
            auto dimension = line.fields.value(3);
            if (dimension.startsWith('"') || dimension.startsWith("“"))
                dimension = unquote(dimension);
            const bool array = !dimension.isEmpty();
            if (!line.fields.value(2).isEmpty() || (array && dimension.trimmed() != "0"))
                line.error("公开支持库数据类型仅支持值成员和一维动态数组 " + name);
            auto id = publicType(lib, receivers, line, false);
            fields[current].append(Field{id, array});
            auto type = id == 0x80000000 ? Str("通用型")
                        : id == 0x10004  ? Str("字体")
                        : id < 65536     ? lib.types.at(int(id) - 1)
                                         : basicType(id);
            if (lib.props[current].contains(name, Qt::CaseInsensitive))
                line.error("公开成员重名 " + name);
            lib.memberDefinitions[current][name] = {QDir(p.root).absoluteFilePath(line.file), line.number};
            lib.props[current] << name;
            lib.propTypes[current] << (array ? type + "[]" : type);
            auto aliases = memberAliases.value(lib.types.at(current - 1)).toObject();
            if (aliases.contains(name))
                lib.memberEnglish[current][name] = aliases[name].toString();
        }
    }
    QHash<Id, Str> layouts;
    QSet<Id> active;
    std::function<Str(Id)> abiType = [&](Id id) {
        if (layouts.contains(id))
            return layouts.value(id);
        Str encoded = hex(id);
        if (receivers.contains(int(id)))
            encoded += "o" + Str::fromLatin1(receivers[int(id)].toUtf8().toHex());
        if (lib.nativeRecords.contains(int(id))) {
            require(active.size() < 128 && !active.contains(id),
                    "公开数据类型循环引用或嵌套过深 " + lib.types.value(int(id) - 1));
            active.insert(id);
            bool nested = false;
            for (auto field : fields.value(int(id))) {
                if (field.type <= 0x10004)
                    nested = true;
                encoded += (field.array ? "a" : "r") + abiType(field.type);
            }
            // Keep the symbol bounded for deeply shared layouts and reflect
            // changes to transitive fields in the compiled ABI as well.
            if (nested)
                encoded =
                    hex(id) + "n" +
                    Str::fromLatin1(
                        QCryptographicHash::hash(encoded.toLatin1(), QCryptographicHash::Sha256).toHex());
            active.remove(id);
        }
        layouts.insert(id, encoded);
        return encoded;
    };
    for (auto id : lib.nativeRecords)
        abiType(Id(id));
    QSet<Str> names, publicNames;
    for (int i : lib.compilerCommands)
        publicNames.insert(lib.commands.at(i).toCaseFolded());
    int next = 0;
    for (const auto &unit : source.units) {
        if (unit.head.directive == "类")
            continue;
        for (const auto &method : unit.methods) {
            const auto &head = method.head;
            if (!head.fields.value(2).contains("公开"))
                continue;
            auto name = method.name();
            if (name.isEmpty() || names.contains(name.toCaseFolded()))
                head.error("重复或空白的公开支持库命令 " + name);
            names.insert(name.toCaseFolded());
            int i = ordinals.value(name).toInt(-1);
            if (i < 0) {
                while (reserved.contains(next))
                    ++next;
                i = next++;
            }
            if (i >= 65536)
                head.error("支持库命令数量过多");
            while (lib.commands.size() <= i) {
                lib.commands << Str{};
                lib.help << Str{};
                lib.group << 0;
            }
            lib.sourceCommands[name] = i;
            const auto mapped = methods.contains(name);
            auto exposed = mapped ? methods.take(name).toString() : name;
            if (exposed.isEmpty() || publicNames.contains(exposed.toCaseFolded()))
                head.error("公开命令名称重复或空白 " + exposed);
            publicNames.insert(exposed.toCaseFolded());
            int skip = 0, owner = 0;
            if (mapped) {
                const auto path = exposed.split('.');
                owner = lib.types.indexOf(path.value(0)) + 1;
                if (path.size() != 2 || path.at(1).isEmpty() || !receivers.contains(owner))
                    head.error("成员命令应指定有效对象类型和方法名 " + exposed);
                if (method.params.isEmpty() || method.params.first().fields.value(1) != receivers[owner] ||
                    !method.params.first().fields.value(2).isEmpty())
                    head.error("成员命令需要首个参数为 " + receivers[owner] + " 的实例 " + exposed);
                skip = 1;
                lib.sourceOwners[i] = owner;
                lib.members[owner].append(i);
                if (sharedMethods.contains(name)) {
                    const auto more = readList(sharedMethods, name);
                    sharedMethods.remove(name);
                    auto family = platform.objectFamilies.value(receivers.value(owner));
                    if (family.isEmpty() || more.isEmpty())
                        head.error("共享成员命令需要兼容的平台类型 " + name);
                    for (const auto &alias : more) {
                        int index = lib.types.indexOf(alias) + 1;
                        auto key = (alias + "." + path.at(1)).toCaseFolded();
                        if (!receivers.contains(index) ||
                            platform.objectFamilies.value(receivers.value(index)) != family ||
                            publicNames.contains(key))
                            head.error("共享成员命令所属类型不兼容或命令重复 " + key);
                        publicNames.insert(key);
                        lib.members[index].append(i);
                    }
                }
            }
            lib.commands[i] = mapped ? exposed.section('.', 1) : exposed;
            const bool hidden = hiddenMethods.removeAll(name) > 0;
            if (hidden && !mapped)
                head.error("隐藏成员命令必须对应一个成员方法 " + name);
            lib.group[i] = hidden ? 0 : mapped ? -1 : 1;
            lib.help[i] = head.fields.value(3);
            if (extensions.removeAll(name))
                lib.extensionCommands.insert(exposed.toCaseFolded());
            Library::Signature sig;
            sig.abi.emplace();
            if (hidden)
                sig.abi->flags |= 4; // Preserve SDK-only methods for legacy calls.
            sig.abi->result = publicType(lib, receivers, head, true);
            sig.result = head.fields.value(1);
            if (sig.result.endsWith("[]"))
                sig.abi->flags |= 64;
            if (receivers.contains(int(sig.abi->result)))
                sig.result =
                    lib.types.value(int(sig.abi->result) - 1) + ((sig.abi->flags & 64) ? "[]" : "");
            auto initial = defaults.value(name).toObject();
            // Some SDK labels start with digits, and hidden copy constructors
            // may have an unnamed argument. Keep valid names in the source.
            auto params = labels.value(name).toObject();
            for (auto it = params.begin(); it != params.end(); ++it) {
                bool valid = false;
                int n = it.key().toInt(&valid);
                auto label = it->toString();
                if (!valid || n < 0 || n >= method.params.size() - skip || it.key() != Str::number(n) ||
                    !it->isString() || (!hidden && label.isEmpty()) ||
                    (!label.isEmpty() &&
                     !QRegularExpression("^[^,，\\s\\[\\]]+(?:\\([^,，\\[\\]\\r\\n]+\\))?$")
                          .match(label)
                          .hasMatch()))
                    head.error("参数名或下标无效 " + it.key());
            }
            auto slotsFor = [&](const Json &rules, const Str &kind) {
                const auto row = rules.value(name);
                auto indices = row.toArray();
                if (rules.contains(name) && !row.isArray())
                    head.error(kind + " 应为参数下标数组");
                for (auto value : indices) {
                    int n = value.toInt(-1);
                    if (n < 0 || n >= method.params.size() - skip)
                        head.error(kind + " 参数下标越界");
                }
                return indices;
            };
            auto wrapped = slotsFor(flexible, "值或数组");
            auto implicit = slotsFor(implicitRefs, "隐式参考");
            auto callbacks = slotsFor(intCallbacks, "整数回调");
            auto entries = slotsFor(threadEntries, "线程入口");
            if (threadEntries.contains(name) && entries.size() != 1)
                head.error("每个线程启动命令只能指定一个线程入口");
            threadEntries.remove(name);
            auto choices = slotsFor(selectors, "名称或索引");
            auto sources = slotsFor(blobs, "文本或字节集");
            blobs.remove(name);
            const auto rule = acceptedObjects.take(acceptedObjects.contains(name) ? name : exposed);
            auto objectArgs = rule.toObject();
            if (!rule.isUndefined() && (objectArgs.isEmpty() || !rule.isObject()))
                head.error("通用对象需要参数下标及允许的类型列表");
            sig.english = aliases.value(name).toString();
            sig.variadic = variadic.removeAll(name) > 0;
            if (sig.variadic)
                sig.abi->flags |= 32;
            for (int n = 0; n < method.params.size() - skip; ++n) {
                const auto &param = method.params[n + skip];
                auto options = param.fields.value(2);
                Id flags = (options.contains("参考") ? 4 : 0) | (options.contains("可空") ? 2 : 0) |
                           (options.contains("数组") ? 32 : 0);
                auto t = publicType(lib, receivers, param, false);
                if (wrapped.contains(n)) {
                    if (!(flags & 32))
                        param.error("值或数组下标应对应一个数组参数");
                    flags |= 64;
                }
                if (t == 0x1000a && (flags & ~catalog::optional))
                    param.error("反馈标签需要标签值参数");
                if (t == 0x80000006 && (flags & ~catalog::optional))
                    param.error("子程序回调需要值参数");
                if (callbacks.contains(n)) {
                    if (t != 0x80000006)
                        param.error("整数回调需要子程序指针参数");
                    flags |= catalog::integerCallback;
                }
                if (entries.contains(n)) {
                    if (t != 0x80000006 || flags)
                        param.error("线程入口需要独立的必选子程序指针值参数");
                    flags |= catalog::integerCallback | catalog::threadEntry;
                }
                if (sources.contains(n)) {
                    if (t != 0x80000000 || (flags & ~catalog::optional))
                        param.error("文本或字节集需要通用型值参数");
                    flags |= catalog::textOrBinary;
                }
                if (choices.contains(n)) {
                    if (t != catalog::string || (flags & ~catalog::optional))
                        param.error("名称或索引需要文本型值参数");
                    t = 0x80000000;
                    flags |= catalog::sourceSelector;
                }
                Library::Signature::Parameter arg{t, flags};
                auto candidates = objectArgs.take(Str::number(n));
                if (!candidates.isUndefined()) {
                    const auto family = platform.objectFamilies.value(receivers.value(int(t)));
                    if (family.isEmpty() || (flags & ~catalog::optional) || candidates.toArray().isEmpty())
                        param.error("通用对象需要兼容的平台对象值参数及非空类型列表");
                    for (auto value : candidates.toArray()) {
                        int type = lib.types.indexOf(value.toString()) + 1;
                        if (!receivers.contains(type) ||
                            platform.objectFamilies.value(receivers.value(type)) != family ||
                            arg.acceptedObjects.contains(Id(type)))
                            param.error("通用对象类型重复或不兼容 " + value.toString());
                        arg.acceptedObjects << Id(type);
                    }
                    if (!arg.acceptedObjects.contains(t))
                        param.error("通用对象需要包含声明的类型");
                    arg.flags |= catalog::objectArgument;
                }
                sig.abi->parameters.append(arg);
                Str text = params.value(Str::number(n)).toString(param.name()) + " " +
                           (t == 0x80000000 || !arg.acceptedObjects.isEmpty() ? Str("通用型")
                            : t == 0x10004                                    ? Str("字体")
                            : t == 0x1000a                                    ? Str("标签")
                            : t < 65536                                       ? lib.types.value(int(t) - 1)
                                                                              : basicType(t));
                if (implicit.contains(n) && !(flags & 4))
                    param.error("隐式参考需要声明参考参数");
                if ((flags & 4) && !(flags & 64) && !implicit.contains(n))
                    text += " 参考";
                if ((flags & 32) && !(flags & 64) &&
                    !(sig.variadic && n == method.params.size() - skip - 1))
                    text += " 数组";
                if (flags & 2)
                    text = "[" + text + "]";
                sig.args.append(text);
            }
            if (!entries.isEmpty()) {
                const auto &args = sig.abi->parameters;
                const int data = entries.first().toInt() + 1;
                if (data >= args.size() || args.at(data).type != catalog::integer ||
                    args.at(data).flags != catalog::optional)
                    head.error("线程入口后必须紧跟一个可空整数型值参数");
            }
            if (!objectArgs.isEmpty())
                head.error("通用对象参数下标无效 " + objectArgs.keys().join("、"));
            for (auto it = initial.begin(); it != initial.end(); ++it) {
                bool ok = false;
                int n = it.key().toInt(&ok);
                if (!ok || n < 0 || n >= sig.args.size() || !(sig.abi->parameters.at(n).flags & 2) ||
                    !(it->isBool() || it->isDouble() || it->isString()))
                    head.error("默认值的下标须对应可空参数 " + it.key());
                sig.defaults[n] = it.value();
            }
            if (sig.variadic) {
                if (sig.abi->parameters.isEmpty())
                    head.error("可变参数命令应以非参考数组参数结尾");
                const auto &last = sig.abi->parameters.last();
                auto shape = last.flags & ~Id(2);
                const bool flatten =
                    (last.type == 0x80000000 || last.type == catalog::string) && shape == (32 | 64);
                if (shape != 32 && !flatten)
                    head.error(
                        "可变参数命令应以非参考数组参数结尾，值或数组只适用于通用型和文本型可变参数");
            }
            lib.signatures.insert(i, sig);
            // Include the public type signature to turn a stale or incompatible
            // CMake archive into a link error instead of an unsafe ABI mismatch.
            Str suffix = abiType(sig.abi->result) + Str::number(sig.abi->flags, 16);
            if (owner)
                suffix += "_self" + Str::fromLatin1(receivers[owner].toUtf8().toHex());
            for (auto &arg : sig.abi->parameters) {
                suffix += "_" + abiType(arg.type) + Str::number(arg.flags, 16);
                for (auto accepted : arg.acceptedObjects)
                    suffix += "a" + abiType(accepted);
            }
            lib.nativeSymbols[i] = supportPrefix(lib.name) +
                                   Str::fromLatin1(name.toCaseFolded().toUtf8().toHex()) + "_" + suffix;
            lib.implementations[i] = {QDir(p.root).absoluteFilePath(head.file), head.number,
                                      lib.help.value(i)};
        }
    }
    // Keep unimplemented SDK slots for import and help without inventing
    // a callable symbol, body or ABI. Only actual uses restrict compilation.
    QSet<Str> hiddenNames;
    for (const auto &value : unavailable) {
        const auto item = value.toObject();
        const int i = item["编号"].toInt(), owner = item["所属类型"].toInt();
        auto name = item["名称"].toString().trimmed(), reason = item["说明"].toString().trimmed();
        require(!item.contains("所属类型") ||
                    (item["所属类型"].isDouble() && owner > 0 &&
                     (receivers.contains(owner) || lib.nativeRecords.contains(owner) ||
                      lib.unavailableTypes.contains(owner))),
                "不可用命令所属类型无效 " + name);
        auto qualified = owner ? lib.types[owner - 1] + "." + name : name;
        require(!item.contains("隐藏") || item["隐藏"].isBool(), "隐藏标记必须为逻辑值 " + name);
        const bool hidden = item["隐藏"].toBool();
        const auto key = qualified.toCaseFolded();
        // Some SDKs name both their implicit constructor and a public method
        // 创建. Only an existing public method of this exact type may share
        // the name. The hidden slot retains its number and original prototype.
        bool lifecycle = false;
        if (hidden && owner && publicNames.contains(key) && !item.contains("共享类型")) {
            for (int ordinal : lib.members.value(owner))
                if (lib.group.value(ordinal) < 0 && lib.nativeSymbols.contains(ordinal) &&
                    lib.commands.value(ordinal) == name) {
                    lifecycle = true;
                    break;
                }
        }
        require(!name.isEmpty() && !name.contains('.') && !hiddenNames.contains(key) &&
                    (lifecycle || !publicNames.contains(key)),
                "不可用命令名称无效或重复 " + qualified);
        require(!reason.isEmpty(), "不可用命令缺少说明 " + qualified);
        if (hidden)
            hiddenNames.insert(key);
        publicNames.insert(key);
        while (lib.commands.size() <= i) {
            lib.commands << Str{};
            lib.help << Str{};
            lib.group << 0;
        }
        lib.commands[i] = name;
        lib.group[i] = hidden ? 0 : owner ? -1 : 1;
        lib.help[i] = reason;
        // Unsupported operations are looked up by name, so a lifecycle slot
        // must not make the public method with the same name unavailable.
        if (!lifecycle)
            lib.unavailableCommands[i] = reason;
        if (owner) {
            auto &members = lib.members[owner];
            auto pos = members.size();
            if (hidden)
                while (pos > 0 && members[pos - 1] > i)
                    --pos;
            members.insert(pos, i);
        }
        require(!item.contains("共享类型") || (owner && item["共享类型"].isArray()),
                "共享类型需要成员命令和类型编号数组 " + name);
        for (const auto &entry : item["共享类型"].toArray()) {
            const int other = entry.toInt();
            const auto type = lib.types.value(other - 1);
            const auto otherName = (type + "." + name).toCaseFolded();
            require(other > 0 && !type.isEmpty() && !lib.enums.contains(other) &&
                        !publicNames.contains(otherName),
                    "不可用命令共享类型无效或成员重名 " + name);
            publicNames.insert(otherName);
            lib.members[other].append(i);
        }
        auto &sig = lib.signatures[i];
        sig.result = item["返回"].toString();
        sig.english = item["英文名"].toString();
        sig.args = readList(item, "参数");
        // Hidden SDK prototypes can have unnamed arguments. A leading
        // space separates the empty name from the declared type.
        if (hidden) {
            auto args = item["参数"].toArray();
            for (int n = 0; n < args.size(); ++n)
                sig.args[n] = args.at(n).toString();
        }
        sig.variadic = item["可变参数"].toBool();
        require(!item.contains("默认值") || item["默认值"].isObject(),
                "不可用命令的默认值应为参数映射 " + qualified);
        const auto defaults = item["默认值"].toObject();
        for (auto it = defaults.constBegin(); it != defaults.constEnd(); ++it) {
            bool ok = false;
            int n = it.key().toInt(&ok);
            require(ok && n >= 0 && n < sig.args.size() && sig.args.at(n).startsWith('[') &&
                        sig.args.at(n).endsWith(']') && (it->isBool() || it->isDouble() || it->isString()),
                    "默认值的下标须对应可空参数 " + qualified + " " + it.key());
            sig.defaults[n] = it.value();
        }
    }
    QSet<int> sparseOwners;
    for (const auto &value : holes) {
        const auto entry = value.toObject();
        const int start = entry["起始编号"].toInt(), count = entry["数量"].toInt();
        const int owner = entry["所属类型"].toInt();
        const auto label = entry["名称"].toString("???").trimmed();
        const bool named = label != "???";
        require(!label.isEmpty() && !label.contains('.') &&
                    (!entry.contains("名称") || entry["名称"].isString()) &&
                    (named || (!entry.contains("英文名") && !entry.contains("返回"))) &&
                    (!entry.contains("共享类型") || (owner && entry["共享类型"].isArray())),
                "保留命令区间的名称、原型或共享类型无效");
        QVector<int> owners;
        auto reserveOwner = [&](int id) {
            require((receivers.contains(id) || lib.nativeRecords.contains(id) ||
                     lib.unavailableTypes.contains(id)) &&
                        !owners.contains(id),
                    "保留命令区间所属类型不存在或重复 " + Str::number(id));
            owners << id;
            sparseOwners.insert(id);
        };
        if (owner)
            reserveOwner(owner);
        for (auto other : entry["共享类型"].toArray())
            reserveOwner(other.toInt());
        // Some SDKs give every reserved slot the same hidden prototype.
        // Keep it for round trips, without exposing a callable command.
        if (named) {
            auto checkName = [&](const Str &prefix) {
                require(!publicNames.contains((prefix + label).toCaseFolded()),
                        "保留命令区间与已有命令重名 " + label);
            };
            if (!owner)
                checkName({});
            for (int id : owners)
                checkName(lib.types.at(id - 1) + ".");
        }
        while (lib.commands.size() < start + count) {
            lib.commands << Str{};
            lib.help << Str{};
            lib.group << 0;
        }
        for (int i = start; i < start + count; ++i) {
            lib.commands[i] = label;
            if (named) {
                auto &sig = lib.signatures[i];
                sig.english = entry["英文名"].toString();
                sig.result = entry["返回"].toString();
                lib.unavailableCommands[i] = "原版预留命令";
            }
            for (int id : owners)
                lib.members[id].append(i);
        }
    }
    // Default sparse tables to ordinal order, including any disabled methods.
    for (int owner : sparseOwners) {
        auto &members = lib.members[owner];
        std::sort(members.begin(), members.end());
    }
    // SDK method order need not follow ordinal or source file order. Only
    // allow a permutation of the already registered methods of this type.
    require(!p.index.contains("成员命令顺序") || p.index["成员命令顺序"].isObject(),
            "成员命令顺序应按类型名称指定命令编号数组");
    const auto orders = p.index["成员命令顺序"].toObject();
    for (auto it = orders.constBegin(); it != orders.constEnd(); ++it) {
        const int owner = lib.types.indexOf(it.key()) + 1;
        require(lib.members.contains(owner) && it->isArray(), "成员命令顺序的类型或列表无效 " + it.key());
        const auto &members = lib.members[owner];
        QSet<int> remaining(members.cbegin(), members.cend());
        QVector<int> order;
        for (auto id : it->toArray()) {
            require(remaining.remove(id.toInt(-1)), "成员命令顺序中有重复或不属于该类型的编号 " + it.key());
            order << id.toInt();
        }
        require(remaining.isEmpty(), "成员命令顺序缺少已声明的方法 " + it.key());
        lib.members[owner] = order;
    }
    for (auto &line : source.declarations) {
        if (line.directive != "常量" || !line.fields.value(2).contains("公开"))
            continue;
        if (lib.constants.contains(line.name(), Qt::CaseInsensitive))
            line.error("公开常量重名 " + line.name());
        if (constantAliases.contains(line.name()))
            lib.constantEnglish[lib.constants.size()] = constantAliases.value(line.name()).toString();
        lib.constants << line.name();
        lib.constantValues[line.name()] = literalConstant(line);
        lib.constantDefinitions[line.name()] = {QDir(p.root).absoluteFilePath(line.file), line.number};
    }
    // The author declares availability against stable source names, before
    // methods are exposed as Type.Method or mapped to legacy ordinals.
    for (auto key : {Str("命令平台"), Str("常量平台")}) {
        if (!p.index.contains(key))
            continue;
        require(p.index[key].isObject(), key + " 必须是名称和支持平台的映射");
        const auto rules = p.index[key].toObject();
        auto &targets = key == "命令平台" ? lib.commandPlatforms : lib.constantPlatforms;
        for (auto it = rules.constBegin(); it != rules.constEnd(); ++it) {
            int ordinal = key == "命令平台" ? lib.sourceCommands.value(it.key(), -1)
                                            : lib.constants.indexOf(it.key());
            require(ordinal >= 0, key + " 找不到公开声明 " + it.key());
            try {
                targets[ordinal] = libraryTargets(Json{{"平台", it.value()}});
            } catch (const Error &err) {
                fail(key + " " + it.key() + "  " + err.message);
            }
        }
    }
    for (auto it = implicitRefs.constBegin(); it != implicitRefs.constEnd(); ++it)
        require(lib.sourceCommands.contains(it.key()), "隐式参考找不到公开命令 " + it.key());
    commandCategories(lib, p.index["命令分类"]);
    require(blobs.isEmpty(), "文本或字节集找不到公开命令 " + blobs.keys().join("、"));
    require(threadEntries.isEmpty(), "线程入口找不到公开命令 " + threadEntries.keys().join("、"));
    require(acceptedObjects.isEmpty(), "通用对象找不到公开命令 " + acceptedObjects.keys().join("、"));
    require(sharedMethods.isEmpty(), "共享成员命令找不到原方法 " + sharedMethods.keys().join("、"));
    require(methods.isEmpty(), "找不到成员命令 " + methods.keys().join("、"));
    require(hiddenMethods.isEmpty(), "找不到隐藏成员命令 " + hiddenMethods.join("、"));
    require(variadic.isEmpty() && extensions.isEmpty(),
            "找不到公开命令 " + (variadic + extensions).join("、"));
    require(!names.isEmpty() || !lib.constants.isEmpty(), "支持库没有公开命令或常量 " + lib.name);
    return lib;
}

static QStringList bundledPaths(const Str &name) {
    const auto relative = "/" + name + "/" + name + ".eproj";
    return {QCoreApplication::applicationDirPath() + "/support" + relative,
            Str(ECC_SUPPORT_ROOT) + relative};
}

Library sourceInterface(const Project &p, const Str &entry) {
    // Direct inspection of a packaged .eproj must show the same controls as
    // importing its SDK. A copy elsewhere remains a standalone source library.
    const auto name = p.index.value("名称").toString();
    if (!entry.isEmpty() && Str(ECC_SUPPORT_NAMES).split(',').contains(name)) {
        const QFileInfo file(entry);
        for (const auto &path : bundledPaths(name))
            if (file == QFileInfo(path))
                return buildSourceInterface(p, entry, catalog::bundledCompanion(name));
    }
    return buildSourceInterface(p, entry, {});
}

Library loadSupport(const Str &entry, const MacroTarget &target) {
    auto file = QFileInfo(entry);
    require(file.isFile() && entry.endsWith(".eproj", Qt::CaseInsensitive),
            "找不到源码支持库工程 " + entry);
    const auto path = file.canonicalFilePath();
    return sourceInterface(preprocess(Project::read(path), target), path);
}

QStringList sourceProjects(const Project &p, bool transitive) {
    QStringList result;
    QSet<Str> pending, done;
    QMap<Str, Str> names;
    std::function<void(const Project &)> visit = [&](const Project &parent) {
        for (const auto &project : readList(parent.index, "源码支持库")) {
            auto file = QFileInfo(QDir(parent.root), project);
            require(file.isFile() && project.endsWith(".eproj", Qt::CaseInsensitive),
                    "找不到源码支持库 " + file.absoluteFilePath());
            auto path = file.canonicalFilePath();
            if (done.contains(path))
                continue;
            require(pending.size() < 32 && done.size() < 512 && !pending.contains(path),
                    "源码支持库循环引用或嵌套过深 " + path);
            auto child = Project::read(path);
            require(isSupport(child), "需要支持库工程 " + path);
            auto name = child.index["名称"].toString().toCaseFolded();
            require(!names.contains(name) || names[name] == path, "存在同名的源码支持库 " + name);
            names[name] = path;
            pending.insert(path);
            if (transitive)
                visit(child);
            pending.remove(path);
            done.insert(path);
            result << path;
        }
    };
    visit(p);
    return result;
}
void addSupport(Project &p, const Str &path) {
    auto file = QFileInfo(path).canonicalFilePath();
    loadSupport(file, MacroTarget::host());
    for (const auto &existing : sourceProjects(p))
        if (existing == file)
            return;
    auto references = p.index.value("源码支持库").toArray();
    references.append(p.root.isEmpty() ? file : QDir(p.root).relativeFilePath(file));
    auto candidate = p;
    candidate.index["源码支持库"] = references;
    sourceProjects(candidate, true);
    p.index["源码支持库"] = references;
}

void addBundledSupport(QVector<Library> &ports) {
    // Resolve only the source projects packaged by this build, never an
    // arbitrary project or .fne in the working directory.
    for (const auto &name : Str(ECC_SUPPORT_NAMES).split(',', Qt::SkipEmptyParts)) {
        Str path;
        for (const auto &file : bundledPaths(name)) {
            path = QFileInfo(file).canonicalFilePath();
            if (!path.isEmpty())
                break;
        }
        if (path.isEmpty())
            continue;
        const auto project = preprocess(Project::read(path), MacroTarget::host());
        auto lib = buildSourceInterface(project, path, catalog::bundledCompanion(name));
        require(lib.name == name, "内置支持库名称不匹配 " + path);
        // Only bundled projects can register additional SDK identities.
        // Keep their GUIDs and versions distinct for lossless legacy export,
        // while sharing the one compiled object and read-only source tree.
        auto add = [&](const Library &item) {
            // Some unrelated original SDKs (MySQL and xplib) share a GUID.
            for (const auto &existing : ports)
                require(existing.name.compare(item.name, Qt::CaseInsensitive),
                        "内置支持库名称重复 " + item.name);
            ports.append(item);
        };
        add(lib);
        const auto others = project.index.value("兼容支持库");
        require(others.isUndefined() || others.isArray(), "兼容支持库必须是数组 " + path);
        for (auto entry : others.toArray()) {
            auto other = lib;
            other.sourceModule = lib.name;
            supportIdentity(other, entry.toObject());
            if (project.index.contains("命令分类"))
                other.categories = lib.categories;
            add(other);
        }
    }
}
} // namespace e
