#include "frontend.hpp"
#include "libs/catalog.hpp"

namespace e::ir {
Str Generator::widgetProperty(const Str &kind, const Str &name) const {
    auto api = widgetLibraries.constFind(kind);
    if (api == widgetLibraries.cend())
        return {};
    const auto owner = api->types.indexOf(kind) + 1;
    return api->propTypes.value(owner).value(api->props.value(owner).indexOf(name));
}
bool Generator::binaryProperty(const Str &kind, const Str &name) const {
    if (widgetProperty(kind, name) == "字节集")
        return true;
    if (kind == "画板" || kind == "标签")
        return name == "底图";
    if (kind == "图片框" || kind == "按钮" || kind == "选择框" || kind == "单选框")
        return name == "图片";
    if (kind == "图形按钮")
        return name == "正常图片" || name == "点燃图片" || name == "按下图片" || name == "禁止图片";
    if (kind == "列表框" || kind == "组合框" || kind == "选择列表框")
        return name == "列表项目" || name == "项目数值";
    if (kind == "动画框")
        return name == "背景图片";
    if (kind == "动画物体")
        return name == "图片" || name.endsWith("声音");
    if (kind == "树型框")
        return name == "项目" || name == "图片组" || name == "检查框图片组";
    if (kind == "状态条")
        return name == "项目" || name == "图片组";
    if (kind == "工具条")
        return name == "工具条按钮" || name == "图片组" || name == "热点图片组" || name == "禁止图片组";
    if (kind == "超级列表框")
        return name == "报表列" || name == "表项" || name == "图片组" || name == "表头图片组" ||
               name == "状态图片组";
    return false;
}
V Generator::itemCommand(V object, const Expr &call) {
    static const auto controls = nativeLibrary("iext"), animation = nativeLibrary("iext2");
    static const auto core = Library::load({}, "krnln");
    bool canvas = object.widget == "画板";
    bool printer = object.widget == "打印机";
    bool animated = object.widget == "动画框" || object.widget == "动画物体";
    auto widget = widgetLibraries.constFind(object.widget);
    bool extension = widget != widgetLibraries.cend();
    const auto &api = extension ? *widget : (canvas || printer) ? core : animated ? animation : controls;
    auto index = api.types.indexOf(object.widget) + 1;
    int op = -1;
    for (auto i : api.members.value(index))
        if (api.commands[i] == call.text) {
            op = i;
            break;
        }
    auto name = object.widget + "." + call.text;
    require(op >= 0, "未知组件方法 " + name);
    if (api.unavailableCommands.contains(op))
        fail(name + " " + api.unavailableCommands.value(op));
    if (printer && op >= 634 && op <= 637)
        fail(name + " 依赖 Windows 打印机驱动的纸张管理接口");
    if ((canvas && op == 280) || (printer && op == 306))
        fail("取设备句柄需要 Windows 设备上下文，64 位目标不可用");
    auto signature = api.signatures.value(op);
    auto recordType = [&](const Str &spelling) {
        if (!extension || !api.nativeRecords.contains(api.types.indexOf(spelling) + 1))
            return Void;
        return userTypes.value(key(api.name + "." + spelling));
    };
    auto recordLayout = [&](T t) {
        std::string layout;
        for (auto &slot : aggregates[t].fields) {
            require(slot.t >= Byte && slot.t <= Binary && !slot.refField,
                    name + " 的格式记录仅支持基本类型字段");
            layout.push_back(char(slot.t));
        }
        return b.CreateGlobalString(layout);
    };
    auto args = call.args.mid(1);
    int count = signature.args.size();
    if (signature.variadic)
        count = qMax(count, args.size());
    require(args.size() <= count && count <= 512, name + " 参数过多");

    // Native references live in a pointer-sized table. The constant string
    // marks omitted, integer, text, array, binary and control arguments.
    Str tags(count, '-');
    QVector<Value *> numbers;
    auto table = ArrayType::get(b.getPtrTy(), qMax(1, count));
    auto refs = alloc(table, "references");
    for (int i = 0; i < count; ++i) {
        int at = qMin(i, signature.args.size() - 1);
        auto spec = signature.args.at(at);
        bool output = extension && signature.abi && (signature.abi->flags & catalog::writeback) &&
                      (signature.abi->parameters.value(at).flags & catalog::ref);
        Value *number = b.getInt32(0);
        if (i >= args.size() || args.at(i).empty()) {
            require(spec.startsWith('['), name + " 缺少参数 " + spec);
            if (output)
                tags[i] = '_';
        } else if (output) {
            auto actual = address(args.at(i));
            auto type = signature.abi->parameters.at(at).type;
            require(actual.addr && ((type == catalog::string && actual.t == Text) ||
                                    (type == catalog::integer && actual.t == Int)),
                    name + " 需要同类型的变量 " + spec);
            b.CreateStore(actual.addr, b.CreateInBoundsGEP(table, refs, {b.getInt32(0), b.getInt32(i)}));
            tags[i] = 'R';
            number = b.getInt32(actual.t);
        } else {
            bool generic = extension && spec.contains("通用型");
            bool scalarOrArray = signature.abi && (signature.abi->parameters.value(at).flags & 64);
            bool fractional = extension && (spec.contains(" 双精度小数型") || spec.contains(" 小数型"));
            if (extension && spec.contains(" 整数型 参考") && !spec.contains(" 数组")) {
                auto actual = address(args.at(i));
                require(actual.t == Int && actual.addr, name + " 需要整数型变量 " + spec);
                b.CreateStore(actual.addr,
                              b.CreateInBoundsGEP(table, refs, {b.getInt32(0), b.getInt32(i)}));
                tags[i] = 'r';
                numbers << number;
                continue;
            }
            bool octets = extension && spec.contains(" 字节型") &&
                          (spec.contains(" 数组") ||
                           (signature.abi && (signature.abi->parameters.value(at).flags & 8)));
            auto value = octets && args[i].kind == Expr::Array ? arrayLiteral(args[i], Byte)
                         : (spec.contains("字节集") || (generic && args[i].kind == Expr::Array))
                             ? binaryLiteral(args[i])
                             : expr(args[i]);
            bool string = spec.contains("文本型");
            char tag = 'i';
            auto expected = recordType(Str(spec).remove(']').section(' ', 1, 1));
            if (expected != Void) {
                require(value.t == expected, name + " 需要参数 " + spec);
                value = managedCall("e_box_record", {value.v, recordLayout(expected)}, Dynamic);
                tag = 'v';
            } else if (octets) {
                require(value.t == Array && value.elem == Byte, name + " 需要字节型数组");
                tag = 'B';
            } else if (generic && signature.abi &&
                       (signature.abi->parameters.value(at).flags & catalog::objectArgument)) {
                require(nativeObject(value.t), name + " 需要支持库对象");
                tag = 'o';
            } else if (generic && value.t == Widget)
                tag = 'w';
            else if (generic && scalarOrArray && value.t == Array && value.elem == Widget)
                tag = 'W';
            else if (generic || fractional) {
                if (fractional)
                    value = convert(value, Real);
                if (value.t == Dynamic)
                    tag = 'v';
                else {
                    require(value.t >= Byte && value.t <= Binary, name + " 需要基本类型");
                    auto slot = alloc(type(value.t), "component.argument");
                    b.CreateStore(value.v, slot);
                    number = b.getInt32(value.t);
                    value.v = slot;
                    tag = 't';
                }
            } else if (extension && spec.contains(" 菜单")) {
                require(value.t == Widget && value.widget == "菜单", name + " 需要菜单项");
                tag = 'w';
            } else if (extension && spec.contains(" 打印机")) {
                require(value.t == Widget && value.widget == "打印机", name + " 需要打印机对象");
                tag = 'w';
            } else if (canvas && op == 305 && i == 4) {
                require(value.t == Widget && value.widget == "画板", name + " 需要目标画板");
                tag = 'w';
            } else if (spec.contains("动画物体")) {
                require(value.t == Widget && value.widget == "动画物体", name + " 需要动画物体");
                tag = 'w';
            } else if (spec.contains(" 字体")) {
                require(value.t == resolve("字体"), name + " 需要字体");
                tag = 'f';
            } else if (spec.contains("字节集")) {
                require(value.t == Binary, name + " 需要字节集");
                tag = 'b';
            } else if (value.t == Array || spec.contains("数组")) {
                require(value.t == Array &&
                            ((!animated && op == 16 && i >= 1) ||
                             ((animated || canvas || printer || extension) &&
                              (spec.contains("数组") || scalarOrArray))) &&
                            (string ? value.elem == Text : value.elem == Int || value.elem == Bool),
                        name + " 数组类型不符合 " + spec);
                tag = 'a';
            } else if (string || spec.contains("通用型")) {
                value = toText(value);
                tag = 's';
            } else
                number = convert(value, Int).v;
            if (tag != 'i')
                b.CreateStore(value.v, b.CreateInBoundsGEP(table, refs, {b.getInt32(0), b.getInt32(i)}));
            tags[i] = QLatin1Char(tag);
        }
        numbers << number;
    }
    SmallVector<Value *, 6> params{object.v, b.getInt32(op), str(tags),
                                   count ? indices(numbers) : zero(Pointer), refs};
    if (extension) {
        if (signature.result == "双精度小数型" || signature.result == "小数型")
            return convert({Real, runtime("e_item_real", type(Real), params)}, resolve(signature.result));
        if (signature.result == "双精度小数型[]")
            return managedCall("e_item_reals", params, Array, Real);
        if (signature.result == "菜单[]") {
            auto value = managedCall("e_item_menus", params, Array, Widget);
            value.widget = "菜单";
            return value;
        }
        if (signature.result == "字体")
            return managedCall("e_item_font", params, resolve("字体"));
        if (auto rec = recordType(signature.result); rec != Void) {
            auto value = managedCall("e_item_variant", params, Dynamic);
            auto instance = b.CreateCall(aggregates[rec].create);
            temps.append(instance);
            runtime("e_unbox_record", type(Void), {value.v, instance, recordLayout(rec)});
            return {rec, instance};
        }
        auto t = userTypes.value(key(api.name + "." + signature.result));
        if (nativeObject(t))
            return managedCall("e_item_native", params, t);
    }
    if (signature.result == "通用型")
        return managedCall("e_item_variant", params, Dynamic);
    if (signature.result == "文本型[]")
        return managedCall("e_item_strings", params, Array, Text);
    if (signature.result == "整数型[]")
        return managedCall("e_item_indices", params, Array, Int);
    if (signature.result == "字节集")
        return managedCall("e_item_object", params, Binary);
    if (signature.result == "文本型")
        return managedCall("e_item_object", params);
    auto result = runtime("e_item_number", type(Int), params);
    if (signature.result.isEmpty())
        return {};
    if (signature.result == "字节型")
        return convert({Int, result}, Byte);
    require(signature.result == "逻辑型" || signature.result == "整数型",
            "未知返回类型 " + signature.result);
    return signature.result == "逻辑型" ? convert({Int, result}, Bool) : V{Int, result};
}
} // namespace e::ir
