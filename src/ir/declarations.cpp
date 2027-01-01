#include "frontend.hpp"
#include "support.hpp"
#include "libs/catalog.hpp"

namespace e::ir {
void Generator::declarations() {
    const auto exports = isSupport(project) ? sourceInterface(project) : Library{};
    importEnums(exports);
    initForms();
    declareTypes();
    declareImports();
    for (auto &line : source.declarations) {
        auto f = line.fields;
        if (line.directive == "全局变量")
            slot(line, true, {});
        else if (line.directive == "常量") {
            auto name = key(f.value(0));
            if (constants.contains(name))
                line.error("常量重复 " + f[0]);
            if (!f.value(1).isEmpty())
                constants[name] = expression(f.value(1));
        } else if (line.directive == "图片" || line.directive == "声音") {
            auto file = unquote(f.value(1));
            if (!project.paths("资源").contains(file))
                line.error("缺少资源 " + file);
            constants[key(f[0])] = {Expr::String, file};
        }
    }
    for (auto &unit : source.units) {
        auto id = key(unit.name());
        auto owner = unit.head.directive == "类" ? userTypes.value(id) : Void;
        if (!owner)
            for (auto &field : unit.fields)
                slot(field, true, id + ".");
        for (auto &m : unit.methods) {
            auto name = id + "." + key(m.name());
            if (m.name().isEmpty() || methods.contains(name))
                m.head.error("子程序名称为空或重复 " + name);
            Proc f;
            f.unit = id;
            f.method = &m;
            f.owner = owner;
            try {
                auto result = m.head.fields.value(1);
                if (result.endsWith("[]")) {
                    result.chop(2);
                    require(!result.isEmpty(), "返回数组需要指定成员类型");
                    f.ret = Array;
                    f.returnElement = resolve(result);
                } else
                    f.ret = resolve(result, true);
            } catch (const Error &x) {
                m.head.error(x.message);
            }
            SmallVector<Type *, 8> argTypes;
            if (owner)
                argTypes.push_back(b.getPtrTy());
            for (auto &l : m.params) {
                auto fields = l.fields;
                auto flags = fields.value(2);
                Parameter param{key(fields[0]), Int, Void, flags.contains("参考"), flags.contains("可空")};
                param.voidCallback = fields.value(1) == "无参回调";
                if (param.voidCallback && (param.ref || flags.contains("数组")))
                    l.error("无参回调只能作为按值传递的参数");
                try {
                    param.t = param.voidCallback ? Pointer : resolve(fields.value(1));
                } catch (const Error &x) {
                    l.error(x.message);
                }
                if (param.t == Widget)
                    param.widget = fields.value(1);
                if (flags.contains("数组")) {
                    param.elem = param.t;
                    param.t = Array;
                }
                param.indirect = param.ref || param.t >= Named || param.t == Array;
                f.params.append(param);
                argTypes.push_back(param.indirect ? b.getPtrTy() : type(param.t));
                if (param.optional)
                    argTypes.push_back(type(Bool));
            }
            auto sig = FunctionType::get(type(f.ret), argTypes, false);
            bool publicMethod = m.head.fields.value(2).contains("公开");
            bool exportCommand = isSupport(project) && !owner && publicMethod;
            auto link = exportCommand || (project.isModule() && publicMethod) ? Function::ExternalLinkage
                                                                              : Function::InternalLinkage;
            auto ordinal = exports.sourceCommands.value(m.name(), -1);
            auto symbol = exportCommand ? exports.nativeSymbols.value(ordinal) : name;
            if (exportCommand && ordinal >= 0) {
                auto receiver = exports.sourceOwners.value(ordinal);
                if (receiver) {
                    auto t = f.params.first().t;
                    require(nativeObject(t) && nativeTypes[t].create->getName() ==
                                                   exports.nativeTypes.value(receiver).toStdString(),
                            "对象方法需要对应的平台类型 " + name);
                }
                const auto signature = exports.signatures.value(ordinal);
                for (int i = 0; i < signature.abi->parameters.size(); ++i) {
                    auto &param = f.params[i + int(receiver != 0)];
                    auto arg = signature.abi->parameters.at(i);
                    param.integerCallback = arg.flags & catalog::integerCallback;
                    param.threadEntry = arg.flags & catalog::threadEntry;
                    param.selector = arg.flags & catalog::sourceSelector;
                    param.textOrBinary = arg.flags & catalog::textOrBinary;
                }
            }
            require(!symbol.isEmpty(), "找不到公开命令 " + name);
            f.fn = Function::Create(sig, link, symbol.toStdString(), module);
            methods[name] = f;
            if (!owner) {
                auto shortName = key(m.name());
                auto found = globalMethods.find(shortName);
                if (found == globalMethods.end())
                    globalMethods.insert(shortName, name);
                else
                    found.value().clear();
            }
        }
    }
    defineTypes();
}
Proc *Generator::function(const Str &name) {
    auto k = key(name);
    if (proc && proc->owner) {
        if (auto f = member(proc->owner, k))
            return f;
    }
    if (proc && methods.contains(proc->unit + "." + k))
        return &methods[proc->unit + "." + k];
    auto found = globalMethods.constFind(k);
    if (found == globalMethods.cend())
        return nullptr;
    require(!found->isEmpty(), "多个程序集定义了 " + name);
    return &methods[found.value()];
}
} // namespace e::ir
