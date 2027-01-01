#include "builtins.hpp"

namespace e::ir {
std::optional<V> BuiltinCall::lowerWindows() const {
    if (name == "载入") {
        arity(1, 3);
        auto target = arg(0);
        require(target.t == Widget && target.widget == "窗口", "载入需要窗口");
        auto parent = ir.zero(Pointer);
        Value *owner = parent;
        if (exists(1)) {
            auto window = arg(1);
            require(window.t == Widget && window.widget == "窗口", "父窗口类型不正确");
            owner = window.v;
        }
        return ir.convert({Int, ir.runtime("e_load_window", ir.type(Int), {target.v, owner, intArg(2, 1)})},
                          Bool);
    }
    if (name == "快照") {
        arity(0, 3);
        return ir.managedCall("e_window_snapshot", {intArg(0), intArg(1), intArg(2)}, Binary);
    }
    if (name == "多文件对话框") {
        arity(0, 6);
        auto title = textArg(0), filter = textArg(1), initial = intArg(2), path = textArg(3),
             keep = intArg(4);
        Value *parent = ir.zero(Int);
        if (exists(5)) {
            auto owner = arg(5);
            parent = owner.t == Widget ? ir.runtime("e_control_handle", ir.type(Int), {owner.v})
                                       : ir.convert(owner, Int).v;
        }
        return ir.managedCall("e_open_files", {title, filter, initial, path, keep, parent}, Array, Text);
    }
    if (name == "取事件组件") {
        arity(0, 0);
        return V{Widget, ir.runtime("e_event_source", ir.type(Widget))};
    }
    if (name == "取组件名称" || name == "取对象类型") {
        arity(1, 1);
        auto object = arg(0);
        if (name == "取对象类型" && object.t >= Native)
            return ir.literal(ir.typeName(object.t).toUtf8());
        require(object.t == Widget, name + " 需要窗口或组件");
        return ir.managedCall("e_widget_identity", {object.v, ir.b.getInt32(name == "取对象类型")});
    }
    if (name == "寻找组件") {
        arity(1, 5);
        auto parent = arg(0);
        require(parent.t == Widget, "寻找组件需要父窗口或父组件");
        return V{Int, ir.runtime(
                          "e_widget_search", ir.type(Int),
                          {parent.v, textArg(1), textArg(2), intArg(3, INT32_MIN), intArg(4, INT32_MAX)})};
    }
    if (name == "取找到组件数目") {
        arity(1, 1);
        return V{Int, ir.runtime("e_widget_matches", ir.type(Int), {intArg(0)})};
    }
    if (name == "取所找到组件") {
        arity(2, 2);
        return V{Widget, ir.runtime("e_widget_match", ir.type(Widget), {intArg(0), intArg(1)})};
    }
    if (name == "清除组件寻找句柄") {
        arity(1, 1);
        ir.runtime("e_widget_clear", ir.type(Void), {intArg(0)});
        return V{};
    }
    if (name == "复制窗口组件") {
        arity(2, 2);
        auto original = arg(0);
        require(original.t == Widget, "复制窗口组件需要一个窗口组件");
        auto copy = ir.address(args[1]);
        require(copy.t == Widget && !copy.widget.isEmpty(), "副本必须保存到组件变量或组件数组成员");
        return ir.convert(
            {Int, ir.runtime("e_copy_widget", ir.type(Int), {original.v, copy.addr, ir.str(copy.widget)})},
            Bool);
    }
    if (name == "事件转移") {
        arity(1, 2);
        auto first = arg(0);
        auto to = exists(1) ? arg(1) : V{Widget, ir.zero(Widget)};
        require(first.t == Widget && to.t == Widget, "事件转移参数必须是窗口组件");
        return ir.convert({Int, ir.runtime("e_transfer", ir.type(Int), {first.v, to.v})}, Bool);
    }
    if (name == "是否已创建") {
        arity(1, 1);
        auto v = arg(0);
        require(v.t == Widget, "是否已创建需要窗口或组件");
        return ir.convert({Int, ir.runtime("e_created", ir.type(Int), {v.v})}, Bool);
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerMedia() const {
    static const QMap<Str, int> desktop{
        {"取剪辑板文本", 177}, {"置剪辑板文本", 178}, {"剪辑板中可有文本", 179}, {"清除剪辑板", 180},
        {"取屏幕宽度", 181},   {"取屏幕高度", 182},   {"取鼠标水平位置", 183},   {"取鼠标垂直位置", 184},
        {"取颜色数", 185},     {"鸣叫", 193},         {"置等待鼠标", 413},       {"恢复鼠标", 414},
        {"取默认底色", 453}};
    if (int op = desktop.value(name)) {
        arity(op == 178, op == 178);
        if (op == 177)
            return ir.managedCall("e_clipboard_text", {});
        auto result = ir.runtime("e_desktop", ir.type(Int), {ir.b.getInt32(op), textArg(0)});
        if (op == 178 || op == 179)
            return ir.convert({Int, result}, Bool);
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
            auto status = ir.runtime("e_media_command", ir.type(Int), {ir.b.getInt32(op)});
            return op == 646 ? V{Int, status} : V{};
        }
        int first = op == 416 ? 2 : op == 431 ? 1 : 0;
        arity(first + 1, op == 195 ? 2 : op == 643 ? 4 : 512);
        int count = first ? args.size() - first : 1;
        auto tracks = ArrayType::get(ir.type(Text), count);
        auto list = ir.alloc(tracks, "tracks");
        auto times = first ? intArg(0, 1) : ir.integer(1).v;
        auto delay = op == 416 ? intArg(1) : ir.integer(0).v;
        Str kinds;
        for (int i = 0; i < count; ++i) {
            auto item =
                args[first + i].kind == Expr::Array ? ir.binaryLiteral(args[first + i]) : arg(first + i);
            auto kind = item.t == Array ? item.elem : item.t;
            require((item.t != Array || op == 416 || op == 431) &&
                        (kind == Text || (kind == Binary && (op == 195 || op == 416))),
                    name + " 需要文件名或声音数据");
            kinds += item.t == Array ? (kind == Binary ? 'B' : 'T') : (kind == Binary ? 'b' : 't');
            ir.b.CreateStore(item.v,
                             ir.b.CreateInBoundsGEP(tracks, list, {ir.b.getInt32(0), ir.b.getInt32(i)}));
        }
        auto label = ir.zero(Widget);
        Value *feedback = label;
        if (op == 195)
            times = ir.b.CreateSelect(ir.b.CreateICmpNE(intArg(1), ir.b.getInt32(0)), ir.b.getInt32(-1),
                                      ir.b.getInt32(1));
        if (op == 643) {
            delay = intArg(1);
            if (exists(2)) {
                auto c = arg(2);
                require(c.t == Widget && c.widget == "标签", "同步播放MP3的反馈目标需要标签");
                feedback = c.v;
            }
            if (exists(3))
                (void)textArg(3);
        }
        auto result = ir.runtime("e_play", ir.type(Int),
                                 {ir.b.getInt32(op), times, delay, feedback, ir.str(kinds), list});
        return op == 195 ? ir.convert({Int, result}, Bool) : V{};
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerPictures() const {
    if (name == "载入图片") {
        arity(1, 1);
        auto data = args[0].kind == Expr::Array ? ir.binaryLiteral(args[0]) : arg(0);
        require(data.t == Text || data.t == Binary, "载入图片需要图片字节集或文件名");
        return V{Int, ir.runtime("e_load_image", ir.type(Int), {data.v, ir.b.getInt32(data.t == Text)})};
    }
    if (name == "卸载图片") {
        arity(1, 1);
        ir.runtime("e_free_image", ir.type(Void), {intArg(0)});
        return V{};
    }
    if (name == "取颜色值") {
        arity(3, 3);
        Value *value = ir.b.getInt32(0);
        for (int i = 0; i < 3; ++i)
            value = ir.b.CreateOr(value, ir.b.CreateShl(ir.b.CreateAnd(intArg(i), 255), 8 * i));
        return V{Int, value};
    }
    return std::nullopt;
}

std::optional<V> BuiltinCall::lowerInteraction() const {
    if (name == "标准输入") {
        arity(0, 1);
        return ir.managedCall(ir.debug ? "e_trace_input" : "e_console_input", {intArg(0, 1)});
    }
    if (name == "标准输出") {
        arity(1, 4096);
        int first = args.size() > 1 ? 1 : 0;
        auto device = first ? intArg(0, 1) : ir.b.getInt32(1);
        for (int i = first; i < args.size(); ++i)
            ir.runtime("e_console", ir.type(Void), {textArg(i), device});
        return V{};
    }
    if (name == "检查" || name == "暂停") {
        bool check = name == "检查";
        arity(check, check);
        auto failed = check ? ir.b.CreateNot(ir.convert(arg(0), Bool).v) : ir.b.getTrue();
        auto location = ir.statement ? ir.statement->location() : Str();
        if (ir.debug)
            ir.runtime("e_trace_break", ir.type(Void),
                       {ir.b.CreateZExt(failed, ir.type(Int)), ir.b.getInt32(check)});
        else if (check)
            ir.runtime("e_check", ir.type(Void), {ir.b.CreateZExt(failed, ir.type(Int)), ir.str(location)});
        return V{};
    }
    if (name == "调试输出" || name == "输出调试文本") {
        for (int i = 0; i < args.size(); ++i) {
            if (i)
                ir.runtime("e_print", ir.type(Void), {ir.literal(" ").v, ir.b.getInt32(0)});
            ir.runtime("e_print", ir.type(Void), {textArg(i), ir.b.getInt32(i + 1 == args.size())});
        }
        return V{};
    }
    if (name == "输入框") {
        arity(4, 6);
        auto dest = ir.address(args[3]);
        require(dest.t == Text || numeric(dest.t), "输入框第四个参数需要文本或数值变量");
        auto response = ir.managedCall("e_input", {textArg(0), textArg(1), textArg(2), intArg(4, 1)});
        auto ok = ir.b.CreateIsNotNull(response.v);
        auto value =
            dest.t == Text
                ? response
                : ir.convert({Real, ir.runtime("e_to_number", ir.type(Real), {response.v})}, dest.t);
        ir.assign(dest, {dest.t, ir.b.CreateSelect(ok, value.v, ir.load(dest).v)});
        return V{Bool, ok};
    }
    if (name == "信息框") {
        arity(1, 4);
        return V{Int, ir.runtime("e_message", ir.type(Int), {textArg(0), intArg(1), textArg(2)})};
    }
    if (name == "结束") {
        arity(0, 1);
        ir.runtime("e_exit", ir.type(Void), {intArg(0)});
        return V{};
    }
    return std::nullopt;
}
} // namespace e::ir
