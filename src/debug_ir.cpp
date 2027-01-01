#include "frontend.hpp"

namespace e::ir {
void Generator::debugInit() {
    // Type descriptions are embedded in the program only for a debug build.
    // The runtime sees storage addresses, the IDE receives formatted values.
    Json types;
    for (int i = Byte; i <= int(Widget); ++i)
        types[Str::number(i)] = Json{{"name", typeName(T(i))}};
    for (auto i = nativeTypes.cbegin(); i != nativeTypes.cend(); ++i)
        types[Str::number(i.key())] = Json{{"name", i->name}};
    for (auto i = aggregates.cbegin(); i != aggregates.cend(); ++i) {
        List fields;
        for (int n = 0; n < i->fields.size(); ++n) {
            auto &slot = i->fields.at(n);
            fields.append(
                Json{{"name", i->fieldNames.at(n)}, {"type", int(slot.t)}, {"element", int(slot.elem)}});
        }
        types[Str::number(i.key())] = Json{{"name", i->name}, {"fields", fields}};
    }
    auto layout = QJsonDocument(types).toJson(QJsonDocument::Compact);
    runtime("e_trace_init", type(Void),
            {fn->getArg(0), fn->getArg(1), b.CreateGlobalString(layout.toStdString())});
    auto global = [&](const Line &line, const Str &unit) {
        auto scope = unit.isEmpty() ? Str() : key(unit) + ".";
        auto slot = globals.value(scope + key(line.name()));
        if (!slot.addr)
            return;
        runtime("e_trace_global", type(Void),
                {str(unit), str(line.name()), b.getInt32(slot.t), b.getInt32(slot.elem), slot.addr});
    };
    for (auto &l : source.declarations)
        if (l.directive == "全局变量")
            global(l, {});
    for (auto &unit : source.units)
        if (unit.head.directive != "类")
            for (auto &l : unit.fields)
                global(l, unit.name());
}
void Generator::debugVariables() {
    auto bind = [&](const Str &name, const Str &scope, const Slot &slot) {
        if (!slot.addr)
            return;
        auto present = slot.present ? b.CreateZExt(slot.present, type(Int)) : b.getInt32(1);
        runtime("e_trace_bind", type(Void),
                {str(name), str(scope), b.getInt32(slot.t), b.getInt32(slot.elem), slot.addr, present});
    };
    for (auto &l : proc->method->params)
        bind(l.name(), l.fields.value(2).contains("参考") ? "参考参数" : "参数",
             locals.value(key(l.name())));
    for (auto &l : proc->method->locals)
        if (!l.synthetic)
            bind(l.name(), l.fields.value(2).contains("静态") ? "静态局部变量" : "局部变量",
                 locals.value(key(l.name())));
    if (self) {
        auto &record = aggregates[proc->owner];
        for (const auto &member : record.members) {
            auto name = member.name();
            bind(name, "类变量", field({proc->owner, self}, name));
        }
    }
}
void Generator::trace(const Line &line) {
    // A cancelled worker leaves through an ordinary return so locals and
    // class destructors run. A loop with an empty body still reaches trace().
    if (threads && proc && proc->method->name() != "_销毁") {
        if (!threadExit) {
            auto outer = b.saveIP();
            auto active = temps;
            temps.clear();
            threadExit = block("thread.exit");
            at(threadExit);
            finish({});
            temps = std::move(active);
            b.restoreIP(outer);
        }
        auto next = block("thread.continue");
        auto stop = runtime("e_thread_stopping", type(Int));
        b.CreateCondBr(b.CreateIsNotNull(stop), threadExit, next);
        at(next);
    }
    if (debug && !line.synthetic)
        runtime("e_trace_line", type(Void), {b.getInt32(line.number)});
}
} // namespace e::ir
