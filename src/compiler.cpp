#include "frontend.hpp"
#include "dependencies.hpp"
#include "support.hpp"
#include "libs/catalog.hpp"
#include "preprocessor.hpp"
#include "target_runtime.hpp"
#include <QCoreApplication>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Transforms/Utils/Local.h>
#include <llvm/TargetParser/Host.h>

namespace e::ir {
static const QStringList types{"无返回值", "字节型",       "短整数型",   "整数型",     "长整数型",
                               "小数型",   "双精度小数型", "逻辑型",     "日期时间型", "文本型",
                               "字节集",   "数组",         "子程序指针", "窗口组件",   "通用型"};
T Generator::resolve(const Str &name, bool result) const {
    if (name.isEmpty())
        return result ? Void : Int;
    if (name == "通用型" || name == "_类型_80000000")
        return Dynamic;
    if (name == "字节集型")
        return Binary;
    if (name == "子程序指针" || name == "子程序指针型")
        return Pointer;
    if (userTypes.contains(key(name)))
        return userTypes.value(key(name));
    if (widgetTypes.contains(name))
        return Widget;
    int i = types.indexOf(name);
    require(i > 0 && i < int(Array), "LLVM 暂不支持此类型 " + name);
    return T(i);
}
Str Generator::typeName(T t) const {
    if (nativeObject(t))
        return nativeTypes[t].name;
    return t >= Named ? aggregates[t].name : types.value(t);
}
Type *Generator::type(T t) {
    switch (t) {
        case Void:
            return b.getVoidTy();
        case Bool:
            return b.getInt1Ty();
        case Byte:
            return b.getInt8Ty();
        case Short:
            return b.getInt16Ty();
        case Int:
            return b.getInt32Ty();
        case Long:
            return b.getInt64Ty();
        case Float:
            return b.getFloatTy();
        case Real:
        case Date:
            return b.getDoubleTy();
        default:
            return b.getPtrTy();
    }
}
Constant *Generator::zero(T t) {
    require(t != Void, "无返回值的命令不能作为表达式");
    return Constant::getNullValue(type(t));
}
Value *Generator::str(const Str &s) {
    return b.CreateGlobalString(s.toStdString(), {}, 0, &module);
}
Value *Generator::runtime(const char *name, Type *ret, ArrayRef<Value *> args) {
    SmallVector<Type *, 8> params;
    for (auto arg : args) {
        require(arg != nullptr && !arg->getType()->isVoidTy(), "缺少命令参数");
        params.push_back(arg->getType());
    }
    auto signature = FunctionType::get(ret, params, false);
    if (auto prior = module.getFunction(name))
        require(prior->getFunctionType() == signature, "运行时接口类型不一致 " + Str(name));
    return b.CreateCall(module.getOrInsertFunction(name, signature), args);
}
V Generator::managedCall(const char *name, ArrayRef<Value *> args, T t, T elem) {
    auto v = runtime(name, type(t), args);
    temps.append(v);
    return {t, v, elem};
}
void Generator::cleanup() {
    for (auto it = temps.crbegin(); it != temps.crend(); ++it)
        runtime("e_release", type(Void), {*it});
    temps.clear();
}
void Generator::releaseSlot(Value *address) {
    auto value = b.CreateLoad(b.getPtrTy(), address);
    b.CreateStore(zero(Text), address);
    runtime("e_release", type(Void), {value});
}
void Generator::cleanupLocals() {
    for (auto address : owned)
        releaseSlot(address);
}
Value *Generator::alloc(Type *t, const Str &name) {
    auto &entry = fn->getEntryBlock();
    IRBuilder<> atStart(&entry, entry.begin());
    return atStart.CreateAlloca(t, nullptr, name.toStdString());
}
Value *Generator::indices(const QVector<Value *> &values) {
    auto arrayTy = ArrayType::get(type(Int), values.size());
    auto ptr = alloc(arrayTy, "dims");
    for (int i = 0; i < values.size(); ++i) {
        auto slot = b.CreateInBoundsGEP(arrayTy, ptr, {b.getInt32(0), b.getInt32(i)});
        b.CreateStore(values[i], slot);
    }
    return ptr;
}
void Generator::initArray(const Slot &a) {
    QVector<Value *> dims;
    for (auto d : a.dims)
        dims.append(b.getInt32(d));
    Value *make = zero(Pointer);
    if (a.elem >= Named)
        make = aggregates[a.elem].create;
    else if (nativeObject(a.elem))
        make = nativeTypes[a.elem].create;
    auto v = runtime("e_array", type(Array),
                     {b.getInt32(managed(a.elem)), b.getInt32(dims.size()), indices(dims), make});
    b.CreateStore(v, a.addr);
}
void Generator::initialize(const Slot &a) {
    if (a.t == Array)
        initArray(a);
    else if (nativeObject(a.t) && !a.refField)
        b.CreateStore(b.CreateCall(nativeTypes[a.t].create), a.addr);
    else if (a.t >= Named && !a.refField)
        b.CreateStore(b.CreateCall(aggregates[a.t].create), a.addr);
    else
        b.CreateStore(zero(a.t), a.addr);
}
Slot Generator::shape(const Line &l) {
    Slot a;
    auto f = l.fields;
    if (f.value(0).isEmpty())
        l.error("缺少变量名");
    try {
        a.t = resolve(f.value(1));
    } catch (const Error &x) {
        l.error(x.message);
    }
    if (a.t == Widget)
        a.widget = f.value(1);
    a.refField = l.directive == "成员" && f.value(2).contains("参考");
    if (!f.value(3).isEmpty()) {
        a.elem = a.t;
        a.t = Array;
        auto dimensions = f.value(3);
        if (dimensions.startsWith('"') || dimensions.startsWith("“"))
            dimensions = unquote(dimensions);
        for (auto &part : dimensions.split(',')) {
            bool ok = false;
            int n = part.trimmed().toInt(&ok);
            if (!ok || n < 0)
                l.error("数组维数无效 " + part);
            a.dims << n;
        }
    }
    return a;
}
Slot Generator::slot(const Line &l, bool global, const Str &scope) {
    Slot a = shape(l);
    const auto &f = l.fields;
    auto name = key(scope + f.value(0));
    if (global) {
        if (globals.contains(name))
            l.error("变量重复 " + f.value(0));
        a.addr = new GlobalVariable(module, type(a.t), false, GlobalValue::InternalLinkage, zero(a.t),
                                    name.toStdString());
        globals[name] = a;
        if (managed(a.t))
            managedGlobals.append(a);
    } else {
        if (locals.contains(name))
            l.error("变量重复 " + f.value(0));
        if (f.value(2).contains("静态"))
            a = slot(l, true, proc->unit + "." + proc->method->name() + ".");
        else {
            a.addr = alloc(type(a.t), name);
            if (instanceFactory(a)) {
                // Resolve use order once the constant branches are known.
                b.CreateStore(zero(a.t), a.addr);
                localInstances.insert(a.addr, a);
            } else {
                initialize(a);
                if (managed(a.t))
                    owned.append(a.addr);
            }
        }
        locals[name] = a;
    }
    return a;
}
Slot Generator::lookup(const Str &name) {
    auto k = key(name);
    if (locals.contains(k))
        return used(locals[k]);
    if (proc && proc->owner && aggregates[proc->owner].index.contains(k))
        return field({proc->owner, self}, k);
    if (proc && globals.contains(proc->unit + "." + k))
        return used(globals[proc->unit + "." + k]);
    if (globals.contains(k))
        return used(globals[k]);
    if (proc && proc->owner)
        checkBaseField(proc->owner, name);
    return {};
}
Slot Generator::variable(const Str &name) {
    auto s = lookup(name);
    if (s.addr)
        return s;
    fail("未声明的变量 " + name);
}
Slot Generator::windowField(const Expr &x) {
    if (x.kind != Expr::Member || x.args[0].kind != Expr::Name)
        return {};
    auto owner = key(x.args[0].text);
    auto unit = proc && owner == "本窗口" ? proc->unit : windows.value(owner);
    if (unit.isEmpty() || controls.contains(key(x.format())))
        return {};
    return used(globals.value(unit + "." + key(x.text)));
}
Slot Generator::address(const Expr &x) {
    if (auto a = windowField(x); a.addr)
        return a;
    if (x.kind == Expr::Name)
        return variable(x.text);
    if (x.kind == Expr::Member)
        return field(expr(x.args[0]), x.text);
    if (x.kind == Expr::Index) {
        QVector<const Expr *> path;
        auto root = &x;
        while (root->kind == Expr::Index) {
            path.prepend(&root->args[1]);
            root = &root->args[0];
        }
        auto a = expr(*root);
        if (a.t == Binary) {
            require(path.size() == 1, "字节集只支持一个下标");
            return {Byte,
                    runtime("e_byte_slot", type(Pointer), {a.v, convert(expr(*path.first()), Int).v})};
        }
        require(a.t == Array, "需要数组 " + root->format());
        QVector<Value *> values;
        for (auto idx : path)
            values << convert(expr(*idx), Int).v;
        Slot slot(a.elem, runtime("e_slot", type(Text), {a.v, b.getInt32(values.size()), indices(values)}));
        slot.widget = a.widget;
        return slot;
    }
    fail("表达式不可赋值 " + x.format());
}
V Generator::load(const Slot &a) {
    Value *v = b.CreateLoad(type(a.t), a.addr);
    if (managed(a.t))
        v = managedCall("e_retain", {v}, a.t, a.elem).v;
    V value{a.t, v, a.elem, a.widget};
    if (a.t == Int || a.t == Text || a.t == Binary)
        value.sourceSlot = a.addr;
    return value;
}
void Generator::assign(const Slot &a, V x) {
    auto v = convert(x, a.t);
    if (a.t == Array)
        require(a.elem == x.elem, "数组元素类型不匹配");
    if (!a.refField)
        v = copyValue(v);
    if (managed(a.t))
        runtime("e_store", type(Void), {a.addr, v.v});
    else
        b.CreateStore(v.v, a.addr);
}
void Generator::store(const Expr &dest, V x) {
    if (auto a = windowField(dest); a.addr)
        return assign(a, x);
    if (dest.kind == Expr::Member) {
        auto target = expr(dest.args[0]);
        if (nativeObject(target.t)) {
            nativeProperty(target, dest.text, &x);
            return;
        }
        if (target.t != Widget) {
            assign(field(target, dest.text), x);
            if (target.fontOwner)
                runtime("e_control_set_font", type(Void), {target.fontOwner, target.fontKey, target.v});
            return;
        }
        if (target.widget == "打印机")
            require(
                !QStringList{"当前页号", "已打印份数", "打印区宽度", "打印区高度", "打印被中止"}.contains(
                    dest.text),
                "打印机." + dest.text + " 是只读属性");
        if (dest.text == "字体" || widgetProperty(target.widget, dest.text) == "字体") {
            require(x.t == resolve("字体"), "字体属性需要字体数据");
            runtime("e_control_set_font", type(Void), {target.v, str(dest.text), x.v});
            return;
        }
        if (binaryProperty(target.widget, dest.text)) {
            if (x.t == Dynamic)
                x = convert(x, Binary);
            require(x.t == Binary, dest.text + " 需要字节集");
            runtime("e_put_bytes", type(Void), {target.v, str(dest.text), x.v});
            return;
        }
        auto text = toText(x);
        runtime("e_put", type(Void), {target.v, str(dest.text), text.v});
    } else
        assign(address(dest), x);
}
void Generator::declarations() {
    const auto exports = isSupport(project) ? sourceInterface(project) : Library{};
    importEnums(exports);
    initForms();
    declareTypes();
    declareImports();
    for (auto &line : source.declarations) {
        auto f = line.fields;
        if (line.directive == "全局变量")
            slot(line, true, {});
        else if (line.directive == "常量") {
            auto name = key(f.value(0));
            if (constants.contains(name))
                line.error("常量重复 " + f[0]);
            if (!f.value(1).isEmpty())
                constants[name] = expression(f.value(1));
        } else if (line.directive == "图片" || line.directive == "声音") {
            auto file = unquote(f.value(1));
            if (!project.paths("资源").contains(file))
                line.error("缺少资源 " + file);
            constants[key(f[0])] = {Expr::String, file};
        }
    }
    for (auto &unit : source.units) {
        auto id = key(unit.name());
        auto owner = unit.head.directive == "类" ? userTypes.value(id) : Void;
        if (!owner)
            for (auto &field : unit.fields)
                slot(field, true, id + ".");
        for (auto &m : unit.methods) {
            auto name = id + "." + key(m.name());
            if (m.name().isEmpty() || methods.contains(name))
                m.head.error("子程序名称为空或重复 " + name);
            Proc f;
            f.unit = id;
            f.method = &m;
            f.owner = owner;
            try {
                auto result = m.head.fields.value(1);
                if (result.endsWith("[]")) {
                    result.chop(2);
                    require(!result.isEmpty(), "返回数组需要指定成员类型");
                    f.ret = Array;
                    f.returnElement = resolve(result);
                } else
                    f.ret = resolve(result, true);
            } catch (const Error &x) {
                m.head.error(x.message);
            }
            SmallVector<Type *, 8> argTypes;
            if (owner)
                argTypes.push_back(b.getPtrTy());
            for (auto &l : m.params) {
                auto fields = l.fields;
                auto flags = fields.value(2);
                Parameter param{key(fields[0]), Int, Void, flags.contains("参考"), flags.contains("可空")};
                param.voidCallback = fields.value(1) == "无参回调";
                if (param.voidCallback && (param.ref || flags.contains("数组")))
                    l.error("无参回调只能作为按值传递的参数");
                try {
                    param.t = param.voidCallback ? Pointer : resolve(fields.value(1));
                } catch (const Error &x) {
                    l.error(x.message);
                }
                if (param.t == Widget)
                    param.widget = fields.value(1);
                if (flags.contains("数组")) {
                    param.elem = param.t;
                    param.t = Array;
                }
                param.indirect = param.ref || param.t >= Named || param.t == Array;
                f.params.append(param);
                argTypes.push_back(param.indirect ? b.getPtrTy() : type(param.t));
                if (param.optional)
                    argTypes.push_back(type(Bool));
            }
            auto sig = FunctionType::get(type(f.ret), argTypes, false);
            bool publicMethod = m.head.fields.value(2).contains("公开");
            bool exportCommand = isSupport(project) && !owner && publicMethod;
            auto link = exportCommand || (project.index["类型"] == "易模块" && publicMethod)
                            ? Function::ExternalLinkage
                            : Function::InternalLinkage;
            auto ordinal = exports.sourceCommands.value(m.name(), -1);
            auto symbol = exportCommand ? exports.nativeSymbols.value(ordinal) : name;
            if (exportCommand && ordinal >= 0) {
                auto receiver = exports.sourceOwners.value(ordinal);
                if (receiver) {
                    auto t = f.params.first().t;
                    require(nativeObject(t) && nativeTypes[t].create->getName() ==
                                                   exports.nativeTypes.value(receiver).toStdString(),
                            "对象方法需要对应的平台类型 " + name);
                }
                const auto signature = exports.signatures.value(ordinal);
                for (int i = 0; i < signature.abi->parameters.size(); ++i) {
                    auto &param = f.params[i + int(receiver != 0)];
                    auto arg = signature.abi->parameters.at(i);
                    param.integerCallback = arg.flags & catalog::integerCallback;
                    param.threadEntry = arg.flags & catalog::threadEntry;
                    param.selector = arg.flags & catalog::sourceSelector;
                    param.textOrBinary = arg.flags & catalog::textOrBinary;
                }
            }
            require(!symbol.isEmpty(), "找不到公开命令 " + name);
            f.fn = Function::Create(sig, link, symbol.toStdString(), module);
            methods[name] = f;
            if (!owner) {
                auto shortName = key(m.name());
                auto found = globalMethods.find(shortName);
                if (found == globalMethods.end())
                    globalMethods.insert(shortName, name);
                else
                    found.value().clear();
            }
        }
    }
    defineTypes();
}
Proc *Generator::function(const Str &name) {
    auto k = key(name);
    if (proc && proc->owner) {
        if (auto f = member(proc->owner, k))
            return f;
    }
    if (proc && methods.contains(proc->unit + "." + k))
        return &methods[proc->unit + "." + k];
    auto found = globalMethods.constFind(k);
    if (found == globalMethods.cend())
        return nullptr;
    require(!found->isEmpty(), "多个程序集定义了 " + name);
    return &methods[found.value()];
}
// A literal or a function result passed by reference needs a writable slot
// for this call. A managed slot owns its own reference so the callee may
// replace it without invalidating the original expression's temporary.
Slot Generator::temporaryArgument(V value, SmallVectorImpl<Value *> &releases) {
    auto local = alloc(type(value.t), "argument");
    auto data = value.v;
    if (managed(value.t)) {
        data = runtime("e_retain", type(value.t), {data});
        releases.push_back(local);
    }
    b.CreateStore(data, local);
    Slot slot(value.t, local, value.elem);
    slot.widget = value.widget;
    return slot;
}
V Generator::invoke(Proc &target, const QVector<Expr> &args, Value *object) {
    require(args.size() <= target.params.size(), "参数过多 " + target.method->name());
    SmallVector<Value *, 8> values;
    SmallVector<Value *, 4> omitted;
    QVector<QPair<Slot, Value *>> writeback, boxedRefs;
    auto boxArray = [&](V value) {
        if (value.elem >= Native)
            return runtime("e_box_object_array", type(Array),
                           {value.v, b.getInt32(value.elem), dataType({value.elem, nullptr}).v});
        require(value.elem >= Byte && value.elem <= Binary, "通用型数组参数不支持此成员类型");
        return runtime("e_box_array", type(Array), {value.v, b.getInt32(value.elem)});
    };
    auto boxedReference = [&](const Slot &dst) {
        for (const auto &entry : boxedRefs)
            if (entry.first.addr == dst.addr)
                return entry.second;
        const bool array = dst.t == Array;
        auto local = alloc(type(array ? Array : Dynamic), "boxed.reference");
        auto value = load(dst);
        if (array) {
            b.CreateStore(boxArray(value), local);
        } else if (dst.t >= Native) {
            auto data =
                runtime("e_box_object", type(Dynamic), {value.v, b.getInt32(dst.t), dataType(value).v});
            b.CreateStore(data, local);
        } else {
            auto boxed = convert(value, Dynamic);
            b.CreateStore(runtime("e_retain", type(Dynamic), {boxed.v}), local);
        }
        boxedRefs.append({dst, local});
        omitted.push_back(local);
        return local;
    };
    if (target.owner) {
        if (!object)
            object = self;
        require(object, "需要类对象 " + target.method->name());
        values.push_back(object);
    }
    for (int i = 0; i < target.params.size(); ++i) {
        auto &p = target.params[i];
        auto x = args.value(i);
        // The support-library ABI marks writable output parameters. Unlike
        // user procedures they must not silently discard an output value.
        if (target.libraryCommand && p.ref && !x.empty() && !referenceable(x))
            fail("表达式不可赋值 " + x.format());
        if (x.empty()) {
            require(p.optional, "缺少参数 " + p.name);
            if (p.indirect || nativeObject(p.t)) {
                Slot slot(p.t, alloc(type(p.t), "omitted"), p.elem);
                if (p.t == Array)
                    slot.dims << 0;
                initialize(slot);
                if (proc)
                    if (auto factory = instanceFactory(slot))
                        instanceUses.append({b.GetInsertBlock(), factory});
                values.push_back(p.indirect ? slot.addr : b.CreateLoad(type(p.t), slot.addr));
                if (managed(p.t))
                    omitted.push_back(slot.addr);
            } else
                values.push_back(zero(p.t));
        } else if (p.t == Pointer && !p.indirect &&
                   (p.voidCallback || target.libraryCommand ||
                    (isSupport(project) && target.fn->hasExternalLinkage()))) {
            // Ordinary 子程序指针 values keep their source signature. A
            // fixed callback prototype is checked at the caller boundary.
            values.push_back(p.threadEntry ? checkedThreadEntry(x, !args.value(i + 1).empty())
                                           : checkedCallback(x, p.integerCallback));
        } else if (p.t == Widget &&
                   (!p.indirect || ((x.kind == Expr::Name || x.kind == Expr::Member) && isControl(x) &&
                                    !(x.kind == Expr::Name && lookup(x.text).addr)))) {
            auto value = expr(x);
            require(value.t == Widget && (value.widget.isEmpty() || value.widget == p.widget),
                    p.name + " 需要 " + p.widget + " 组件");
            if (p.indirect) {
                // A named control has a fixed identity and no variable slot.
                // Its properties are shared, while rebinding the parameter
                // is local to this call. Variables still pass by address.
                auto slot = alloc(type(Widget), "control.reference");
                b.CreateStore(value.v, slot);
                values.push_back(slot);
            } else
                values.push_back(value.v);
        } else if (!p.acceptedObjects.isEmpty()) {
            auto value = expr(x);
            require(nativeObject(value.t) && p.acceptedObjects.contains(value.t),
                    p.name + " 不支持对象类型 " + typeName(value.t));
            values.push_back(value.v);
        } else if (p.textOrBinary) {
            auto value = x.kind == Expr::Array ? binaryLiteral(x) : expr(x);
            require(value.t == Text || value.t == Binary || value.t == Dynamic,
                    p.name + " 需要文本或字节集");
            values.push_back(copyValue(convert(value, Dynamic)).v);
        } else if (p.selector) {
            auto v = expr(x);
            require(v.t == Text || numeric(v.t), p.name + " 需要索引或名称");
            values.push_back(toText(v).v);
        } else if (p.flexible) {
            auto dst = p.ref ? address(x) : Slot{};
            if (p.ref && dst.t == Array) {
                require(dst.elem == p.elem, "数组参数类型不符合 " + p.name);
                values.push_back(dst.addr);
            } else {
                if (p.ref)
                    require(dst.t == p.elem, "参考参数类型不符合 " + p.name);
                auto value = p.ref                   ? load(dst)
                             : p.flatten             ? collectValues(x, p.elem, p.name)
                             : x.kind == Expr::Array ? arrayLiteral(x, p.elem)
                                                     : expr(x);
                if (value.t != Array) {
                    auto array = managedCall("e_array",
                                             {b.getInt32(managed(p.elem)), b.getInt32(1),
                                              indices({b.getInt32(1)}), zero(Pointer)},
                                             Array, p.elem);
                    auto first = runtime("e_slot", type(Pointer),
                                         {array.v, b.getInt32(1), indices({b.getInt32(1)})});
                    assign({p.elem, first}, value);
                    value = array;
                }
                require(value.elem == p.elem, "数组参数类型不符合 " + p.name);
                auto slot = alloc(type(Array), "single.or.array");
                b.CreateStore(runtime("e_retain", type(Array), {value.v}), slot);
                values.push_back(slot);
                omitted.push_back(slot);
                if (p.ref)
                    writeback.append({dst, slot});
            }
        } else if (p.t == Dynamic && p.ref && referenceable(x)) {
            const auto dst = address(x);
            if (dst.t == Dynamic)
                values.push_back(dst.addr);
            else {
                require((dst.t >= Byte && dst.t <= Binary) || dst.t >= Native,
                        "通用型参考参数需要值变量 " + p.name);
                values.push_back(boxedReference(dst));
            }
        } else if (p.indirect) {
            // Class variables are passed by address even without an explicit
            // 参考 flag. An expression needs its own slot for the call.
            Slot actual;
            if (referenceable(x))
                actual = address(x);
            if (actual.addr && actual.t == p.t && actual.elem == p.elem) {
                if (p.t == Widget || p.elem == Widget)
                    require(actual.widget.isEmpty() || actual.widget == p.widget,
                            p.name + " 需要 " + p.widget + " 组件");
                values.push_back(actual.addr);
            } else if (p.ref && !target.libraryCommand && actual.addr && p.t >= Byte && p.t < actual.t &&
                       actual.t <= Long && module.getDataLayout().isLittleEndian()) {
                // A narrower reference aliases the low bytes of the original
                // integer. Copying through a temporary would erase aliases.
                values.push_back(actual.addr);
            } else if (actual.addr && actual.t == Array && p.t == Array && p.elem == Dynamic) {
                values.push_back(boxedReference(actual));
            } else {
                require(!p.ref || !actual.addr, "参考参数类型不符合 " + p.name);
                auto value = p.t == Array && x.kind == Expr::Array ? arrayLiteral(x, p.elem)
                             : p.t == Binary                       ? binaryLiteral(x)
                             : p.t == Dynamic && x.kind == Expr::Array
                                 ? convert(binaryLiteral(x), Dynamic)
                                 : convert(actual.addr ? load(actual) : expr(x), p.t);
                if (p.elem == Dynamic && value.t == Array && value.elem != Dynamic) {
                    value = {Array, boxArray(value), Dynamic};
                    temps.append(value.v);
                }
                require(value.elem == p.elem,
                        "数组参数类型不符合 " + p.name + " 需要 " + typeName(p.elem) + " 数组");
                values.push_back(temporaryArgument(value, omitted).addr);
            }
        } else {
            auto arg = p.t == Binary                             ? binaryLiteral(x)
                       : p.t == Dynamic && x.kind == Expr::Array ? convert(binaryLiteral(x), Dynamic)
                                                                 : convert(expr(x), p.t);
            require(arg.elem == p.elem, "数组参数类型不符合 " + p.name);
            // A DLL wrapper can return the address of its by-value byte
            // argument. The caller owns the copy through this expression.
            if (p.t == Binary && canReturnByteAddress(target))
                values.push_back(managedCall("e_byte_argument", {arg.v}, Binary).v);
            else
                values.push_back(copyValue(arg).v);
        }
        if (p.optional)
            values.push_back(b.getInt1(!x.empty()));
    }
    if (proc)
        instanceUses.append({b.GetInsertBlock(), target.fn});
    Value *callee = target.fn;
    if (object && target.dispatch >= 0)
        callee = runtime("e_virtual", b.getPtrTy(), {object, b.getInt32(target.dispatch)});
    auto v = b.CreateCall(target.fn->getFunctionType(), callee, values);
    for (auto &out : boxedRefs) {
        if (out.first.t == Array && out.first.elem >= Native)
            runtime("e_unbox_object_array", type(Void),
                    {b.CreateLoad(type(Array), out.second), b.CreateLoad(type(Array), out.first.addr),
                     b.getInt32(out.first.elem), dataType({out.first.elem, nullptr}).v});
        else if (out.first.t == Array)
            runtime("e_unbox_array", type(Void),
                    {b.CreateLoad(type(Array), out.second), b.CreateLoad(type(Array), out.first.addr),
                     b.getInt32(out.first.elem)});
        else if (out.first.t >= Native)
            runtime("e_object_writeback", type(Void),
                    {b.CreateLoad(type(Dynamic), out.second), out.first.addr, b.getInt32(out.first.t),
                     dataType({out.first.t, nullptr}).v});
        else
            assign(out.first, load({Dynamic, out.second}));
    }
    for (auto &out : writeback) {
        auto array = b.CreateLoad(type(Array), out.second);
        auto first = runtime("e_slot", type(Pointer), {array, b.getInt32(1), indices({b.getInt32(1)})});
        assign(out.first, load({out.first.t, first}));
    }
    for (auto it = omitted.rbegin(); it != omitted.rend(); ++it)
        releaseSlot(*it);
    if (managed(target.ret))
        temps.append(v);
    V result{target.ret, v, target.returnElement};
    result.classTemporary = target.ret >= Named && aggregates[target.ret].isClass;
    return result;
}
bool Generator::canReturnByteAddress(const Proc &target) const {
    return !imports.isEmpty() && !target.libraryCommand &&
           (target.ret == Long || (target.ret == Int && buildTarget.bits() == 32));
}
void Generator::keepReturnedBytes(Value *result) {
    if (!canReturnByteAddress(*proc) || temps.isEmpty())
        return;
    // Caller-owned arguments outlive this frame, including assignments to
    // the callee's local copies. One non-null copy suffices for one result.
    Value *owner = nullptr;
    unsigned index = proc->owner ? 1 : 0;
    for (const auto &p : proc->params) {
        if (p.t == Binary && !p.indirect) {
            auto arg = fn->getArg(index);
            owner = owner ? b.CreateSelect(b.CreateIsNull(owner), arg, owner) : arg;
        }
        index += p.optional ? 2 : 1;
    }
    if (!owner)
        return;
    for (auto temp : temps) {
        auto call = llvm::dyn_cast<llvm::CallInst>(temp);
        auto callee = call ? call->getCalledFunction() : nullptr;
        if (callee && (callee->getName() == "e_native_begin" || callee->getName() == "e_byte_argument"))
            runtime("e_keep_returned_bytes", type(Void),
                    {owner, temp, b.CreateSExtOrTrunc(result, type(Long))});
    }
}
void Generator::finish(V result) {
    auto ret = proc->ret;
    if (ret != Void) {
        if (!result.v) {
            if (ret == Array)
                result = arrayLiteral(Expr{Expr::Array, {}}, proc->returnElement);
            else
                result = {ret, zero(ret)};
        }
        if (ret == Array)
            require(result.t == Array && result.elem == proc->returnElement,
                    "返回数组成员类型应为 " + typeName(proc->returnElement));
        // A local destructor may mutate the source after this point. Take
        // the same value snapshot as an assignment.
        result = copyValue(convert(result, ret));
        if (managed(ret))
            runtime("e_retain", type(ret), {result.v});
        else
            keepReturnedBytes(result.v);
    } else
        require(!result.v, "该子程序未声明返回值类型");
    // Destructors run in the returning frame. Popping it first would hide
    // the caller and turn a debugger step-over into a step into the destructor.
    cleanup();
    cleanupLocals();
    if (debug)
        runtime("e_trace_leave", type(Void));
    auto end = ret == Void ? b.CreateRetVoid() : b.CreateRet(result.v);
    if (!localInstances.isEmpty())
        exits.append(debug ? end->getPrevNode() : end);
}
void Generator::body(Proc &f) {
    proc = &f;
    threadExit = nullptr;
    fn = f.fn;
    locals.clear();
    owned.clear();
    temps.clear();
    flow.clear();
    localInstances.clear();
    instanceUses.clear();
    exits.clear();
    at(block("entry"));
    unsigned j = 0;
    self = f.owner ? fn->getArg(j++) : nullptr;
    if (self)
        self->setName("this");
    if (debug) {
        auto &head = f.method->head;
        runtime("e_trace_enter", type(Void),
                {str(head.file), str(f.unit), str(f.method->name()), b.getInt32(head.number)});
    }
    int parameterIndex = 0;
    for (const auto &p : f.params) {
        auto &arg = *fn->getArg(j++);
        if (locals.contains(p.name))
            f.method->head.error("参数名重复 " + p.name);
        arg.setName(p.name.toStdString());
        Slot a(p.t, &arg, p.elem);
        if (p.t == Widget || p.elem == Widget)
            a.widget = f.method->params[parameterIndex].fields.value(1);
        ++parameterIndex;
        if (p.optional)
            a.present = fn->getArg(j++);
        if (!p.indirect) {
            a.addr = alloc(type(p.t), p.name);
            if (managed(p.t)) {
                runtime("e_retain", type(p.t), {&arg});
                owned.append(a.addr);
            }
            b.CreateStore(&arg, a.addr);
        }
        locals[p.name] = a;
    }
    searchCursor = nullptr;
    for (auto &line : f.method->body)
        if (line.text.contains("寻找文件")) {
            // A new enumeration belongs to a single invocation, so recursive
            // directory walkers can resume their outer loop after a nested call.
            searchCursor = alloc(type(Pointer), "search");
            b.CreateStore(zero(Pointer), searchCursor);
            owned.append(searchCursor);
            break;
        }
    for (auto &v : f.method->locals)
        slot(v, false, {});
    Instruction *entry = nullptr;
    if (!localInstances.isEmpty()) {
        auto start = block("statements");
        entry = b.CreateBr(start);
        at(start);
    }
    if (debug)
        debugVariables();
    for (auto &l : f.method->body) {
        statement = &l;
        try {
            line(l);
            cleanup();
        } catch (const Error &x) {
            if (x.message.startsWith(l.location() + " "))
                throw;
            l.error(x.message);
        }
    }
    statement = nullptr;
    if (!flow.isEmpty()) {
        auto &top = flow.last();
        auto expected = top.tag.endsWith("首")  ? top.tag.left(top.tag.size() - 1) + "尾"
                        : top.tag == "判断开始" ? Str("判断结束")
                                                : top.tag + "结束";
        fail(top.location + "  缺少 ." + expected);
    }
    finish({});
    initializeInstances(entry);
    proc = nullptr;
    self = nullptr;
    locals.clear();
    owned.clear();
}
void Generator::supportLifetime() {
    const auto prefix = supportPrefix(project.index["名称"].toString().trimmed());
    auto count = new GlobalVariable(module, type(Int), false, GlobalValue::InternalLinkage, zero(Int),
                                    "library.users");
    const auto instances = globalInstances();
    // A library may be shared by several other libraries. Construct it once,
    // after the application exists, and destroy it after its last client.
    for (bool start : {true, false}) {
        auto symbol = (prefix + (start ? "init" : "finish")).toStdString();
        fn = Function::Create(FunctionType::get(type(Void), {}, false), Function::ExternalLinkage, symbol,
                              module);
        at(block("entry"));
        auto old = b.CreateLoad(type(Int), count);
        auto next = b.CreateAdd(old, b.getInt32(start ? 1 : -1));
        b.CreateStore(next, count);
        auto work = block("perform"), done = block("done");
        b.CreateCondBr(b.CreateIsNull(start ? static_cast<Value *>(old) : next), work, done);
        at(work);
        if (start) {
            for (auto &lib : sourceLibraries)
                runtime((supportPrefix(lib) + "init").toLatin1().constData(), type(Void));
            for (auto &slot : managedGlobals)
                if (!instanceFactory(slot) && (slot.t == Array || slot.t >= Native))
                    initialize(slot);
            for (auto &slot : instances)
                initialize(slot);
        } else {
            for (auto &slot : instances)
                releaseSlot(slot.addr);
            for (auto &slot : managedGlobals)
                if (!instanceFactory(slot))
                    releaseSlot(slot.addr);
            for (auto it = sourceLibraries.crbegin(); it != sourceLibraries.crend(); ++it)
                runtime((supportPrefix(*it) + "finish").toLatin1().constData(), type(Void));
        }
        b.CreateBr(done);
        at(done);
        b.CreateRetVoid();
    }
}
void Generator::mainFunction() {
    if (isSupport(project))
        return supportLifetime();
    auto sig = FunctionType::get(type(Int), {type(Int), b.getPtrTy()}, false);
    fn = Function::Create(sig, Function::ExternalLinkage, "main", module);
    at(block("entry"));
    runtime("e_start", type(Void), {fn->getArg(0), fn->getArg(1)});
    // A console program can still request the native file picker. Choose
    // the Qt application class once, before the event dispatcher starts.
    if (!forms.isEmpty() || module.getFunction("e_open_files")) {
        auto json = QJsonDocument(forms).toJson(QJsonDocument::Compact);
        runtime("e_ui_init", type(Void),
                {fn->getArg(0), fn->getArg(1), b.CreateGlobalString(json.toStdString())});
    } else
        runtime("e_core_init", type(Void), {fn->getArg(0), fn->getArg(1)});
    for (auto &lib : sourceLibraries)
        runtime((supportPrefix(lib) + "init").toLatin1().constData(), type(Void));
    for (auto &a : managedGlobals)
        if (!instanceFactory(a) && (a.t == Array || a.t >= Native))
            initialize(a);
    if (!forms.isEmpty())
        bind();
    if (debug)
        debugInit();
    auto instances = globalInstances();
    for (auto &a : instances)
        initialize(a);
    for (auto entry : project.index["模块初始化"].toArray()) {
        auto init = function(entry.toString());
        require(init, "缺少模块初始化子程序 " + entry.toString());
        invoke(*init, {});
        cleanup();
    }
    const bool runModule = project.index["类型"] == "易模块";
    const auto entry =
        runModule ? project.index["初始化子程序"].toString("_启动子程序") : Str("_启动子程序");
    auto main = function(entry);
    if (runModule)
        require(main, "易模块缺少 " + entry + "，请添加初始化子程序后再单独运行。");
    else
        require(main || !forms.isEmpty(), "没有 _启动子程序 或启动窗口");
    V status = integer(0);
    if (main) {
        auto v = invoke(*main, {});
        if (v.t != Void)
            status = convert(v, Int);
        cleanup();
    }
    if (!forms.isEmpty())
        status = {Int, runtime("e_ui_run", type(Int))};
    if (threads)
        runtime("e_threads_shutdown", type(Void), {status.v});
    for (auto &a : instances)
        releaseSlot(a.addr);
    for (auto &a : managedGlobals)
        if (!instanceFactory(a))
            releaseSlot(a.addr);
    for (auto it = sourceLibraries.crbegin(); it != sourceLibraries.crend(); ++it)
        runtime((supportPrefix(*it) + "finish").toLatin1().constData(), type(Void));
    if (debug)
        runtime("e_trace_end", type(Void));
    b.CreateRet(status.v);
}
bool Generator::checkBody(Proc &f, QStringList *errors) {
    try {
        body(f);
        return true;
    } catch (const Error &error) {
        if (!errors)
            throw;
        // An incomplete caller must not pull in imported functions before
        // unreachable blocks have been pruned. Keep its incoming uses for
        // the diagnostic, but discard its outgoing uses and half-built CFG.
        b.ClearInsertionPoint();
        f.fn->deleteBody();
        expanding.clear();
        exprDepth = 0;
        statement = nullptr;
        proc = nullptr;
        self = nullptr;
        const auto unit = project.linkedOriginalNames.value(f.unit, f.unit);
        const auto method = f.method->name();
        errors->append(error.message + "\n所在子程序  " + unit + "." +
                       project.linkedOriginalNames.value(key(method), method));
        return false;
    }
}
void Generator::linkedBodies(QStringList *errors) {
    // Keep the same checks for the caller's own code. Lower imported bodies
    // on demand, like objects in a static archive. Direct calls and callback
    // addresses appear in LLVM use lists. An indirect call needs the target
    // class and slot recorded by invoke() in a reachable source block.
    QSet<Function *> roots;
    QHash<Value *, const Proc *> virtualMethods;
    QHash<const Proc *, Function *> virtualCalls;
    QHash<Function *, Function *> virtualCallers;
    for (auto entry : project.index["模块初始化"].toArray())
        if (auto init = function(entry.toString()))
            roots.insert(init->fn);
    for (const auto &c : controls) {
        const auto prefix = "_" + key(c.path.section('.', -1)) + "_";
        for (const auto &f : methods)
            if (f.unit == c.unit && key(f.method->name()).startsWith(prefix))
                roots.insert(f.fn);
    }
    for (auto &f : methods) {
        if (!project.linkedSources.contains(f.method->head.file) || f.fn->hasExternalLinkage())
            roots.insert(f.fn);
        if (f.dispatch >= 0)
            virtualMethods.insert(f.fn, &f);
    }
    // Only on failure, walk actual LLVM uses back to the nearest caller
    // outside the imported module. Avoid paths through dead source branches.
    QHash<Function *, Str> names;
    auto pathTo = [&](Function *failed) {
        if (names.isEmpty())
            for (const auto &f : methods) {
                auto name = f.method->name();
                names.insert(f.fn, project.linkedOriginalNames.value(key(name), name));
            }
        QVector<Function *> pending{failed};
        QHash<Function *, Function *> next;
        next.insert(failed, nullptr);
        for (int i = 0; i < pending.size(); ++i) {
            auto callee = pending.at(i);
            if (roots.contains(callee)) {
                QStringList path;
                for (auto step = callee; step; step = next.value(step))
                    path << names.value(step);
                return path.join(" → ");
            }
            auto visit = [&](Function *caller) {
                if (!names.contains(caller) || next.contains(caller))
                    return;
                next.insert(caller, callee);
                pending.append(caller);
            };
            visit(virtualCallers.value(callee));
            for (auto user : callee->users())
                if (auto instruction = dyn_cast<Instruction>(user))
                    visit(instruction->getFunction());
        }
        return names.value(failed);
    };
    QSet<Function *> failedBodies;
    bool changed;
    do {
        changed = false;
        for (auto &f : methods) {
            if (!f.fn->empty() || failedBodies.contains(f.fn) ||
                (f.fn->use_empty() && !roots.contains(f.fn) && !virtualCallers.contains(f.fn)))
                continue;
            try {
                if (!checkBody(f, errors)) {
                    failedBodies.insert(f.fn);
                    if (project.linkedSources.contains(f.method->head.file))
                        errors->last() += "\n模块调用  " + pathTo(f.fn);
                    continue;
                }
            } catch (const Error &err) {
                if (!project.linkedSources.contains(f.method->head.file))
                    throw;
                fail(err.message + "\n模块调用  " + pathTo(f.fn));
            }
            // A release build must not pull in a dependency reachable only
            // from a constant-false debug branch (and vice versa).
            removeUnreachableBlocks(*f.fn);
            for (auto use : f.instanceUses)
                if (auto method = virtualMethods.value(use))
                    if (!virtualCalls.contains(method))
                        virtualCalls.insert(method, f.fn);
            changed = true;
        }
        // Factories of global variables are referenced by main() later.
        // Creating a live type may in turn require its base, members, vtable
        // and destructor. Delay building tables for unused imported classes.
        for (const auto &slot : managedGlobals)
            if (!slot.addr->use_empty())
                if (auto make = instanceFactory(slot))
                    roots.insert(make);
        for (auto it = aggregates.begin(); it != aggregates.end(); ++it) {
            auto &a = it.value();
            if (!a.create->empty() || (a.create->use_empty() && !roots.contains(a.create)))
                continue;
            constructor(it.key());
            changed = true;
        }
        // A new class may override an already called method, or a newly
        // lowered method may introduce a call on an existing class. The base
        // initializers/destructors are called directly by constructor().
        for (auto it = aggregates.cbegin(); it != aggregates.cend(); ++it) {
            const auto &a = it.value();
            if (a.create->empty() || a.vtable.isEmpty())
                continue;
            for (auto call = virtualCalls.cbegin(); call != virtualCalls.cend(); ++call) {
                if (!derives(it.key(), call.key()->owner))
                    continue;
                auto target = a.vtable.at(call.key()->dispatch)->fn;
                if (!virtualCallers.contains(target)) {
                    virtualCallers.insert(target, call.value());
                    changed = true;
                }
            }
        }
    } while (changed);
    for (const auto &a : aggregates) {
        if (!a.table || a.vtable.isEmpty())
            continue;
        auto table = cast<GlobalVariable>(a.table);
        SmallVector<Constant *, 16> entries;
        for (auto method : a.vtable)
            entries.push_back(method->fn->empty() ? zero(Pointer) : method->fn);
        table->setInitializer(ConstantArray::get(cast<ArrayType>(table->getValueType()), entries));
    }
}
void Generator::generate(Output kind) {
    // Debug instrumentation is independent of how a module is used. A
    // debug build of a client must still see empty module test routines.
    const bool isModule = project.index["类型"] == "易模块";
    source.clearModuleTests(project, isModule && (kind == Output::Object || kind == Output::IR));
    declarations();
    QStringList errors;
    auto collect = kind == Output::CheckMethods ? &errors : nullptr;
    if (project.linkedSources.isEmpty()) {
        for (auto &f : methods)
            checkBody(f, collect);
    } else
        linkedBodies(collect);
    if (!errors.isEmpty())
        fail(errors.join("\n") + "\n" + Str::number(errors.size()) +
             " 个子程序检查失败，每个仅显示首处错误。");
    if (!isModule || kind == Output::ProgramObject)
        mainFunction();
    defineWin32Callbacks();
    defineProcedureLookup();
    defineWorkerLookup();
    if (!project.linkedSources.isEmpty()) {
        auto discard = [](Function *function) {
            if (!function || !function->empty())
                return;
            require(function->use_empty(),
                    "模块遗漏了被引用的实现 " + Str::fromStdString(function->getName().str()));
            function->eraseFromParent();
        };
        for (const auto &f : methods)
            discard(f.fn);
        for (const auto &a : aggregates) {
            discard(a.create);
            discard(a.destroy);
        }
    }
}
} // namespace e::ir

