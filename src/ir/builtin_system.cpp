#include "builtins.hpp"
#include "preprocessor.hpp"

namespace e::ir {
std::optional<V> BuiltinCall::lowerAddresses() const {
    if (name == "指针是否有效") {
        arity(1, 1);
        auto v = ir.convert(arg(0), Pointer);
        return V{Bool, ir.b.CreateIsNotNull(v.v)};
    }
    if (name == "取最后错误") {
        arity(0, 0);
        return V{Int, ir.runtime("e_native_last_error", ir.type(Int), {})};
    }
    auto localAddress = [&](int index) {
        auto value = arg(index);
        if (value.t == Dynamic)
            value = ir.convert(value, Long);
        require(value.t >= Byte && value.t <= Long, name + " 需要整数型或长整数型地址");
        // Preserve bit 31 of original Win32 addresses, even on a 64-bit host.
        return ir.b.CreateZExtOrTrunc(value.v, ir.type(Long));
    };
    if (name == "写到内存") {
        arity(2, 3);
        auto data = args[0].kind == Expr::Array ? ir.binaryLiteral(args[0]) : arg(0);
        require(data.t != Array || data.elem == Byte, "写到内存只支持基本类型或字节数组");
        auto bytes = ir.toBinary(data);
        auto address = localAddress(1);
        auto limit = exists(2) ? ir.convert(arg(2), Long).v : ir.b.getInt64(-1);
        Value *terminate = ir.b.getInt32(data.t == Text);
        if (data.t == Dynamic) {
            auto tag = ir.runtime("e_value_kind", ir.type(Int), {data.v});
            terminate = ir.b.CreateZExt(ir.b.CreateICmpEQ(tag, ir.b.getInt32(Text)), ir.type(Int));
        }
        ir.runtime("e_pointer_write", ir.type(Void), {bytes.v, address, limit, terminate});
        return V{};
    }
    if (name == "指针到字节集" || name == "指针到文本" || name == "指针到整数" || name == "指针到小数" ||
        name == "指针到双精度小数") {
        const int count = name == "指针到字节集" ? 2 : 1;
        arity(count, count);
        auto address = localAddress(0);
        if (count == 2)
            return ir.managedCall("e_pointer_bytes", {address, ir.convert(arg(1), Long).v}, Binary);
        if (name == "指针到文本")
            return ir.managedCall("e_pointer_text", {address});
        if (name == "指针到整数")
            return V{Int, ir.runtime("e_pointer_integer", ir.type(Int), {address})};
        if (name == "指针到小数")
            return V{Float, ir.runtime("e_pointer_float", ir.type(Float), {address})};
        return V{Real, ir.runtime("e_pointer_double", ir.type(Real), {address})};
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerEnvironment() const {
    if (name == "取启动时间") {
        arity(0, 0);
        return V{Int, ir.runtime("e_ticks", ir.type(Int))};
    }
    if (name == "处理事件") {
        arity(0, 0);
        ir.runtime("e_pump", ir.type(Void));
        return V{};
    }
    if (name == "延时" || name == "延迟") {
        arity(1, 1);
        ir.runtime(ir.threads ? "e_thread_delay" : "e_delay", ir.type(Void), {intArg(0)});
        return V{};
    }
    if (name == "运行") {
        arity(1, 3);
        return ir.convert(
            {Int, ir.runtime("e_run_command", ir.type(Int), {textArg(0), intArg(1), intArg(2)})}, Bool);
    }
    if (name == "是否为调试版") {
        arity(0, 0);
        return V{Bool, ir.b.getInt1(ir.debug)};
    }
    if (name == "取系统语言") {
        arity(0, 0);
        return V{Int, ir.runtime("e_system_language", ir.type(Int))};
    }
    if (name == "取核心库版本") {
        arity(0, 0);
        static const auto core = Library::load({}, "krnln");
        auto version = Str("%1.%2").arg(core.major).arg(core.minor).toDouble();
        return V{Real, ConstantFP::get(ir.type(Real), version)};
    }
    if (name == "取运行时数据类型") {
        arity(1, 1);
        return ir.dataType(args[0].kind == Expr::Array ? ir.binaryLiteral(args[0]) : arg(0));
    }
    if (name == "取程序名称") {
        arity(1, 1);
        auto kind = dyn_cast<ConstantInt>(ir.convert(arg(0), Int).v);
        require(kind, "取程序名称需要整数常量");
        return ir.literal(ir.programName(int(kind->getSExtValue())).toUtf8());
    }
    if (name == "条件宏是否存在") {
        arity(1, 1);
        auto macro = constantText(0);
        require(ir.statement, "无法确定条件宏的位置");
        return ir.boolean(
            macroDefined(ir.project, ir.statement->file, ir.statement->number, macro, ir.buildTarget));
    }
    if (name == "取数据类型尺寸") {
        arity(1, 1);
        auto id = ir.convert(arg(0), Int).v;
        // The public type constants 1..8 have the same order as Byte..Date.
        // #子程序指针型 (9) is target-sized, unlike a serialized logic value.
        Value *size =
            ir.b.CreateSelect(ir.b.CreateICmpEQ(id, ir.b.getInt32(9)),
                              ir.b.getInt32(ir.module.getDataLayout().getPointerSize()), ir.b.getInt32(0));
        for (unsigned t = Byte; t <= Date; ++t)
            size = ir.b.CreateSelect(ir.b.CreateICmpEQ(id, ir.b.getInt32(t)),
                                     ir.b.getInt32(storedWidth(T(t))), size);
        return V{Int, size};
    }
    if (name == "取操作系统类别" || name == "取操作系统类别2") {
        arity(0, 0);
        return V{Int, ir.runtime("e_platform_version", ir.type(Int), {ir.b.getInt32(name.endsWith('2'))})};
    }
    if (name == "取主机名") {
        arity(0, 0);
        return ir.managedCall("e_host_name", {});
    }
    if (name == "取硬盘特征字") {
        arity(0, 0);
        fail("核心库命令 取硬盘特征字 尚无兼容首块物理硬盘特征字的原生实现");
    }
    return std::nullopt;
}
} // namespace e::ir
