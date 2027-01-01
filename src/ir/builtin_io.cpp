#include "builtins.hpp"
#include "core/commands.hpp"

namespace e::ir {
std::optional<V> BuiltinCall::lowerFiles() const {
    static const auto fileCommands = [] {
        const auto &commands = core::commandNames();
        QMap<Str, int> table;
        for (int i = 134; i <= 175; ++i)
            table[commands.at(i)] = i;
        for (int i = 418; i <= 421; ++i)
            table[commands.at(i)] = i;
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
        auto path = textArg(0);
        if (op == 136)
            return ir.managedCall("e_volume", {path});
        if (op == 148) {
            require(ir.searchCursor, "寻找文件需要在子程序内调用");
            return ir.managedCall("e_find_file", {ir.searchCursor, path, intArg(1, -1)});
        }
        if (op == 149)
            return V{Date, ir.runtime("e_file_time", ir.type(Date), {path})};
        if (op == 153)
            return ir.managedCall("e_temp_name", {path});
        auto result = ir.runtime("e_file_action", ir.type(Int),
                                 {ir.b.getInt32(op), path, op == 152 ? ir.zero(Text) : textArg(1),
                                  op == 152 ? intArg(1) : ir.b.getInt32(0)});
        return op <= 135 || op == 150 || op == 151 ? V{Int, result} : ir.convert({Int, result}, Bool);
    }
    if (op == 156 || op == 157) {
        if (op == 157)
            arity(0, 0);
        else {
            arity(1, 3);
            require(exists(0), "打开文件需要文件名");
        }
        return V{Int, ir.runtime("e_open", ir.type(Int),
                                 {textArg(0), intArg(1, 3), intArg(2, 1), ir.b.getInt32(op == 157)})};
    }
    if (op == 421) {
        arity(2, 2);
        require(exists(0) && exists(1), "删除数据需要文件号和字节数");
        auto file = intArg(0);
        return ir.convert({Int, ir.runtime("e_stream_remove", ir.type(Int), {file, intArg(1)})}, Bool);
    }
    if (op >= 418 && op <= 420) {
        arity(2, 4096);
        require(exists(0), name + " 需要文件号");
        auto file = intArg(0);
        // The SDK inserts each text line in order, with its own CRLF.
        Value *success = ir.b.getTrue();
        for (int i = 1; i < args.size(); ++i) {
            require(exists(i), name + " 参数不能为空");
            auto value = op == 418 ? ir.binaryLiteral(args[i]) : arg(i);
            if (op == 418)
                require(value.t == Binary, name + " 需要字节集");
            else {
                if (value.t == Binary || value.t == Pointer || value.t >= Native)
                    continue;
                value = ir.toText(value);
            }
            auto result = ir.runtime("e_stream_insert", ir.type(Int), {file, ir.b.getInt32(op), value.v});
            success = ir.b.CreateAnd(success, ir.b.CreateICmpNE(result, ir.zero(Int)));
        }
        return V{Bool, success};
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
        auto file = intArg(0);
        if (op == 165 || op == 167 || op == 169) {
            if (op == 165)
                require(exists(1), "读入字节集需要指定长度");
            return ir.managedCall("e_stream_read", {file, ir.b.getInt32(op), intArg(1, -1)},
                                  op == 165 ? Binary : Text);
        }
        if (op == 166 || op == 168 || op == 170 || op == 171 || op == 172) {
            Value *success = ir.b.getTrue();
            for (int i = 1; i < args.size(); ++i) {
                require(exists(i), name + " 参数不能为空");
                Value *result;
                if (op == 171 || op == 172) {
                    Slot a;
                    if (op == 171)
                        a = ir.address(args[i]);
                    else {
                        auto v = arg(i);
                        require(v.t != Void, "写出数据需要有效数据");
                        a = {v.t, ir.alloc(ir.type(v.t), "file.value"), v.elem};
                        ir.b.CreateStore(v.v, a.addr);
                    }
                    auto t = a.t == Array ? a.elem : a.t;
                    int kind = t == Text ? 10 : t == Binary ? 11 : t == Bool ? 9 : storedWidth(t);
                    require(kind, name + " 不支持 " + ir.typeName(t));
                    result = ir.runtime("e_stream_value", ir.type(Int),
                                        {file, ir.b.getInt32(op == 171), ir.b.getInt32(kind),
                                         ir.b.getInt32(a.t == Array), a.addr});
                } else {
                    auto value = op == 166 ? ir.convert(arg(i), Binary) : ir.toText(arg(i));
                    result = ir.runtime("e_stream_write", ir.type(Int), {file, ir.b.getInt32(op), value.v});
                }
                success = ir.b.CreateAnd(success, ir.b.CreateICmpNE(result, ir.zero(Int)));
            }
            return V{Bool, success};
        }
        if (op >= 160 && op <= 162)
            require((op == 162 || exists(1)) && exists(2), name + " 缺少参数");
        auto value =
            ir.runtime("e_stream", ir.type(Int),
                       {file, ir.b.getInt32(op), intArg(1, op == 162 ? 1 : 0), intArg(2), intArg(3)});
        if (op == 158 || op == 159)
            return V{};
        return op >= 174 ? V{Int, value} : ir.convert({Int, value}, Bool);
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerSettings() const {
    if (name == "取文本注册项" || name == "取数值注册项" || name == "取字节集注册项" ||
        name == "写注册项" || name == "删除注册项" || name == "注册项是否存在") {
        bool write = name == "写注册项", remove = name == "删除注册项", check = name == "注册项是否存在";
        arity(write ? 3 : 2, remove || check ? 2 : 3);
        require(exists(0) && exists(1), name + " 缺少根目录或注册项名称");
        auto root = intArg(0), path = textArg(1);
        if (remove || check)
            return ir.convert({Int, ir.runtime(remove ? "e_setting_remove" : "e_setting_exists",
                                               ir.type(Int), {root, path})},
                              Bool);
        if (write) {
            auto value = args[2].kind == Expr::Array ? ir.binaryLiteral(args[2]) : arg(2);
            if (value.t != Dynamic && !numeric(value.t) && value.t != Text && value.t != Binary)
                return V{Bool, ir.b.getFalse()};
            return ir.convert({Int, ir.runtime("e_setting_write", ir.type(Int),
                                               {root, path, ir.convert(value, Dynamic).v})},
                              Bool);
        }
        if (name == "取数值注册项")
            return V{Int, ir.runtime("e_setting_number", ir.type(Int), {root, path, intArg(2)})};
        if (name == "取字节集注册项")
            return ir.managedCall(
                "e_setting_read",
                {root, path, ir.b.getInt32(2), exists(2) ? ir.binaryLiteral(args[2]).v : ir.zero(Binary)},
                Binary);
        return ir.managedCall("e_setting_read", {root, path, ir.b.getInt32(1), textArg(2)});
    }
    if (name == "取文本注册表项" || name == "取数值注册表项" || name == "取字节集注册表项" ||
        name == "写注册表项" || name == "删除注册表项") {
        bool remove = name == "删除注册表项", write = name == "写注册表项";
        arity(remove ? 1 : write ? 4 : 3, remove ? 3 : 4);
        require(exists(0) && (remove || (exists(1) && exists(2))), name + " 缺少必需的名称");
        auto app = textArg(0), group = textArg(1), entry = textArg(2);
        if (remove)
            return ir.convert({Int, ir.runtime("e_pref_remove", ir.type(Int), {app, group, entry})}, Bool);
        if (write) {
            auto value = args[3].kind == Expr::Array ? ir.binaryLiteral(args[3]) : arg(3);
            if (value.t != Dynamic && !numeric(value.t) && value.t != Text && value.t != Binary)
                return V{Bool, ir.b.getFalse()};
            int kind = value.t == Text ? 1 : value.t == Binary ? 2 : value.t == Dynamic ? 4 : 3;
            auto result =
                ir.runtime("e_pref_write", ir.type(Int),
                           {app, group, entry, ir.b.getInt32(kind), kind == 3 ? ir.zero(Pointer) : value.v,
                            kind == 3 ? ir.convert(value, Int).v : ir.zero(Int)});
            return ir.convert({Int, result}, Bool);
        }
        if (name == "取数值注册表项")
            return V{Int, ir.runtime("e_pref_number", ir.type(Int), {app, group, entry, intArg(3)})};
        if (name == "取字节集注册表项")
            return ir.managedCall("e_pref_read",
                                  {app, group, entry, ir.b.getInt32(2),
                                   exists(3) ? ir.binaryLiteral(args[3]).v : ir.zero(Binary)},
                                  Binary);
        return ir.managedCall("e_pref_read", {app, group, entry, ir.b.getInt32(1), textArg(3)});
    }
    if (name == "读配置项") {
        arity(3, 4);
        return ir.managedCall("e_ini_read", {textArg(0), textArg(1), textArg(2), textArg(3)});
    }
    if (name == "写配置项") {
        arity(2, 4);
        auto ok = ir.runtime("e_ini_write", ir.type(Int),
                             {textArg(0), textArg(1), textArg(2), textArg(3), ir.b.getInt32(exists(2)),
                              ir.b.getInt32(exists(3))});
        return ir.convert({Int, ok}, Bool);
    }
    if (name == "取配置节名") {
        arity(1, 1);
        return ir.managedCall("e_ini_names", {textArg(0)}, Array, Text);
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerStreams() const {
    if (name == "读入文件") {
        arity(1, 1);
        return ir.managedCall("e_file_read", {textArg(0)}, Binary);
    }
    if (name == "写到文件") {
        arity(2, 1024);
        auto path = textArg(0);
        auto content = ir.binaryLiteral(args[1]);
        for (int i = 2; i < args.size(); ++i)
            content = ir.binary("＋", content, ir.binaryLiteral(args[i]));
        return ir.convert({Int, ir.runtime("e_file_write", ir.type(Int), {path, content.v})}, Bool);
    }
    if (name == "取命令行") {
        arity(1, 1);
        ir.store(args[0], ir.managedCall("e_arguments", {}, Array, Text));
        return V{};
    }
    if (name == "取运行目录" || name == "取执行文件名" || name == "取当前目录") {
        arity(0, 0);
        return ir.managedCall("e_directory", {ir.b.getInt32(name == "取运行目录"     ? 65
                                                            : name == "取执行文件名" ? 66
                                                                                     : 140)});
    }
    if (name == "读环境变量") {
        arity(1, 1);
        return ir.managedCall("e_env", {textArg(0)});
    }
    if (name == "写环境变量") {
        arity(2, 2);
        return ir.convert({Int, ir.runtime("e_setenv", ir.type(Int), {textArg(0), textArg(1)})}, Bool);
    }
    return std::nullopt;
}
} // namespace e::ir
