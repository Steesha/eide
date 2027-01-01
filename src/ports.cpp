#include "frontend.hpp"
#include "support.hpp"
#include "libs/catalog.hpp"
#include <algorithm>

namespace e::ir {
void Generator::importEnums(const Library &lib) {
    for (auto it = lib.enums.cbegin(); it != lib.enums.cend(); ++it) {
        auto name = lib.types.value(it.key() - 1);
        if (name.isEmpty())
            continue;
        if (!userTypes.contains(key(name)))
            userTypes[key(name)] = Int;
        userTypes[key(lib.name + "." + name)] = Int;
        for (auto e = it->cbegin(); e != it->cend(); ++e) {
            // SDK key enums can distinguish e.g. 键A and 键a. Keep normal
            // case-insensitive matching as a fallback for other constants.
            auto symbol = name + "." + e.key();
            exactConstants[symbol] = e.value();
            libraryConstants[key(symbol)] = e.value();
        }
    }
}
void Generator::addLibrary(const Library &lib) {
    // Link only compiled-in symbols. Neither a legacy library nor an editing
    // snapshot gets to choose a symbol or a C calling convention.
    const bool core = !lib.name.compare("krnln", Qt::CaseInsensitive) &&
                      (lib.guid.isEmpty() || key(lib.guid) == "d09f2340818511d396f6aaf844c7e325");
    const auto registered = core ? catalog::wedbLibrary() : nativeLibrary(lib.name, lib.guid);
    const auto &port =
        lib.sourceProject.isEmpty() || lib.sourceProject == registered.sourceProject ? registered : lib;
    // An .ec and its importing application can both list the same SDK.
    // They must share one set of native type IDs and component bindings.
    if (!port.name.isEmpty()) {
        const auto id = key(port.name);
        auto linked = linkedPorts.constFind(id);
        if (linked != linkedPorts.cend()) {
            require(*linked == port.sourceProject, "同名支持库来自不同工程 " + port.name);
            return;
        }
        linkedPorts.insert(id, port.sourceProject);
    }
    const Id libraryId = core ? 1 : nextLibraryId++;
    require(libraryId < 0x4000, "引用的支持库过多");
    const bool sourcePort = !port.sourceProject.isEmpty();
    const auto binding = sourcePort ? NativeCommand::Source : NativeCommand::Runtime;
    if (sourcePort) {
        const auto &module = port.sourceModule.isEmpty() ? port.name : port.sourceModule;
        if (!sourceLibraries.contains(module))
            sourceLibraries.append(module);
        // The entry may be called through a member or an imported module.
        // Compile cancellation points and shut down workers before globals.
        if (!isSupport(project))
            for (const auto &sig : port.signatures) {
                if (!sig.abi)
                    continue;
                for (const auto &arg : sig.abi->parameters)
                    if (arg.flags & catalog::threadEntry)
                        threads = true;
            }
    }
    for (const auto i : port.widgetTypes) {
        auto name = port.types.value(i - 1);
        require(!name.isEmpty() && !widgetLibraries.contains(name), "支持库组件名重复 " + name);
        widgetLibraries.insert(name, port);
        runtimeWidgets[name] = (libraryId << 16) | Id(i);
    }
    QMap<Id, T> types;
    for (auto it = port.nativeTypes.cbegin(); it != port.nativeTypes.cend(); ++it) {
        auto name = port.types.value(it.key() - 1);
        auto qualified = key(lib.name + "." + name);
        require(!name.isEmpty() && !userTypes.contains(qualified), "支持库类型名重复 " + qualified);
        T t = T(Native + nativeTypes.size());
        require(t < Named, "支持库类型数量超限");
        runtimeTypes[t] = (libraryId << 16) | Id(it.key());
        auto &native = nativeTypes[t];
        native.name = name;
        native.events = port.events.value(it.key());
        native.eventSignatures = port.eventSignatures.value(it.key());
        native.component = port.nativeComponents.contains(it.key()) || !native.events.isEmpty();
        native.writable = port.writableProperties.value(it.key());
        auto properties = port.props.value(it.key()), kinds = port.propTypes.value(it.key());
        for (int i = 0; i < properties.size(); ++i)
            if (!properties[i].isEmpty() && !kinds.value(i).isEmpty())
                native.properties.insert(properties[i], kinds.at(i));
        auto factory = it.value().toLatin1();
        auto signature = FunctionType::get(b.getPtrTy(), {}, false);
        native.create =
            cast<Function>(module.getOrInsertFunction(factory.constData(), signature).getCallee());
        userTypes[qualified] = t;
        if (!userTypes.contains(key(name)))
            userTypes[key(name)] = t;
        types[it.key()] = t;
    }
    for (int index = 1; index <= port.types.size(); ++index) {
        if (!port.nativeRecords.contains(index))
            continue;
        const auto name = port.types.at(index - 1);
        auto qualified = key(lib.name + "." + name);
        auto fields = port.props.value(index), kinds = port.propTypes.value(index);
        require(!name.isEmpty() && !userTypes.contains(qualified) && fields.size() == kinds.size(),
                "支持库数据类型定义错误 " + qualified);
        auto t = T(Named + aggregates.size());
        runtimeTypes[t] = (libraryId << 16) | Id(index);
        auto &a = aggregates[t];
        a.name = name;
        a.head = splitLine(".数据类型 " + name, 1, lib.name);
        for (int i = 0; i < fields.size(); ++i) {
            auto kind = kinds[i];
            const bool array = kind.endsWith("[]");
            if (array)
                kind.chop(2);
            int id = port.types.indexOf(kind) + 1;
            if (port.nativeRecords.contains(id) || port.nativeTypes.contains(id) || port.enums.contains(id))
                kind = lib.name + "." + kind;
            a.members.append(splitLine(".成员 " + fields[i] + ", " + kind + (array ? ", , \"0\"" : ""),
                                       i + 2, lib.name));
        }
        userTypes[qualified] = t;
        if (!userTypes.contains(key(name)))
            userTypes[key(name)] = t;
        types[index] = t;
    }
    for (auto it = port.enums.cbegin(); it != port.enums.cend(); ++it)
        types[it.key()] = Int;
    for (auto it = types.cbegin(); it != types.cend(); ++it) {
        if (!nativeObject(it.value()))
            continue;
        auto &members = nativeTypes[it.value()].methods;
        for (auto i : port.members.value(it.key())) {
            if (port.unavailableCommands.contains(i)) {
                nativeTypes[it.value()].unavailable[key(port.commands.value(i))] =
                    port.unavailableCommands.value(i);
                continue;
            }
            auto symbol = port.nativeSymbols.value(i);
            if (symbol.isEmpty())
                continue;
            auto name = port.commands.value(i);
            auto sig = port.signatures.value(i);
            require(sig.abi.has_value(), "支持库方法缺少命令原型 " + name);
            members.insert(key(name), {symbol, port.name, name, *sig.abi, types, binding, i});
        }
    }
    for (int i = 0; i < lib.commands.size(); ++i) {
        const auto &name = lib.commands.at(i);
        if (name.isEmpty() || lib.group.value(i) <= 0 || nativeCommands.contains(key(name)))
            continue;
        auto symbol = port.nativeSymbols.value(i);
        if (!symbol.isEmpty() && port.commands.value(i) == name) {
            auto sig = port.signatures.value(i);
            require(sig.abi.has_value(), "支持库缺少命令原型 " + name);
            const auto target = port.compilerCommands.contains(i) ? NativeCommand::Intrinsic : binding;
            nativeCommands.insert(key(name), {symbol, lib.name, name, *sig.abi, types, target, i});
            if (!isSupport(project) && (symbol == "e_thread_start" || symbol == "e_thread_start_values"))
                threads = true;
        } else if (lib.name.compare("krnln", Qt::CaseInsensitive))
            unported.insert(key(name), lib.name);
    }
    for (auto it = port.constantValues.cbegin(); it != port.constantValues.cend(); ++it) {
        libraryConstants[key(it.key())] = it.value();
        exactConstants[it.key()] = it.value();
    }
    importEnums(lib);
}

V Generator::nativeProperty(V object, const Str &name, const V *input) {
    const auto &api = nativeTypes[object.t];
    auto kind = api.properties.value(name);
    require(!kind.isEmpty(), api.name + " 没有此属性 " + name);
    auto t = resolve(kind);
    require(t >= Byte && t <= Binary, "支持库属性类型暂不支持 " + kind);
    auto slot = alloc(type(t), "native.property");
    if (input) {
        require(api.writable.contains(name), api.name + "." + name + " 属性只读");
        auto v = convert(*input, t);
        b.CreateStore(v.v, slot);
        runtime("e_native_put", type(Void), {object.v, str(name), slot, b.getInt32(t)});
        return {};
    }
    b.CreateStore(zero(t), slot);
    runtime("e_native_get", type(Void), {object.v, str(name), slot, b.getInt32(t)});
    auto value = b.CreateLoad(type(t), slot);
    if (managed(t))
        temps.append(value);
    return {t, value};
}

V Generator::special(const Str &name, const QVector<Expr> &args) {
    require(args.size() <= 512, name + " 参数过多");
    if (name == "验证") {
        Value *failed = b.getFalse();
        for (auto &arg : args) {
            if (arg.empty())
                continue;
            auto value = expr(arg);
            Value *empty = nullptr;
            if (value.t == Text || value.t == Binary || value.t == Array) {
                auto count = runtime(value.t == Array ? "e_count" : "e_len", type(Int),
                                     {value.v, b.getInt32(value.t == Binary)});
                empty = b.CreateIsNull(count);
            } else if (value.t == Float || value.t == Real) {
                auto real = convert(value, Real).v;
                empty = b.CreateAnd(b.CreateFCmpOGT(real, ConstantFP::get(type(Real), -0.00001)),
                                    b.CreateFCmpOLT(real, ConstantFP::get(type(Real), 0.00001)));
            } else if (value.t == Date)
                empty = b.CreateFCmpOEQ(value.v, zero(Date));
            else if (value.t != Void)
                empty = b.CreateIsNull(value.v);
            else
                fail("验证不接受无返回值命令");
            failed = b.CreateOr(failed, empty);
        }
        if (debug)
            runtime("e_trace_break", type(Void), {b.CreateZExt(failed, type(Int)), b.getInt32(1)});
        return {};
    }
    bool write = name == "调试输出";
    require(write || (!args.isEmpty() && !args.first().empty()), "取文本需要原始文本");
    auto refs = ArrayType::get(type(Text), qMax(1, args.size()));
    auto values = alloc(refs, "format.args");
    QVector<Value *> kinds;
    for (int i = 0; i < args.size(); ++i) {
        auto value = args[i].empty() ? literal("") : expr(args[i]);
        auto t = value.t;
        if (t == Array) {
            require(value.elem >= Byte && value.elem <= Binary, "格式化数组只支持基本类型");
            kinds << b.getInt32(256 + value.elem);
        } else {
            if (t != Binary)
                value = toText(value);
            kinds << b.getInt32(t);
        }
        b.CreateStore(value.v, b.CreateInBoundsGEP(refs, values, {b.getInt32(0), b.getInt32(i)}));
    }
    auto result = managedCall("e_spec_text", {b.getInt32(write), b.getInt32(args.size()),
                                              kinds.isEmpty() ? zero(Pointer) : indices(kinds), values});
    if (!write)
        return result;
    runtime("e_print", type(Void), {result.v, b.getInt32(1)});
    return {};
}
Value *Generator::checkedThreadEntry(const Expr &arg, bool hasValue) {
    // Always cross the native boundary with void(i32). A literal source
    // procedure reference lets us check the signature before LLVM IR is
    // emitted, even if the procedure does not take an argument.
    require(arg.kind == Expr::Pointer, "启动线程需要 &子程序名");
    auto target = function(arg.text);
    require(target && !target->owner, "启动线程需要普通子程序");
    require(target->params.size() == int(hasValue) &&
                (!hasValue || (target->params[0].t == Int && !target->params[0].indirect &&
                               !target->params[0].optional)),
            "线程子程序应当无参数或接收一个整数型参数，且与启动线程的第二个参数一致");
    if (proc)
        instanceUses.append({b.GetInsertBlock(), target->fn});
    auto outer = b.saveIP();
    auto signature = FunctionType::get(type(Void), {type(Int)}, false);
    auto entry = Function::Create(signature, Function::InternalLinkage, "thread.entry", module);
    b.SetInsertPoint(BasicBlock::Create(ctx, "entry", entry));
    SmallVector<Value *, 1> pass;
    if (hasValue)
        pass.push_back(entry->getArg(0));
    auto result = b.CreateCall(target->fn, pass);
    if (managed(target->ret))
        runtime("e_release", type(Void), {result});
    b.CreateRetVoid();
    b.restoreIP(outer);
    return entry;
}

Value *Generator::localWorker(Value *pointer) {
    if (!workerLookup) {
        auto sig = FunctionType::get(type(Pointer), {type(Pointer)}, false);
        workerLookup = Function::Create(sig, Function::InternalLinkage, "worker.lookup", module);
    }
    return b.CreateCall(workerLookup, {pointer});
}

void Generator::defineWorkerLookup() {
    if (!workerLookup)
        return;
    if (workerLookup->use_empty()) {
        workerLookup->eraseFromParent();
        return;
    }
    IRBuilder<> lookup(BasicBlock::Create(ctx, "entry", workerLookup));
    Value *result = zero(Pointer);
    auto signature = FunctionType::get(type(Void), {type(Pointer)}, false);
    // Only named local procedures whose address was taken can get an
    // adapter. Unbox into the exact LLVM signature, never reinterpret a
    // runtime value as code. Optional or borrowed slots cannot outlive a call.
    auto outer = b.saveIP();
    for (const auto &f : methods) {
        if (f.owner || f.fn->empty() || !f.fn->hasAddressTaken() || f.ret > Date ||
            f.params.size() > int(maxWorkerArgs))
            continue;
        if (std::any_of(f.params.cbegin(), f.params.cend(), [](const Parameter &p) {
                return p.indirect || p.optional || p.t < Byte || p.t > Binary;
            }))
            continue;
        auto entry = Function::Create(signature, Function::InternalLinkage, "worker.entry", module);
        b.SetInsertPoint(BasicBlock::Create(ctx, "entry", entry));
        SmallVector<Value *, maxWorkerArgs> pass, cleanup;
        uint32_t kinds[maxWorkerArgs] = {};
        for (int i = 0; i < f.params.size(); ++i) {
            const auto t = f.params[i].t;
            kinds[i] = t;
            auto box =
                b.CreateLoad(type(Pointer), b.CreateGEP(type(Pointer), entry->getArg(0), b.getInt32(i)));
            auto slot = b.CreateAlloca(type(t));
            b.CreateStore(zero(t), slot);
            runtime("e_unbox", type(Void), {box, slot, b.getInt32(t)});
            auto value = b.CreateLoad(type(t), slot);
            pass.push_back(value);
            if (managed(t))
                cleanup.push_back(value);
        }
        b.CreateCall(f.fn, pass);
        for (auto value : cleanup)
            runtime("e_release", type(Void), {value});
        b.CreateRetVoid();
        // Same layout as WorkerSignature in the thread runtime.
        auto layout = ConstantStruct::getAnon(
            {entry, b.getInt32(f.params.size()), ConstantDataArray::get(ctx, ArrayRef<uint32_t>(kinds))});
        auto descriptor = new GlobalVariable(module, layout->getType(), true, GlobalValue::PrivateLinkage,
                                             layout, "worker.signature");
        result =
            lookup.CreateSelect(lookup.CreateICmpEQ(workerLookup->getArg(0), f.fn), descriptor, result);
    }
    b.restoreIP(outer);
    lookup.CreateRet(result);
}

Value *Generator::checkedCallback(const Expr &arg, bool withInteger) {
    if (arg.kind == Expr::Pointer) {
        const auto callback = function(arg.text);
        bool valid = callback && !callback->owner && callback->ret == Void &&
                     callback->params.size() == int(withInteger);
        if (valid && withInteger) {
            const auto &p = callback->params.first();
            valid = p.t == Int && !p.indirect && !p.optional;
        }
        require(valid, withInteger ? "支持库回调需要接收一个整数型参数的无返回值普通子程序"
                                   : "支持库回调需要 &普通无参无返回值子程序");
        if (proc)
            instanceUses.append({b.GetInsertBlock(), callback->fn});
        return callback->fn;
    }
    // A source implementation can forward its already-checked callback.
    // Pass the immutable incoming argument, not a reassignable local slot.
    if (proc && arg.kind == Expr::Name) {
        const bool support = isSupport(project) && proc->fn->hasExternalLinkage();
        unsigned index = proc->owner ? 1 : 0;
        for (const auto &p : proc->params) {
            if ((p.voidCallback || support) && p.t == Pointer && !p.indirect && p.name == key(arg.text)) {
                require(p.integerCallback == withInteger, "支持库回调参数声明与平台接口不一致 " + p.name);
                return fn->getArg(index);
            }
            index += p.optional ? 2 : 1;
        }
    }
    fail("支持库回调只接受可在编译时核对的子程序引用");
}

// The SDK distinguishes a literal {65, 0, 66} (three byte values) from
// a 字节集 variable that contains the same bytes (one binary value).
static bool byteElements(const Expr &arg) {
    return arg.kind == Expr::Array && std::all_of(arg.args.cbegin(), arg.args.cend(), [](const Expr &e) {
               bool ok = false;
               auto n = e.text.toUInt(&ok);
               return e.kind == Expr::Number && ok && n < 256;
           });
}
V Generator::collectValues(const Expr &list, T element, const Str &name) {
    auto dest = managedCall(
        "e_array", {b.getInt32(1), b.getInt32(1), indices({b.getInt32(0)}), zero(Pointer)}, Array, element);
    for (const auto &arg : list.args) {
        require(!arg.empty(), name + " 可变参数中不能包含空项");
        if (element == Text) {
            auto value = arg.kind == Expr::Array ? arrayLiteral(arg, Text) : expr(arg);
            require(value.t == Text || (value.t == Array && value.elem == Text),
                    name + " 需要文本或文本数组");
            runtime("e_append_texts", type(Void), {dest.v, value.v, b.getInt32(value.t == Array)});
            continue;
        }
        auto value = byteElements(arg) ? arrayLiteral(arg, Byte) : expr(arg);
        auto kind = value.t == Array ? value.elem : value.t;
        require((kind >= Byte && kind <= Binary) || kind == Dynamic, "可变参数需要基本类型或其数组");
        auto slot = alloc(type(value.t), "source.argument");
        b.CreateStore(value.v, slot);
        auto tag = b.getInt32(value.t == Array ? 256 + kind : kind);
        runtime("e_append_values", type(Void), {dest.v, slot, tag});
    }
    return dest;
}

V Generator::invokeSource(const NativeCommand &cmd, const QVector<Expr> &args, Value *object) {
    // A source library uses exactly the same calling convention as a local
    // procedure, including i1 booleans, omitted arguments and array references.
    auto typeOf = [&](Id id) {
        if (cmd.types.contains(id))
            return cmd.types.value(id);
        if (id == 0x80000000)
            return Dynamic;
        if (id == 0x1000a)
            return Widget;
        return id == 0x10004 ? resolve("字体") : resolve(basicType(id), true);
    };
    Method method;
    method.head.fields << cmd.name;
    Proc target;
    target.method = &method;
    target.libraryCommand = true;
    target.ret = typeOf(cmd.abi.result);
    if (cmd.abi.flags & 64) {
        target.returnElement = target.ret;
        target.ret = Array;
    }
    SmallVector<Type *, 8> types;
    if (object) {
        // The first .ecc parameter borrows the receiver. A normal by-value
        // call would clone the native object and lose its state on return.
        target.owner = Native;
        types.push_back(b.getPtrTy());
    }
    for (const auto &arg : cmd.abi.parameters) {
        Parameter p{cmd.name + " 参数 " + Str::number(target.params.size() + 1),
                    (arg.flags & catalog::sourceSelector) ? Text : typeOf(arg.type), Void,
                    bool(arg.flags & 4), bool(arg.flags & 2)};
        if (arg.flags & 32) {
            p.elem = p.t;
            p.t = Array;
        }
        p.indirect = p.ref || p.t >= Named || p.t == Array;
        p.flexible = arg.flags & 64;
        p.flatten = p.flexible && (cmd.abi.flags & 32) && (p.elem == Dynamic || p.elem == Text) &&
                    target.params.size() + 1 == cmd.abi.parameters.size();
        p.integerCallback = arg.flags & catalog::integerCallback;
        p.threadEntry = arg.flags & catalog::threadEntry;
        if (arg.type == 0x1000a)
            p.widget = "标签";
        p.selector = arg.flags & catalog::sourceSelector;
        p.textOrBinary = arg.flags & catalog::textOrBinary;
        for (auto accepted : arg.acceptedObjects)
            p.acceptedObjects << typeOf(accepted);
        types.push_back(p.indirect ? b.getPtrTy() : type(p.t));
        if (p.optional)
            types.push_back(type(Bool));
        target.params << p;
    }
    auto signature = FunctionType::get(type(target.ret), types, false);
    auto symbol = cmd.symbol.toStdString();
    target.fn = cast<Function>(module.getOrInsertFunction(symbol, signature).getCallee());
    if (!(cmd.abi.flags & 32))
        return invoke(target, args, object);
    auto fixed = target.params.size() - 1;
    if (target.params.last().optional &&
        (args.size() <= fixed || (args.size() == fixed + 1 && args.last().empty())))
        return invoke(target, args, object);
    require(args.size() > fixed && args.size() <= 512, cmd.name + " 缺少可变参数或参数过多");
    for (int i = fixed; i < args.size(); ++i)
        require(!args[i].empty(), cmd.name + " 可变参数中不能包含空项");
    auto packed = args.mid(0, fixed);
    packed.append(Expr{Expr::Array, {}, args.mid(fixed)});
    return invoke(target, packed, object);
}

// A database condition is a statement evaluated with the current row, not
// a Boolean argument evaluated once before the call. Emit it in the caller
// so local variables and class fields keep their ordinary lexical binding.
Value *Generator::recordScan(const NativeCommand &cmd, const QVector<Expr> &args, Value *alias) {
    const Expr *filter = nullptr, *value = nullptr;
    for (int i = 0; i < cmd.abi.parameters.size(); ++i) {
        auto flags = cmd.abi.parameters.at(i).flags;
        if (!(flags & (catalog::scanValue | catalog::scanFilter)))
            continue;
        if (i >= args.size() || args.at(i).empty()) {
            require(flags & 3, cmd.name + " 的第 " + Str::number(i + 1) + " 个参数不可省略");
            continue;
        }
        if (flags & catalog::scanFilter)
            filter = &args.at(i);
        if (flags & catalog::scanValue)
            value = &args.at(i);
    }
    if (!filter && !value)
        return zero(Pointer);
    auto scan = managedCall("e_wedb_scan_begin", {b.getInt32(cmd.ordinal), alias}, Binary).v;
    // Do not release temporaries from the outer expression in either branch.
    // Each iteration has a separate lifetime, including nested database calls.
    QVector<Value *> outer;
    temps.swap(outer);
    auto next = block("db.next"), match = block("db.match"), end = block("db.done");
    go(next);
    at(next);
    auto available = runtime("e_wedb_scan_next", type(Int), {scan});
    auto check = filter ? block("db.filter") : match;
    b.CreateCondBr(b.CreateICmpNE(available, b.getInt32(0)), check, end);
    if (filter) {
        at(check);
        auto condition = convert(expr(*filter), Bool).v;
        cleanup();
        b.CreateCondBr(condition, match, next);
    }
    at(match);
    auto number = value ? convert(expr(*value), Real).v : zero(Real);
    runtime("e_wedb_scan_match", type(Void), {scan, number});
    cleanup();
    go(next);
    at(end);
    temps.swap(outer);
    return scan;
}

V Generator::invokeNative(const NativeCommand &cmd, const QVector<Expr> &args, Value *object) {
    if (cmd.binding == NativeCommand::Source)
        return invokeSource(cmd, args, object);
    if (cmd.binding == NativeCommand::Intrinsic)
        return special(cmd.name, args);
    const auto &params = cmd.abi.parameters;
    auto location = cmd.lib + "." + cmd.name;
    const bool repeated = (cmd.abi.flags & 32) && !params.isEmpty();
    const bool variadic = repeated && (params.last().flags & catalog::tagged);
    const bool automation = cmd.symbol.startsWith("e_com_");
    auto automationObject = [&](T kind) {
        return nativeObject(kind) && (kind == cmd.types.value(48) || kind == cmd.types.value(49));
    };
    const bool textList = repeated && params.last().flags == 64 && params.last().type == catalog::string;
    require(args.size() <= ((variadic || textList) ? 512 : params.size()), location + " 参数过多");
    SmallVector<Value *, 8> values;
    if (object)
        values.push_back(object);
    auto nativeType = [&](Id id) {
        if (!id)
            return Void;
        if (id == 0x80000000)
            return Dynamic;
        if (id == 0x10004)
            return resolve("字体");
        if (id == catalog::coreObject)
            return resolve("krnln.对象");
        if (id == catalog::coreVariant)
            return resolve("krnln.变体型");
        if (cmd.types.contains(id))
            return cmd.types.value(id);
        require(!basicType(id).isEmpty(), "支持库原型中存在未知类型 " + location);
        return resolve(basicType(id));
    };
    bool scanned = false;
    for (int i = 0; i < params.size(); ++i) {
        const auto &p = params.at(i);
        if (p.flags & (catalog::scanFilter | catalog::scanValue)) {
            if (!scanned) {
                auto alias = cmd.ordinal == 382 ? values.front() : zero(Pointer);
                values.push_back(recordScan(cmd, args, alias));
                scanned = true;
            }
            continue;
        }
        bool selector = p.type == 0x80000000;
        auto t = selector && !(p.flags & (32 | catalog::boxed)) ? Text : nativeType(p.type);
        auto message = location + " 的第 " + Str::number(i + 1) + " 个参数";
        auto ref = p.flags & 4;
        bool absent = i >= args.size() || args.at(i).empty();
        require(absent || !(p.flags & catalog::omittedOnly), message + " 的语句条件暂不支持");
        if (textList && i == params.size() - 1 && args.size() > params.size()) {
            auto list = collectValues(Expr{Expr::Array, {}, args.mid(i)}, Text, location);
            values.push_back(list.v);
            values.push_back(b.getInt32(1));
            break;
        }
        if (variadic && i == params.size() - 1) {
            require(!absent || (p.flags & 3), message + " 不可省略");
            auto count = qMax(0, args.size() - i);
            // The editor leaves a vacant variadic cell on zero-argument
            // properties and methods. COM treats it as an index otherwise.
            // Keep omitted positions before an actual argument, and do not
            // reinterpret a missing property value as its preceding index.
            if (automation && cmd.symbol != "e_com_put")
                while (count && args.at(i + count - 1).empty())
                    --count;
            auto slots = ArrayType::get(type(Pointer), qMax(1, count));
            auto pointers = alloc(slots, "native.arguments");
            QVector<Value *> tags;
            for (int j = 0; j < count; ++j) {
                const auto &arg = args.at(i + j);
                auto dst = b.CreateInBoundsGEP(slots, pointers, {b.getInt32(0), b.getInt32(j)});
                if (arg.empty()) {
                    require(p.flags & 3, location + " 缺少可变参数");
                    tags.append(b.getInt32(0));
                    b.CreateStore(zero(Pointer), dst);
                    continue;
                }
                auto v = byteElements(arg) ? arrayLiteral(arg, Byte) : expr(arg);
                auto kind = v.t == Array ? v.elem : v.t;
                const bool wrapped = automation && automationObject(kind);
                require(((kind >= Byte && kind <= Binary) ||
                         ((selector || automation) && !ref && v.t == Dynamic) || wrapped) &&
                            (v.t != Array || (p.flags & 64)),
                        location + " 的可变参数需要基本类型或其数组");
                if (wrapped)
                    kind = Native;
                auto slot = alloc(type(v.t), "native.argument");
                b.CreateStore(v.v, slot);
                b.CreateStore(slot, dst);
                tags.append(b.getInt32(v.t == Array ? 256 + kind : kind));
            }
            values.push_back(b.getInt32(count));
            values.push_back(pointers);
            values.push_back(count ? indices(tags) : zero(Pointer));
            break;
        }
        if (absent) {
            require(p.flags & 3, message + " 不可省略");
            if (p.flags & (64 | catalog::tagged | catalog::textOrBinary)) {
                values.push_back(zero(Pointer));
                values.push_back(b.getInt32(0));
            } else if (p.flags & 32)
                values.push_back(zero(Pointer));
            else if (!ref && (t == Int || t == Bool))
                values.push_back(b.getInt32(p.initial));
            else
                values.push_back(zero(ref ? Pointer : t));
        } else if (p.flags & catalog::recordArgument) {
            auto value = expr(args.at(i));
            auto element = (p.flags & 32) ? value.elem : value.t;
            require((!(p.flags & 32) || value.t == Array) && element >= Named &&
                        !aggregates[element].isClass,
                    message + ((p.flags & 32) ? " 需要记录数组" : " 需要数据类型变量"));
            // As for other arrays, the storage can be resized by the platform
            // layer. The runtime keeps the record constructor in Array::make.
            values.push_back(value.v);
        } else if (t == Pointer && (p.flags & catalog::workerEntry)) {
            values.push_back(localWorker(convert(expr(args.at(i)), Pointer).v));
        } else if (t == Pointer && (p.flags & catalog::windowEvent)) {
            const auto &x = args.at(i);
            const unsigned arity = p.flags & catalog::integerCallback ? 2 : 1;
            if (x.kind == Expr::Pointer) {
                auto f = function(x.text);
                require(f && acceptsEvent(*f, arity),
                        message + " 需要接收 " + Str::number(arity) + " 个整数的无返回值子程序");
                values.push_back(expr(x).v);
            } else {
                auto callback = convert(expr(x), Pointer);
                values.push_back(localProcedure(b.CreatePtrToInt(callback.v, type(Long)), arity));
            }
        } else if (t == Pointer) {
            values.push_back(checkedCallback(args.at(i), p.flags & catalog::integerCallback));
        } else if (p.flags & catalog::tagged) {
            Value *slot;
            unsigned tag;
            if (ref) {
                auto dst = address(args.at(i));
                require(dst.t >= Byte && dst.t <= Binary, message + " 需要基本类型变量");
                slot = dst.addr;
                tag = dst.t;
            } else {
                auto &arg = args.at(i);
                bool flexible = p.flags & 64;
                const bool variant = cmd.symbol == "e_variant_set";
                // Numeric brace literals in 变体型.赋值 are byte strings, while
                // named arrays retain their declared element width and type.
                const bool blob =
                    arg.kind == Expr::Array &&
                    (!flexible ||
                     (variant && std::all_of(arg.args.cbegin(), arg.args.cend(), [](const Expr &item) {
                          bool ok = false;
                          const int n = item.text.toInt(&ok);
                          return item.kind == Expr::Number && ok && n >= 0 && n <= 255;
                      })));
                auto v = blob ? binaryLiteral(arg) : expr(arg);
                auto kind = v.t == Array ? v.elem : v.t;
                const bool wrapped = (variant || automation) && automationObject(kind);
                require(((kind >= Byte && kind <= Binary) || (selector && v.t == Dynamic) || wrapped) &&
                            (v.t != Array || flexible),
                        message + " 需要基本类型" + (variant ? "、变体型" : "") +
                            (flexible ? "或其数组" : ""));
                // Native IDs are per compilation. COM and VARIANT share
                // one tag and the runtime checks their concrete type.
                if (wrapped)
                    kind = Native;
                slot = alloc(type(v.t), "native.value");
                tag = v.t == Array ? 256 + kind : kind;
                b.CreateStore(v.v, slot);
            }
            values.push_back(slot);
            values.push_back(b.getInt32(tag));
        } else if (p.flags & catalog::textOrBinary) {
            auto &arg = args.at(i);
            auto v = arg.kind == Expr::Array ? binaryLiteral(arg) : expr(arg);
            require(v.t == Text || v.t == Binary, message + " 需要文本或字节集");
            values.push_back(v.v);
            values.push_back(b.getInt32(v.t == Binary));
        } else if (p.flags & 64) {
            // Either one managed value or an array of exactly that type.
            auto v = expr(args.at(i));
            require(managed(t) && (v.t == t || (v.t == Array && v.elem == t)),
                    message +
                        (t == Text ? Str(" 需要文本或文本数组") : " 需要 " + typeName(t) + " 或其数组"));
            values.push_back(v.v);
            values.push_back(b.getInt32(v.t == Array));
        } else if (p.flags & 32) {
            // The SDK passes array storage directly. A native routine may
            // update elements, but cannot replace the caller's array handle.
            auto v = expr(args.at(i));
            require(v.t == Array && v.elem == t, message + " 需要 " + typeName(t) + " 数组");
            values.push_back(v.v);
        } else if (ref) {
            auto dst = address(args.at(i));
            require(dst.t == t, message + " 需要 " + typeName(t) + " 变量");
            values.push_back(dst.addr);
        } else if (p.flags & catalog::boxed) {
            auto value = args[i].kind == Expr::Array ? binaryLiteral(args[i]) : expr(args[i]);
            values.push_back(convert(value, Dynamic).v);
        } else if (selector) {
            auto v = expr(args.at(i));
            require(v.t == Text || numeric(v.t), message + " 需要索引或名称");
            values.push_back(toText(v).v);
        } else {
            auto v = t == Binary ? binaryLiteral(args.at(i)) : convert(expr(args.at(i)), t);
            values.push_back(t == Bool ? convert(v, Int).v : v.v);
        }
        if (p.flags & catalog::presence) {
            // A directly forwarded optional value must carry the original
            // presence bit. An expression (including 0 or false) is supplied.
            Value *provided = b.getInt32(!absent);
            if (!absent && isSupport(project) && args.at(i).kind == Expr::Name) {
                const auto param = locals.constFind(key(args.at(i).text));
                if (param != locals.cend() && param->present)
                    provided = b.CreateZExt(param->present, type(Int));
            }
            values.push_back(provided);
        }
    }
    auto ret = nativeType(cmd.abi.result);
    auto symbol = cmd.symbol.toLatin1();
    if (cmd.abi.flags & 64)
        return managedCall(symbol.constData(), values, Array, ret);
    if (managed(ret))
        return managedCall(symbol.constData(), values, ret);
    auto abiType = ret == Bool ? Int : ret;
    auto result = runtime(symbol.constData(), type(abiType), values);
    if (ret == Void)
        return {};
    if (ret == Bool)
        return convert({Int, result}, Bool);
    return {ret, result};
}
} // namespace e::ir
