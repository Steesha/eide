#include "port_test.hpp"
#include "bytecode.hpp"
#include <QFileInfo>

namespace e::test {
namespace {
using namespace wire;
Str decoded(const Code &code, const Symbols &symbols) {
    Stats stats;
    List attrs;
    QSet<int> guards;
    auto lines = code.decode(symbols, stats, attrs, guards);
    require(!stats.undecoded && lines.size() == 1, "旧编号指令解码失败");
    return lines.first();
}
// Build an independent legacy fixture. Change just the stored class ID in
// the method header, keeping the class directory and section checks intact.
Bytes staleMethodOwner(Bytes raw, Id owner, Id previous, bool ambiguous = false) {
    auto checksum = [](const Bytes &b) {
        Id n = 0;
        for (int i = 0; i < b.size(); ++i)
            n ^= Id(uchar(b.at(i))) << (8 * (i % 4));
        return dword(n);
    };
    for (int at = 8; at + 100 <= raw.size();) {
        int length = qFromLittleEndian<Id>(raw.constData() + at + 56);
        if (uchar(raw.at(at + 11)) != 3) {
            at += 100 + length;
            continue;
        }
        auto data = raw.mid(at + 100, length);
        int method = data.indexOf(string("取宽度")) - 12;
        require(method >= 0 && data.mid(method, 4) == dword(owner), "测试文件缺少方法头");
        data.replace(method, 4, dword(previous));
        if (ambiguous) {
            // Make both classes list the same ID, without changing the
            // program's global method table or its method headers.
            int a = data.indexOf(string("图片类")) + string("图片类").size() + 8;
            int b = data.indexOf(string("文字类")) + string("文字类").size() + 8;
            require(a > 16 && b > a && b < method, "测试文件缺少类目录");
            data.replace(b, 4, data.mid(a, 4));
        }
        raw.replace(at + 100, length, data);
        raw.replace(at + 52, 4, checksum(data));
        raw.replace(at + 4, 4, checksum(raw.mid(at + 8, 92)));
        return raw;
    }
    fail("测试文件缺少程序段");
}
void movedClassMethod() {
    for (bool module : {false, true}) {
        auto p = module ? Project::createModule("归属") : Project::create("归属", false);
        p.files[p.paths("源码").first()] += R"ecc(.类 图片类, , 公开
.子程序 取宽度, 整数型, 公开
返回 (27)
.子程序 取高度, 整数型, 公开
返回 (11)
.类 文字类, , 公开
.子程序 取长度, 整数型, 公开
返回 (23)
)ecc";
        const auto valid = encodeLegacy(p, {});
        auto unit = [](const Project &app) {
            return app.index["原格式"].toObject()["程序集"].toArray().at(1).toObject();
        };
        const auto owner = id(unit(decodeLegacy(valid, {}))["编号"]);
        const auto raw = staleMethodOwner(valid, owner, 0x4907abde);
        auto restored = decodeLegacy(raw, {});
        const auto file = unit(restored)["文件"].toString();
        auto &code = restored.files[file];
        require(code.contains("返回 (27)") && code.indexOf("取宽度") < code.indexOf("取高度") &&
                    encodeLegacy(restored, {}) == raw,
                "从类目录恢复遗留方法并保留原字节");
        code.replace("返回 (11)", "返回 (12)");
        auto sibling = decodeLegacy(encodeLegacy(restored, {}), {});
        auto method = [&](const Project &app) {
            return unit(app)["子程序"].toArray().first().toObject();
        };
        require(id(method(sibling)["原所属"]) == 0x4907abde && sibling.files[file] == code,
                "编辑同类其他方法时保留旧归属");
        code.replace("返回 (27)", "返回 (31)");
        auto edited = decodeLegacy(encodeLegacy(restored, {}), {});
        require(id(method(edited)["所属"]) == owner && !method(edited).contains("原所属") &&
                    edited.files[file] == code,
                "编辑已移动的方法后应改用现有类编号");
        bool rejected = false;
        try {
            decodeLegacy(staleMethodOwner(valid, owner, 0x4907abde, true), {});
        } catch (const Error &e) {
            rejected = e.message.contains("唯一确定归属");
        }
        require(rejected, "多个类列出同一遗留方法时不可猜测所属类");
    }
}
void shadowedOuterVariables() {
    auto source = Project::create("同名变量", false);
    source.files[source.paths("源码").first()] = R"ecc(.版本 2
.程序集 程序集1
.程序集变量 计数, 整数型
.子程序 _启动子程序, 整数型
.局部变量 计数, 整数型
.局部变量 计数_局部, 整数型
计数 ＝ 2
计数_局部 ＝ 3
调试输出 (计数, 计数_局部)
返回 (0)
)ecc";
    auto setup = decodeLegacy(encodeLegacy(source, {}), {});
    auto file = setup.paths("源码").first();
    auto &body = setup.files[file];
    require(body.contains(".局部变量 计数,") && !body.contains("计数_局部2"), "普通同名声明保留原名");
    auto unit = setup.index["原格式"].toObject()["程序集"].toArray().first().toObject();
    auto n = id(unit["变量"].toArray().first().toObject()["编号"]);
    // Explicitly reference the outer slot in addition to both locals.
    auto outer = "_符号_" + hex(n).toUtf8();
    body.replace("计数 ＝ 2", outer + " ＝ 1\n计数 ＝ 2");
    body.replace("(计数, 计数_局部)", "(" + outer + ", 计数, 计数_局部)");
    auto original = encodeLegacy(setup, {});
    auto p = decodeLegacy(original, {});
    auto &code = p.files[file];
    require(code.contains(".局部变量 计数_局部2,") && code.contains("计数_局部2 ＝ 2") &&
                code.contains("(计数, 计数_局部2, 计数_局部)") && encodeLegacy(p, {}) == original,
            "同一方法使用被遮蔽的外层变量时生成不冲突的局部名，保留原始字节\n" + utf8(body) + "\n" +
                utf8(code));
    expectNative(p, "1 2 3\n");
    code.replace("计数_局部2", "新计数");
    auto renamed = decodeLegacy(encodeLegacy(p, {}), {});
    require(renamed.files[file] == code, "显式改名应优先于导入时的重名处理");
}
void currentFormReferences() {
    Symbols s;
    s.libs.append(Library::load({}, "krnln"));
    s.unit = 0x19010002;
    s.method = 0x04010003;
    constexpr Id form = 0x06010004, window = 0x52010005, oldForm = 0x06010104, oldWindow = 0x52010105;
    s.formOfUnit[s.unit] = form;
    s.define(form, "本窗口", s.unit, window);
    s.define(window, "主窗口", s.unit, 0x10001);
    s.define(0x25010006, "数值", s.method, 0x80000301);
    auto code = Code::encode({splitLine("数值 ＝ 本窗口.宽度", 1, "窗口.ecc")}, s);
    code.data.replace(dword(form), dword(oldForm)).replace(dword(window), dword(oldWindow));
    const auto unresolved = [&](const Symbols &symbols) {
        return decoded(code, symbols).contains("_符号_06010104");
    };
    require(unresolved(s), "没有旧窗体记录不能直接替换为本窗口");
    s.retiredNames[oldForm] = "本窗口";
    require(decoded(code, s) == "数值 ＝ 本窗口.宽度", "从旧窗体及属性类型恢复当前窗口");
    auto other = s;
    other.formOfUnit[0x19010007] = 0x06010008;
    require(unresolved(other), "旧窗口类型失效且存在多个窗体时保留原编号");
    auto liveType = code;
    liveType.data.replace(dword(oldWindow), dword(window));
    require(decoded(liveType, other) == "数值 ＝ 本窗口.宽度", "多窗口时有效类型仍能指明当前窗体");
    other = s;
    other.retiredNames[oldWindow] = "旧窗口";
    require(unresolved(other), "不能将另有旧窗口名的类型视作当前窗体");
    other = s;
    other.define(oldWindow, "另一个窗口", 0x19010007, 0x10001);
    require(unresolved(other), "不能覆盖仍指向其他窗口的类型编号");
    other = s;
    other.define(0x16010009, "宽度", s.unit, 0x10005);
    require(unresolved(other), "同名控件不能改变旧窗口属性的含义");
    other = s;
    other.items[form].owner = 0x19010007;
    require(unresolved(other), "窗体和当前程序集必须对应");
    other = s;
    other.retiredNames[oldForm] = "其他名称";
    require(unresolved(other), "实名记录不是当前窗体自身的匿名引用");
    code.data.replace(dword(oldWindow), dword(0x10008));
    require(unresolved(s), "控件属性不能替换为窗口属性");
}
void scopedReferences() {
    Symbols s;
    s.libs.append(Library::load({}, "krnln"));
    s.unit = 0x09010001;
    s.method = 0x04010002;
    auto encode = [&](const Str &line) {
        return Code::encode({splitLine(line, 1, "测试.ecc")}, s);
    };
    constexpr Id unitVar = 0x15010003, global = 0x05010004, oldVar = 0x15010203, oldGlobal = 0x05010204;
    s.define(unitVar, "设备句柄", s.unit, 0x80000301);
    s.define(global, "增量", 0, 0x80000301);
    s.retiredNames[oldVar] = "设备句柄";
    s.retiredNames[oldGlobal] = "增量";
    auto assign = encode("设备句柄 ＝ 增量");
    assign.data.replace(dword(unitVar), dword(oldVar)).replace(dword(global), dword(oldGlobal));
    require(decoded(assign, s) == "设备句柄 ＝ 增量", "恢复当前程序集变量和全局变量");
    auto shadow = s;
    shadow.define(0x25010005, "增量", s.method, 0x80000301);
    require(decoded(assign, shadow).contains("_符号_05010204"), "局部同名变量不得捕获旧全局变量");
    auto different = s;
    different.unit++;
    require(decoded(assign, different).contains("_符号_15010203"), "不能跨程序集借用变量");
    different = s;
    different.retiredNames[oldVar] = "增量";
    require(decoded(assign, different).contains("_符号_15010203"), "不能把程序集变量猜成全局变量");

    constexpr Id method = 0x04010006, oldMethod = 0x04010206;
    s.define(method, "框架初始化", s.unit);
    s.optionalParameters[method] = {};
    s.retiredNames[oldMethod] = "框架初始化";
    auto invoke = encode("框架初始化 ()");
    invoke.data.replace(dword(method), dword(oldMethod));
    require(decoded(invoke, s) == "框架初始化 ()", "恢复同一程序集的无参子程序");
    auto arity = s;
    arity.optionalParameters[method] = {false};
    require(decoded(invoke, arity).contains("_符号_04010206"), "缺少必需参数时不得重定向旧调用");
    arity.optionalParameters[method] = {true};
    require(decoded(invoke, arity) == "框架初始化 ()", "省略可空参数仍可指向唯一声明");
    arity.define(0x04010007, "框架初始化", s.unit);
    require(decoded(invoke, arity).contains("_符号_04010206"), "同一程序集有重名方法时保留旧编号");

    constexpr Id record = 0x41010030, field = 0x35010031, oldField = 0x35010032;
    s.define(record, "顶点");
    s.define(0x25010033, "点", s.method, record);
    s.define(field, "X", record, 0x80000501);
    s.retiredNames[oldField] = "x";
    auto assignField = encode("点.X ＝ 增量");
    assignField.data.replace(dword(field), dword(oldField));
    require(decoded(assignField, s) == "点.X ＝ 增量", "按旧字段编号和所属类型恢复当前大小写");
    auto ambiguous = s;
    ambiguous.define(0x35010034, "X", record, 0x80000501);
    require(decoded(assignField, ambiguous).contains("_属性_"), "同一类型有重名成员时保留旧编号");
    ambiguous = s;
    ambiguous.items[field].owner = 0x41010035;
    require(decoded(assignField, ambiguous).contains("_属性_"), "不借用其他记录的同名成员");

    constexpr Id cls = 0x49010040, member = 0x04010041, oldMember = 0x04010042;
    s.define(cls, "计数器");
    s.define(0x15010043, "对象", s.unit, cls);
    s.define(member, "更新", cls);
    s.optionalParameters[member] = {false};
    s.retiredNames[oldMember] = "更新";
    auto update = encode("对象.更新 (1)");
    update.data.replace(dword(member), dword(oldMember));
    require(decoded(update, s) == "对象.更新 (1)", "通过接收对象的类和参数表恢复旧方法编号");
    ambiguous = s;
    ambiguous.privateMethods.insert(member);
    require(decoded(update, ambiguous).contains("_符号_"), "不调用其他类的私有方法");
    ambiguous = s;
    ambiguous.optionalParameters[member] = {false, false};
    require(decoded(update, ambiguous).contains("_符号_"), "类方法参数数目不匹配时保留旧编号");
    ambiguous = s;
    ambiguous.items[member].owner = 0x49010044;
    require(decoded(update, ambiguous).contains("_符号_"), "不借用另一类的同名方法");

    constexpr Id edit = 0x16010051, oldEdit = 0x16010052;
    s.formOfUnit[s.unit] = 0x06010053;
    s.define(edit, "编辑框3", s.unit, 0x10005);
    s.retiredNames[oldEdit] = "编辑框3";
    auto append = encode("编辑框3.加入文本 (“测试”)");
    append.data.replace(dword(edit), dword(oldEdit));
    require(decoded(append, s) == "编辑框3.加入文本 (“测试”)", "根据所属窗口和方法类型恢复旧编辑框");
    auto other = s;
    other.items[edit].type = 0x10006;
    require(decoded(append, other).contains("_符号_16010052"), "不能把编辑框方法恢复为图片框");
    other = s;
    other.define(0x25010054, "编辑框3", s.method, 0x10005);
    require(decoded(append, other).contains("_符号_16010052"), "旧控件名被局部变量遮蔽");
    other = s;
    other.libs[0].members[6].append(332);
    require(decoded(append, other).contains("_符号_16010052"), "多种控件共用同一命令时不能据此推断类型");

    constexpr Id owner = 0x19010008, window = 0x52010009, child = 0x1601000a;
    constexpr Id oldWindow = 0x52010209, oldChild = 0x1601020a;
    s.define(window, "_启动窗口", owner, 0x10001);
    s.define(child, "画板1", owner, 0x10008);
    s.define(0x1601000b, "画板1", 0x1901000c, 0x10008);
    s.retiredNames[oldWindow] = "_启动窗口";
    s.retiredNames[oldChild] = "画板1";
    auto read = encode("设备句柄 ＝ _启动窗口.画板1.宽度");
    read.data.replace(dword(window), dword(oldWindow)).replace(dword(child), dword(oldChild));
    require(decoded(read, s) == "设备句柄 ＝ _启动窗口.画板1.宽度", "按明确指定的窗口恢复其控件");
    auto mismatch = s;
    mismatch.items[child].type = 0x10005;
    require(decoded(read, mismatch).contains("_属性_"), "组件类型与指令不符时保留原编号");
    s.define(0x5201000d, "_启动窗口", 0x1901000c, 0x10001);
    require(decoded(read, s).contains("_符号_52010209"), "同名窗口的归属不明确");
}
} // namespace

