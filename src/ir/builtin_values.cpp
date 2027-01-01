#include "builtins.hpp"
#include <llvm/IR/Intrinsics.h>

namespace e::ir {
std::optional<V> BuiltinCall::lowerSelection() const {
    if (name == "是否为空") {
        arity(1, 1);
        require(args[0].kind == Expr::Name, "是否为空需要可空参数名");
        auto a = ir.variable(args[0].text);
        require(a.present, "不是可空参数 " + args[0].text);
        return V{Bool, ir.b.CreateNot(a.present)};
    }
    if (name == "选择" || name == "多项选择") {
        bool condition = name == "选择";
        arity(condition ? 3 : 2, condition ? 3 : 65535);
        auto index = condition
                         ? ir.b.CreateSelect(ir.convert(arg(0), Bool).v, ir.b.getInt32(1), ir.b.getInt32(2))
                         : intArg(0);
        // Braces denote either an array or a byte string. Propagate the
        // expected type through nested choices, never into the condition.
        auto result = expectBinary ? ir.binaryLiteral(args[1]) : arg(1);
        require(result.t != Void, "选择项不能是无返回值命令");
        for (int i = 2; i < args.size(); ++i) {
            auto current = result.t == Binary ? ir.binaryLiteral(args[i]) : ir.convert(arg(i), result.t);
            result.v = ir.b.CreateSelect(ir.b.CreateICmpEQ(index, ir.b.getInt32(i)), current.v, result.v);
        }
        return result;
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerBits() const {
    if (name == "取反") {
        arity(1, 1);
        return V{Bool, ir.b.CreateNot(ir.convert(arg(0), Bool).v)};
    }
    if (name == "左移" || name == "右移") {
        arity(2, 2);
        auto value = ir.convert(arg(0), Int).v;
        // x86 的 32 位移位计数仅取低五位。LLVM 越界移位会得到 poison。
        auto count = ir.b.CreateAnd(ir.convert(arg(1), Int).v, ir.b.getInt32(31));
        return V{Int, name == "左移" ? ir.b.CreateShl(value, count) : ir.b.CreateAShr(value, count)};
    }
    if (name == "合并整数" || name == "合并短整数") {
        arity(2, 2);
        auto width = name == "合并整数" ? 16 : 8;
        auto low = ir.b.CreateAnd(ir.convert(arg(0), Int).v, ir.b.getInt32((1 << width) - 1));
        auto high = ir.b.CreateShl(ir.convert(arg(1), Int).v, width);
        return ir.convert({Int, ir.b.CreateOr(low, high)}, width == 16 ? Int : Short);
    }
    if (name == "反转整数字节序") {
        arity(1, 1);
        return V{Int, ir.b.CreateUnaryIntrinsic(Intrinsic::bswap, ir.convert(arg(0), Int).v)};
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
        return V{Int, ir.b.getInt32(value)};
    }
    if (name == "位取反") {
        arity(1, 1);
        return V{Int, ir.b.CreateNot(intArg(0))};
    }
    if (name == "位与" || name == "位或" || name == "位异或") {
        arity(2, 1024);
        Value *v = intArg(0);
        for (int i = 1; i < args.size(); ++i)
            v = name == "位与"   ? ir.b.CreateAnd(v, intArg(i))
                : name == "位或" ? ir.b.CreateOr(v, intArg(i))
                                 : ir.b.CreateXor(v, intArg(i));
        return V{Int, v};
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerAssignment() const {
    if (name == "赋值") {
        arity(2, 2);
        ir.store(args[0], arg(1));
        return V{};
    }
    if (name == "连续赋值") {
        arity(2, 1024);
        auto x = arg(0);
        for (int i = 1; i < args.size(); ++i)
            ir.store(args[i], x);
        return V{};
    }
    if (name == "交换变量") {
        arity(2, 2);
        auto x = arg(0), y = arg(1);
        ir.store(args[0], y);
        ir.store(args[1], x);
        return V{};
    }
    if (name == "强制交换变量") {
        arity(2, 2);
        auto left = ir.address(args[0]), right = ir.address(args[1]);
        bool same = left.t == right.t && left.elem == right.elem && left.widget == right.widget;
        bool plain = storedWidth(left.t) && storedWidth(left.t) == storedWidth(right.t) && left.t != Bool &&
                     right.t != Bool;
        require(same || plain, "强制交换变量需要相同的对象类型或等宽的数值类型");
        // 先读两个槽再整体交换所有权。这里不能通过通常的赋值路径复制记录。
        auto a = ir.b.CreateLoad(ir.type(left.t), left.addr);
        auto c = ir.b.CreateLoad(ir.type(right.t), right.addr);
        ir.b.CreateStore(ir.b.CreateBitCast(c, ir.type(left.t)), left.addr);
        ir.b.CreateStore(ir.b.CreateBitCast(a, ir.type(right.t)), right.addr);
        return V{};
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerNumbers() const {
    if (name == "到文本") {
        arity(1, 1);
        return ir.toText(args[0].kind == Expr::Array ? ir.binaryLiteral(args[0]) : arg(0));
    }
    if (name == "到字节" || name == "到短整数" || name == "到数值" || name == "到整数" ||
        name == "到长整数" || name == "到小数" || name == "到双精度小数") {
        arity(1, 1);
        V x = args[0].kind == Expr::Array ? ir.binaryLiteral(args[0]) : arg(0);
        auto target = name == "到字节"     ? Byte
                      : name == "到短整数" ? Short
                      : name == "到整数"   ? Int
                      : name == "到长整数" ? Long
                      : name == "到小数"   ? Float
                                           : Real;
        if (x.t == Pointer && (target == Int || target == Long)) {
            require(target == Long || ir.buildTarget.bits() == 32,
                    "64 位子程序指针需要使用到长整数，以免截断地址");
            return V{target, ir.b.CreatePtrToInt(ir.dllAddress(x.v), ir.type(target))};
        }
        if (x.t == Binary)
            return ir.unpackScalar(x.v, target, ir.b.getInt32(1), ir.zero(Pointer));
        if (x.t == Text && target == Long)
            return V{Long, ir.runtime("e_parse_long", ir.type(Long), {x.v})};
        if (x.t == Text)
            x = {Real, ir.runtime("e_to_number", ir.type(Real), {x.v})};
        return ir.convert(x, target);
    }
    static const QStringList maths{"取符号",   "取绝对值",   "取整",    "绝对取整", "四舍五入",
                                   "求次方",   "求平方根",   "求正弦",  "求余弦",   "求正切",
                                   "求反正切", "求自然对数", "求反对数"};
    if (maths.contains(name)) {
        int op = 22 + maths.indexOf(name);
        arity(op == 27 ? 2 : 1, op == 26 || op == 27 ? 2 : 1);
        return V{Real, ir.runtime("e_math", ir.type(Real),
                                  {ir.b.getInt32(op), realArg(0), exists(1) ? realArg(1) : ir.zero(Real)})};
    }
    if (name == "是否运算正确") {
        arity(1, 1);
        return ir.convert({Int, ir.runtime("e_finite", ir.type(Int), {realArg(0)})}, Bool);
    }
    if (name == "置随机数种子") {
        arity(0, 1);
        ir.runtime("e_seed", ir.type(Void), {intArg(0)});
        return V{};
    }
    if (name == "取随机数") {
        arity(0, 2);
        return V{Int, ir.runtime("e_rand", ir.type(Int), {intArg(0), intArg(1, INT32_MAX)})};
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerArrays() const {
    if (name == "取数组成员数" || name == "取数组下标") {
        arity(1, 2);
        auto a = arg(0);
        require(a.t != Void, name + " 需要变量或数组值");
        const bool bound = name == "取数组下标";
        auto dim = intArg(1, bound ? 1 : 0);
        if (bound)
            if (auto index = dyn_cast<ConstantInt>(dim))
                require(index->getSExtValue() >= 1, "数组维索引必须大于或等于 1");
        if (a.t != Array)
            return ir.integer(bound ? 0 : -1);
        return V{Int, ir.runtime(bound ? "e_bound" : "e_count", ir.type(Int), {a.v, dim})};
    }
    if (name == "复制数组") {
        arity(2, 2);
        auto a = arg(1);
        require(a.t == Array, "需要数组");
        ir.store(args[0], a);
        return V{};
    }
    if (name == "数组清零") {
        arity(1, 1);
        auto a = arg(0);
        require(a.t == Array, "数组清零需要数组");
        ir.runtime("e_clear_array", ir.type(Void), {a.v});
        return V{};
    }
    if (name == "重定义数组" || name == "清除数组") {
        bool clear = name == "清除数组";
        arity(clear ? 1 : 3, clear ? 1 : 34);
        auto a = arg(0);
        require(a.t == Array, "需要数组");
        QVector<Value *> dims;
        if (clear)
            dims << ir.b.getInt32(0);
        else
            for (int i = 2; i < args.size(); ++i)
                dims << intArg(i);
        ir.runtime("e_resize", ir.type(Void),
                   {a.v, intArg(1), ir.b.getInt32(dims.size()), ir.indices(dims)});
        return V{};
    }
    if (name == "加入成员" || name == "插入成员") {
        int k = name == "加入成员" ? 1 : 2;
        arity(k + 1, k + 1);
        auto a = arg(0);
        require(a.t == Array, "需要数组");
        auto pos = k == 1 ? ir.integer(0).v : intArg(1);
        auto value = args[k].kind != Expr::Array ? arg(k)
                     : a.elem == Binary          ? ir.binaryLiteral(args[k])
                                                 : ir.arrayLiteral(args[k], a.elem);
        if (value.t == Array) {
            require(a.elem == value.elem, name + " 的数组成员类型不匹配");
            ir.runtime("e_insert_array", ir.type(Void), {a.v, pos, value.v});
            return V{};
        }
        auto ptr = ir.runtime("e_insert", ir.type(Text), {a.v, pos});
        ir.assign({a.elem, ptr}, value);
        return V{};
    }
    if (name == "删除成员") {
        arity(2, 3);
        auto a = arg(0);
        require(a.t == Array, "需要数组");
        return V{Int, ir.runtime("e_remove", ir.type(Int), {a.v, intArg(1), intArg(2, 1)})};
    }
    if (name == "数组排序") {
        arity(1, 2);
        auto a = arg(0);
        require(a.t == Array && (a.elem == Text || a.elem == Date || numeric(a.elem)),
                "数组排序需要数值、日期或文本数组");
        ir.runtime("e_sort", ir.type(Void), {a.v, ir.b.getInt32(a.elem), intArg(1, 1)});
        return V{};
    }
    return std::nullopt;
}
} // namespace e::ir
