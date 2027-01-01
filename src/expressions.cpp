#include "frontend.hpp"
#include "libs/dates.hpp"
#include "preprocessor.hpp"
#include <llvm/IR/Intrinsics.h>
#include <QDateTime>
#include <cmath>
#include <limits>

namespace e::ir {
V Generator::convert(V x, T t) {
    require(x.t != Void && x.v, "需要有返回值的表达式");
    if (t == x.t)
        return x;
    if (t == Dynamic && x.t >= Native)
        return managedCall("e_box_object", {copyValue(x).v, b.getInt32(x.t), dataType(x).v}, Dynamic);
    if (x.t == Dynamic && t >= Native)
        return managedCall("e_unbox_object", {x.v, b.getInt32(t), dataType({t, nullptr}).v}, t);
    if (t == Dynamic && x.t >= Byte && x.t <= Binary) {
        auto slot = alloc(type(x.t), "boxed.value");
        b.CreateStore(x.v, slot);
        return managedCall("e_box", {slot, b.getInt32(x.t)}, Dynamic);
    }
    if (x.t == Dynamic && t >= Byte && t <= Binary) {
        auto value = alloc(type(t), "component.value");
        b.CreateStore(zero(t), value);
        runtime("e_unbox", type(Void), {x.v, value, b.getInt32(t)});
        auto result = b.CreateLoad(type(t), value);
        if (managed(t))
            temps.append(result);
        return {t, result};
    }
    if (t >= Named && derives(x.t, t)) {
        x.t = t;
        return x;
    }
    if (t == Bool && (numeric(x.t) || x.t == Date))
        return {Bool, fp(x.t) ? b.CreateFCmpONE(x.v, zero(x.t)) : b.CreateICmpNE(x.v, zero(x.t))};
    if ((numeric(x.t) || x.t == Bool || x.t == Date) && (numeric(t) || t == Date)) {
        if (fp(t) && fp(x.t))
            return {t, b.CreateFPCast(x.v, type(t))};
        if (fp(t))
            return {t, (x.t == Byte || x.t == Bool) ? b.CreateUIToFP(x.v, type(t))
                                                    : b.CreateSIToFP(x.v, type(t))};
        if (fp(x.t)) {
            auto wide = b.CreateFPCast(x.v, type(Real));
            auto n = runtime("e_integer", type(Long), {wide});
            return {t, b.CreateIntCast(n, type(t), true)};
        }
        return {t, b.CreateIntCast(x.v, type(t), x.t != Byte && x.t != Bool)};
    }
    fail("不能将 " + typeName(x.t) + " 转换成 " + typeName(t));
}
V Generator::literal(const Bytes &data, T t) {
    auto ptr = b.CreateGlobalString(StringRef(data.constData(), data.size()));
    return managedCall("e_literal", {ptr, b.getInt32(data.size())}, t);
}
V Generator::toText(V x) {
    if (x.t == Dynamic)
        return convert(x, Text);
    if (x.t == Text)
        return x;
    if (x.t == Date)
        return managedCall("e_date_text", {x.v});
    if (x.t == Bool)
        return managedCall("e_bool_text", {convert(x, Int).v});
    if (x.t == Array && x.elem == Byte)
        return managedCall("e_array_text", {x.v});
    if (x.t == Binary)
        return managedCall("e_string", {b.getInt32(90), x.v, b.getInt32(0)});
    if (fp(x.t))
        return managedCall("e_real_text", {convert(x, Real).v});
    if (numeric(x.t))
        return managedCall("e_int_text", {convert(x, Long).v});
    fail("不能转换为文本 " + typeName(x.t));
}
V Generator::binary(const Str &op, V a, V c) {
    int id = operatorId(op);
    if (a.t == Dynamic && c.t == Dynamic) {
        auto kind = (id == 38 || id == 39) ? Text : Real;
        a = convert(a, kind);
        c = convert(c, kind);
    } else if (a.t == Dynamic)
        a = convert(a, c.t);
    else if (c.t == Dynamic)
        c = convert(c, a.t);
    require(a.t != Void && c.t != Void, "运算符两侧必须有值");
    if ((id == 38 || id == 39) && nativeObject(a.t)) {
        require(a.t == c.t, "对象类型不兼容");
        auto same = runtime("e_same_native", type(Int), {a.v, c.v});
        return {Bool, id == 38 ? b.CreateIsNotNull(same) : b.CreateIsNull(same)};
    }
    if ((id == 38 || id == 39) && (a.t >= Named || a.t == Widget || a.t == Pointer)) {
        require(a.t == c.t || derives(a.t, c.t) || derives(c.t, a.t), "对象类型不兼容");
        if (a.t == Widget) {
            auto same = runtime("e_same_widget", type(Int), {a.v, c.v});
            return {Bool, id == 38 ? b.CreateIsNotNull(same) : b.CreateIsNull(same)};
        }
        return {Bool, id == 38 ? b.CreateICmpEQ(a.v, c.v) : b.CreateICmpNE(a.v, c.v)};
    }
    if (id == 45 || id == 46) {
        auto l = convert(a, Bool).v, r = convert(c, Bool).v;
        return {Bool, id == 45 ? b.CreateAnd(l, r) : b.CreateOr(l, r)};
    }
    if (a.t == Text || c.t == Text || a.t == Binary || c.t == Binary) {
        require(a.t == c.t, "文本或字节集运算的类型不一致");
        if (id == 19)
            return managedCall("e_cat", {a.v, c.v}, a.t);
        if (id == 44)
            return convert({Int, runtime("e_similar", type(Int), {a.v, c.v})}, Bool);
        require(id >= 38 && id <= 43, "此运算符不支持文本或字节集");
        a = {Int, runtime(a.t == Binary ? "e_binary_cmp" : "e_cmp", type(Int), {a.v, c.v})};
        c = integer(0);
    }
    if (id == 17 || id == 18) {
        auto l = convert(a, Long).v, r = convert(c, Long).v;
        auto v = runtime("e_divide", type(Long), {l, r, b.getInt32(id == 18)});
        return convert({Long, v}, a.t == Long || c.t == Long ? Long : Int);
    }
    T t = fp(a.t) || fp(c.t) || id == 16 ? Real : (a.t == Long || c.t == Long ? Long : Int);
    auto l = convert(a, t).v, r = convert(c, t).v;
    bool f = fp(t);
    switch (id) {
        case 15:
            return {t, f ? b.CreateFMul(l, r) : b.CreateMul(l, r)};
        case 16:
            return {Real, b.CreateFDiv(l, r)};
        case 19:
            return {t, f ? b.CreateFAdd(l, r) : b.CreateAdd(l, r)};
        case 20:
            return {t, f ? b.CreateFSub(l, r) : b.CreateSub(l, r)};
        case 38:
            return {Bool, f ? b.CreateFCmpOEQ(l, r) : b.CreateICmpEQ(l, r)};
        case 39:
            return {Bool, f ? b.CreateFCmpUNE(l, r) : b.CreateICmpNE(l, r)};
        case 40:
            return {Bool, f ? b.CreateFCmpOLT(l, r) : b.CreateICmpSLT(l, r)};
        case 41:
            return {Bool, f ? b.CreateFCmpOGT(l, r) : b.CreateICmpSGT(l, r)};
        case 42:
            return {Bool, f ? b.CreateFCmpOLE(l, r) : b.CreateICmpSLE(l, r)};
        case 43:
            return {Bool, f ? b.CreateFCmpOGE(l, r) : b.CreateICmpSGE(l, r)};
        default:
            fail("未实现的运算符 " + op);
    }
}
V Generator::operation(const Str &op, const QVector<Expr> &args) {
    require(!args.isEmpty(), "缺少操作数");
    if (op == "负" && args.size() == 1 && args.first().kind == Expr::Number &&
        args.first().text == "9223372036854775808")
        return {Long, b.getInt64(INT64_MIN)};
    auto x = args.first().kind == Expr::Array ? binaryLiteral(args.first()) : expr(args.first());
    if (op == "负") {
        require(numeric(x.t) && args.size() == 1, "取负需要一个数值参数");
        if (fp(x.t))
            return {x.t, b.CreateFNeg(x.v)};
        auto t = x.t == Long ? Long : Int;
        return {t, b.CreateNeg(convert(x, t).v)};
    }
    require(args.size() >= 2, "缺少右操作数");
    for (int i = 1; i < args.size(); ++i)
        x = binary(op, x, x.t == Binary ? binaryLiteral(args[i]) : expr(args[i]));
    return x;
}
V Generator::expr(const Expr &x, bool expectBinary) {
    require(++exprDepth <= 256, "表达式嵌套过深");
    struct Scope {
        int &depth;
        ~Scope() { --depth; }
    } done{exprDepth};
    switch (x.kind) {
        case Expr::Number: {
            bool ok;
            auto n = x.text.toLongLong(&ok);
            if (ok && n >= INT32_MIN && n <= INT32_MAX)
                return integer(int(n));
            if (ok)
                return {Long, b.getInt64(n)};
            auto d = x.text.toDouble(&ok);
            require(ok && std::isfinite(d), "数字常量超出范围");
            return {Real, ConstantFP::get(type(Real), d)};
        }
        case Expr::Date: {
            auto t = rt::parseDate(x.text);
            require(t.isValid(), "日期格式错误 " + x.text);
            double value =
                QDate(1899, 12, 30).daysTo(t.date()) + t.time().msecsSinceStartOfDay() / 86400000.;
            return {Date, ConstantFP::get(type(Date), value)};
        }
        case Expr::String:
            return literal(x.text.toUtf8());
        case Expr::Boolean:
            return boolean(x.text == "真");
        case Expr::Name:
            if (auto a = lookup(x.text); a.addr)
                return load(a);
            if (isControl(x))
                return controlValue(x);
            fail("未声明的变量 " + x.text);
        case Expr::Index:
            // Projects imported before call-result receivers were decoded
            // explicitly still contain the old placeholder in their source.
            if (x.legacyCallResult() && !lookup(x.args[0].text).addr)
                return expr(x.args[1]);
            return load(address(x));
        case Expr::Member:
            if (isControl(x))
                return controlValue(x);
            return get(x);
        case Expr::Call:
            return builtin(x, expectBinary);
        case Expr::Operator:
            return operation(x.text, x.args);
        case Expr::Constant: {
            auto k = key(x.text);
            if (constants.contains(k)) {
                require(!expanding.contains(k), "常量循环引用 " + x.text);
                expanding.insert(k);
                auto &c = constants[k];
                auto value = project.paths("资源").contains(c.text)
                                 ? literal(project.files.value(c.text), Binary)
                                 : expr(c);
                expanding.remove(k);
                return value;
            }
            if (k == "换行符")
                return literal("\r\n");
            if (k == "引号")
                return literal("\"");
            if (k == "左引号")
                return literal("“");
            if (k == "右引号")
                return literal("”");
            static const auto values = [] {
                QMap<Str, double> map;
                for (auto it = coreNumbers().begin(); it != coreNumbers().end(); ++it)
                    map[it.key().toCaseFolded()] = it.value();
                map["圆周率"] = map.value("pi");
                return map;
            }();
            if (values.contains(k)) {
                auto n = values.value(k);
                if (std::trunc(n) == n && n >= INT32_MIN && n <= INT32_MAX)
                    return integer(int(n));
                return {Real, ConstantFP::get(type(Real), n)};
            }
            if (libraryConstants.contains(k)) {
                auto value = exactConstants.value(x.text, libraryConstants.value(k));
                if (value.isString())
                    return literal(value.toString().toUtf8());
                if (value.isBool())
                    return {Bool, b.getInt1(value.toBool())};
                auto number = value.toDouble();
                if (std::trunc(number) == number && number >= INT32_MIN && number <= INT32_MAX)
                    return integer(int(number));
                return {Real, ConstantFP::get(type(Real), number)};
            }
            fail("未定义常量 #" + x.text);
        }
        case Expr::Array:
            return arrayLiteral(x);
        case Expr::Pointer: {
            auto f = function(x.text);
            require(f && !f->owner, "需要普通子程序 " + x.text);
            if (proc)
                instanceUses.append({b.GetInsertBlock(), f->fn});
            return {Pointer, f->fn};
        }
        default:
            fail("缺少参数值");
    }
}
V Generator::arrayLiteral(const Expr &x, T elem) {
    if (x.args.isEmpty() && elem == Void)
        return literal({}, Binary);
    V first;
    auto element = [&](const Expr &arg) {
        return elem == Dynamic && arg.kind == Expr::Array ? binaryLiteral(arg) : expr(arg);
    };
    if (!x.args.isEmpty())
        first = element(x.args.first());
    if (elem == Void)
        elem = first.t;
    require(elem != Void && elem != Array, "不支持此数组成员");
    auto array = managedCall(
        "e_array",
        {b.getInt32(managed(elem)), b.getInt32(1), indices({b.getInt32(x.args.size())}), zero(Pointer)},
        Array, elem);
    if (fillIntegerTable(x, array))
        return array;
    for (int i = 0; i < x.args.size(); ++i) {
        auto slot = runtime("e_slot", type(Text), {array.v, b.getInt32(1), indices({b.getInt32(i + 1)})});
        assign({elem, slot}, i ? element(x.args[i]) : first);
    }
    return array;
}
bool Generator::fillIntegerTable(const Expr &x, V array) {
    // Large lookup tables otherwise allocate a stack index and emit a call
    // for every entry. Never speculate on calls or other nonliteral values.
    if (x.args.size() < 16 || array.elem < Byte || array.elem > Long)
        return false;
    SmallVector<Constant *, 32> values;
    unsigned bits = 0;
    for (const auto &arg : x.args) {
        if (arg.kind != Expr::Number && !(arg.kind == Expr::Operator && arg.text == "负" &&
                                          arg.args.size() == 1 && arg.args.first().kind == Expr::Number))
            return false;
        auto value = expr(arg);
        if (fp(value.t))
            return false; // Rounding to an integer is a runtime operation.
        auto item = cast<ConstantInt>(convert(value, array.elem).v);
        bits = std::max(bits, item->getValue().getActiveBits());
        values.push_back(item);
    }
    // Narrow only after applying the ordinary destination type conversion.
    auto stored = b.getIntNTy(bits <= 8 ? 8 : bits <= 16 ? 16 : bits <= 32 ? 32 : 64);
    for (auto &item : values)
        item = ConstantExpr::getTruncOrBitCast(item, stored);
    auto layout = ArrayType::get(stored, values.size());
    auto data = new GlobalVariable(module, layout, true, GlobalValue::PrivateLinkage,
                                   ConstantArray::get(layout, values), "integer.table");
    data->setUnnamedAddr(GlobalValue::UnnamedAddr::Global);
    auto start = b.GetInsertBlock(), loop = block("table.copy"), done = block("table.end");
    go(loop);
    at(loop);
    auto index = b.CreatePHI(type(Int), 2);
    index->addIncoming(b.getInt32(0), start);
    auto next = b.CreateAdd(index, b.getInt32(1));
    auto src = b.CreateInBoundsGEP(layout, data, {b.getInt32(0), index});
    auto dst = runtime("e_slot", type(Pointer), {array.v, b.getInt32(1), indices({next})});
    b.CreateStore(b.CreateZExtOrTrunc(b.CreateLoad(stored, src), type(array.elem)), dst);
    index->addIncoming(next, loop);
    b.CreateCondBr(b.CreateICmpULT(next, b.getInt32(values.size())), loop, done);
    at(done);
    return true;
}
V Generator::binaryLiteral(const Expr &x) {
    // A brace literal can mean a byte string or a typed array. Preserve the
    // byte-string context through CloneConstData, unless a local procedure
    // or an imported function shadows the core command.
    if (x.kind == Expr::Call && x.args.size() == 2 && x.args[1].kind == Expr::Array &&
        (x.text == "复制易包常量" || x.text == commandPlaceholder(0, 662))) {
        const auto &receiver = x.args[0];
        bool core =
            receiver.kind == Expr::Name && key(receiver.text) == "krnln" && !lookup(receiver.text).addr;
        if (core || (receiver.empty() && !function(x.text) && !imports.contains(key(x.text))))
            return managedCall("e_copy", {binaryLiteral(x.args[1]).v}, Binary);
    }
    if (x.kind != Expr::Array)
        return convert(expr(x, true), Binary);
    Bytes content;
    for (const auto &v : x.args) {
        bool ok = false;
        int n = v.text.toInt(&ok);
        require(v.kind == Expr::Number && ok && n >= 0 && n < 256,
                "字节集常量的成员必须为 0 至 255 的整数");
        content += char(n);
    }
    return literal(content, Binary);
}
V Generator::toBinary(V x) {
    if (x.t == Dynamic)
        return managedCall("e_value_bytes", {x.v}, Binary);
    if (x.t == Binary)
        return x;
    if (x.t == Pointer) {
        auto width = module.getDataLayout().getPointerSize();
        return managedCall("e_pack", {b.CreatePtrToInt(x.v, type(Long)), b.getInt32(width)}, Binary);
    }
    if (x.t == Text)
        return managedCall("e_string", {b.getInt32(102), x.v, b.getInt32(0)}, Binary);
    if (x.t == Array) {
        auto size = storedWidth(x.elem);
        require(size, "到字节集需要数值、逻辑或日期数组");
        return managedCall("e_array_bytes", {x.v, b.getInt32(size), b.getInt32(x.elem == Bool)}, Binary);
    }
    auto size = storedWidth(x.t);
    require(size, "不支持转换为字节集的类型 " + typeName(x.t));
    auto bits = fp(x.t) ? b.CreateBitCast(x.v, size == 8 ? type(Long) : type(Int)) : x.v;
    return managedCall("e_pack", {b.CreateZExtOrTrunc(bits, type(Long)), b.getInt32(size)}, Binary);
}
bool Generator::acceptsEvent(const Proc &method, unsigned arguments) const {
    if (method.owner || method.ret != Void || method.params.size() != int(arguments))
        return false;
    for (const auto &p : method.params)
        if (p.t != Int || p.indirect || p.optional)
            return false;
    return true;
}
Value *Generator::localProcedure(Value *bits, unsigned eventArguments) {
    auto &fn = procedureLookups[eventArguments];
    if (!fn) {
        auto signature = FunctionType::get(type(Pointer), {type(Long)}, false);
        fn = Function::Create(signature, Function::InternalLinkage, "procedure.lookup", module);
    }
    return b.CreateCall(fn, {bits});
}
void Generator::defineProcedureLookup() {
    // Only deserialize references to procedures already taken in this
    // program. A byte string is never cast to a callable address.
    for (unsigned arity = 0; arity < std::size(procedureLookups); ++arity) {
        auto fn = procedureLookups[arity];
        if (!fn)
            continue;
        if (fn->use_empty()) {
            fn->eraseFromParent();
            continue;
        }
        IRBuilder<> lookup(BasicBlock::Create(ctx, "entry", fn));
        auto raw = fn->getArg(0);
        Value *result = zero(Pointer);
        for (const auto &f : methods) {
            if (f.owner || f.fn->empty() || !f.fn->hasAddressTaken())
                continue;
            if (arity && !acceptsEvent(f, arity))
                continue;
            auto known = lookup.CreatePtrToInt(f.fn, type(Long));
            auto match = lookup.CreateICmpEQ(raw, known);
            // 到整数(&子程序) uses the Win32 stdcall adapter. Recover the
            // original source procedure, never the foreign calling convention.
            if (!arity)
                if (auto alias = win32Aliases.value(f.fn))
                    match = lookup.CreateOr(
                        match, lookup.CreateICmpEQ(raw, lookup.CreatePtrToInt(alias, type(Long))));
            result = lookup.CreateSelect(match, f.fn, result);
        }
        lookup.CreateRet(result);
    }
}
V Generator::readBinary(const QVector<Expr> &args) {
    auto data = binaryLiteral(args[0]);
    auto code = convert(expr(args[1]), Int).v;
    Value *index = zero(Pointer), *pos = b.getInt32(1);
    if (args.size() > 2 && !args[2].empty()) {
        const auto &x = args[2];
        auto value = expr(x);
        if (referenceable(x) && value.t == Int && value.sourceSlot)
            index = value.sourceSlot;
        pos = convert(value, Int).v;
    }
    auto known = dyn_cast<ConstantInt>(code);
    if (!known)
        return managedCall("e_unpack_value", {data.v, code, pos, index}, Dynamic);
    auto id = known->getSExtValue();
    require(id >= 1 && id <= 10, "不支持读取的字节集数据类型 " + args[1].format());
    if (id == 9) {
        auto width = module.getDataLayout().getPointerSize();
        auto raw = runtime("e_unpack", type(Long), {data.v, b.getInt32(width), pos, index});
        auto length = runtime("e_len", type(Int), {data.v, b.getInt32(1)});
        auto complete = b.CreateICmpSLE(pos, b.CreateSub(length, b.getInt32(width - 1)));
        return {Pointer, localProcedure(b.CreateSelect(complete, raw, b.getInt64(0)))};
    }
    if (id == 10)
        return managedCall("e_unpack_string", {data.v, pos, index});
    return unpackScalar(data.v, T(id), pos, index);
}
V Generator::unpackScalar(Value *data, T result, Value *pos, Value *index) {
    auto size = storedWidth(result);
    auto raw = runtime("e_unpack", type(Long), {data, b.getInt32(size), pos, index});
    if (result == Bool)
        return convert({Long, raw}, Bool);
    if (fp(result)) {
        auto bits = size == 8 ? raw : b.CreateTrunc(raw, type(Int));
        return {result, b.CreateBitCast(bits, type(result))};
    }
    return {result, b.CreateTruncOrBitCast(raw, type(result))};
}
V Generator::dataType(V value) {
    require(value.t != Void && value.t != Array, "取运行时数据类型需要一个值或数组成员");
    if (value.t == Dynamic) {
        auto tag = runtime("e_value_kind", type(Int), {value.v});
        Value *result = runtime("e_box_object_type", type(Int), {value.v});
        for (unsigned t = Byte; t <= Binary; ++t)
            result = b.CreateSelect(b.CreateICmpEQ(tag, b.getInt32(t)), b.getInt32(basicId(typeName(T(t)))),
                                    result);
        return {Int, result};
    }
    if (value.t == Widget) {
        static const auto core = Library::load({}, "krnln");
        auto id = runtimeWidgets.value(value.widget);
        auto i = core.types.indexOf(value.widget);
        if (i >= 0)
            id = 0x10001 + Id(i);
        require(id, "缺少组件类型号 " + value.widget);
        return {Int, b.getInt32(id)};
    }
    if (value.t < Native)
        return {Int, b.getInt32(basicId(typeName(value.t)))};
    if (!runtimeTypes.contains(value.t)) {
        auto &item = aggregates[value.t];
        auto layout = project.index.value("原格式").toObject();
        auto key = item.isClass ? "程序集" : "数据类型";
        const Id kind = item.isClass ? 0x49000000 : 0x41000000;
        // Reserve the original record numbers before assigning IDs to
        // declarations added after import, even if their use comes first.
        QSet<Id> taken;
        Id found = 0;
        for (auto entry : layout.value(key).toArray()) {
            auto info = entry.toObject();
            auto raw = info.value("编号").toDouble();
            if (raw < kind || raw >= kind + 0x1000000u)
                continue;
            auto id = Id(raw);
            taken.insert(id);
            if (info.value("名称").toString().compare(item.name, Qt::CaseInsensitive) == 0)
                found = id;
        }
        if (!found || runtimeTypes.values().contains(found)) {
            found = kind | 0x10001;
            while (taken.contains(found) || runtimeTypes.values().contains(found))
                ++found;
        }
        runtimeTypes[value.t] = found;
    }
    return {Int, b.getInt32(runtimeTypes.value(value.t))};
}
Str Generator::programName(int kind) const {
    switch (kind) {
        case 1:
            return proc && proc->method ? proc->method->name() : Str{};
        case 2:
            if (proc)
                for (const auto &unit : source.units)
                    if (key(unit.name()) == proc->unit)
                        return unit.name();
            return {};
        case 3:
            return QDir::toNativeSeparators(project.entryPath);
        case 4:
            return project.entryPath.isEmpty() ? project.index.value("名称").toString()
                                               : QFileInfo(project.entryPath).completeBaseName();
        case 6:
            return project.index.value("名称").toString();
        default:
            return {};
    }
}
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
    auto arity = [&](int min, int max) {
        if (args.size() < min || args.size() > max)
            fail(name + " 参数数量不正确");
    };
    auto exists = [&](int i) {
        return i < args.size() && !args[i].empty();
    };
    auto arg = [&](int i) {
        require(exists(i), name + " 缺少第 " + Str::number(i + 1) + " 个参数");
        return expr(args[i]);
    };
    auto n = [&](int i, int def = 0) {
        return exists(i) ? convert(arg(i), Int).v : integer(def).v;
    };
    auto s = [&](int i) -> Value * {
        return exists(i) ? toText(arg(i)).v : zero(Text);
    };
    auto real = [&](int i) {
        return convert(arg(i), Real).v;
    };
    auto constantText = [&](int i) {
        QSet<Str> seen;
        auto value = args.value(i);
        while (value.kind == Expr::Constant) {
            auto id = key(value.text);
            require(!seen.contains(id), "常量循环引用 " + value.text);
            seen.insert(id);
            if (!constants.contains(id)) {
                auto data = exactConstants.value(value.text, libraryConstants.value(id));
                if (data.isString())
                    return data.toString();
                break;
            }
            value = constants.value(id);
        }
        require(value.kind == Expr::String && !project.paths("资源").contains(value.text),
                name + " 需要文本常量");
        return value.text;
    };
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
            return managedCall("e_copy", {value.v}, value.t, value.elem);
        require((value.t >= Byte && value.t <= Date) || value.t == Dynamic,
                "复制易包常量需要基本类型或数组");
        return value;
    }
    if (name == "载入") {
        arity(1, 3);
        auto target = arg(0);
        require(target.t == Widget && target.widget == "窗口", "载入需要窗口");
        auto parent = zero(Pointer);
        Value *owner = parent;
        if (exists(1)) {
            auto window = arg(1);
            require(window.t == Widget && window.widget == "窗口", "父窗口类型不正确");
            owner = window.v;
        }
        return convert({Int, runtime("e_load_window", type(Int), {target.v, owner, n(2, 1)})}, Bool);
    }
    if (name == "快照") {
        arity(0, 3);
        return managedCall("e_window_snapshot", {n(0), n(1), n(2)}, Binary);
    }
    if (name == "多文件对话框") {
        arity(0, 6);
        auto title = s(0), filter = s(1), initial = n(2), path = s(3), keep = n(4);
        Value *parent = zero(Int);
        if (exists(5)) {
            auto owner = arg(5);
            parent = owner.t == Widget ? runtime("e_control_handle", type(Int), {owner.v})
                                       : convert(owner, Int).v;
        }
        return managedCall("e_open_files", {title, filter, initial, path, keep, parent}, Array, Text);
    }
    if (name == "取事件组件") {
        arity(0, 0);
        return {Widget, runtime("e_event_source", type(Widget))};
    }
    if (name == "取组件名称" || name == "取对象类型") {
        arity(1, 1);
        auto object = arg(0);
        if (name == "取对象类型" && object.t >= Native)
            return literal(typeName(object.t).toUtf8());
        require(object.t == Widget, name + " 需要窗口或组件");
        return managedCall("e_widget_identity", {object.v, b.getInt32(name == "取对象类型")});
    }
    if (name == "寻找组件") {
        arity(1, 5);
        auto parent = arg(0);
        require(parent.t == Widget, "寻找组件需要父窗口或父组件");
        return {Int, runtime("e_widget_search", type(Int),
                             {parent.v, s(1), s(2), n(3, INT32_MIN), n(4, INT32_MAX)})};
    }
    if (name == "取找到组件数目") {
        arity(1, 1);
        return {Int, runtime("e_widget_matches", type(Int), {n(0)})};
    }
    if (name == "取所找到组件") {
        arity(2, 2);
        return {Widget, runtime("e_widget_match", type(Widget), {n(0), n(1)})};
    }
    if (name == "清除组件寻找句柄") {
        arity(1, 1);
        runtime("e_widget_clear", type(Void), {n(0)});
        return {};
    }
    if (name == "复制窗口组件") {
        arity(2, 2);
        auto original = arg(0);
        require(original.t == Widget, "复制窗口组件需要一个窗口组件");
        auto copy = address(args[1]);
        require(copy.t == Widget && !copy.widget.isEmpty(), "副本必须保存到组件变量或组件数组成员");
        return convert(
            {Int, runtime("e_copy_widget", type(Int), {original.v, copy.addr, str(copy.widget)})}, Bool);
    }
    if (name == "事件转移") {
        arity(1, 2);
        auto first = arg(0);
        auto to = exists(1) ? arg(1) : V{Widget, zero(Widget)};
        require(first.t == Widget && to.t == Widget, "事件转移参数必须是窗口组件");
        return convert({Int, runtime("e_transfer", type(Int), {first.v, to.v})}, Bool);
    }
    if (name == "是否已创建") {
        arity(1, 1);
        auto v = arg(0);
        require(v.t == Widget, "是否已创建需要窗口或组件");
        return convert({Int, runtime("e_created", type(Int), {v.v})}, Bool);
    }
    if (name == "是否为空") {
        arity(1, 1);
        require(args[0].kind == Expr::Name, "是否为空需要可空参数名");
        auto a = variable(args[0].text);
        require(a.present, "不是可空参数 " + args[0].text);
        return {Bool, b.CreateNot(a.present)};
    }
    if (name == "选择" || name == "多项选择") {
        bool condition = name == "选择";
        arity(condition ? 3 : 2, condition ? 3 : 65535);
        auto index =
            condition ? b.CreateSelect(convert(arg(0), Bool).v, b.getInt32(1), b.getInt32(2)) : n(0);
        // Braces denote either an array or a byte string. Propagate the
        // expected type through nested choices, never into the condition.
        auto result = expectBinary ? binaryLiteral(args[1]) : arg(1);
        require(result.t != Void, "选择项不能是无返回值命令");
        for (int i = 2; i < args.size(); ++i) {
            auto current = result.t == Binary ? binaryLiteral(args[i]) : convert(arg(i), result.t);
            result.v = b.CreateSelect(b.CreateICmpEQ(index, b.getInt32(i)), current.v, result.v);
        }
        return result;
    }
    if (name == "指针是否有效") {
        arity(1, 1);
        auto v = convert(arg(0), Pointer);
        return {Bool, b.CreateIsNotNull(v.v)};
    }
    if (name == "取最后错误") {
        arity(0, 0);
        return {Int, runtime("e_native_last_error", type(Int), {})};
    }
    auto localAddress = [&](int index) {
        auto value = arg(index);
        if (value.t == Dynamic)
            value = convert(value, Long);
        require(value.t >= Byte && value.t <= Long, name + " 需要整数型或长整数型地址");
        // Preserve bit 31 of original Win32 addresses, even on a 64-bit host.
        return b.CreateZExtOrTrunc(value.v, type(Long));
    };
    if (name == "写到内存") {
        arity(2, 3);
        auto data = args[0].kind == Expr::Array ? binaryLiteral(args[0]) : arg(0);
        require(data.t != Array || data.elem == Byte, "写到内存只支持基本类型或字节数组");
        auto bytes = toBinary(data);
        auto address = localAddress(1);
        auto limit = exists(2) ? convert(arg(2), Long).v : b.getInt64(-1);
        Value *terminate = b.getInt32(data.t == Text);
        if (data.t == Dynamic) {
            auto tag = runtime("e_value_kind", type(Int), {data.v});
            terminate = b.CreateZExt(b.CreateICmpEQ(tag, b.getInt32(Text)), type(Int));
        }
        runtime("e_pointer_write", type(Void), {bytes.v, address, limit, terminate});
        return {};
    }
    if (name == "指针到字节集" || name == "指针到文本" || name == "指针到整数" || name == "指针到小数" ||
        name == "指针到双精度小数") {
        const int count = name == "指针到字节集" ? 2 : 1;
        arity(count, count);
        auto address = localAddress(0);
        if (count == 2)
            return managedCall("e_pointer_bytes", {address, convert(arg(1), Long).v}, Binary);
        if (name == "指针到文本")
            return managedCall("e_pointer_text", {address});
        if (name == "指针到整数")
            return {Int, runtime("e_pointer_integer", type(Int), {address})};
        if (name == "指针到小数")
            return {Float, runtime("e_pointer_float", type(Float), {address})};
        return {Real, runtime("e_pointer_double", type(Real), {address})};
    }
    if (name == "取所有发音") {
        arity(1, 1);
        return managedCall("e_pronunciations", {s(0)}, Array, Text);
    }
    if (name == "取发音数目") {
        arity(1, 1);
        return {Int, runtime("e_pronunciation_count", type(Int), {s(0)})};
    }
    if (name == "取拼音" || name == "取声母" || name == "取韵母") {
        arity(1, 2);
        return managedCall("e_pinyin", {s(0), n(1, 1),
                                        b.getInt32(name == "取声母"   ? 1
                                                   : name == "取韵母" ? 2
                                                                      : 0)});
    }
    if (name == "发音比较" || name == "输入字比较") {
        arity(2, 4);
        bool input = name == "输入字比较";
        return convert({Int, runtime("e_sound_compare", type(Int),
                                     {s(0), s(1), n(2, 1), n(3, input ? 3 : 0), b.getInt32(input)})},
                       Bool);
    }
    static const QMap<Str, int> desktop{
        {"取剪辑板文本", 177}, {"置剪辑板文本", 178}, {"剪辑板中可有文本", 179}, {"清除剪辑板", 180},
        {"取屏幕宽度", 181},   {"取屏幕高度", 182},   {"取鼠标水平位置", 183},   {"取鼠标垂直位置", 184},
        {"取颜色数", 185},     {"鸣叫", 193},         {"置等待鼠标", 413},       {"恢复鼠标", 414},
        {"取默认底色", 453}};
    if (int op = desktop.value(name)) {
        arity(op == 178, op == 178);
        if (op == 177)
            return managedCall("e_clipboard_text", {});
        auto result = runtime("e_desktop", type(Int), {b.getInt32(op), s(0)});
        if (op == 178 || op == 179)
            return convert({Int, result}, Bool);
        return (op >= 181 && op <= 185) || op == 453 ? V{Int, result} : V{};
    }
    static const QMap<Str, int> audio{{"播放音乐", 195},    {"停止播放", 196},     {"播放MID", 416},
                                      {"播放MP3", 431},     {"同步播放MP3", 643},  {"暂停播放MP3", 644},
                                      {"继续播放MP3", 645}, {"取MP3播放状态", 646}};
    if (int op = audio.value(name)) {
#ifndef ECC_HAS_AUDIO
        fail("此编译器构建缺少 Qt Multimedia，无法使用 " + name);
#endif
        if (op == 196 || op >= 644) {
            arity(0, 0);
            auto status = runtime("e_media_command", type(Int), {b.getInt32(op)});
            return op == 646 ? V{Int, status} : V{};
        }
        int first = op == 416 ? 2 : op == 431 ? 1 : 0;
        arity(first + 1, op == 195 ? 2 : op == 643 ? 4 : 512);
        int count = first ? args.size() - first : 1;
        auto tracks = ArrayType::get(type(Text), count);
        auto list = alloc(tracks, "tracks");
        auto times = first ? n(0, 1) : integer(1).v;
        auto delay = op == 416 ? n(1) : integer(0).v;
        Str kinds;
        for (int i = 0; i < count; ++i) {
            auto item =
                args[first + i].kind == Expr::Array ? binaryLiteral(args[first + i]) : arg(first + i);
            auto kind = item.t == Array ? item.elem : item.t;
            require((item.t != Array || op == 416 || op == 431) &&
                        (kind == Text || (kind == Binary && (op == 195 || op == 416))),
                    name + " 需要文件名或声音数据");
            kinds += item.t == Array ? (kind == Binary ? 'B' : 'T') : (kind == Binary ? 'b' : 't');
            b.CreateStore(item.v, b.CreateInBoundsGEP(tracks, list, {b.getInt32(0), b.getInt32(i)}));
        }
        auto label = zero(Widget);
        Value *feedback = label;
        if (op == 195)
            times = b.CreateSelect(b.CreateICmpNE(n(1), b.getInt32(0)), b.getInt32(-1), b.getInt32(1));
        if (op == 643) {
            delay = n(1);
            if (exists(2)) {
                auto c = arg(2);
                require(c.t == Widget && c.widget == "标签", "同步播放MP3的反馈目标需要标签");
                feedback = c.v;
            }
            if (exists(3))
                (void)s(3);
        }
        auto result =
            runtime("e_play", type(Int), {b.getInt32(op), times, delay, feedback, str(kinds), list});
        return op == 195 ? convert({Int, result}, Bool) : V{};
    }
    if (name == "取启动时间") {
        arity(0, 0);
        return {Int, runtime("e_ticks", type(Int))};
    }
    if (name == "处理事件") {
        arity(0, 0);
        runtime("e_pump", type(Void));
        return {};
    }
    if (name == "延时" || name == "延迟") {
        arity(1, 1);
        runtime(threads ? "e_thread_delay" : "e_delay", type(Void), {n(0)});
        return {};
    }
    if (name == "运行") {
        arity(1, 3);
        return convert({Int, runtime("e_run_command", type(Int), {s(0), n(1), n(2)})}, Bool);
    }
    if (name == "是否为调试版") {
        arity(0, 0);
        return {Bool, b.getInt1(debug)};
    }
    if (name == "取系统语言") {
        arity(0, 0);
        return {Int, runtime("e_system_language", type(Int))};
    }
    if (name == "取核心库版本") {
        arity(0, 0);
        static const auto core = Library::load({}, "krnln");
        auto version = Str("%1.%2").arg(core.major).arg(core.minor).toDouble();
        return {Real, ConstantFP::get(type(Real), version)};
    }
    if (name == "取运行时数据类型") {
        arity(1, 1);
        return dataType(args[0].kind == Expr::Array ? binaryLiteral(args[0]) : arg(0));
    }
    if (name == "取程序名称") {
        arity(1, 1);
        auto kind = dyn_cast<ConstantInt>(convert(arg(0), Int).v);
        require(kind, "取程序名称需要整数常量");
        return literal(programName(int(kind->getSExtValue())).toUtf8());
    }
    if (name == "条件宏是否存在") {
        arity(1, 1);
        auto macro = constantText(0);
        require(statement, "无法确定条件宏的位置");
        return boolean(macroDefined(project, statement->file, statement->number, macro, buildTarget));
    }
    if (name == "取数据类型尺寸") {
        arity(1, 1);
        auto id = convert(arg(0), Int).v;
        // The public type constants 1..8 have the same order as Byte..Date.
        // #子程序指针型 (9) is target-sized, unlike a serialized logic value.
        Value *size = b.CreateSelect(b.CreateICmpEQ(id, b.getInt32(9)),
                                     b.getInt32(module.getDataLayout().getPointerSize()), b.getInt32(0));
        for (unsigned t = Byte; t <= Date; ++t)
            size = b.CreateSelect(b.CreateICmpEQ(id, b.getInt32(t)), b.getInt32(storedWidth(T(t))), size);
        return {Int, size};
    }
    if (name == "取操作系统类别" || name == "取操作系统类别2") {
        arity(0, 0);
        return {Int, runtime("e_platform_version", type(Int), {b.getInt32(name.endsWith('2'))})};
    }
    if (name == "取主机名") {
        arity(0, 0);
        return managedCall("e_host_name", {});
    }
    if (name == "取硬盘特征字") {
        arity(0, 0);
        fail("核心库命令 取硬盘特征字 尚无兼容首块物理硬盘特征字的原生实现");
    }
    static const auto fileCommands = [] {
        Library core;
        coreSymbols(core);
        QMap<Str, int> table;
        for (int i = 134; i <= 175; ++i)
            table[core.commands[i]] = i;
        for (int i = 418; i <= 421; ++i)
            table[core.commands[i]] = i;
        return table;
    }();
    const int op = fileCommands.value(name);
    if (op >= 134 && op <= 153 && op != 140) {
        int lo = (op <= 136 || op == 148 || op == 153)                             ? 0
                 : (op == 137 || op == 143 || op == 144 || op == 146 || op == 152) ? 2
                                                                                   : 1;
        int hi = op == 148 ? 2 : qMax(lo, 1);
        arity(lo, hi);
        for (int i = 0; i < lo; ++i)
            if (op != 137 || i != 0)
                require(exists(i), name + " 需要第 " + Str::number(i + 1) + " 个参数");
        auto path = s(0);
        if (op == 136)
            return managedCall("e_volume", {path});
        if (op == 148) {
            require(searchCursor, "寻找文件需要在子程序内调用");
            return managedCall("e_find_file", {searchCursor, path, n(1, -1)});
        }
        if (op == 149)
            return {Date, runtime("e_file_time", type(Date), {path})};
        if (op == 153)
            return managedCall("e_temp_name", {path});
        auto result = runtime(
            "e_file_action", type(Int),
            {b.getInt32(op), path, op == 152 ? zero(Text) : s(1), op == 152 ? n(1) : b.getInt32(0)});
        return op <= 135 || op == 150 || op == 151 ? V{Int, result} : convert({Int, result}, Bool);
    }
    if (op == 156 || op == 157) {
        if (op == 157)
            arity(0, 0);
        else {
            arity(1, 3);
            require(exists(0), "打开文件需要文件名");
        }
        return {Int, runtime("e_open", type(Int), {s(0), n(1, 3), n(2, 1), b.getInt32(op == 157)})};
    }
    if (op == 421) {
        arity(2, 2);
        require(exists(0) && exists(1), "删除数据需要文件号和字节数");
        auto file = n(0);
        return convert({Int, runtime("e_stream_remove", type(Int), {file, n(1)})}, Bool);
    }
    if (op >= 418 && op <= 420) {
        arity(2, 4096);
        require(exists(0), name + " 需要文件号");
        auto file = n(0);
        // The SDK inserts each text line in order, with its own CRLF.
        Value *success = b.getTrue();
        for (int i = 1; i < args.size(); ++i) {
            require(exists(i), name + " 参数不能为空");
            auto value = op == 418 ? binaryLiteral(args[i]) : arg(i);
            if (op == 418)
                require(value.t == Binary, name + " 需要字节集");
            else {
                if (value.t == Binary || value.t == Pointer || value.t >= Native)
                    continue;
                value = toText(value);
            }
            auto result = runtime("e_stream_insert", type(Int), {file, b.getInt32(op), value.v});
            success = b.CreateAnd(success, b.CreateICmpNE(result, zero(Int)));
        }
        return {Bool, success};
    }
    if (op >= 158 && op <= 175) {
        int lo = op == 159                                                         ? 0
                 : op >= 160 && op <= 162                                          ? 3
                 : op == 165 || op == 166 || (op >= 168 && op <= 172 && op != 169) ? 2
                                                                                   : 1;
        int hi = op == 160                                            ? 4
                 : op == 167 || op == 173                             ? 2
                 : op == 166 || op == 168 || (op >= 170 && op <= 172) ? 4096
                                                                      : lo;
        arity(lo, hi);
        if (lo)
            require(exists(0), name + " 需要文件号");
        auto file = n(0);
        if (op == 165 || op == 167 || op == 169) {
            if (op == 165)
                require(exists(1), "读入字节集需要指定长度");
            return managedCall("e_stream_read", {file, b.getInt32(op), n(1, -1)},
                               op == 165 ? Binary : Text);
        }
        if (op == 166 || op == 168 || op == 170 || op == 171 || op == 172) {
            Value *success = b.getTrue();
            for (int i = 1; i < args.size(); ++i) {
                require(exists(i), name + " 参数不能为空");
                Value *result;
                if (op == 171 || op == 172) {
                    Slot a;
                    if (op == 171)
                        a = address(args[i]);
                    else {
                        auto v = arg(i);
                        require(v.t != Void, "写出数据需要有效数据");
                        a = {v.t, alloc(type(v.t), "file.value"), v.elem};
                        b.CreateStore(v.v, a.addr);
                    }
                    auto t = a.t == Array ? a.elem : a.t;
                    int kind = t == Text ? 10 : t == Binary ? 11 : t == Bool ? 9 : storedWidth(t);
                    require(kind, name + " 不支持 " + typeName(t));
                    result = runtime(
                        "e_stream_value", type(Int),
                        {file, b.getInt32(op == 171), b.getInt32(kind), b.getInt32(a.t == Array), a.addr});
                } else {
                    auto value = op == 166 ? convert(arg(i), Binary) : toText(arg(i));
                    result = runtime("e_stream_write", type(Int), {file, b.getInt32(op), value.v});
                }
                success = b.CreateAnd(success, b.CreateICmpNE(result, zero(Int)));
            }
            return {Bool, success};
        }
        if (op >= 160 && op <= 162)
            require((op == 162 || exists(1)) && exists(2), name + " 缺少参数");
        auto value =
            runtime("e_stream", type(Int), {file, b.getInt32(op), n(1, op == 162 ? 1 : 0), n(2), n(3)});
        if (op == 158 || op == 159)
            return {};
        return op >= 174 ? V{Int, value} : convert({Int, value}, Bool);
    }
    if (name == "取文本注册项" || name == "取数值注册项" || name == "取字节集注册项" ||
        name == "写注册项" || name == "删除注册项" || name == "注册项是否存在") {
        bool write = name == "写注册项", remove = name == "删除注册项", check = name == "注册项是否存在";
        arity(write ? 3 : 2, remove || check ? 2 : 3);
        require(exists(0) && exists(1), name + " 缺少根目录或注册项名称");
        auto root = n(0), path = s(1);
        if (remove || check)
            return convert(
                {Int, runtime(remove ? "e_setting_remove" : "e_setting_exists", type(Int), {root, path})},
                Bool);
        if (write) {
            auto value = args[2].kind == Expr::Array ? binaryLiteral(args[2]) : arg(2);
            if (value.t != Dynamic && !numeric(value.t) && value.t != Text && value.t != Binary)
                return {Bool, b.getFalse()};
            return convert(
                {Int, runtime("e_setting_write", type(Int), {root, path, convert(value, Dynamic).v})},
                Bool);
        }
        if (name == "取数值注册项")
            return {Int, runtime("e_setting_number", type(Int), {root, path, n(2)})};
        if (name == "取字节集注册项")
            return managedCall(
                "e_setting_read",
                {root, path, b.getInt32(2), exists(2) ? binaryLiteral(args[2]).v : zero(Binary)}, Binary);
        return managedCall("e_setting_read", {root, path, b.getInt32(1), s(2)});
    }
    if (name == "取文本注册表项" || name == "取数值注册表项" || name == "取字节集注册表项" ||
        name == "写注册表项" || name == "删除注册表项") {
        bool remove = name == "删除注册表项", write = name == "写注册表项";
        arity(remove ? 1 : write ? 4 : 3, remove ? 3 : 4);
        require(exists(0) && (remove || (exists(1) && exists(2))), name + " 缺少必需的名称");
        auto app = s(0), group = s(1), entry = s(2);
        if (remove)
            return convert({Int, runtime("e_pref_remove", type(Int), {app, group, entry})}, Bool);
        if (write) {
            auto value = args[3].kind == Expr::Array ? binaryLiteral(args[3]) : arg(3);
            if (value.t != Dynamic && !numeric(value.t) && value.t != Text && value.t != Binary)
                return {Bool, b.getFalse()};
            int kind = value.t == Text ? 1 : value.t == Binary ? 2 : value.t == Dynamic ? 4 : 3;
            auto result = runtime("e_pref_write", type(Int),
                                  {app, group, entry, b.getInt32(kind), kind == 3 ? zero(Pointer) : value.v,
                                   kind == 3 ? convert(value, Int).v : zero(Int)});
            return convert({Int, result}, Bool);
        }
        if (name == "取数值注册表项")
            return {Int, runtime("e_pref_number", type(Int), {app, group, entry, n(3)})};
        if (name == "取字节集注册表项")
            return managedCall(
                "e_pref_read",
                {app, group, entry, b.getInt32(2), exists(3) ? binaryLiteral(args[3]).v : zero(Binary)},
                Binary);
        return managedCall("e_pref_read", {app, group, entry, b.getInt32(1), s(3)});
    }
    if (name == "读配置项") {
        arity(3, 4);
        return managedCall("e_ini_read", {s(0), s(1), s(2), s(3)});
    }
    if (name == "写配置项") {
        arity(2, 4);
        auto ok = runtime("e_ini_write", type(Int),
                          {s(0), s(1), s(2), s(3), b.getInt32(exists(2)), b.getInt32(exists(3))});
        return convert({Int, ok}, Bool);
    }
    if (name == "取配置节名") {
        arity(1, 1);
        return managedCall("e_ini_names", {s(0)}, Array, Text);
    }
    if (name == "读入文件") {
        arity(1, 1);
        return managedCall("e_file_read", {s(0)}, Binary);
    }
    if (name == "写到文件") {
        arity(2, 1024);
        auto path = s(0);
        auto content = binaryLiteral(args[1]);
        for (int i = 2; i < args.size(); ++i)
            content = binary("＋", content, binaryLiteral(args[i]));
        return convert({Int, runtime("e_file_write", type(Int), {path, content.v})}, Bool);
    }
    if (name == "取命令行") {
        arity(1, 1);
        store(args[0], managedCall("e_arguments", {}, Array, Text));
        return {};
    }
    if (name == "取运行目录" || name == "取执行文件名" || name == "取当前目录") {
        arity(0, 0);
        return managedCall("e_directory", {b.getInt32(name == "取运行目录"     ? 65
                                                      : name == "取执行文件名" ? 66
                                                                               : 140)});
    }
    if (name == "读环境变量") {
        arity(1, 1);
        return managedCall("e_env", {s(0)});
    }
    if (name == "写环境变量") {
        arity(2, 2);
        return convert({Int, runtime("e_setenv", type(Int), {s(0), s(1)})}, Bool);
    }
    if (name == "载入图片") {
        arity(1, 1);
        auto data = args[0].kind == Expr::Array ? binaryLiteral(args[0]) : arg(0);
        require(data.t == Text || data.t == Binary, "载入图片需要图片字节集或文件名");
        return {Int, runtime("e_load_image", type(Int), {data.v, b.getInt32(data.t == Text)})};
    }
    if (name == "卸载图片") {
        arity(1, 1);
        runtime("e_free_image", type(Void), {n(0)});
        return {};
    }
    if (name == "取颜色值") {
        arity(3, 3);
        Value *value = b.getInt32(0);
        for (int i = 0; i < 3; ++i)
            value = b.CreateOr(value, b.CreateShl(b.CreateAnd(n(i), 255), 8 * i));
        return {Int, value};
    }
    if (name == "标准输入") {
        arity(0, 1);
        return managedCall(debug ? "e_trace_input" : "e_console_input", {n(0, 1)});
    }
    if (name == "标准输出") {
        arity(1, 4096);
        int first = args.size() > 1 ? 1 : 0;
        auto device = first ? n(0, 1) : b.getInt32(1);
        for (int i = first; i < args.size(); ++i)
            runtime("e_console", type(Void), {s(i), device});
        return {};
    }
    if (name == "检查" || name == "暂停") {
        bool check = name == "检查";
        arity(check, check);
        auto failed = check ? b.CreateNot(convert(arg(0), Bool).v) : b.getTrue();
        auto location = statement ? statement->location() : Str();
        if (debug)
            runtime("e_trace_break", type(Void), {b.CreateZExt(failed, type(Int)), b.getInt32(check)});
        else if (check)
            runtime("e_check", type(Void), {b.CreateZExt(failed, type(Int)), str(location)});
        return {};
    }
    if (name == "调试输出" || name == "输出调试文本") {
        for (int i = 0; i < args.size(); ++i) {
            if (i)
                runtime("e_print", type(Void), {literal(" ").v, b.getInt32(0)});
            runtime("e_print", type(Void), {s(i), b.getInt32(i + 1 == args.size())});
        }
        return {};
    }
    if (name == "输入框") {
        arity(4, 6);
        auto dest = address(args[3]);
        require(dest.t == Text || numeric(dest.t), "输入框第四个参数需要文本或数值变量");
        auto response = managedCall("e_input", {s(0), s(1), s(2), n(4, 1)});
        auto ok = b.CreateIsNotNull(response.v);
        auto value = dest.t == Text
                         ? response
                         : convert({Real, runtime("e_to_number", type(Real), {response.v})}, dest.t);
        assign(dest, {dest.t, b.CreateSelect(ok, value.v, load(dest).v)});
        return {Bool, ok};
    }
    if (name == "信息框") {
        arity(1, 4);
        return {Int, runtime("e_message", type(Int), {s(0), n(1), s(2)})};
    }
    if (name == "结束") {
        arity(0, 1);
        runtime("e_exit", type(Void), {n(0)});
        return {};
    }
    if (name == "取反") {
        arity(1, 1);
        return {Bool, b.CreateNot(convert(arg(0), Bool).v)};
    }
    if (name == "左移" || name == "右移") {
        arity(2, 2);
        auto value = convert(arg(0), Int).v;
        // x86 的 32 位移位计数仅取低五位。LLVM 越界移位会得到 poison。
        auto count = b.CreateAnd(convert(arg(1), Int).v, b.getInt32(31));
        return {Int, name == "左移" ? b.CreateShl(value, count) : b.CreateAShr(value, count)};
    }
    if (name == "合并整数" || name == "合并短整数") {
        arity(2, 2);
        auto width = name == "合并整数" ? 16 : 8;
        auto low = b.CreateAnd(convert(arg(0), Int).v, b.getInt32((1 << width) - 1));
        auto high = b.CreateShl(convert(arg(1), Int).v, width);
        return convert({Int, b.CreateOr(low, high)}, width == 16 ? Int : Short);
    }
    if (name == "反转整数字节序") {
        arity(1, 1);
        return {Int, b.CreateUnaryIntrinsic(Intrinsic::bswap, convert(arg(0), Int).v)};
    }
    if (name == "二进制") {
        arity(1, 1);
        auto bits = constantText(0);
        require(!bits.isEmpty() && bits.size() <= 32, "二进制文本常量需要 1 至 32 位");
        quint32 value = 0;
        for (QChar bit : bits) {
            require(bit == '0' || bit == '1', "二进制文本常量只能含 0 和 1");
            value = (value << 1) | (bit == '1');
        }
        return {Int, b.getInt32(value)};
    }
    if (name == "位取反") {
        arity(1, 1);
        return {Int, b.CreateNot(n(0))};
    }
    if (name == "位与" || name == "位或" || name == "位异或") {
        arity(2, 1024);
        Value *v = n(0);
        for (int i = 1; i < args.size(); ++i)
            v = name == "位与"   ? b.CreateAnd(v, n(i))
                : name == "位或" ? b.CreateOr(v, n(i))
                                 : b.CreateXor(v, n(i));
        return {Int, v};
    }
    if (name == "赋值") {
        arity(2, 2);
        store(args[0], arg(1));
        return {};
    }
    if (name == "连续赋值") {
        arity(2, 1024);
        auto x = arg(0);
        for (int i = 1; i < args.size(); ++i)
            store(args[i], x);
        return {};
    }
    if (name == "交换变量") {
        arity(2, 2);
        auto x = arg(0), y = arg(1);
        store(args[0], y);
        store(args[1], x);
        return {};
    }
    if (name == "强制交换变量") {
        arity(2, 2);
        auto left = address(args[0]), right = address(args[1]);
        bool same = left.t == right.t && left.elem == right.elem && left.widget == right.widget;
        bool plain = storedWidth(left.t) && storedWidth(left.t) == storedWidth(right.t) && left.t != Bool &&
                     right.t != Bool;
        require(same || plain, "强制交换变量需要相同的对象类型或等宽的数值类型");
        // 先读两个槽再整体交换所有权。这里不能通过通常的赋值路径复制记录。
        auto a = b.CreateLoad(type(left.t), left.addr);
        auto c = b.CreateLoad(type(right.t), right.addr);
        b.CreateStore(b.CreateBitCast(c, type(left.t)), left.addr);
        b.CreateStore(b.CreateBitCast(a, type(right.t)), right.addr);
        return {};
    }
    if (name == "到文本") {
        arity(1, 1);
        return toText(args[0].kind == Expr::Array ? binaryLiteral(args[0]) : arg(0));
    }
    if (name == "到字节" || name == "到短整数" || name == "到数值" || name == "到整数" ||
        name == "到长整数" || name == "到小数" || name == "到双精度小数") {
        arity(1, 1);
        V x = args[0].kind == Expr::Array ? binaryLiteral(args[0]) : arg(0);
        auto target = name == "到字节"     ? Byte
                      : name == "到短整数" ? Short
                      : name == "到整数"   ? Int
                      : name == "到长整数" ? Long
                      : name == "到小数"   ? Float
                                           : Real;
        if (x.t == Pointer && (target == Int || target == Long)) {
            require(target == Long || buildTarget.bits() == 32,
                    "64 位子程序指针需要使用到长整数，以免截断地址");
            return {target, b.CreatePtrToInt(dllAddress(x.v), type(target))};
        }
        if (x.t == Binary)
            return unpackScalar(x.v, target, b.getInt32(1), zero(Pointer));
        if (x.t == Text && target == Long)
            return {Long, runtime("e_parse_long", type(Long), {x.v})};
        if (x.t == Text)
            x = {Real, runtime("e_to_number", type(Real), {x.v})};
        return convert(x, target);
    }
    static const QStringList maths{"取符号",   "取绝对值",   "取整",    "绝对取整", "四舍五入",
                                   "求次方",   "求平方根",   "求正弦",  "求余弦",   "求正切",
                                   "求反正切", "求自然对数", "求反对数"};
    if (maths.contains(name)) {
        int op = 22 + maths.indexOf(name);
        arity(op == 27 ? 2 : 1, op == 26 || op == 27 ? 2 : 1);
        return {Real,
                runtime("e_math", type(Real), {b.getInt32(op), real(0), exists(1) ? real(1) : zero(Real)})};
    }
    if (name == "是否运算正确") {
        arity(1, 1);
        return convert({Int, runtime("e_finite", type(Int), {real(0)})}, Bool);
    }
    if (name == "置随机数种子") {
        arity(0, 1);
        runtime("e_seed", type(Void), {n(0)});
        return {};
    }
    if (name == "取随机数") {
        arity(0, 2);
        return {Int, runtime("e_rand", type(Int), {n(0), n(1, INT32_MAX)})};
    }
    auto blob = [&](int i) -> Value * {
        return exists(i) ? binaryLiteral(args[i]).v : zero(Binary);
    };
    if (name == "文本到UTF8" || name == "文本到UTF16" || name == "取统一文本") {
        bool uniform = name == "取统一文本";
        arity(1, uniform ? 3 : 1);
        auto value = convert(arg(0), Text).v;
        auto wide = uniform ? n(1, 1) : b.getInt32(name == "文本到UTF16");
        auto terminated = uniform ? n(2, 1) : wide;
        return managedCall("e_unicode_bytes", {value, wide, terminated}, Binary);
    }
    if (name == "取统一文本长度") {
        arity(1, 2);
        return {Int, runtime("e_unicode_length", type(Int), {convert(arg(0), Text).v, n(1, 1)})};
    }
    if (name == "UTF8到文本" || name == "UTF16到文本") {
        arity(1, 1);
        require(exists(0), name + " 需要字节集");
        return managedCall("e_unicode_text", {blob(0), b.getInt32(name == "UTF16到文本")});
    }
    if (name == "取字节集内整数") {
        arity(2, 3);
        require(exists(0) && exists(1), name + " 需要字节集和偏移");
        return {Int, runtime("e_byte_integer", type(Int), {blob(0), n(1), n(2)})};
    }
    if (name == "置字节集内整数") {
        arity(3, 4);
        require(exists(0) && exists(1) && exists(2), name + " 需要字节集、偏移和整数");
        runtime("e_byte_set_integer", type(Void), {blob(0), n(1), n(2), n(3)});
        return {};
    }
    if (name == "到字节集") {
        arity(1, 1);
        return toBinary(arg(0));
    }
    if (name == "取字节集数据") {
        arity(2, 3);
        return readBinary(args);
    }
    if (name == "取字节集左边" || name == "取字节集右边" || name == "取字节集中间") {
        bool mid = name == "取字节集中间";
        arity(mid ? 3 : 2, mid ? 3 : 2);
        return managedCall(
            "e_byte_slice",
            {blob(0), mid ? n(1) : integer(1).v, n(mid ? 2 : 1), b.getInt32(name == "取字节集右边")},
            Binary);
    }
    if (name == "寻找字节集" || name == "倒找字节集") {
        arity(2, 3);
        bool reverse = name == "倒找字节集";
        return {Int, runtime("e_byte_find", type(Int),
                             {blob(0), blob(1), n(2, reverse ? INT32_MAX : 1), b.getInt32(reverse)})};
    }
    if (name == "字节集替换") {
        arity(3, 4);
        return managedCall("e_byte_splice", {blob(0), n(1), n(2), blob(3)}, Binary);
    }
    if (name == "子字节集替换") {
        arity(2, 5);
        return managedCall("e_byte_replace", {blob(0), blob(1), blob(2), n(3, 1), n(4, -1)}, Binary);
    }
    if (name == "取空白字节集" || name == "取重复字节集") {
        bool blank = name == "取空白字节集";
        arity(blank ? 1 : 2, blank ? 1 : 2);
        return managedCall("e_byte_repeat", {n(0), blob(1), b.getInt32(blank)}, Binary);
    }
    if (name == "分割字节集" || name == "分割文本") {
        arity(1, 3);
        require(exists(0), name + " 缺少第 1 个参数");
        const bool binary = name == "分割字节集";
        auto item = binary ? Binary : Text;
        auto source = binary ? blob(0) : s(0);
        auto separator =
            exists(1) ? (binary ? blob(1) : s(1)) : literal(binary ? Bytes(1, '\0') : Bytes(","), item).v;
        return managedCall(binary ? "e_split_bytes" : "e_split", {source, separator, n(2, INT32_MAX)},
                           Array, item);
    }
    if (name == "取文本长度" || name == "取字节集长度") {
        arity(1, 1);
        auto x = arg(0);
        if (x.t == Dynamic)
            x = convert(x, name == "取文本长度" ? Text : Binary);
        require(x.t == Text || x.t == Binary, "取长度需要文本或字节集");
        return {Int, runtime("e_len", type(Int), {x.v, b.getInt32(x.t == Binary)})};
    }
    if (name == "取文本左边" || name == "取文本右边" || name == "取文本中间") {
        bool mid = name == "取文本中间";
        arity(mid ? 3 : 2, mid ? 3 : 2);
        return managedCall("e_slice", {s(0), mid ? n(1) : integer(1).v, n(mid ? 2 : 1),
                                       b.getInt32(name == "取文本右边" ? 78 : 77)});
    }
    static const QMap<Str, int> ops{{"到大写", 84}, {"到小写", 85},     {"到全角", 86},    {"到半角", 87},
                                    {"删首空", 91}, {"删尾空", 92},     {"删首尾空", 93},  {"删全部空", 94},
                                    {"字符", 80},   {"取空白文本", 97}, {"取重复文本", 98}};
    if (ops.contains(name)) {
        int op = ops[name];
        arity(op == 98 ? 2 : 1, op == 98 ? 2 : 1);
        bool count = op == 97 || op == 98 || op == 80;
        return managedCall("e_string", {b.getInt32(op), s(count ? 1 : 0), count ? n(0) : integer(0).v});
    }
    if (name == "到时间") {
        arity(1, 1);
        auto x = arg(0);
        if (x.t == Date || numeric(x.t))
            return convert(x, Date);
        return {Date, runtime("e_date", type(Date), {toText(x).v})};
    }
    if (name == "数值到金额") {
        arity(1, 2);
        return managedCall("e_money", {real(0), n(1)});
    }
    if (name == "数值到格式文本") {
        arity(1, 3);
        return managedCall("e_formatted", {real(0), n(1, -1), n(2)});
    }
    if (name == "取十六进制文本" || name == "取八进制文本") {
        arity(1, 1);
        return managedCall("e_radix", {n(0), b.getInt32(name == "取十六进制文本" ? 16 : 8)});
    }
    if (name == "十六进制") {
        arity(1, 1);
        return {Int, runtime("e_hex", type(Int), {s(0)})};
    }
    if (name == "数值到大写") {
        arity(1, 2);
        return managedCall("e_upper_number", {real(0), n(1)});
    }
    if (name == "取现行时间") {
        arity(0, 0);
        return {Date, runtime("e_now", type(Date))};
    }
    if (name == "置现行时间") {
        arity(1, 1);
        auto value = convert(arg(0), Date);
        return convert({Int, runtime("e_set_now", type(Int), {value.v})}, Bool);
    }
    if (name == "指定时间") {
        arity(1, 6);
        return {Date, runtime("e_date_make", type(Date), {n(0), n(1, 1), n(2, 1), n(3), n(4), n(5)})};
    }
    if (name == "时间到文本") {
        arity(1, 2);
        return managedCall("e_date_part_text", {real(0), n(1, 1)});
    }
    if (name == "取某月天数") {
        arity(2, 2);
        return {Int, runtime("e_month_days", type(Int), {n(0), n(1)})};
    }
    if (name == "增减时间") {
        arity(3, 3);
        return {Date, runtime("e_date_add", type(Date), {real(0), n(1), n(2)})};
    }
    if (name == "取时间间隔") {
        arity(3, 3);
        return {Real, runtime("e_date_diff", type(Real), {real(0), real(1), n(2)})};
    }
    if (name == "取日期" || name == "取时间") {
        arity(1, 1);
        return {Date, runtime("e_date_only", type(Date), {real(0), b.getInt32(name == "取时间")})};
    }
    static const QMap<Str, int> parts{{"取年份", 1}, {"取月份", 3}, {"取日", 5}, {"取星期几", 9},
                                      {"取小时", 6}, {"取分钟", 7}, {"取秒", 8}, {"取时间部分", 0}};
    if (parts.contains(name)) {
        int part = parts[name];
        arity(part ? 1 : 2, part ? 1 : 2);
        return {Int, runtime("e_date_part", type(Int), {real(0), part ? b.getInt32(part) : n(1)})};
    }
    if (name == "取代码") {
        arity(1, 2);
        return {Int, runtime("e_code", type(Int), {s(0), n(1, 1)})};
    }
    if (name == "文本比较") {
        arity(2, 3);
        return {Int, runtime("e_compare", type(Int), {s(0), s(1), n(2, 1)})};
    }
    if (name == "寻找文本" || name == "倒找文本") {
        arity(2, 4);
        bool reverse = name == "倒找文本";
        return {Int, runtime("e_find", type(Int),
                             {s(0), s(1), n(2, reverse ? INT32_MAX : 1), b.getInt32(reverse), n(3)})};
    }
    if (name == "文本替换") {
        arity(4, 4);
        return managedCall("e_splice", {s(0), n(1), n(2), s(3)});
    }
    if (name == "子文本替换") {
        arity(2, 6);
        return managedCall("e_replace", {s(0), s(1), s(2), n(3, 1), n(4, -1), n(5, 1)});
    }
    if (name == "取数组成员数" || name == "取数组下标") {
        arity(1, 2);
        auto a = arg(0);
        require(a.t != Void, name + " 需要变量或数组值");
        const bool bound = name == "取数组下标";
        auto dim = n(1, bound ? 1 : 0);
        if (bound)
            if (auto index = dyn_cast<ConstantInt>(dim))
                require(index->getSExtValue() >= 1, "数组维索引必须大于或等于 1");
        if (a.t != Array)
            return integer(bound ? 0 : -1);
        return {Int, runtime(bound ? "e_bound" : "e_count", type(Int), {a.v, dim})};
    }
    if (name == "复制数组") {
        arity(2, 2);
        auto a = arg(1);
        require(a.t == Array, "需要数组");
        store(args[0], a);
        return {};
    }
    if (name == "数组清零") {
        arity(1, 1);
        auto a = arg(0);
        require(a.t == Array, "数组清零需要数组");
        runtime("e_clear_array", type(Void), {a.v});
        return {};
    }
    if (name == "重定义数组" || name == "清除数组") {
        bool clear = name == "清除数组";
        arity(clear ? 1 : 3, clear ? 1 : 34);
        auto a = arg(0);
        require(a.t == Array, "需要数组");
        QVector<Value *> dims;
        if (clear)
            dims << b.getInt32(0);
        else
            for (int i = 2; i < args.size(); ++i)
                dims << n(i);
        runtime("e_resize", type(Void), {a.v, n(1), b.getInt32(dims.size()), indices(dims)});
        return {};
    }
    if (name == "加入成员" || name == "插入成员") {
        int k = name == "加入成员" ? 1 : 2;
        arity(k + 1, k + 1);
        auto a = arg(0);
        require(a.t == Array, "需要数组");
        auto pos = k == 1 ? integer(0).v : n(1);
        auto value = args[k].kind != Expr::Array ? arg(k)
                     : a.elem == Binary          ? binaryLiteral(args[k])
                                                 : arrayLiteral(args[k], a.elem);
        if (value.t == Array) {
            require(a.elem == value.elem, name + " 的数组成员类型不匹配");
            runtime("e_insert_array", type(Void), {a.v, pos, value.v});
            return {};
        }
        auto ptr = runtime("e_insert", type(Text), {a.v, pos});
        assign({a.elem, ptr}, value);
        return {};
    }
    if (name == "删除成员") {
        arity(2, 3);
        auto a = arg(0);
        require(a.t == Array, "需要数组");
        return {Int, runtime("e_remove", type(Int), {a.v, n(1), n(2, 1)})};
    }
    if (name == "数组排序") {
        arity(1, 2);
        auto a = arg(0);
        require(a.t == Array && (a.elem == Text || a.elem == Date || numeric(a.elem)),
                "数组排序需要数值、日期或文本数组");
        runtime("e_sort", type(Void), {a.v, b.getInt32(a.elem), n(1, 1)});
        return {};
    }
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
} // namespace e::ir