namespace e {
static std::string targetTriple(const MacroTarget &platform) {
    if (platform.name() == MacroTarget::host().name())
        return llvm::sys::getDefaultTargetTriple();
    auto cpu = platform.cpu;
    if (cpu == "x86")
        cpu = "i686";
    if (cpu == "arm64")
        cpu = "aarch64";
    if (cpu == "arm")
        cpu = platform.system == "Windows" ? "thumbv7" : "armv7";
    if (platform.system == "Windows")
        return (cpu + "-pc-windows-msvc").toStdString();
    if (platform.system == "Linux")
        return (cpu + "-unknown-linux-" + (platform.cpu == "arm" ? "gnueabihf" : "gnu")).toStdString();
    require(platform.system == "macOS" && platform.bits() == 64, "不支持的 LLVM 目标 " + platform.name());
    return (cpu + "-apple-macosx11.0.0").toStdString();
}

static Bytes compileProject(const Project &project, Output kind, bool debug, const MacroTarget &platform,
                            QStringList *supports, const CompileNotice &notice) {
    using namespace llvm;
    static const bool initialized = [] {
    // Register only the backends linked into this build. Static LLVM
    // distributions need not contain all of LLVM's optional targets.
#ifdef ECC_LLVM_X86
        LLVMInitializeX86TargetInfo();
        LLVMInitializeX86Target();
        LLVMInitializeX86TargetMC();
        LLVMInitializeX86AsmPrinter();
#endif
#ifdef ECC_LLVM_AArch64
        LLVMInitializeAArch64TargetInfo();
        LLVMInitializeAArch64Target();
        LLVMInitializeAArch64TargetMC();
        LLVMInitializeAArch64AsmPrinter();
#endif
#ifdef ECC_LLVM_ARM
        LLVMInitializeARMTargetInfo();
        LLVMInitializeARMTarget();
        LLVMInitializeARMTargetMC();
        LLVMInitializeARMAsmPrinter();
#endif
        return !InitializeNativeTarget() && !InitializeNativeTargetAsmPrinter();
    }();
    require(initialized, "LLVM 无法初始化本机目标");
#if LLVM_VERSION_MAJOR >= 21
    auto triple = Triple(targetTriple(platform));
#else
    auto triple = targetTriple(platform);
#endif
    std::string diagnostic;
    auto target = TargetRegistry::lookupTarget(triple, diagnostic);
    require(target, Str::fromStdString(diagnostic));
    std::unique_ptr<TargetMachine> machine(
        target->createTargetMachine(triple, "generic", "", TargetOptions(), Reloc::PIC_));
    require(bool(machine), "无法创建 LLVM 目标机");
    auto active = preprocess(project, platform);
    auto deps = Dependencies::inspectTarget(active, platform);
    if (notice) {
        // The root has already been expanded. Imported modules are counted
        // in the resolver, before their platform-specific branches disappear.
        deps.x86Blocks += legacyX86Blocks(project);
        if (deps.x86Blocks)
            notice(deps.architectureNotice());
    }
    auto linked = deps.link(active, platform.name());
    if (supports)
        *supports = deps.supportProjects(active, true);
    ir::Generator gen(linked, platform);
    gen.debug = debug;
    for (const auto &d : deps.items)
        if (d.kind == DependencyKind::Library)
            gen.addLibrary(d.library);
    gen.module.setTargetTriple(triple);
    gen.module.setDataLayout(machine->createDataLayout());
    require(gen.module.getDataLayout().getPointerSizeInBits() == unsigned(platform.bits()),
            "LLVM 指针大小与目标不符 " + platform.name());
    gen.generate(kind);
    raw_string_ostream log(diagnostic);
    if (verifyModule(gen.module, &log))
        fail("LLVM 校验失败\n" + Str::fromStdString(diagnostic));
    if (kind == Output::Check || kind == Output::CheckMethods)
        return {};
    SmallVector<char, 0> data;
    raw_svector_ostream output(data);
    if (kind == Output::IR)
        gen.module.print(output, nullptr);
    else {
        llvm::legacy::PassManager passes;
        require(!machine->addPassesToEmitFile(passes, output, nullptr, CodeGenFileType::ObjectFile),
                "目标机不能生成对象文件");
        passes.run(gen.module);
    }
    return {data.data(), int(data.size())};
}
Bytes compile(const Project &project, Output kind, bool debug, const MacroTarget &target,
              const CompileNotice &notice) {
    return compileProject(project, kind, debug, target, nullptr, notice);
}
static QStringList windowsLibraries() {
    return {"user32.lib",      "shell32.lib", "ole32.lib",   "oleaut32.lib", "uuid.lib",
            "advapi32.lib",    "sapi.lib",    "mpr.lib",     "winmm.lib",    "setupapi.lib",
            "xinput9_1_0.lib", "gdi32.lib",   "comctl32.lib"};
}
static Toolchain crossToolchain(const MacroTarget &target) {
    require(target.system == "Windows",
            "尚未配置 " + target.name() + " 链接器和运行库，可用 object 生成目标文件");
    const auto root = runtimeDirectory(target);
    Toolchain kit;
    kit.runtime = root.filePath("ert.lib");
    require(root.exists("ert.lib") && root.exists("eproject.lib"),
            "缺少 " + target.name() + " 运行库，请安装到 " + root.absolutePath() +
                " 或用 ECC_TARGETS_DIR 指定目标目录");
    kit.libraries << root.filePath("eproject.lib");
    for (const auto &name :
         QStringList{"PrintSupport", "Sql", "Xml", "Network", "Multimedia", "Widgets", "Gui", "Core"}) {
        const auto path = "lib/Qt5" + name + ".lib";
        if (name == "Multimedia" && !root.exists(path))
            continue;
        require(root.exists(path), "缺少 " + target.name() + " 导入库 " + root.filePath(path));
        kit.libraries << root.filePath(path);
    }
    kit.libraries << "winsqlite3.lib" << windowsLibraries() << "kernel32.lib" << "msvcrt.lib"
                  << "msvcprt.lib"
                  << "vcruntime.lib" << "ucrt.lib" << "oldnames.lib";
    const auto arch = target.cpu == "x86_64" ? Str("x64") : target.cpu;
    kit.linkOptions << "/nologo" << "/machine:" + arch << "/subsystem:console";
    auto dirs = qEnvironmentVariable("ECC_WINDOWS_LIB").split(QDir::listSeparator(), Qt::SkipEmptyParts);
#ifdef ECC_MSVC_LIB_DIRS
    if (dirs.isEmpty()) {
        for (const auto &path : Str(ECC_MSVC_LIB_DIRS).split('|', Qt::SkipEmptyParts)) {
            auto original = QDir::fromNativeSeparators(path);
            dirs << original.section('/', 0, -2) + "/" + arch;
        }
    }
    kit.linker = QFileInfo(ECC_CXX).dir().filePath("link.exe");
#else
    kit.linker = QStandardPaths::findExecutable("lld-link");
#ifdef ECC_LLD_LINK
    if (kit.linker.isEmpty() && QFileInfo(ECC_LLD_LINK).isExecutable())
        kit.linker = ECC_LLD_LINK;
#endif
#endif
    if (root.exists("lib/msvc"))
        dirs << root.filePath("lib/msvc");
    for (const auto &dir : dirs)
        kit.linkOptions << "/libpath:" + QDir::toNativeSeparators(dir);
    return kit;
}
Toolchain toolchain(bool debug, const MacroTarget &target) {
    if (target.name() != MacroTarget::host().name())
        return crossToolchain(target);
    Toolchain kit;
    kit.linker = ECC_CXX;
    kit.runtime = QCoreApplication::applicationDirPath() + "/" + ECC_RT;
    kit.libraries << QCoreApplication::applicationDirPath() + "/" + ECC_PROJECT;
    kit.libraries << Str(ECC_QT_PRINT) << Str(ECC_SQLITE) << Str(ECC_QT_SQL) << Str(ECC_QT_XML);
    Q_UNUSED(debug)
    kit.libraries << Str(ECC_QT_NETWORK);
#ifdef Q_OS_MACOS
    kit.libraries << "-Wl,-framework,CoreFoundation" << "-Wl,-framework,Foundation"
                  << "-Wl,-framework,AVFoundation" << "-Wl,-framework,CoreMIDI"
                  << "-Wl,-framework,CoreAudio" << "-lobjc";
#elif defined(ECC_ICU_I18N)
    kit.libraries << Str(ECC_ICU_I18N) << Str(ECC_ICU_CORE);
#endif
#ifdef ECC_QT_TTS
    kit.libraries << Str(ECC_QT_TTS);
#endif
#ifdef ECC_ESPEAK
    kit.libraries << Str(ECC_ESPEAK);
#endif
#ifdef ECC_ALSA
    kit.libraries << Str(ECC_ALSA);
#endif
#ifdef ECC_PAD_LIBRARY
    kit.libraries << Str(ECC_PAD_LIBRARY);
#endif
#ifdef ECC_QT_MEDIA
    kit.libraries << Str(ECC_QT_MEDIA);
#endif
    kit.libraries << Str(ECC_QT_WIDGETS) << Str(ECC_QT_GUI) << Str(ECC_QT_CORE);
#ifdef Q_OS_WIN
    const QDir installed(QCoreApplication::applicationDirPath() + "/lib");
    for (auto &path : kit.libraries) {
        const auto name = QFileInfo(path).fileName();
        if (name.startsWith("Qt5") && installed.exists(name))
            path = installed.filePath(name);
    }
    kit.libraries << windowsLibraries();
#else
    QDir folder = QFileInfo(ECC_QT_CORE).absoluteDir();
#ifdef Q_OS_MACOS
    while (folder.absolutePath().contains(".framework") && folder.cdUp()) {
    }
#endif
    kit.rpath = folder.absolutePath();
#endif
    return kit;
}
void build(const Project &project, const Str &output, bool debug, const MacroTarget &target,
           const CompileNotice &notice) {
    require(!isSupport(project), "支持库请生成对象文件，不能直接运行");
    QTemporaryDir d;
    require(d.isValid(), "无法创建临时链接目录");
    auto obj = d.filePath("program.obj");
    QStringList supports;
    saveFile(obj, compileProject(project, Output::ProgramObject, debug, target, &supports, notice));
    auto kit = toolchain(debug, target);
    require(QFileInfo::exists(kit.runtime), "找不到运行库 " + kit.runtime);
    auto dest = QFileInfo(output).absoluteFilePath();
    QProcess linker;
    QStringList args{obj};
    for (const auto &file : supports) {
        auto object = d.filePath("support-" + Str::number(args.size()) + ".obj");
        saveFile(object, compile(Project::read(file), Output::Object, false, target));
        args << object;
    }
    args << kit.runtime;
    args << kit.libraries;
    if (target.name() != MacroTarget::host().name()) {
        require(!kit.linker.isEmpty(), "找不到 lld-link，请安装 LLVM 的 LLD 链接器");
        require(kit.linkOptions.filter("/libpath:").size() > 0,
                "请使用 ECC_WINDOWS_LIB 指定目标架构的 MSVC、UCRT 和 Windows SDK 库目录");
        // Invoke link.exe / lld-link directly, so explicitly include their
        // default asInvoker manifest in the PE, as the CMake driver does.
        args << kit.linkOptions << "/manifest:embed" << "/out:" + dest;
        auto env = QProcessEnvironment::systemEnvironment();
        env.remove("LIB"); // The host development prompt may target another CPU.
#ifdef ECC_WINDOWS_SDK_BIN
        env.insert("PATH", QDir::toNativeSeparators(ECC_WINDOWS_SDK_BIN) + ";" + env.value("PATH"));
#endif
        linker.setProcessEnvironment(env);
    } else {
#ifdef Q_OS_WIN
        args << "/Fe:" + dest;
#ifdef ECC_MSVC_LIB_DIRS
        args << "/link";
        for (const auto &path : Str(ECC_MSVC_LIB_DIRS).split('|', Qt::SkipEmptyParts))
            args << "/LIBPATH:" + QDir::toNativeSeparators(path);
#endif
#else
        args << "-Wl,-rpath," + kit.rpath << "-o" << dest;
#endif
    }
    linker.setProcessChannelMode(QProcess::MergedChannels);
    linker.start(kit.linker, args);
    if (!linker.waitForStarted() || !linker.waitForFinished(120000))
        fail("链接失败 " + linker.errorString() + "\n" + Str::fromUtf8(linker.readAll()));
    if (linker.exitStatus() != QProcess::NormalExit || linker.exitCode() != 0)
        fail(Str("链接失败，退出码 %1\n").arg(linker.exitCode()) + Str::fromUtf8(linker.readAll()));
}
} // namespace e