void retiredTests() {
    movedClassMethod();
    scopedReferences();
    shadowedOuterVariables();
    currentFormReferences();
    const Str sample = "installed/e/samples/常用工具/易容大师/ecom_src/PicRgn/透明复制.e";
    if (QFileInfo::exists(sample)) {
        const auto raw = readFile(sample);
        auto p = decodeLegacy(raw, "installed/e/lib");
        const Str file = "源码/窗口程序集1.ecc";
        auto &body = p.files[file];
        require(body.contains("本窗口.宽度 ＋ 1") && encodeLegacy(p, {}) == raw,
                "旧窗体宽度引用应保留原始字节");
        compile(p, Output::Check);
        body.replace("本窗口.宽度 ＋ 1", "本窗口.宽度 ＋ 2");
        auto layout = p.index["原格式"].toObject();
        auto order = layout["段序"].toArray();
        for (int i = order.size() - 1; i >= 0; --i)
            if (order.at(i).toObject()["段"] == 5)
                order.removeAt(i);
        layout["段序"] = order;
        p.index["原格式"] = layout;
        auto edited = decodeLegacy(encodeLegacy(p, {}), "installed/e/lib");
        require(edited.files.value(file) == body && body.contains("本窗口.宽度 ＋ 2"),
                "编辑后重新编码应使用当前窗体和窗口编号，无需旧编号表");
    }
    const Str model = "installed/e/lib/ogrelib/samples/DirectX3D例程6.e";
    if (QFileInfo::exists(model)) {
        auto raw = readFile(model);
        auto p = decodeLegacy(raw, "installed/e/lib");
        auto &code = p.files["源码/窗口程序集1.ecc"];
        require(code.contains(".局部变量 材质_局部, 材质") && code.contains("材质[记数].环境光颜色") &&
                    encodeLegacy(p, {}) == raw,
                "材质数组引用不能被同名的局部记录遮蔽");
        compile(p, Output::Check);
    }
    const Str vertices = "installed/e/lib/ogrelib/samples/DirectX3D例程3.e";
    if (QFileInfo::exists(vertices)) {
        auto raw = readFile(vertices);
        auto p = decodeLegacy(raw, "installed/e/lib");
        auto &code = p.files["源码/窗口程序集1.ecc"];
        require(code.contains("顶点[1].X") && code.contains("参顶点数据[记数].Z") &&
                    !code.contains("_属性_") && encodeLegacy(p, {}) == raw,
                "旧顶点成员按同一类型恢复并保留原始字节");
        compile(p, Output::Check);
        code.replace("顶点[1].X ＝ -1", "顶点[1].X ＝ -3");
        auto changed = decodeLegacy(encodeLegacy(p, {}), "installed/e/lib");
        require(changed.files["源码/窗口程序集1.ecc"] == code && code.contains("顶点[1].X ＝ -3"),
                "修改顶点坐标后使用当前成员编号");
    }
    const Str regexExample = "installed/e/samples/DEELX正则表达式/DEELX_取所有匹配文本.e";
    if (QFileInfo::exists(regexExample)) {
        auto raw = readFile(regexExample);
        auto app = decodeLegacy(raw, "installed/e/lib");
        auto code = app.files.value("源码/窗口程序集_启动窗口.ecc");
        require(code.count("编辑框3.加入文本") == 2 && !code.contains("_符号_16010018") &&
                    encodeLegacy(app, {}) == raw,
                "旧编辑框调用按命令所属类型还原，保留原始指令");
        compile(app, Output::Check);
        auto path = Str("源码/窗口程序集_启动窗口.ecc");
        app.files[path].replace("编辑框3.加入文本 (返回数组[i], #换行符)",
                                "编辑框3.加入文本 (返回数组[i], “换行”, #换行符)");
        auto layout = app.index["原格式"].toObject();
        auto order = layout["段序"].toArray();
        for (int i = order.size() - 1; i >= 0; --i)
            if (order.at(i).toObject()["段"] == 5)
                order.removeAt(i);
        layout["段序"] = order;
        app.index["原格式"] = layout;
        auto restored = decodeLegacy(encodeLegacy(app, {}), "installed/e/lib");
        require(restored.files.value(path) == app.files[path] && app.files[path].count("“换行”") == 2,
                "编辑后两次控件调用都应使用现有编号，无需旧名称表");
    }
    // Inspect the original bytecode in memory. Neither an OpenGL context nor
    // execution of the sample programs is required for the round trip.
    const Str dir = "installed/e/lib/OPenGL/samples/";
    for (auto sample : {"单缓存模式.e", "深度缓存测试.e", "模板缓存.e"}) {
        auto file = dir + sample;
        if (!QFileInfo::exists(file))
            continue;
        auto raw = readFile(file);
        auto app = decodeLegacy(raw, "installed/e/lib");
        auto path = Str("源码/框架程序集.ecc");
        auto &code = app.files[path];
        require(encodeLegacy(app, {}) == raw, file + " 未编辑时必须保留旧指令字节");
        if (file.endsWith("模板缓存.e")) {
            require(code.contains("_符号_1501012a ＝ 0.5"), "历史程序集变量不可替换为同名全局变量");
            continue;
        }
        if (file.endsWith("单缓存模式.e")) {
            require(code.contains("_启动窗口.画板1.写出") && !code.contains("_符号_52010506"),
                    "跨程序集的窗口和控件编号未恢复");
            code.replace("可以写字和画画啦！", "可以画画");
        } else {
            require(code.contains("框架初始化 ()") && code.contains("交换缓存 (设备句柄)") &&
                        !code.contains("_符号_04010009") && !code.contains("_符号_15010524"),
                    "同一程序集内的旧子程序或变量编号未恢复");
            code.replace("框架初始化 ()", "框架初始化 ()  ' 编辑后");
            code.replace("交换缓存 (设备句柄)", "交换缓存 (设备句柄 ＋ 0)");
        }
        // Modified methods must use the live IDs without section 5's help.
        auto layout = app.index["原格式"].toObject();
        auto order = layout["段序"].toArray();
        for (int i = 0; i < order.size(); ++i)
            if (order.at(i).toObject()["段"] == 5)
                order.removeAt(i--);
        layout["段序"] = order;
        app.index["原格式"] = layout;
        auto changed = decodeLegacy(encodeLegacy(app, {}), "installed/e/lib");
        require(changed.files.value(path) == code, file + " 改动后引用应使用现存声明编号");
    }
}
} // namespace e::test
