#pragma once
#include "project.hpp"
#include <initializer_list>

namespace e::catalog {
constexpr Id integer = 0x80000301, boolean = 0x80000002, date = 0x80000003, string = 0x80000004,
             binary = 0x80000005;
constexpr Id optional = 2, ref = 4;
// Qualified type IDs from the core library, independent of a port's own
// one-based list of component types.
constexpr Id coreObject = 0x10030, coreVariant = 0x10031;
// Native-only calling conventions. These flags never come from a project.
constexpr Id tagged = 0x10000, textOrBinary = 0x20000, presence = 0x40000;
constexpr Id integerCallback = 0x80000, objectArgument = 0x100000;
constexpr Id writeback = 0x200000, omittedOnly = 0x400000;
constexpr Id scanFilter = 0x800000, scanValue = 0x1000000;
constexpr Id recordArgument = 0x2000000;
// Some SDK selectors are exposed as 通用型 but the source declaration
// deliberately accepts a normalized string. Keep the two ABIs distinct.
constexpr Id sourceSelector = 0x4000000;
// Pass a managed 通用型 (or its slot for reference parameters), retaining
// the original scalar type across the .ecc / platform boundary.
constexpr Id boxed = 0x8000000;
// The caller adapts a checked zero/one-argument procedure to void(i32).
constexpr Id threadEntry = 0x10000000;
// A window event can forward a procedure variable. The compiler resolves
// it against the exact one- or two-integer signature in the current image.
constexpr Id windowEvent = 0x20000000;
// A typed local worker descriptor, never a numeric entry point.
constexpr Id workerEntry = 0x40000000;
struct Parameter {
    const char *name;
    Id type;
    Id flags = 0;
    int initial = 0;
};
struct Catalog : Library {
    Catalog(Str name, Str guid, Str caption, int major, int minor, int count) {
        this->name = name;
        this->guid = guid;
        this->caption = caption;
        this->major = major;
        this->minor = minor;
        categories << caption;
        group.resize(count);
        for (int i = 0; i < count; ++i) {
            commands << Str{};
            help << Str{};
        }
    }
    // Type IDs are one-based. Some SDK objects keep unnamed property slots
    // so serialized property indices stay stable across architectures.
    Id object(const char *name, const char *factory, int hidden = 0) {
        require(!types.contains(name, Qt::CaseInsensitive), this->name + " 平台对象重复 " + name);
        types << name;
        const Id id = types.size();
        nativeTypes[id] = factory;
        for (int i = 0; i < hidden; ++i) {
            props[id] << Str{};
            propTypes[id] << Str{};
        }
        return id;
    }
    void command(int ordinal, const char *name, const char *symbol, Id result,
                 std::initializer_list<Parameter> args = {}, const char *description = "") {
        require(ordinal >= 0 && ordinal < commands.size(),
                this->name + " 命令编号越界 " + Str::number(ordinal));
        if (this->name == "ePlatform" && !commands.at(ordinal).isEmpty())
            fail("平台命令编号 " + Str::number(ordinal) + " 重复，已有 " + commands.at(ordinal) +
                 "，无法注册 " + name);
        Signature sig;
        sig.abi.emplace();
        sig.abi->result = result;
        auto typeName = [&](Id id) {
            if (id && id <= Id(types.size()))
                return types.value(int(id) - 1);
            if (id == 0x80000000)
                return Str("通用型");
            if (id == 0x80000008)
                return Str("语句");
            if (id == 0x10004)
                return Str("字体");
            if (id == coreObject)
                return Str("对象");
            if (id == coreVariant)
                return Str("变体型");
            return basicType(id);
        };
        sig.result = typeName(result);
        for (const auto &arg : args) {
            auto value = Str(arg.name) + " " + typeName(arg.type);
            if (arg.flags & ref)
                value += " 参考";
            if (arg.flags & 32)
                value += " 数组";
            if (arg.flags & 3)
                value = "[" + value + "]";
            if (arg.flags & 1)
                sig.defaults[sig.args.size()] =
                    arg.type == boolean ? QJsonValue(bool(arg.initial)) : QJsonValue(arg.initial);
            sig.args << value;
            sig.abi->parameters.append({arg.type, arg.flags, arg.initial});
        }
        group[ordinal] = 1;
        commands[ordinal] = name;
        signatures[ordinal] = sig;
        help[ordinal] = description;
        if (symbol)
            nativeSymbols[ordinal] = symbol;
    }
    void method(int owner, int ordinal, const char *name, const char *symbol, Id result,
                std::initializer_list<Parameter> args = {}, bool array = false,
                const char *description = "") {
        command(ordinal, name, symbol, result, args, description);
        group[ordinal] = -1;
        members[owner].append(ordinal);
        if (array) {
            auto &sig = signatures[ordinal];
            sig.abi->flags |= 64;
            sig.result += "[]";
        }
    }
};
Library bundledCompanion(const Str &name);
void addCalendarPlatform(Catalog &c);
void addImageGroupPlatform(Catalog &c);
void addXmlPlatform(Catalog &c);
void addSqlitePlatform(Catalog &c);
void addEdbPlatform(Catalog &c);
void addIpcPlatform(Catalog &c);
void addThreadsPlatform(Catalog &c);
void addMysqlPlatform(Catalog &c);
void addStructuresPlatform(Catalog &c);
void addCalculationPlatform(Catalog &c);
void addCommobjPlatform(Catalog &c);
void addBitmapPlatform(Catalog &c);
void addZipPlatform(Catalog &c);
void addConsolePlatform(Catalog &c);
void addImageConvertPlatform(Catalog &c);
Library platformLibrary();
Library gridLibrary();
Library chartLibrary();
Library logoLibrary();
Library iext6Library();
Library iext5Library();
Library figureWidgets();
void addFigurePlatform(Catalog &c);
Library codeeditLibrary();
Library vectorframeWidgets();
void addVectorFramePlatform(Catalog &c);
Library htmlviewLibrary();
Library vclbaseLibrary();
Library wedbLibrary();
Library jediLibrary();
Library captureLibrary();
Library extmenuLibrary();
Library oaWidgets();
void addOaPlatform(Catalog &c);
Library scriptLibrary();
} // namespace e::catalog
