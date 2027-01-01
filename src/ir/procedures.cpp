#include "frontend.hpp"

namespace e::ir {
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
} // namespace e::ir
