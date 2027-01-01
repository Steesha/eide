#include "frontend.hpp"
#include "support.hpp"

namespace e::ir {
void Generator::supportLifetime() {
    const auto prefix = supportPrefix(project.index["名称"].toString().trimmed());
    auto count = new GlobalVariable(module, type(Int), false, GlobalValue::InternalLinkage, zero(Int),
                                    "library.users");
    const auto instances = globalInstances();
    // A library may be shared by several other libraries. Construct it once,
    // after the application exists, and destroy it after its last client.
    for (bool start : {true, false}) {
        auto symbol = (prefix + (start ? "init" : "finish")).toStdString();
        fn = Function::Create(FunctionType::get(type(Void), {}, false), Function::ExternalLinkage, symbol,
                              module);
        at(block("entry"));
        auto old = b.CreateLoad(type(Int), count);
        auto next = b.CreateAdd(old, b.getInt32(start ? 1 : -1));
        b.CreateStore(next, count);
        auto work = block("perform"), done = block("done");
        b.CreateCondBr(b.CreateIsNull(start ? static_cast<Value *>(old) : next), work, done);
        at(work);
        if (start) {
            for (auto &lib : sourceLibraries)
                runtime((supportPrefix(lib) + "init").toLatin1().constData(), type(Void));
            for (auto &slot : managedGlobals)
                if (!instanceFactory(slot) && (slot.t == Array || slot.t >= Native))
                    initialize(slot);
            for (auto &slot : instances)
                initialize(slot);
        } else {
            for (auto &slot : instances)
                releaseSlot(slot.addr);
            for (auto &slot : managedGlobals)
                if (!instanceFactory(slot))
                    releaseSlot(slot.addr);
            for (auto it = sourceLibraries.crbegin(); it != sourceLibraries.crend(); ++it)
                runtime((supportPrefix(*it) + "finish").toLatin1().constData(), type(Void));
        }
        b.CreateBr(done);
        at(done);
        b.CreateRetVoid();
    }
}
void Generator::mainFunction() {
    if (isSupport(project))
        return supportLifetime();
    auto sig = FunctionType::get(type(Int), {type(Int), b.getPtrTy()}, false);
    fn = Function::Create(sig, Function::ExternalLinkage, "main", module);
    at(block("entry"));
    runtime("e_start", type(Void), {fn->getArg(0), fn->getArg(1)});
    // A console program can still request the native file picker. Choose
    // the Qt application class once, before the event dispatcher starts.
    if (!forms.isEmpty() || module.getFunction("e_open_files")) {
        auto json = QJsonDocument(forms).toJson(QJsonDocument::Compact);
        runtime("e_ui_init", type(Void),
                {fn->getArg(0), fn->getArg(1), b.CreateGlobalString(json.toStdString())});
    } else
        runtime("e_core_init", type(Void), {fn->getArg(0), fn->getArg(1)});
    for (auto &lib : sourceLibraries)
        runtime((supportPrefix(lib) + "init").toLatin1().constData(), type(Void));
    for (auto &a : managedGlobals)
        if (!instanceFactory(a) && (a.t == Array || a.t >= Native))
            initialize(a);
    if (!forms.isEmpty())
        bind();
    if (debug)
        debugInit();
    auto instances = globalInstances();
    for (auto &a : instances)
        initialize(a);
    for (auto entry : project.index["模块初始化"].toArray()) {
        auto init = function(entry.toString());
        require(init, "缺少模块初始化子程序 " + entry.toString());
        invoke(*init, {});
        cleanup();
    }
    const bool runModule = project.isModule();
    const auto entry =
        runModule ? project.index["初始化子程序"].toString("_启动子程序") : Str("_启动子程序");
    auto main = function(entry);
    if (runModule)
        require(main, "易模块缺少 " + entry + "，请添加初始化子程序后再单独运行。");
    else
        require(main || !forms.isEmpty(), "没有 _启动子程序 或启动窗口");
    V status = integer(0);
    if (main) {
        auto v = invoke(*main, {});
        if (v.t != Void)
            status = convert(v, Int);
        cleanup();
    }
    if (!forms.isEmpty())
        status = {Int, runtime("e_ui_run", type(Int))};
    if (threads)
        runtime("e_threads_shutdown", type(Void), {status.v});
    for (auto &a : instances)
        releaseSlot(a.addr);
    for (auto &a : managedGlobals)
        if (!instanceFactory(a))
            releaseSlot(a.addr);
    for (auto it = sourceLibraries.crbegin(); it != sourceLibraries.crend(); ++it)
        runtime((supportPrefix(*it) + "finish").toLatin1().constData(), type(Void));
    if (debug)
        runtime("e_trace_end", type(Void));
    b.CreateRet(status.v);
}
} // namespace e::ir
