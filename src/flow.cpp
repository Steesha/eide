#include "frontend.hpp"

namespace e::ir {
void Generator::line(const Line &l) {
    if (l.text.isEmpty() || l.directive == "草稿")
        return;
    if (l.directive == "禁用" || (!flow.isEmpty() && !flow.last().end)) {
        // Disabling a header removes the branch, not the statements inside
        // it. Binary .e files have no disable flag on .否则 or .如果真结束.
        auto disabled = l.directive == "禁用";
        auto inner = disabled ? splitLine(l.text.mid(3), l.number, l.file) : l;
        // Even a draft condition carries the original opening opcode.
        if (disabled && inner.directive == "草稿" && inner.fields.size() == 2 &&
            (inner.fields[0] == "如果" || inner.fields[0] == "如果真"))
            inner.directive = inner.fields[0];
        auto tag = inner.directive;
        if (disabled && (tag == "如果" || tag == "如果真" || tag == "判断开始" || tag == "计次循环首" ||
                         tag == "变量循环首" || tag == "判断循环首" || tag == "循环判断首")) {
            flow.append(Flow(inner));
            return;
        }
        if (!flow.isEmpty() && !flow.last().end) {
            auto open = flow.last().tag;
            if ((tag == "否则" && open == "如果") ||
                ((tag == "判断" || tag == "默认") && open == "判断开始"))
                return;
            auto close = open.endsWith("首")  ? open.left(open.size() - 1) + "尾"
                         : open == "判断开始" ? Str("判断结束")
                                              : open + "结束";
            if (tag == close) {
                flow.removeLast();
                return;
            }
        }
        if (disabled)
            return;
    }
    if (!l.directive.isEmpty()) {
        controlFlow(l);
        return;
    }
    auto x = l.parse();
    trace(l);
    if (x.kind == Expr::Operator && x.text == "＝") {
        auto &target = x.args[0], &value = x.args[1];
        if (value.kind == Expr::Array) {
            Slot a;
            if (target.kind == Expr::Member && !windowField(target).addr) {
                auto owner = expr(target.args[0]);
                if (owner.t == Widget && binaryProperty(owner.widget, target.text)) {
                    runtime("e_put_bytes", type(Void), {owner.v, str(target.text), binaryLiteral(value).v});
                    return;
                }
                a = field(owner, target.text);
            } else
                a = address(target);
            // A scalar 通用型 can own a byte string, but not an array
            // descriptor. This also applies to an element of 通用型[].
            if (a.t == Binary || a.t == Dynamic)
                return assign(a, binaryLiteral(value));
            require(a.t == Array, "数组初值必须赋给数组或字节集变量");
            auto array = load(a);
            if (a.dims.size() == 1 && a.dims[0] == 0)
                runtime("e_resize", type(Void),
                        {array.v, b.getInt32(0), b.getInt32(1), indices({b.getInt32(value.args.size())})});
            if (fillIntegerTable(value, array))
                return;
            for (int i = 0; i < value.args.size(); ++i) {
                auto v = expr(value.args[i]);
                auto p =
                    runtime("e_slot", type(Text), {array.v, b.getInt32(1), indices({b.getInt32(i + 1)})});
                assign({a.elem, p}, v);
            }
        } else if (target.kind == Expr::Name) {
            auto dest = address(target);
            assign(dest, dest.t == Binary ? binaryLiteral(value) : expr(value));
        } else
            store(target, expr(value));
    } else if (x.kind == Expr::Call && x.args[0].empty() && x.text == "返回") {
        require(x.args.size() <= 2, "返回只能有一个参数");
        if (x.args.size() == 2 && !x.args[1].empty()) {
            auto &arg = x.args[1];
            if (proc->ret == Array && arg.kind == Expr::Array)
                finish(arrayLiteral(arg, proc->returnElement));
            else
                finish(proc->ret == Binary ? binaryLiteral(arg) : expr(arg));
        } else
            finish({});
        at(block("after.return"));
    } else if (x.kind == Expr::Call && x.args[0].empty() &&
               (x.text == "到循环尾" || x.text == "跳出循环")) {
        auto it =
            std::find_if(flow.crbegin(), flow.crend(), [](const Flow &f) { return f.step != nullptr; });
        require(it != flow.crend(), x.text + " 必须在循环内使用");
        go(x.text == "到循环尾" ? it->step : it->end);
        at(block("after.jump"));
    } else if (x.kind == Expr::Call)
        expr(x);
    else
        fail("请使用赋值或命令调用");
}

void Generator::controlFlow(const Line &l) {
    const auto &tag = l.directive;
    auto need = [&](const Str &kind) -> Flow & {
        require(!flow.isEmpty() && flow.last().tag == kind, "." + tag + " 与上方的语句块不匹配");
        return flow.last();
    };
    auto arguments = [&](int min, int max) {
        auto x = l.parse();
        require(x.kind == Expr::Call && x.text == tag && x.args[0].empty(), "控制命令需要括号");
        auto args = x.args.mid(1);
        require(args.size() >= min && args.size() <= max, tag + " 参数数量不正确");
        return args;
    };
    auto condition = [&]() {
        trace(l);
        auto x = convert(expr(arguments(1, 1)[0]), Bool);
        cleanup();
        return x.v;
    };
    if (tag == "如果" || tag == "如果真" || tag == "判断开始") {
        Flow f(l);
        auto yes = block("then");
        f.end = block("end.if");
        f.next = tag == "如果真" ? f.end : block("else");
        b.CreateCondBr(condition(), yes, f.next);
        at(yes);
        flow.append(f);
    } else if (tag == "否则" || tag == "默认" || tag == "判断") {
        auto &f = need(tag == "否则" ? "如果" : "判断开始");
        require(!f.alternative, "重复或错位的分支");
        go(f.end);
        at(f.next);
        if (tag == "判断") {
            auto yes = block("case");
            f.next = block("next.case");
            b.CreateCondBr(condition(), yes, f.next);
            at(yes);
        } else {
            trace(l);
            f.alternative = true;
        }
    } else if (tag == "如果结束" || tag == "如果真结束" || tag == "判断结束") {
        auto &f = need(tag == "判断结束" ? "判断开始" : tag.left(tag.size() - 2));
        go(f.end);
        if (!f.alternative && f.next != f.end) {
            at(f.next);
            go(f.end);
        }
        at(f.end);
        flow.removeLast();
        trace(l);
    } else if (tag == "判断循环首" || tag == "循环判断首") {
        Flow f(l);
        f.body = block("loop.body");
        f.step = block("loop.test");
        f.end = block("loop.end");
        if (tag == "判断循环首") {
            go(f.step);
            at(f.step);
            b.CreateCondBr(condition(), f.body, f.end);
        } else {
            arguments(0, 0);
            go(f.body);
        }
        at(f.body);
        if (tag == "循环判断首")
            trace(l);
        flow.append(f);
    } else if (tag == "计次循环首" || tag == "变量循环首") {
        bool count = tag == "计次循环首";
        auto args = count ? arguments(1, 2) : arguments(2, 4);
        Flow f(l);
        f.body = block("loop.body");
        f.step = block("loop.inc");
        f.end = block("loop.end");
        auto check = block("loop.test");
        f.next = check;
        auto from = count || args[0].empty() ? integer(1) : expr(args[0]);
        auto to = expr(args[count ? 0 : 1]);
        auto delta = count || args.value(2).empty() ? integer(1) : expr(args[2]);
        auto index = args.value(count ? 1 : 3);
        Slot dest;
        if (!index.empty()) {
            require(index.kind == Expr::Name, "循环变量必须为变量名");
            dest = address(index);
            require(numeric(dest.t), "循环变量必须是数值型");
        }
        bool floating = !count && (fp(from.t) || fp(to.t) || fp(delta.t) || fp(dest.t));
        T t = floating ? Real : Long;
        f.counter = {t, alloc(type(t), "index")};
        assign(f.counter, from);
        auto last = convert(to, t).v;
        f.delta = convert(delta, t).v;
        cleanup();
        go(check);
        at(check);
        trace(l);
        auto i = load(f.counter).v;
        auto positive = floating ? b.CreateFCmpOGT(f.delta, zero(t)) : b.CreateICmpSGT(f.delta, zero(t));
        auto negative = floating ? b.CreateFCmpOLT(f.delta, zero(t)) : b.CreateICmpSLT(f.delta, zero(t));
        auto below = floating ? b.CreateFCmpOLE(i, last) : b.CreateICmpSLE(i, last);
        auto above = floating ? b.CreateFCmpOGE(i, last) : b.CreateICmpSGE(i, last);
        b.CreateCondBr(b.CreateOr(b.CreateAnd(positive, below), b.CreateAnd(negative, above)), f.body,
                       f.end);
        at(f.body);
        if (dest.addr)
            assign(dest, {t, i});
        flow.append(f);
    } else if (tag == "计次循环尾" || tag == "变量循环尾" || tag == "判断循环尾" || tag == "循环判断尾") {
        auto &f = need(tag.left(tag.size() - 1) + "首");
        if (tag == "判断循环尾")
            trace(l);
        go(f.step);
        if (tag == "循环判断尾") {
            at(f.step);
            b.CreateCondBr(condition(), f.body, f.end);
        } else {
            arguments(0, 0);
            if (f.counter.addr) {
                at(f.step);
                trace(l);
                auto i = load(f.counter).v;
                auto next = fp(f.counter.t) ? b.CreateFAdd(i, f.delta) : b.CreateAdd(i, f.delta);
                b.CreateStore(next, f.counter.addr);
                go(f.next);
            }
        }
        at(f.end);
        flow.removeLast();
    } else
        fail("尚未实现控制命令 ." + tag);
}
} // namespace e::ir
