#include "builtins.hpp"
#include <array>

namespace e::ir {
V Generator::builtin(const Expr &call, bool expectBinary) {
    Str name = call.text;
    static const auto known = [] {
        Library lib;
        coreSymbols(lib);
        return lib.commands;
    }();
    auto args = call.args.mid(1);
    const auto &receiver = call.args[0];
    bool qualifiedCore =
        receiver.kind == Expr::Name && key(receiver.text) == "krnln" && !lookup(receiver.text).addr;
    if (!receiver.empty() && !qualifiedCore)
        return command(call);
    if (qualifiedCore || name.startsWith("_命令_0_")) {
        if (qualifiedCore) {
            if (!known.contains(name))
                return command(call);
        } else {
            bool ok = false;
            auto index = name.section('_', -1).toUInt(&ok, 16);
            require(ok && index < Id(known.size()) && commandPlaceholder(0, index) == name,
                    "未知的核心命令 " + name);
            name = known[int(index)];
        }
    } else {
        if (auto f = function(name))
            return invoke(*f, args);
        if (auto it = imports.constFind(key(name)); it != imports.cend())
            return invokeExternal(it.value(), args);
    }
    if (auto it = nativeCommands.constFind(key(name));
        it != nativeCommands.cend() && it->lib.compare("spec", Qt::CaseInsensitive) == 0)
        return invokeNative(*it, args);
    static const QSet<Str> implicitWindow{
        "销毁",     "取窗口句柄", "获取焦点",     "可有焦点", "取用户区宽度", "取用户区高度", "禁止重画",
        "允许重画", "重画",       "部分重画",     "取消重画", "刷新显示",     "移动",         "调整层次",
        "弹出菜单", "置托盘图标", "弹出托盘菜单", "激活",     "置外形图片",   "取标记组件"};
    if (proc && implicitWindow.contains(name) && windows.values().contains(proc->unit)) {
        auto member = call;
        member.args[0].kind = Expr::Name;
        member.args[0].text = "本窗口";
        return command(member);
    }
    if (auto value = BuiltinCall(*this, name, args, expectBinary).lower())
        return *value;
    static const QStringList commands{"如果",       "如果真",     "判断",       "判断循环首", "判断循环尾",
                                      "循环判断首", "循环判断尾", "计次循环首", "计次循环尾", "变量循环首",
                                      "变量循环尾", "到循环尾",   "跳出循环",   "返回",       "结束",
                                      "相乘",       "相除",       "整除",       "求余数",     "相加",
                                      "相减",       "负"};
    int id = commands.indexOf(name);
    if (id >= 15)
        return operation(operatorName(id), args);
    if (auto it = nativeCommands.constFind(key(name)); it != nativeCommands.cend())
        return invokeNative(*it, args);
    if (unported.contains(key(name)))
        fail("支持库 " + unported[key(name)] + " 的命令 " + name +
             " 缺少原生实现，不能直接调用原版 x86 FNE");
    if (known.contains(name))
        fail("核心库命令 " + name + " 不支持此调用方式，请检查所属组件或原生实现");
    fail("找不到命令或子程序 " + name + "，请检查名称以及模块和支持库引用");
}

void BuiltinCall::arity(int minimum, int maximum) const {
    require(args.size() >= minimum && args.size() <= maximum, name + " 参数数量不正确");
}
bool BuiltinCall::exists(int index) const {
    return index >= 0 && index < args.size() && !args[index].empty();
}
V BuiltinCall::arg(int index) const {
    require(exists(index), name + " 缺少第 " + Str::number(index + 1) + " 个参数");
    return ir.expr(args[index]);
}
Value *BuiltinCall::intArg(int index, int fallback) const {
    return exists(index) ? ir.convert(arg(index), Int).v : ir.integer(fallback).v;
}
Value *BuiltinCall::textArg(int index) const {
    return exists(index) ? ir.toText(arg(index)).v : ir.zero(Text);
}
Value *BuiltinCall::realArg(int index) const {
    return ir.convert(arg(index), Real).v;
}
Value *BuiltinCall::binaryArg(int index) const {
    return exists(index) ? ir.binaryLiteral(args[index]).v : ir.zero(Binary);
}
Str BuiltinCall::constantText(int index) const {
    QSet<Str> seen;
    auto value = args.value(index);
    while (value.kind == Expr::Constant) {
        auto id = key(value.text);
        require(!seen.contains(id), "常量循环引用 " + value.text);
        seen.insert(id);
        if (!ir.constants.contains(id)) {
            auto data = ir.exactConstants.value(value.text, ir.libraryConstants.value(id));
            if (data.isString())
                return data.toString();
            break;
        }
        value = ir.constants.value(id);
    }
    require(value.kind == Expr::String && !ir.project.paths("资源").contains(value.text),
            name + " 需要文本常量");
    return value.text;
}

std::optional<V> BuiltinCall::lower() const {
    static constexpr std::array handlers{
        &BuiltinCall::lowerCompatibility, &BuiltinCall::lowerWindows,    &BuiltinCall::lowerSelection,
        &BuiltinCall::lowerAddresses,     &BuiltinCall::lowerPhonetics,  &BuiltinCall::lowerMedia,
        &BuiltinCall::lowerEnvironment,   &BuiltinCall::lowerFiles,      &BuiltinCall::lowerSettings,
        &BuiltinCall::lowerStreams,       &BuiltinCall::lowerPictures,   &BuiltinCall::lowerInteraction,
        &BuiltinCall::lowerBits,          &BuiltinCall::lowerAssignment, &BuiltinCall::lowerNumbers,
        &BuiltinCall::lowerBinary,        &BuiltinCall::lowerStrings,    &BuiltinCall::lowerFormatting,
        &BuiltinCall::lowerDates,         &BuiltinCall::lowerSearch,     &BuiltinCall::lowerArrays};
    for (auto handler : handlers)
        if (auto value = (this->*handler)())
            return value;
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerCompatibility() const {
    if (name == "置入代码")
        fail(
            "置入代码依赖原版编译器的调用约定，不能直接用于 LLVM。请在 __ECC_NATIVE__ 分支提供源码实现，或编译为原版 .ec。");
    if (name == "压缩图片")
        fail("原版核心库已停止支持压缩图片，请使用图片格式转换命令。");
    if (name == "取子程序地址")
        fail("原版核心库不支持取子程序地址。传递回调请使用 &子程序名，参数类型需与回调声明一致。");
    if (name == "载入易包文件" || name == "载入易包数据" || name == "卸载易包" || name == "易包是否被载入")
        fail(name + " 不支持原版 .epk 易包，文件含 x86 机器码，请提供可重新编译的易语言源码");
    if (name == "复制易包常量") {
        arity(1, 1);
        auto value = arg(0);
        if (value.t == Text || value.t == Binary || value.t == Array)
            return ir.managedCall("e_copy", {value.v}, value.t, value.elem);
        require((value.t >= Byte && value.t <= Date) || value.t == Dynamic,
                "复制易包常量需要基本类型或数组");
        return value;
    }
    return std::nullopt;
}
} // namespace e::ir
