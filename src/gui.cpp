#include "frontend.hpp"
#include "hierarchy.hpp"
#include "formassets.hpp"

namespace e::ir {
void Generator::initForms() {
    widgetTypes = nativeWidgets();
    widgetTypes.insert("窗口");
    for (auto &path : project.paths("窗口")) {
        auto f = json(project.files[path]);
        auto name = f["名称"].toString(), unit = key(f["程序集"].toString());
        require(!name.isEmpty() && !windows.contains(key(name)), "缺少窗口名称或窗口名重复 " + path);
        windows[key(name)] = unit;
        controls[key(name)] = {name, "窗口", unit, {}, {}};
        require(Hierarchy(f["组件"].toArray()).valid, path + " 组件父子关系循环");
        List widgets;
        auto components = f["组件"].toArray();
        resolveMenuIcons(components);
        for (auto item : components) {
            auto c = item.toObject();
            Str type = c["类型"].toString(), n = c["名称"].toString();
            auto k = key(name + "." + n);
            require(!n.isEmpty() && !controls.contains(k), path + " 缺少组件名称或名称重复 " + n);
            auto &cinfo = controls[k];
            cinfo = {name + "." + n, type, unit, {}, {}};
            // Nonvisual components (e.g. ZIP压缩) participate in the same
            // naming and event model, without a placeholder QWidget.
            auto t = userTypes.value(key(type));
            if (nativeObject(t) && nativeTypes[t].component) {
                auto line = splitLine(".程序集变量 " + n + ", " + type, 1, path);
                cinfo.component = slot(line, true, "@" + key(name) + ".");
                for (auto &property : nativeTypes[t].writable) {
                    auto value = c.value(property);
                    if (value.isUndefined() || property == "鼠标指针")
                        continue;
                    if (value.isString() || value.isDouble() || value.isBool())
                        cinfo.settings[property] = value;
                }
                continue;
            }
            require(widgetTypes.contains(type) && type != "窗口", path + " 尚未移植组件 " + type + " " + n);
            if (type == "图片框" || type == "图形按钮" || type == "按钮" || type == "选择框" ||
                type == "单选框") {
                Str ref = c["图片"].toString();
                if (ref.isEmpty()) {
                    for (auto field : {"属性", "前"})
                        if (ref.isEmpty())
                            for (auto v : c["原格式"].toObject()[field].toArray())
                                if (v.isObject()) {
                                    ref = v.toObject()["资源"].toString();
                                    break;
                                }
                }
                if (!ref.isEmpty()) {
                    require(project.paths("资源").contains(ref), "找不到图片 " + ref);
                    if (type == "图形按钮" && !c.contains("正常图片"))
                        c["正常图片"] = ref;
                    if (type != "图形按钮")
                        c["图片"] = Str::fromLatin1(project.files[ref].toBase64());
                }
            }
            for (auto group : {"图片组", "热点图片组", "禁止图片组", "检查框图片组", "表头图片组",
                               "状态图片组", "底图", "正常图片", "点燃图片", "按下图片", "禁止图片"}) {
                auto ref = c[group].toString();
                if (ref.isEmpty())
                    continue;
                require(project.paths("资源").contains(ref), "找不到图片组 " + ref);
                c[group] = Str::fromLatin1(project.files[ref].toBase64());
            }
            if (type == "动画框" || type == "动画物体") {
                for (auto asset : {"背景图片", "图片", "创建声音", "销毁声音", "碰撞声音"}) {
                    auto ref = c[asset].toString();
                    if (ref.isEmpty())
                        continue;
                    require(project.paths("资源").contains(ref), "找不到动画资源 " + ref);
                    c[asset] = Str::fromLatin1(project.files[ref].toBase64());
                }
            }
            if (auto api = widgetLibraries.constFind(type); api != widgetLibraries.cend()) {
                restoreControlAttributes(c, [&](const Str &ref) {
                    require(project.paths("资源").contains(ref), "找不到组件资源 " + ref);
                    return project.files.value(ref);
                });
                for (const auto &property : api->props.value(api->types.indexOf(type) + 1)) {
                    if (!binaryProperty(type, property))
                        continue;
                    auto ref = c[property].toString();
                    if (project.paths("资源").contains(ref))
                        c[property] = Str::fromLatin1(project.files[ref].toBase64());
                }
            }
            c.remove("原格式");
            widgets.append(c);
        }
        f.remove("原格式");
        f["组件"] = widgets;
        forms.append(f);
    }
}
bool Generator::isControl(const Expr &x) {
    auto k = key(x.format());
    if (k == "本窗口" || controls.contains(k))
        return true;
    if (x.kind == Expr::Member) {
        if (!proc || !k.startsWith("本窗口.") || k.count('.') != 1)
            return false;
        for (auto w = windows.cbegin(); w != windows.cend(); ++w)
            if (w.value() == proc->unit && controls.contains(w.key() + "." + key(x.text)))
                return true;
        return false;
    }
    for (auto &c : controls)
        if (key(c.path.section('.', -1)) == k)
            return true;
    return false;
}
Control Generator::control(const Expr &x) {
    auto n = key(x.format());
    // Resolve against the current form before considering any bare names
    // from other forms. The map's alphabetical order has no semantic role.
    if (proc)
        for (auto w = windows.cbegin(); w != windows.cend(); ++w) {
            if (w.value() != proc->unit)
                continue;
            if (n == "本窗口")
                return controls.value(w.key());
            auto local = w.key() + "." + (n.startsWith("本窗口.") ? key(x.text) : n);
            if (controls.contains(local))
                return controls.value(local);
        }
    if (controls.contains(n))
        return controls[n];
    Control result;
    for (auto &c : controls) {
        if (key(c.path.section('.', -1)) != n)
            continue;
        require(result.path.isEmpty(), "组件名称不唯一 " + n + "，请用窗口名限定");
        result = c;
    }
    require(!result.path.isEmpty(), "找不到组件 " + n);
    return result;
}
V Generator::controlValue(const Expr &x) {
    auto c = control(x);
    if (c.component.addr)
        return load(c.component);
    return {Widget, str(c.path), Void, c.kind};
}
V Generator::get(const Expr &x) {
    if (auto a = windowField(x); a.addr)
        return load(a);
    auto c = expr(x.args[0]);
    if (nativeObject(c.t))
        return nativeProperty(c, x.text);
    if (c.t != Widget)
        return load(field(c, x.text));
    if (x.text == "字体" || widgetProperty(c.widget, x.text) == "字体") {
        auto property = str(x.text);
        auto result = managedCall("e_control_font", {c.v, property}, resolve("字体"));
        result.fontOwner = c.v;
        result.fontKey = property;
        return result;
    }
    if (binaryProperty(c.widget, x.text))
        return managedCall("e_get_bytes", {c.v, str(x.text)}, Binary);
    auto s = managedCall("e_get", {c.v, str(x.text)});
    if (c.widget == "横向滚动条" || c.widget == "纵向滚动条" || c.widget == "进度条" ||
        c.widget == "滑块条") {
        static const auto core = Library::load({}, "krnln");
        auto ordinal = core.types.indexOf(c.widget) + 1;
        auto property = core.propTypes.value(ordinal).value(core.props.value(ordinal).indexOf(x.text));
        if (property == "逻辑型")
            return binary("＝", s, literal("真"));
        if (property == "整数型")
            return convert({Real, runtime("e_to_number", type(Real), {s.v})}, Int);
    }
    if (c.widget == "打印机") {
        if (x.text == "打印作业名")
            return s;
        if (x.text == "打印被中止" || x.text == "多份打印方式")
            return binary("＝", s, literal("真"));
        if (QStringList{"打印份数", "最小页号", "最大页号", "首页页号", "末页页号", "打印选择区", "左边空",
                        "顶边空", "右边空", "底边空", "当前页号", "已打印份数", "打印区宽度", "打印区高度"}
                .contains(x.text))
            return convert({Real, runtime("e_to_number", type(Real), {s.v})}, Int);
    }
    auto widget = widgetLibraries.constFind(c.widget);
    if (c.widget == "动画框" || c.widget == "动画物体" || widget != widgetLibraries.cend()) {
        static const auto animation = nativeLibrary("iext2");
        const auto &api = widget == widgetLibraries.cend() ? animation : *widget;
        auto index = api.types.indexOf(c.widget) + 1;
        auto kind = api.propTypes[index].value(api.props[index].indexOf(x.text));
        if (kind == "文本型")
            return s;
        if (kind == "逻辑型")
            return binary("＝", s, literal("真"));
        if (kind == "整数型")
            return convert({Real, runtime("e_to_number", type(Real), {s.v})}, Int);
        if (kind == "小数型" || kind == "双精度小数型")
            return convert({Real, runtime("e_to_number", type(Real), {s.v})}, resolve(kind));
        if (kind == "日期时间型")
            return {Date, runtime("e_date", type(Date), {s.v})};
    }
    if (QStringList{"今天", "公历日期", "首选择日", "尾选择日", "最小日期", "最大日期"}.contains(x.text))
        return {Date, runtime("e_date", type(Date), {s.v})};
    if (QStringList{"农历年份", "农历月份", "农历日份", "属相", "节气", "格式化文本", "显示文本",
                    "日期文本"}
            .contains(x.text))
        return s;
    if (x.text == "是否闰月" || x.text == "是否显示表头")
        return binary("＝", s, literal("真"));
    if (QStringList{"显示加减框",   "显示连线",     "显示根部线",   "允许编辑", "始终显示选择项",
                    "是否有检查框", "自动排列图标", "标题自动换行", "无表头",   "表头可单击",
                    "整行选择",     "显示表格线",   "表列可拖动",   "热点跟踪", "手形指针",
                    "标注非热点",   "标注热点",     "平面滚动条",   "单一选择", "平面",
                    "上边线",       "列表方式",     "允许多行"}
            .contains(x.text))
        return binary("＝", s, literal("真"));
    if (QStringList{"结束编辑文本", "驱动器", "目录", "被选择文件", "通配符", "文件名", "过滤器",
                    "初始目录", "默认文件后缀", "字体名称", "帮助文件名"}
            .contains(x.text))
        return s;
    if (QStringList{"通常", "存档", "系统", "隐藏", "创建时提示", "文件必须存在", "文件覆盖提示",
                    "目录必须存在", "不改变目录", "加粗", "倾斜", "删除线", "下划线"}
            .contains(x.text))
        return binary("＝", s, literal("真"));
    if (x.text == "是否自动折行" || x.text == "播放动画" || x.text == "自动重画" ||
        x.text == "允许选择多项" || x.text == "自动排序" || x.text == "单选" ||
        (c.widget == "状态条" && x.text == "尺寸调节器"))
        return binary("＝", s, literal("真"));
    if (x.text == "电子信箱地址" || x.text == "Internet地址")
        return s;
    if (x.text == "标题" || x.text == "内容" || x.text == "标记" || x.text == "地址")
        return s;
    if (x.text == "被选择文本" || x.text == "密码遮盖字符")
        return s;
    if (x.text == "是否允许多行" || x.text == "隐藏选择")
        return binary("＝", s, literal("真"));
    if (x.text == "只读" || x.text == "是否已更改" || x.text == "自动换行")
        return binary("＝", s, literal("真"));
    if (x.text == "可视" || x.text == "禁止" || x.text == "选中")
        return binary("＝", s, literal("真"));
    if (QStringList{"农历年",        "农历月",        "农历日",        "星期",         "主视图",
                    "农历本月天数",  "农历本年天数",  "初始过滤器",    "字体颜色",     "字体大小",
                    "帮助命令",      "帮助标志值",    "起始选择位置",  "被选择字符数", "最大允许长度",
                    "最大文本长度",  "输入方式",      "转换方式",      "调节器方式",   "调节器底限值",
                    "调节器上限值",  "滚动条",        "对齐方式",      "渐变边框宽度", "渐变边框颜色1",
                    "渐变边框颜色2", "渐变边框颜色3", "边框",          "行高",         "检查框状态数",
                    "类型",          "图标对齐方式",  "排序方式",      "文本背景色",   "起始空白",
                    "左边",          "顶边",          "宽度",          "高度",         "现行选中项",
                    "现行子夹",      "位置",          "时钟周期",      "颜色",         "刷子颜色",
                    "画笔颜色",      "文本颜色",      "文本背景颜色",  "背景颜色",     "透明颜色",
                    "访问后的颜色",  "热点颜色",      "显示方式",      "效果",         "渐变背景方式",
                    "渐变背景颜色1", "渐变背景颜色2", "渐变背景颜色3", "横向对齐方式", "纵向对齐方式",
                    "画板背景色",    "底图方式",      "绘画单位",      "画笔类型",     "刷子类型",
                    "画出方式",      "画笔粗细",      "画板宽度",      "画板高度"}
            .contains(x.text))
        return convert({Real, runtime("e_to_number", type(Real), {s.v})}, Int);
    fail("未移植属性 " + x.text);
}
V Generator::command(const Expr &call) {
    auto args = call.args.mid(1);
    auto name = call.text;
    auto object = expr(call.args[0]);
    if (nativeObject(object.t)) {
        const auto &native = nativeTypes[object.t];
        if (native.unavailable.contains(key(name)))
            fail(native.name + "." + name + " " + native.unavailable.value(key(name)));
        const auto &methods = native.methods;
        auto cmd = methods.constFind(key(name));
        require(cmd != methods.cend(), "未移植支持库方法 " + typeName(object.t) + "." + name);
        return invokeNative(*cmd, args, object.v);
    }
    if (object.t >= Named) {
        auto f = member(object.t, name);
        require(f, "未声明方法 " + typeName(object.t) + "." + name);
        require(f->method->head.fields.value(2).contains("公开"), "不能访问未公开的方法 " + name);
        return invoke(*f, args, object.v);
    }
    require(object.t == Widget, "需要类对象或组件 " + name);
    auto widget = widgetLibraries.constFind(object.widget);
    if (widget != widgetLibraries.cend()) {
        for (auto id : widget->members.value(widget->types.indexOf(object.widget) + 1))
            if (widget->commands.value(id) == name)
                return itemCommand(object, call);
    }
    static const QMap<Str, int> lists{{"取项目数", 236},       {"取项目数值", 237},
                                      {"置项目数值", 238},     {"取项目文本", 239},
                                      {"置项目文本", 240},     {"加入项目", 241},
                                      {"插入项目", 242},       {"删除项目", 243},
                                      {"清空", 244},           {"选择", 245},
                                      {"取顶端可见项目", 246}, {"置顶端可见项目", 247},
                                      {"取已选择项目数", 253}, {"取所有被选择项目", 254},
                                      {"是否被选择", 255},     {"选择项目", 256},
                                      {"取焦点项目", 257},     {"置焦点项目", 258},
                                      {"是否被选中", 276},     {"选中项目", 277},
                                      {"是否被允许", 278},     {"允许", 279}};
    auto kind = object.widget;
    if (name == "取窗口句柄") {
        require(args.isEmpty(), "取窗口句柄不需要参数");
        return {Int, runtime("e_control_handle", type(Int), {object.v})};
    }
    if (name == "取标记组件") {
        require(args.size() == 1 && !args.first().empty(), "取标记组件需要一个标记值");
        auto index = convert(expr(args.first()), Int);
        return {Widget, runtime("e_find_widget", type(Widget), {object.v, index.v})};
    }
    if (kind == "超级链接框" && name == "跳转") {
        require(args.isEmpty(), "超级链接框.跳转 不需要参数");
        runtime("e_visit", type(Void), {object.v});
        return {};
    }
    if (kind == "通用对话框" && name == "打开") {
        require(args.isEmpty(), "通用对话框.打开 不需要参数");
        return convert({Int, runtime("e_dialog", type(Int), {object.v})}, Bool);
    }
    if (name == "发送信息" || name == "投递信息") {
        require(!args.isEmpty() && args.size() <= 3, name + " 需要消息编号和可选的两个整数");
        auto arg = [&](int i) {
            return i < args.size() && !args[i].empty() ? convert(expr(args[i]), Int).v : integer(0).v;
        };
        auto message = arg(0), first = arg(1), second = arg(2);
        auto code = dyn_cast<ConstantInt>(message);
        bool supported = false;
        if (code)
            switch (code->getSExtValue()) {
                case 0:
                case 7:
                case 10:
                case 14:
                case 15:
                case 16:
                case 24:
                case 245:
                    supported = true;
                    break;
                case 176:
                case 177:
                case 182:
                case 183:
                case 184:
                case 185:
                case 186:
                case 187:
                case 193:
                case 197:
                case 198:
                case 199:
                case 201:
                case 205:
                case 206:
                case 207:
                case 213:
                case 768:
                case 769:
                case 770:
                case 771:
                case 772:
                    supported = kind == "编辑框";
                    break;
                case 161:
                    supported = isa<ConstantInt>(first) && cast<ConstantInt>(first)->getSExtValue() == 2;
                    break;
            }
        require(supported || buildTarget.system == "Windows",
                "该消息需要 Windows 消息循环，目前无法移植 " + call.format());
        auto result = runtime("e_window_message", type(Int),
                              {object.v, message, first, second, b.getInt32(name == "投递信息")});
        return name == "发送信息" ? V{Int, result} : convert({Int, result}, Bool);
    }
    if (kind == "标签" && name == "调用反馈事件") {
        require(args.size() <= 3, "调用反馈事件参数过多");
        SmallVector<Value *, 4> params{object.v};
        for (int i = 0; i < 3; ++i)
            params.push_back(i < args.size() && !args[i].empty() ? convert(expr(args[i]), Int).v
                                                                 : b.getInt32(i == 2));
        return {Int, runtime("e_feedback", type(Int), params)};
    }
    if (name == "置外形图片") {
        require(!args.isEmpty() && args.size() <= 2, "置外形图片需要图片和可选的透明色");
        auto data = expr(args[0]);
        require(data.t == Text || data.t == Binary, "置外形图片需要图片字节集或图片文件名");
        auto color = args.size() > 1 && !args[1].empty() ? convert(expr(args[1]), Int) : integer(0xffffff);
        return convert({Int, runtime("e_window_shape", type(Int),
                                     {object.v, data.v, b.getInt32(data.t == Text), color.v})},
                       Bool);
    }
    if (name == "置托盘图标") {
        require(object.widget == "窗口" && args.size() <= 2, "置托盘图标需要窗口、图标和提示信息");
        V icon{Binary, zero(Binary)};
        if (!args.isEmpty() && !args[0].empty())
            icon = args[0].kind == Expr::Array ? binaryLiteral(args[0]) : expr(args[0]);
        require(icon.t == Text || icon.t == Binary || icon.t == Int,
                "托盘图标需要文件名、图标数据或图片句柄");
        auto hint = args.size() > 1 && !args[1].empty() ? toText(expr(args[1])).v : zero(Text);
        runtime("e_tray_icon", type(Void),
                {object.v, icon.t == Int ? zero(Binary) : icon.v, b.getInt32(icon.t == Text),
                 icon.t == Int ? icon.v : zero(Int), hint});
        return {};
    }
    if (name == "弹出托盘菜单")
        require(args.size() == 1, "弹出托盘菜单需要一个菜单项");
    if (name == "弹出菜单" || name == "弹出托盘菜单") {
        require(args.size() >= 1 && args.size() <= 3, "弹出菜单需要菜单和可选的坐标");
        auto menu = expr(args[0]);
        require(menu.t == Widget && menu.widget == "菜单", "弹出菜单需要菜单组件");
        auto n = [&](int i) -> Value * {
            return i < args.size() && !args[i].empty() ? convert(expr(args[i]), Int).v
                                                       : b.getInt32(INT_MIN);
        };
        runtime("e_popup", type(Void), {object.v, menu.v, n(1), n(2)});
        return {};
    }
    static const QStringList common{"销毁",       "获取焦点",  "可有焦点", "取用户区宽度", "取用户区高度",
                                    "禁止重画",   "允许重画",  "重画",     "部分重画",     "取消重画",
                                    "刷新显示",   "移动",      "调整层次", "激活",         "取子夹数目",
                                    "取子夹名称", "置子夹名称"};
    int op = common.indexOf(name);
    if (op >= 0) {
        int lo = op == 8    ? 4
                 : op == 15 ? 1
                 : op == 16 ? 2
                            : 0,
            hi = op == 0 || op == 12 ? 1
                 : op == 11          ? 4
                                     : lo;
        require(args.size() >= lo && args.size() <= hi, name + " 参数数量不正确");
        SmallVector<Value *, 8> values{object.v, b.getInt32(op)};
        auto absent = b.getInt32(INT_MIN);
        for (int i = 0; i < 4; ++i) {
            if (i < lo)
                require(!args[i].empty(), name + " 缺少参数");
            values.push_back(i < args.size() && !args[i].empty() && !(op == 16 && i == 1)
                                 ? convert(expr(args[i]), Int).v
                                 : absent);
        }
        if (op == 15)
            return managedCall("e_tab_text", {object.v, values[2]});
        values.push_back(op == 16 ? toText(expr(args[1])).v : zero(Text));
        auto result = runtime("e_widget", type(Int), values);
        if (op == 2 || op == 16)
            return convert({Int, result}, Bool);
        if (op == 3 || op == 4 || op == 14)
            return {Int, result};
        return {};
    }
    if (kind == "打印机" || kind == "画板" || kind == "树型框" || kind == "工具条" ||
        kind == "超级列表框" || kind == "动画框" || kind == "动画物体")
        return itemCommand(object, call);
    if (kind == "列表框" || kind == "组合框" || kind == "选择列表框" ||
        (kind.isEmpty() && name != "清空")) {
        auto op = lists.value(name);
        if (op) {
            auto n = [&](int i, int def = 0) -> Value * {
                return i < args.size() && !args[i].empty() ? convert(expr(args[i]), Int).v
                                                           : b.getInt32(def);
            };
            auto s = [&](int i) -> Value * {
                return i < args.size() && !args[i].empty() ? toText(expr(args[i])).v : zero(Text);
            };
            switch (op) {
                case 236:
                case 244:
                case 246:
                case 253:
                case 254:
                case 257:
                    require(args.isEmpty(), name + " 不需要参数");
                    break;
                case 238:
                case 240:
                    require(args.size() == 2, name + " 需要两个参数");
                    break;
                case 241:
                case 256:
                case 277:
                case 279:
                    require(args.size() >= 1 && args.size() <= 2, name + " 需要一至两个参数");
                    break;
                case 242:
                    require(args.size() >= 2 && args.size() <= 3, name + " 需要两至三个参数");
                    break;
                default:
                    require(args.size() == 1, name + " 需要一个参数");
            }
            if (op == 239)
                return managedCall("e_list_text", {object.v, n(0)});
            if (op == 254)
                return managedCall("e_list_selection", {object.v}, Array, Int);
            auto index = (op == 241 || op == 245) ? b.getInt32(0) : n(0);
            auto value = (op == 241 || op == 245) ? s(0) : (op == 240 || op == 242) ? s(1) : zero(Text);
            auto number = op == 242                               ? n(2)
                          : (op == 241 || op == 238)              ? n(1)
                          : (op == 256 || op == 277 || op == 279) ? n(1, 1)
                                                                  : b.getInt32(0);
            auto result = runtime("e_list", type(Int), {object.v, b.getInt32(op), index, value, number});
            if (op == 244)
                return {};
            if (op == 238 || op == 240 || op == 243 || op == 247 || op == 255 || op == 256 || op == 258 ||
                op >= 276)
                return convert({Int, result}, Bool);
            return {Int, result};
        }
    }
    if (!kind.isEmpty()) {
        if (kind == "窗口" && isControl(call.args[0])) {
            auto ctl = control(call.args[0]);
            auto f = methods.find(ctl.unit + "." + key(name));
            if (f != methods.end())
                return invoke(f.value(), args);
        }
        if (kind == "状态条") {
            static const auto api = nativeLibrary("iext");
            int op = -1;
            for (auto idx : api.members.value(2))
                if (api.commands[idx] == name)
                    op = idx;
            require(op >= 19 && op <= 36, "未知状态条命令 " + name);
            require(args.size() <= api.signatures[op].args.size(), "状态条." + name + " 参数过多");
            if (op == 21 || op >= 23)
                require(!args.isEmpty() && !args[0].empty(), "状态条." + name + " 需要栏目索引");
            auto num = [&](int i, int def = 0) -> Value * {
                return i < args.size() && !args[i].empty() ? convert(expr(args[i]), Int).v
                                                           : b.getInt32(def);
            };
            auto string = [&](int i) -> Value * {
                return i < args.size() && !args[i].empty() ? toText(expr(args[i])).v : zero(Text);
            };
            auto index = op == 20 ? b.getInt32(0) : num(0);
            auto value = op >= 34 ? toText({Int, num(1, op == 34   ? 50
                                                        : op == 36 ? -1
                                                                   : 0)})
                                        .v
                                  : string(op == 20 ? 0 : 1);
            auto v = managedCall("e_status_cmd",
                                 {object.v, b.getInt32(op), index, value,
                                  op == 20 ? num(1, 50) : b.getInt32(0), string(2), num(3, -1), num(4)});
            if (op == 23 || op == 24)
                return v;
            if (op == 20 || (op >= 22 && op <= 31))
                return convert({Real, runtime("e_to_number", type(Real), {v.v})}, Int);
            return {};
        }
    }
    static const QStringList calendar{"置农历日期", "置公历日期", "增减日期", "打开选择窗口",
                                      "关闭选择窗口"};
    if (calendar.contains(name)) {
        auto cmd = calendar.indexOf(name);
        int min = cmd < 2 ? 3 : 0, max = cmd == 0 ? 4 : cmd == 1 ? 3 : cmd == 2 ? 1 : 0;
        require(args.size() >= min && args.size() <= max, name + " 参数数量不正确");
        SmallVector<Value *, 6> values{object.v, b.getInt32(cmd)};
        for (int i = 0; i < 4; ++i)
            values.push_back(i < args.size() && !args[i].empty() ? convert(expr(args[i]), Int).v
                                                                 : b.getInt32(cmd == 2 && i == 0));
        auto result = runtime("e_calendar_cmd", type(Int), values);
        return cmd > 2 ? V{} : convert({Int, result}, Bool);
    }
    if (kind == "编辑框" && name == "加入文本") {
        // Evaluate the arguments first. The original control appends each
        // string separately and invokes 内容被改变 before the next append.
        SmallVector<Value *, 4> parts;
        for (auto &x : args)
            if (!x.empty())
                parts.push_back(toText(expr(x)).v);
        for (auto value : parts)
            runtime("e_command", type(Void), {object.v, str(name), value});
        return {};
    }
    static const QStringList names{"滚动写行", "写文本行", "写出", "滚动写出",
                                   "加入文本", "清空",     "清除", "关闭"};
    require(names.contains(name), "尚未移植组件命令 " + name);
    auto value = literal("");
    for (auto &x : args) {
        if (x.empty())
            continue;
        value = binary("＋", value, toText(expr(x)));
    }
    runtime("e_command", type(Void), {object.v, str(name), value.v});
    return {};
}
void Generator::bind() {
    for (auto &c : controls) {
        if (c.component.addr && !c.settings.isEmpty()) {
            auto object = b.CreateLoad(type(c.component.t), c.component.addr);
            auto settings = QJsonDocument(c.settings).toJson(QJsonDocument::Compact);
            runtime("e_native_configure", type(Void),
                    {object, b.CreateGlobalString(settings.toStdString())});
        }
        auto prefix = "_" + key(c.path.section('.', -1)) + "_";
        for (auto &f : methods) {
            if (f.unit != c.unit || !key(f.method->name()).startsWith(prefix))
                continue;
            auto event = f.method->name().mid(prefix.size());
            if (c.component.addr && !nativeTypes[c.component.t].events.contains(event, Qt::CaseInsensitive))
                continue;
            auto api = widgetLibraries.constFind(c.kind);
            auto prototype = c.component.addr ? nativeTypes[c.component.t].eventSignatures.value(event)
                             : api == widgetLibraries.cend()
                                 ? Library::Signature{}
                                 : api->eventSignature(api->types.indexOf(c.kind) + 1, event);
            bool textResult = f.ret == Text && prototype.result == "文本型";
            if (f.ret != Void && f.ret != Bool && !numeric(f.ret) && !textResult)
                f.method->head.error("事件返回值与支持库声明不符 " + event);
            // One ABI for all event callbacks. The adapter converts each Qt
            // value to the declared Easy Language type before calling the body.
            auto outer = b.saveIP();
            auto signature = FunctionType::get(type(Int), {b.getPtrTy()}, false);
            auto adapter = Function::Create(signature, Function::InternalLinkage,
                                            "event." + event.toStdString(), module);
            b.SetInsertPoint(BasicBlock::Create(ctx, "dispatch", adapter));
            SmallVector<Value *, 8> parameters;
            auto context = adapter->getArg(0);
            const auto &signatureArgs = prototype.args;
            struct Output {
                int index;
                T t;
                Value *slot;
            };
            QVector<Output> outputs;
            for (int i = 0; i < f.params.size(); ++i) {
                auto &p = f.params.at(i);
                bool menu = p.t == Widget && !p.ref && signatureArgs.value(i).endsWith(" 菜单") &&
                            f.method->params[i].fields.value(1) == "菜单";
                bool bytes = p.t == Binary && signatureArgs.value(i).contains(" 字节集");
                if ((p.t > Text && !menu && !bytes) || (p.ref && !signatureArgs.value(i).contains("参考")))
                    f.method->params[i].error("不支持此事件参数 " + p.name);
                auto index = b.getInt32(i);
                Value *value = nullptr;
                if (menu)
                    value = runtime("e_event_menu", type(Widget), {context, index});
                else if (p.t == Text || bytes) {
                    auto symbol = bytes ? "e_event_bytes" : "e_event_text";
                    value = p.ref ? runtime(symbol, type(p.t), {context, index})
                                  : managedCall(symbol, {context, index}, p.t).v;
                } else {
                    auto x = runtime("e_event_number", type(Real), {context, index});
                    value = convert({Real, x}, p.t).v;
                }
                if (p.ref) {
                    // Allocate in this callback, not in the caller's main().
                    auto address = b.CreateAlloca(type(p.t));
                    b.CreateStore(value, address);
                    outputs.append({i, p.t, address});
                    parameters.push_back(address);
                } else
                    parameters.push_back(value);
                if (p.optional)
                    parameters.push_back(
                        b.CreateICmpSGT(runtime("e_event_count", type(Int), {context}), index));
            }
            eventHandlers.append(f.fn);
            auto answer = b.CreateCall(f.fn, parameters);
            for (const auto &out : outputs) {
                runtime("e_event_set", type(Void),
                        {context, b.getInt32(out.index), out.slot, b.getInt32(out.t)});
                if (managed(out.t))
                    releaseSlot(out.slot);
            }
            // A text result is returned in the argument list. Retain the
            // integer callback ABI even when the host is 64-bit.
            if (textResult)
                runtime("e_event_result", type(Void), {context, answer});
            cleanup();
            b.CreateRet(textResult      ? b.getInt32(1)
                        : f.ret == Void ? b.getInt32(-1)
                                        : convert({f.ret, answer}, Int).v);
            b.restoreIP(outer);
            if (c.component.addr) {
                auto object = b.CreateLoad(type(c.component.t), c.component.addr);
                runtime("e_native_bind", type(Void), {object, str(event), adapter});
            } else
                runtime("e_bind", type(Void), {str(c.path), str(event), adapter});
        }
    }
}
} // namespace e::ir
