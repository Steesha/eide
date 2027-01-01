#include "builtins.hpp"

namespace e::ir {
std::optional<V> BuiltinCall::lowerPhonetics() const {
    if (name == "取所有发音") {
        arity(1, 1);
        return ir.managedCall("e_pronunciations", {textArg(0)}, Array, Text);
    }
    if (name == "取发音数目") {
        arity(1, 1);
        return V{Int, ir.runtime("e_pronunciation_count", ir.type(Int), {textArg(0)})};
    }
    if (name == "取拼音" || name == "取声母" || name == "取韵母") {
        arity(1, 2);
        return ir.managedCall("e_pinyin", {textArg(0), intArg(1, 1),
                                           ir.b.getInt32(name == "取声母"   ? 1
                                                         : name == "取韵母" ? 2
                                                                            : 0)});
    }
    if (name == "发音比较" || name == "输入字比较") {
        arity(2, 4);
        bool input = name == "输入字比较";
        return ir.convert({Int, ir.runtime("e_sound_compare", ir.type(Int),
                                           {textArg(0), textArg(1), intArg(2, 1), intArg(3, input ? 3 : 0),
                                            ir.b.getInt32(input)})},
                          Bool);
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerBinary() const {
    if (name == "文本到UTF8" || name == "文本到UTF16" || name == "取统一文本") {
        bool uniform = name == "取统一文本";
        arity(1, uniform ? 3 : 1);
        auto value = ir.convert(arg(0), Text).v;
        auto wide = uniform ? intArg(1, 1) : ir.b.getInt32(name == "文本到UTF16");
        auto terminated = uniform ? intArg(2, 1) : wide;
        return ir.managedCall("e_unicode_bytes", {value, wide, terminated}, Binary);
    }
    if (name == "取统一文本长度") {
        arity(1, 2);
        return V{Int,
                 ir.runtime("e_unicode_length", ir.type(Int), {ir.convert(arg(0), Text).v, intArg(1, 1)})};
    }
    if (name == "UTF8到文本" || name == "UTF16到文本") {
        arity(1, 1);
        require(exists(0), name + " 需要字节集");
        return ir.managedCall("e_unicode_text", {binaryArg(0), ir.b.getInt32(name == "UTF16到文本")});
    }
    if (name == "取字节集内整数") {
        arity(2, 3);
        require(exists(0) && exists(1), name + " 需要字节集和偏移");
        return V{Int, ir.runtime("e_byte_integer", ir.type(Int), {binaryArg(0), intArg(1), intArg(2)})};
    }
    if (name == "置字节集内整数") {
        arity(3, 4);
        require(exists(0) && exists(1) && exists(2), name + " 需要字节集、偏移和整数");
        ir.runtime("e_byte_set_integer", ir.type(Void), {binaryArg(0), intArg(1), intArg(2), intArg(3)});
        return V{};
    }
    if (name == "到字节集") {
        arity(1, 1);
        return ir.toBinary(arg(0));
    }
    if (name == "取字节集数据") {
        arity(2, 3);
        return ir.readBinary(args);
    }
    if (name == "取字节集左边" || name == "取字节集右边" || name == "取字节集中间") {
        bool mid = name == "取字节集中间";
        arity(mid ? 3 : 2, mid ? 3 : 2);
        return ir.managedCall("e_byte_slice",
                              {binaryArg(0), mid ? intArg(1) : ir.integer(1).v, intArg(mid ? 2 : 1),
                               ir.b.getInt32(name == "取字节集右边")},
                              Binary);
    }
    if (name == "寻找字节集" || name == "倒找字节集") {
        arity(2, 3);
        bool reverse = name == "倒找字节集";
        return V{Int, ir.runtime("e_byte_find", ir.type(Int),
                                 {binaryArg(0), binaryArg(1), intArg(2, reverse ? INT32_MAX : 1),
                                  ir.b.getInt32(reverse)})};
    }
    if (name == "字节集替换") {
        arity(3, 4);
        return ir.managedCall("e_byte_splice", {binaryArg(0), intArg(1), intArg(2), binaryArg(3)}, Binary);
    }
    if (name == "子字节集替换") {
        arity(2, 5);
        return ir.managedCall("e_byte_replace",
                              {binaryArg(0), binaryArg(1), binaryArg(2), intArg(3, 1), intArg(4, -1)},
                              Binary);
    }
    if (name == "取空白字节集" || name == "取重复字节集") {
        bool blank = name == "取空白字节集";
        arity(blank ? 1 : 2, blank ? 1 : 2);
        return ir.managedCall("e_byte_repeat", {intArg(0), binaryArg(1), ir.b.getInt32(blank)}, Binary);
    }
    if (name == "分割字节集" || name == "分割文本") {
        arity(1, 3);
        require(exists(0), name + " 缺少第 1 个参数");
        const bool binary = name == "分割字节集";
        auto item = binary ? Binary : Text;
        auto source = binary ? binaryArg(0) : textArg(0);
        auto separator = exists(1) ? (binary ? binaryArg(1) : textArg(1))
                                   : ir.literal(binary ? Bytes(1, '\0') : Bytes(","), item).v;
        return ir.managedCall(binary ? "e_split_bytes" : "e_split",
                              {source, separator, intArg(2, INT32_MAX)}, Array, item);
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerStrings() const {
    if (name == "取文本长度" || name == "取字节集长度") {
        arity(1, 1);
        auto x = arg(0);
        if (x.t == Dynamic)
            x = ir.convert(x, name == "取文本长度" ? Text : Binary);
        require(x.t == Text || x.t == Binary, "取长度需要文本或字节集");
        return V{Int, ir.runtime("e_len", ir.type(Int), {x.v, ir.b.getInt32(x.t == Binary)})};
    }
    if (name == "取文本左边" || name == "取文本右边" || name == "取文本中间") {
        bool mid = name == "取文本中间";
        arity(mid ? 3 : 2, mid ? 3 : 2);
        return ir.managedCall("e_slice",
                              {textArg(0), mid ? intArg(1) : ir.integer(1).v, intArg(mid ? 2 : 1),
                               ir.b.getInt32(name == "取文本右边" ? 78 : 77)});
    }
    static const QMap<Str, int> ops{{"到大写", 84}, {"到小写", 85},     {"到全角", 86},    {"到半角", 87},
                                    {"删首空", 91}, {"删尾空", 92},     {"删首尾空", 93},  {"删全部空", 94},
                                    {"字符", 80},   {"取空白文本", 97}, {"取重复文本", 98}};
    if (ops.contains(name)) {
        int op = ops[name];
        arity(op == 98 ? 2 : 1, op == 98 ? 2 : 1);
        bool count = op == 97 || op == 98 || op == 80;
        return ir.managedCall(
            "e_string", {ir.b.getInt32(op), textArg(count ? 1 : 0), count ? intArg(0) : ir.integer(0).v});
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerFormatting() const {
    if (name == "到时间") {
        arity(1, 1);
        auto x = arg(0);
        if (x.t == Date || numeric(x.t))
            return ir.convert(x, Date);
        return V{Date, ir.runtime("e_date", ir.type(Date), {ir.toText(x).v})};
    }
    if (name == "数值到金额") {
        arity(1, 2);
        return ir.managedCall("e_money", {realArg(0), intArg(1)});
    }
    if (name == "数值到格式文本") {
        arity(1, 3);
        return ir.managedCall("e_formatted", {realArg(0), intArg(1, -1), intArg(2)});
    }
    if (name == "取十六进制文本" || name == "取八进制文本") {
        arity(1, 1);
        return ir.managedCall("e_radix", {intArg(0), ir.b.getInt32(name == "取十六进制文本" ? 16 : 8)});
    }
    if (name == "十六进制") {
        arity(1, 1);
        return V{Int, ir.runtime("e_hex", ir.type(Int), {textArg(0)})};
    }
    if (name == "数值到大写") {
        arity(1, 2);
        return ir.managedCall("e_upper_number", {realArg(0), intArg(1)});
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerDates() const {
    if (name == "取现行时间") {
        arity(0, 0);
        return V{Date, ir.runtime("e_now", ir.type(Date))};
    }
    if (name == "置现行时间") {
        arity(1, 1);
        auto value = ir.convert(arg(0), Date);
        return ir.convert({Int, ir.runtime("e_set_now", ir.type(Int), {value.v})}, Bool);
    }
    if (name == "指定时间") {
        arity(1, 6);
        return V{Date,
                 ir.runtime("e_date_make", ir.type(Date),
                            {intArg(0), intArg(1, 1), intArg(2, 1), intArg(3), intArg(4), intArg(5)})};
    }
    if (name == "时间到文本") {
        arity(1, 2);
        return ir.managedCall("e_date_part_text", {realArg(0), intArg(1, 1)});
    }
    if (name == "取某月天数") {
        arity(2, 2);
        return V{Int, ir.runtime("e_month_days", ir.type(Int), {intArg(0), intArg(1)})};
    }
    if (name == "增减时间") {
        arity(3, 3);
        return V{Date, ir.runtime("e_date_add", ir.type(Date), {realArg(0), intArg(1), intArg(2)})};
    }
    if (name == "取时间间隔") {
        arity(3, 3);
        return V{Real, ir.runtime("e_date_diff", ir.type(Real), {realArg(0), realArg(1), intArg(2)})};
    }
    if (name == "取日期" || name == "取时间") {
        arity(1, 1);
        return V{Date,
                 ir.runtime("e_date_only", ir.type(Date), {realArg(0), ir.b.getInt32(name == "取时间")})};
    }
    static const QMap<Str, int> parts{{"取年份", 1}, {"取月份", 3}, {"取日", 5}, {"取星期几", 9},
                                      {"取小时", 6}, {"取分钟", 7}, {"取秒", 8}, {"取时间部分", 0}};
    if (parts.contains(name)) {
        int part = parts[name];
        arity(part ? 1 : 2, part ? 1 : 2);
        return V{Int, ir.runtime("e_date_part", ir.type(Int),
                                 {realArg(0), part ? ir.b.getInt32(part) : intArg(1)})};
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerSearch() const {
    if (name == "取代码") {
        arity(1, 2);
        return V{Int, ir.runtime("e_code", ir.type(Int), {textArg(0), intArg(1, 1)})};
    }
    if (name == "文本比较") {
        arity(2, 3);
        return V{Int, ir.runtime("e_compare", ir.type(Int), {textArg(0), textArg(1), intArg(2, 1)})};
    }
    if (name == "寻找文本" || name == "倒找文本") {
        arity(2, 4);
        bool reverse = name == "倒找文本";
        return V{Int, ir.runtime("e_find", ir.type(Int),
                                 {textArg(0), textArg(1), intArg(2, reverse ? INT32_MAX : 1),
                                  ir.b.getInt32(reverse), intArg(3)})};
    }
    if (name == "文本替换") {
        arity(4, 4);
        return ir.managedCall("e_splice", {textArg(0), intArg(1), intArg(2), textArg(3)});
    }
    if (name == "子文本替换") {
        arity(2, 6);
        return ir.managedCall(
            "e_replace", {textArg(0), textArg(1), textArg(2), intArg(3, 1), intArg(4, -1), intArg(5, 1)});
    }
    return std::nullopt;
}
} // namespace e::ir
