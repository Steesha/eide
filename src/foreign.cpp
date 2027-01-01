#include "frontend.hpp"
#include "dependencies.hpp"
#include "foreign_layout.hpp"

namespace e::ir {
namespace {
Str literalName(Str s) {
    return (s.startsWith('"') || s.startsWith("“")) ? unquote(s) : s;
}
// Compute offsets with the target DataLayout. Neither the host compiler's
// sizeof nor the runtime Record layout describes a 32-bit Windows structure.
class ForeignLayout {
    Generator &g;
    const Line &parameter;
    const DataLayout &layout;
    const bool ansi;
    SmallVector<uint32_t, 64> words;
    Type *append(T t, const Slot *array = nullptr, unsigned depth = 0) {
        if (depth > 128 || words.size() > 1024 * 1024)
            parameter.error("外部命令的数据类型过于复杂 " + parameter.name());
        size_t start = words.size();
        words.resize(start + abi::Header, 0);
        Type *result = nullptr;
        // A legacy DLL text field already holds an LPSTR, even when the
        // source member is marked 参考. Do not introduce a second pointer.
        if (array && array->refField && !(ansi && t == Text)) {
            if (!numeric(t) && t != Date && t != Bool && t < Named)
                parameter.error("外部参数 " + parameter.name() + " 不支持该类型的参考成员 " +
                                g.typeName(t));
            words[start + abi::Kind] = abi::Reference;
            append(t, nullptr, depth + 1);
            result = g.type(Pointer);
        } else if (t == Array) {
            words[start + abi::Kind] = abi::Array;
            uint64_t count = depth ? 1 : 0;
            for (int n : array->dims) {
                if (n <= 0 || count > abi::maxBytes / uint64_t(n))
                    parameter.error("外部命令的结构内只支持定长数组 " + parameter.name());
                count *= n;
            }
            words[start + abi::Count] = uint32_t(count);
            auto element = append(array->elem, nullptr, depth + 1);
            result = ArrayType::get(element, count);
        } else if (t >= Named) {
            const auto &a = g.aggregates.constFind(t).value();
            if (a.isClass || a.fields.isEmpty())
                parameter.error("外部参数 " + parameter.name() + " 不支持类或空结构 " + a.name);
            words[start + abi::Kind] = abi::Record;
            words[start + abi::Count] = a.fields.size();
            SmallVector<Type *, 16> fields;
            for (const auto &s : a.fields)
                fields.push_back(append(s.t, &s, depth + 1));
            auto structure = StructType::get(g.ctx, fields);
            auto offsets = layout.getStructLayout(structure);
            size_t child = start + abi::Header;
            for (unsigned i = 0; i < fields.size(); ++i) {
                words[child + abi::Offset] = uint32_t(offsets->getElementOffset(i));
                child += words[child + abi::Span];
            }
            result = structure;
        } else if (t == Text || t == Binary) {
            words[start + abi::Kind] = t == Binary ? abi::Bytes : ansi ? abi::AnsiText : abi::Utf8Text;
            result = g.type(Pointer);
        } else {
            if (!numeric(t) && t != Bool && t != Date && t != Pointer)
                parameter.error("外部参数 " + parameter.name() + " 暂不支持该类型的原生内存布局 " +
                                g.typeName(t));
            words[start + abi::Kind] = t == Bool ? abi::Boolean : abi::Scalar;
            result = g.type(t == Bool ? Int : t);
        }
        auto bytes = layout.getTypeAllocSize(result).getFixedValue();
        if (bytes > abi::maxBytes)
            parameter.error("外部参数过大 " + parameter.name());
        words[start + abi::Size] = uint32_t(bytes);
        words[start + abi::Span] = uint32_t(words.size() - start);
        return result;
    }

public:
    ForeignLayout(Generator &g, const Line &p, bool ansi)
        : g(g), parameter(p), layout(g.module.getDataLayout()), ansi(ansi) {}
    Value *get(T t, bool array) {
        auto name = std::string(array ? "abi.array." : "abi.record.") + std::to_string(t) +
                    (ansi ? ".ansi" : ".utf8");
        if (auto cached = g.module.getGlobalVariable(name, true))
            return cached;
        Slot root(Array, nullptr, t);
        append(array ? Array : t, &root);
        auto data = ConstantDataArray::get(g.ctx, ArrayRef<uint32_t>(words));
        return new GlobalVariable(g.module, data->getType(), true, GlobalValue::PrivateLinkage, data, name);
    }
};
Str prototype(const Foreign &f) {
    auto name = f.head.fields.value(1);
    for (auto &l : f.parameters) {
        auto flags = l.fields.value(2);
        name += "," + l.fields.value(1);
        if (flags.contains("参考"))
            name += "&";
        if (flags.contains("数组"))
            name += "[]";
        if (flags.contains("可空"))
            name += "?";
    }
    return name;
}
} // namespace
void Generator::declareImports() {
    QMap<Str, Str> contracts;
    for (int i = 0; i < source.declarations.size(); ++i) {
        auto &l = source.declarations.at(i);
        if (l.directive != "DLL命令" && l.directive != "外部命令")
            continue;
        auto name = key(l.name());
        auto target = externalPlatform(l);
        auto library = literalName(l.fields.value(2));
        // Some imported Win32 declarations leave the DLL unspecified. Keep
        // them readable and diagnose the missing library at an actual call.
        if (name.isEmpty() || (library.isEmpty() && l.directive != "DLL命令"))
            l.error("需要指定外部命令名和动态库文件名");
        if (target != "Windows" && library.endsWith(".dll", Qt::CaseInsensitive))
            l.error("DLL 文件只适用于 Windows");
        Foreign f{l, {}};
        while (i + 1 < source.declarations.size() && source.declarations[i + 1].directive == "参数")
            f.parameters.append(source.declarations.at(++i));
        auto shape = prototype(f);
        if (contracts.contains(name) && contracts.value(name) != shape)
            l.error("外部命令在各平台的参数及返回类型必须一致 " + l.name());
        contracts[name] = shape;
        if (target != buildTarget.system)
            continue;
        if (imports.contains(name))
            l.error("外部命令重名 " + l.name());
        imports[name] = std::move(f);
    }
}
// A procedure pointer remains a C entry point inside the program and its
// support libraries. Windows x86 API callbacks instead pop their arguments.
// Legacy modules often store &procedure in a field before passing its numeric
// address to a DLL, so the callee is not always known at the conversion site.
Value *Generator::dllAddress(Value *pointer) {
    if (buildTarget.system != "Windows" || buildTarget.cpu != "x86")
        return pointer;
    if (!win32Callbacks) {
        auto signature = FunctionType::get(type(Pointer), {type(Pointer)}, false);
        win32Callbacks =
            Function::Create(signature, Function::InternalLinkage, "win32.callback.address", module);
    }
    return b.CreateCall(win32Callbacks, {pointer});
}

void Generator::defineWin32Callbacks() {
    if (!win32Callbacks)
        return;
    if (win32Callbacks->use_empty()) {
        win32Callbacks->eraseFromParent();
        return;
    }
    // Wait until module reachability is settled. Only adapt procedures
    // whose address was actually taken, with by-value scalar signatures.
    IRBuilder<> lookup(BasicBlock::Create(ctx, "entry", win32Callbacks));
    auto pointer = win32Callbacks->getArg(0);
    Value *result = pointer;
    auto scalar = [](T t) {
        return numeric(t) || t == Bool || t == Date;
    };
    auto abiType = [&](T t) {
        return type(t == Bool ? Int : t);
    };
    for (const auto &f : methods) {
        if (f.owner || f.fn->empty() || !f.fn->hasAddressTaken() || (f.ret != Void && !scalar(f.ret)))
            continue;
        SmallVector<Type *, 8> types;
        for (const auto &p : f.params) {
            if (p.indirect || p.optional || !scalar(p.t))
                break;
            types.push_back(abiType(p.t));
        }
        if (int(types.size()) != f.params.size())
            continue;
        auto sig = FunctionType::get(abiType(f.ret), types, false);
        auto entry = Function::Create(sig, Function::InternalLinkage, "win32.callback", module);
        win32Aliases.insert(f.fn, entry);
        entry->setCallingConv(CallingConv::X86_StdCall);
        IRBuilder<> call(BasicBlock::Create(ctx, "entry", entry));
        SmallVector<Value *, 8> args;
        for (int i = 0; i < f.params.size(); ++i) {
            Value *arg = entry->getArg(i);
            args.push_back(f.params[i].t == Bool ? call.CreateIsNotNull(arg) : arg);
        }
        auto value = call.CreateCall(f.fn, args);
        if (f.ret == Void)
            call.CreateRetVoid();
        else if (f.ret == Bool)
            call.CreateRet(call.CreateZExt(value, type(Int)));
        else
            call.CreateRet(value);
        result = lookup.CreateSelect(lookup.CreateICmpEQ(pointer, f.fn), entry, result);
    }
    lookup.CreateRet(result);
}

V Generator::invokeExternal(const Foreign &target, const QVector<Expr> &args) {
    auto &head = target.head;
    auto &f = head.fields;
    auto library = literalName(f.value(2)), symbol = literalName(f.value(3));
    if (library.isEmpty())
        head.error("需要指定动态库文件名 " + head.name());
    if (symbol.isEmpty())
        symbol = head.name();
    bool ansi = head.directive == "DLL命令";
    auto ret = resolve(f.value(1), true);
    if (ret != Void && ret != Pointer && ret != Text && !numeric(ret) && ret != Bool && ret != Date)
        head.error("外部命令暂不支持此返回类型 " + typeName(ret));
    auto abiType = [&](T t) {
        return type(t == Bool ? Int : t);
    };
    if (args.size() > target.parameters.size())
        fail(head.name() + " 参数过多");
    SmallVector<Type *, 8> types;
    SmallVector<Value *, 8> values;
    SmallVector<Value *, 4> releases;
    Value *buffers = nullptr;
    auto buffer = [&](T t, Value *address, Value *input = nullptr) {
        if (!buffers)
            buffers = managedCall("e_native_begin", {}, Binary).v;
        std::uint32_t kind = t == Binary ? abi::Bytes : ansi ? abi::AnsiText : abi::Utf8Text;
        if (ansi)
            kind |= abi::nullIfUnset;
        if (!address)
            return runtime("e_native_input", type(Pointer), {buffers, input, b.getInt32(kind)});
        return runtime("e_native_buffer", type(Pointer), {buffers, address, b.getInt32(kind)});
    };
    QMap<Value *, Value *> booleans;
    QMap<Value *, QPair<Value *, Value *>> interfaces;
    QMap<Value *, Value *> variants;
    QVector<QPair<Slot, Slot>> widened;
    for (int i = 0; i < target.parameters.size(); ++i) {
        auto &l = target.parameters[i];
        auto flags = l.fields.value(2);
        auto t = resolve(l.fields.value(1));
        bool ref = flags.contains("参考");
        const bool array = flags.contains("数组");
        const bool aggregate = array || t >= Named;
        const bool automation =
            ansi && !array && nativeObject(t) && nativeTypes[t].create->getName() == "e_com_new";
        const bool variant = ansi && (ref || array) && nativeObject(t) &&
                             nativeTypes[t].create->getName() == "e_variant_new";
        if (t == Widget || t == Dynamic || (nativeObject(t) && !automation && !variant))
            l.error("外部参数 " + l.name() + " 暂不支持该类型的原生内存布局");
        types.push_back(ref || aggregate ? type(Pointer) : abiType(t));
        if (i >= args.size() || args[i].empty()) {
            require(flags.contains("可空"), head.name() + " 缺少参数 " + l.name());
            values.push_back(Constant::getNullValue(types.back()));
        } else if (variant) {
            auto slot = address(args.at(i));
            require(array ? (slot.t == Array && slot.elem == t) : slot.t == t,
                    "变体型参数类型不匹配 " + l.name());
            auto &arg = variants[slot.addr];
            if (!arg)
                arg = managedCall("e_variant_argument", {load(slot).v, b.getInt32(array)}, Binary).v;
            values.push_back(runtime("e_variant_pointer", type(Pointer), {arg}));
        } else if (automation) {
            Value *arg = nullptr;
            if (ref) {
                auto slot = address(args.at(i));
                require(slot.t == t, "COM 输出参数需要对象变量 " + l.name());
                auto &item = interfaces[slot.addr];
                if (!item.first) {
                    item.first = load(slot).v;
                    item.second = managedCall("e_com_argument", {item.first, b.getInt32(1)}, Binary).v;
                }
                arg = item.second;
            } else {
                auto obj = convert(expr(args.at(i)), t);
                arg = managedCall("e_com_argument", {obj.v, b.getInt32(0)}, Binary).v;
            }
            values.push_back(runtime("e_com_pointer", type(Pointer), {arg, b.getInt32(ref)}));
        } else if (aggregate) {
            auto layout = ForeignLayout(*this, l, ansi).get(t, array);
            const auto &x = args.at(i);
            auto value = array && x.kind == Expr::Array ? arrayLiteral(x, t)
                         : ref && referenceable(x)      ? load(address(x))
                                                        : expr(x);
            require(array ? (value.t == Array && value.elem == t) : value.t == t,
                    "外部参数类型不匹配 " + l.name());
            if (!buffers)
                buffers = managedCall("e_native_begin", {}, Binary).v;
            values.push_back(runtime("e_native_arg", type(Pointer), {buffers, value.v, layout}));
        } else if (ref) {
            const auto &x = args.at(i);
            if ((t == Text || t == Binary) && !referenceable(x)) {
                auto value = t == Binary ? binaryLiteral(x) : convert(expr(x), t);
                values.push_back(buffer(t, nullptr, value.v));
                continue;
            }
            auto slot = referenceable(x) ? address(x) : temporaryArgument(convert(expr(x), t), releases);
            // An integer output cannot be written over a byte or a short.
            // Widen in a distinct cell and copy the result back at the
            // original width. Aliases with the same ABI type share a cell.
            if (ansi && slot.t >= Byte && slot.t < t && t <= Long) {
                auto dest = slot;
                for (auto &entry : widened)
                    if (entry.first.addr == dest.addr && entry.second.t == t) {
                        slot = entry.second;
                        break;
                    }
                if (slot.t != t) {
                    slot = temporaryArgument(convert(load(dest), t), releases);
                    widened.append({dest, slot});
                }
            }
            // A narrower integer reference aliases the low bytes, just as
            // in an ordinary 易语言 call. Preserve the untouched high bytes.
            bool lowPart = ansi && t >= Byte && t < slot.t && slot.t <= Long &&
                           module.getDataLayout().isLittleEndian();
            require(slot.t == t || lowPart, "传址参数类型不匹配 " + l.name());
            if (t == Text || t == Binary) {
                // The legacy declaration passes a caller-sized char buffer,
                // not the address of the managed string object.
                values.push_back(buffer(t, slot.addr));
            } else if (t == Bool) {
                auto &storage = booleans[slot.addr];
                if (!storage) {
                    storage = alloc(type(Int), "native.bool");
                    b.CreateStore(b.CreateZExt(b.CreateLoad(type(Bool), slot.addr), type(Int)), storage);
                }
                values.push_back(storage);
            } else
                values.push_back(slot.addr);
        } else {
            auto value = t == Binary ? binaryLiteral(args.at(i)) : convert(expr(args.at(i)), t);
            if (t == Text || t == Binary) {
                // Win32 declarations often omit 参考 on LPSTR and BYTE*.
                // Use the original slot without evaluating the expression
                // twice. Non-variable arguments need only a writable copy.
                if (ansi)
                    values.push_back(
                        buffer(t, referenceable(args.at(i)) ? value.sourceSlot : nullptr, value.v));
                else
                    values.push_back(runtime("e_native_bytes", type(Pointer), {value.v}));
            } else if (t == Pointer && ansi)
                values.push_back(dllAddress(convert(value, Pointer).v));
            else if (t == Bool)
                values.push_back(convert(value, Int).v);
            else
                values.push_back(value.v);
        }
    }
    // Dynamic loading is deliberately confined to the generated executable.
    // Import, signature lookup and LLVM verification never load user binaries.
    auto ptr = runtime("e_native_symbol", type(Pointer), {str(library), str(symbol)});
    auto signature = FunctionType::get(abiType(ret), types, false);
    auto result = b.CreateCall(signature, ptr, values);
    if (ansi && buildTarget.cpu == "x86")
        result->setCallingConv(CallingConv::X86_StdCall);
    runtime("e_native_save_error", type(Void), {});
    if (buffers)
        runtime("e_native_end", type(Void), {buffers});
    for (auto arg : variants)
        runtime("e_variant_result", type(Void), {arg});
    for (const auto &entry : interfaces)
        runtime("e_com_result", type(Void), {entry.first, entry.second});
    for (auto it = booleans.cbegin(); it != booleans.cend(); ++it)
        b.CreateStore(b.CreateIsNotNull(b.CreateLoad(type(Int), it.value())), it.key());
    for (const auto &entry : widened)
        assign(entry.first, load(entry.second));
    for (auto it = releases.rbegin(); it != releases.rend(); ++it)
        releaseSlot(*it);
    if (ret == Text)
        return managedCall("e_native_string", {result, b.getInt32(ansi)});
    if (ret == Bool)
        return convert({Int, result}, Bool);
    if (ret == Void)
        return {};
    return {ret, result};
}
} // namespace e::ir
