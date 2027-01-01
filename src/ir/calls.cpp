#include "frontend.hpp"
#include "support.hpp"

namespace e::ir {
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
} // namespace e::ir
