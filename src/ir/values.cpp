#include "frontend.hpp"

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
} // namespace e::ir
