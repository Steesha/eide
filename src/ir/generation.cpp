#include "frontend.hpp"
#include <llvm/Transforms/Utils/Local.h>

namespace e::ir {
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
    const bool isModule = project.isModule();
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
