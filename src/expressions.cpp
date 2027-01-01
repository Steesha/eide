#include "frontend.hpp"
#include "libs/dates.hpp"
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
} // namespace e::ir
