#include "frontend.hpp"
#include "font.hpp"
#include <llvm/IR/PatternMatch.h>

namespace e::ir {
// Records and arrays may themselves own class instances.
Function *Generator::instanceFactory(const Slot &slot) const {
    auto t = slot.t == Array ? slot.elem : slot.t;
    return t >= Named && !slot.refField ? aggregates.constFind(t)->create : nullptr;
}
Slot Generator::used(Slot slot) {
    if (proc && instanceFactory(slot))
        instanceUses.append({b.GetInsertBlock(), slot.addr});
    return slot;
}
// E 5.9 constructs referenced variables at entry, in first reference order,
// and destroys them in the same order. A constant-dead branch does not count.
// Record actual slot uses during lowering, so a comment, a shadowed global,
// or a method with the same spelling cannot start an object's lifetime.
void Generator::initializeInstances(Instruction *entry) {
    if (instanceUses.isEmpty())
        return;
    QSet<BasicBlock *> reachable;
    QVector<BasicBlock *> pending{&fn->getEntryBlock()};
    while (!pending.isEmpty()) {
        auto block = pending.takeLast();
        if (reachable.contains(block))
            continue;
        reachable.insert(block);
        auto end = block->getTerminator();
        using namespace llvm::PatternMatch;
        BasicBlock *yes, *no;
        ConstantInt *condition;
        if (match(end, m_Br(m_ConstantInt(condition), yes, no))) {
            pending.append(condition->isZero() ? no : yes);
            continue;
        }
        for (unsigned i = 0; i < end->getNumSuccessors(); ++i)
            pending.append(end->getSuccessor(i));
    }
    QVector<Value *> ordered;
    QSet<Value *> seen;
    for (const auto &use : instanceUses) {
        auto value = use.second;
        if (!reachable.contains(use.first) || seen.contains(value))
            continue;
        seen.insert(value);
        if (auto local = localInstances.constFind(value); local != localInstances.cend()) {
            ordered.append(value);
            proc->instanceUses.append(instanceFactory(*local));
        } else if (isa<GlobalValue>(value))
            proc->instanceUses.append(value);
    }
    if (ordered.isEmpty())
        return;
    b.SetInsertPoint(entry);
    for (auto address : ordered)
        initialize(localInstances.value(address));
    for (auto end : exits) {
        b.SetInsertPoint(end);
        for (auto address : ordered)
            releaseSlot(address);
    }
}
QVector<Slot> Generator::globalInstances() {
    QHash<Value *, Slot> objects;
    for (const auto &slot : managedGlobals)
        if (instanceFactory(slot))
            objects.insert(slot.addr, slot);
    if (objects.isEmpty())
        return {};

    // Take roots from entry points, not from LLVM's use lists. Even an unused
    // class has a vtable, and a dead procedure can contain ordinary calls.
    QHash<Value *, QVector<Value *>> edges;
    for (const auto &method : methods)
        edges.insert(method.fn, method.instanceUses);
    for (const auto &a : aggregates) {
        auto &children = edges[a.create];
        if (a.base)
            children.append(aggregates[a.base].create);
        for (const auto &field : a.fields)
            if (auto factory = instanceFactory(field))
                children.append(factory);
    }
    // An instantiated class keeps its methods in declaration order, including
    // constructors, destructors and methods reached through virtual dispatch.
    for (const auto &unit : source.units)
        if (unit.head.directive == "类") {
            auto owner = key(unit.name());
            auto &children = edges[aggregates[userTypes[owner]].create];
            for (const auto &method : unit.methods)
                children.append(methods[owner + "." + key(method.name())].fn);
        }
    QVector<Value *> pending;
    for (auto it = eventHandlers.crbegin(); it != eventHandlers.crend(); ++it)
        pending.append(*it);
    for (const auto &method : methods)
        if (method.fn->hasExternalLinkage())
            pending.append(method.fn);
    if (auto start = function("_启动子程序"))
        pending.append(start->fn);
    auto init = project.index["模块初始化"].toArray();
    for (int i = init.size() - 1; i >= 0; --i)
        if (auto start = function(init.at(i).toString()))
            pending.append(start->fn);
    QSet<Value *> seen;
    QVector<Slot> ordered;
    while (!pending.isEmpty()) {
        auto value = pending.takeLast();
        if (seen.contains(value))
            continue;
        seen.insert(value);
        const auto uses = edges.value(value);
        // E 5.9 visits the globals mentioned by a procedure before descending
        // into its callees. The order is observable from _初始化 and _销毁.
        for (auto use : uses) {
            auto slot = objects.constFind(use);
            if (slot != objects.cend() && !seen.contains(use)) {
                seen.insert(use);
                ordered.append(*slot);
            }
        }
        for (auto it = uses.crbegin(); it != uses.crend(); ++it) {
            auto slot = objects.constFind(*it);
            if (slot == objects.cend())
                pending.append(*it);
            else
                pending.append(instanceFactory(*slot));
        }
    }
    return ordered;
}
void Generator::declareTypes() {
    auto add = [&](const Line &head, bool isClass) {
        auto name = head.name();
        // A wrapper class can have the same name as its SDK type. Keep
        // the qualified library name while the local class owns the short one.
        if (name.isEmpty() || name.contains('.') || userTypes.value(key(name)) >= Named ||
            basicId(name) != ~Id(0))
            head.error("类型名称为空或重复 " + name);
        auto t = T(Named + aggregates.size());
        userTypes[key(name)] = t;
        auto &a = aggregates[t];
        a.name = name;
        a.head = head;
        a.isClass = isClass;
        return t;
    };
    auto font = add(splitLine(".数据类型 字体", 1, "系统核心支持库"), false);
    runtimeTypes[font] = 0x10004;
    for (int i = 0; i < fontFields.size(); ++i)
        aggregates[font].members.append(
            splitLine(".成员 " + fontFields[i] + ", " + fontTypes[i], i + 2, "系统核心支持库"));
    T current = Void;
    for (const auto &l : source.declarations) {
        if (l.directive == "数据类型")
            current = add(l, false);
        else if (l.directive == "成员") {
            if (!current)
                l.error("请先声明数据类型");
            aggregates[current].members.append(l);
        } else
            current = Void;
    }
    for (auto &u : source.units)
        if (u.head.directive == "类")
            aggregates[add(u.head, true)].members = u.fields;
    for (auto &a : aggregates) {
        auto base = a.head.fields.value(1);
        if (a.isClass && !base.isEmpty()) {
            a.base = userTypes.value(key(base));
            if (a.base < Named || !aggregates[a.base].isClass)
                a.head.error("未找到基类 " + base);
        }
    }
}
bool Generator::derives(T t, T parent) const {
    for (int i = 0; t >= Named && i <= aggregates.size(); ++i) {
        if (t == parent)
            return true;
        t = aggregates.constFind(t)->base;
    }
    return false;
}
Proc *Generator::member(T t, const Str &name) {
    for (int i = 0; t >= Named && i <= aggregates.size(); ++i) {
        auto &a = aggregates[t];
        auto it = methods.find(key(a.name + "." + name));
        if (it != methods.end())
            return &it.value();
        t = a.base;
    }
    return nullptr;
}
void Generator::checkBaseField(T t, const Str &name) const {
    while (t >= Named && (t = aggregates.constFind(t)->base) != Void)
        if (aggregates.constFind(t)->index.contains(key(name)))
            fail("基类变量 " + name + " 只能在声明它的类中直接使用，请通过基类方法访问");
}
Slot Generator::field(V object, const Str &name) {
    require(object.t >= Named, "不能访问 " + typeName(object.t) + " 的成员 " + name);
    auto &a = aggregates[object.t];
    auto index = a.index.value(key(name), -1);
    if (index < 0 && a.name == "字体" && name.startsWith("_属性_00010004_"))
        index = name.section('_', 3).toInt(nullptr, 16) - 1;
    if (index < 0)
        checkBaseField(object.t, name);
    require(index < a.fields.size(), a.name + " 成员索引无效 " + name);
    require(index >= 0, a.name + " 没有成员 " + name);
    auto s = a.fields[index];
    s.addr = runtime("e_field", b.getPtrTy(), {object.v, b.getInt32(index)});
    return s;
}
V Generator::copyValue(V x) {
    // Assignment and return copy an instance without running its constructor.
    // An object just returned by a call is already an independent value.
    if (x.classTemporary)
        return x;
    if (x.t == Array || x.t == Binary || nativeObject(x.t) || x.t >= Named)
        return managedCall("e_copy", {x.v}, x.t, x.elem);
    return x;
}
namespace {
bool sameSignature(const Proc &a, const Proc &b) {
    if (a.ret != b.ret || a.returnElement != b.returnElement || a.params.size() != b.params.size())
        return false;
    for (int i = 0; i < a.params.size(); ++i) {
        auto &x = a.params[i], &y = b.params[i];
        if (x.t != y.t || x.ref != y.ref || x.elem != y.elem || x.optional != y.optional)
            return false;
    }
    return true;
}
} // namespace
void Generator::layout(T t, QSet<T> &active) {
    auto &a = aggregates[t];
    if (a.create)
        return;
    if (active.contains(t) || active.size() >= 128)
        a.head.error("类型循环包含或嵌套过深 " + a.name);
    active.insert(t);
    if (a.base) {
        layout(a.base, active);
        auto &base = aggregates[a.base];
        a.fields = base.fields;
        // Keep base storage at the same offsets, but not its private names.
        a.fieldNames = base.fieldNames;
        a.vtable = base.vtable;
    }
    for (const auto &l : a.members) {
        auto n = key(l.name());
        if (a.index.contains(n))
            l.error("成员重复 " + n);
        auto s = shape(l);
        if (!s.refField && s.t >= Named)
            layout(s.t, active);
        if (s.elem >= Named && !s.dims.contains(0))
            layout(s.elem, active);
        a.index[n] = a.fields.size();
        a.fieldNames.append(l.name());
        a.fields.append(s);
    }
    for (auto &f : methods) {
        if (f.owner != t)
            continue;
        auto name = f.method->name();
        if (name == "_初始化" || name == "_销毁") {
            if (f.ret != Void || !f.params.isEmpty())
                f.method->head.error("初始化与销毁方法不接受参数和返回值");
            continue;
        }
        auto prior = member(a.base, name);
        if (prior) {
            if (!sameSignature(f, *prior))
                f.method->head.error("覆盖方法与基类签名不一致 " + name);
            f.dispatch = prior->dispatch;
            a.vtable[f.dispatch] = &f;
        } else {
            f.dispatch = a.vtable.size();
            a.vtable.append(&f);
        }
    }
    auto make = FunctionType::get(b.getPtrTy(), {}, false);
    a.create = Function::Create(make, Function::InternalLinkage, "new." + a.name.toStdString(), module);
    if (a.isClass) {
        auto drop = FunctionType::get(b.getVoidTy(), {b.getPtrTy()}, false);
        a.destroy =
            Function::Create(drop, Function::InternalLinkage, "drop." + a.name.toStdString(), module);
    }
    active.remove(t);
}
void Generator::constructor(T t) {
    auto &a = aggregates[t];
    a.table = zero(Pointer);
    if (!a.vtable.isEmpty()) {
        SmallVector<Constant *, 16> functions;
        // A linked program fills these slots after it has discovered the
        // reachable virtual calls. Taking every address here would pull in
        // all methods of every instantiated module class.
        for (auto f : a.vtable)
            functions.push_back(project.linkedSources.isEmpty() ? f->fn : zero(Pointer));
        auto type = ArrayType::get(b.getPtrTy(), functions.size());
        a.table = new GlobalVariable(module, type, true, GlobalValue::InternalLinkage,
                                     ConstantArray::get(type, functions), "vtable." + a.name.toStdString());
    }
    fn = a.create;
    at(block("entry"));
    auto drop = a.destroy ? static_cast<Value *>(a.destroy) : zero(Pointer);
    std::string kinds;
    for (const auto &s : a.fields)
        kinds.push_back(managed(s.t) ? (s.refField ? 2 : 1) : 0);
    auto object = runtime("e_record", b.getPtrTy(),
                          {b.getInt32(a.fields.size()), b.CreateGlobalString(kinds), a.table,
                           b.getInt32(a.vtable.size()), drop});
    QVector<T> chain;
    for (auto n = t; n; n = aggregates[n].base)
        chain.prepend(n);
    auto special = [&](T n, const Str &name, Value *instance) {
        auto f = methods.find(key(aggregates[n].name + "." + name));
        if (f != methods.end())
            b.CreateCall(f->fn, {instance});
    };
    // The original runtime prepares every field before entering any
    // _初始化 method. Virtual calls use the final object's method table
    // throughout construction and destruction, including in a base method.
    for (int i = 0; i < a.fields.size(); ++i) {
        auto s = a.fields[i];
        if (s.t != Array && s.t < Native)
            continue;
        s.addr = runtime("e_field", b.getPtrTy(), {object, b.getInt32(i)});
        initialize(s);
    }
    if (a.isClass)
        for (auto n : chain)
            special(n, "_初始化", object);
    b.CreateRet(object);
    if (a.destroy) {
        fn = a.destroy;
        at(block("entry"));
        auto instance = fn->getArg(0);
        for (auto it = chain.crbegin(); it != chain.crend(); ++it)
            special(*it, "_销毁", instance);
        b.CreateRetVoid();
    }
    fn = nullptr;
}
void Generator::defineTypes() {
    QSet<T> active;
    auto ids = aggregates.keys();
    for (auto t : ids)
        layout(t, active);
    if (project.linkedSources.isEmpty())
        for (auto t : ids)
            constructor(t);
}
} // namespace e::ir
