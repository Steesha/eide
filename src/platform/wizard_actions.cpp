#include "wizard.hpp"
#include "../hierarchy.hpp"
#include "../libs/iext_rows.hpp"
#include "../wire.hpp"
#include <limits>

namespace e::wizard {
void removeFile(Project &p, const Str &group, const Str &name) {
    auto paths = p.index[group].toArray();
    for (int i = 0; i < paths.size(); ++i)
        if (paths.at(i) == name) {
            paths.removeAt(i);
            p.index[group] = paths;
            p.files.remove(name);
            return;
        }
    fail("找不到模板文件 " + name);
}

namespace {
Str normalized(Str name) {
    return name.replace('\\', '/');
}
Str moduleName(const QJsonValue &ref) {
    const auto obj = ref.toObject();
    auto path = normalized(obj.value("路径").toString(obj.value("原路径").toString(ref.toString())));
    if (path.startsWith('$'))
        path.remove(0, 1);
    return key(QFileInfo(path).fileName());
}
Json detached(Json control, int index, const List &all, const Hierarchy &tree) {
    for (auto field : {"编号", "父组件编号", "子组件编号", "窗口编号", "程序集编号"})
        control.remove(field);
    if (control.contains("原格式")) {
        auto meta = control["原格式"].toObject();
        meta.remove("内嵌事件");
        meta.remove("匿名");
        control["原格式"] = meta;
    }
    if (index >= 0) {
        auto node = tree.nodes.at(index);
        if (node.parent >= 0) {
            control["父组件"] = all.at(node.parent).toObject()["名称"];
            if (node.page)
                control["所属子夹"] = node.page;
        }
    }
    return control;
}
void prune(Json &form, QSet<int> removed) {
    if (removed.isEmpty())
        return;
    auto widgets = form["组件"].toArray();
    Hierarchy tree(widgets);
    require(tree.valid, "组件包含循环或缺失父组件");
    QSet<qint64> ids;
    QSet<Str> names;
    for (int index : tree.order) {
        if (removed.contains(tree.nodes.at(index).parent))
            removed.insert(index);
        if (!removed.contains(index))
            continue;
        auto item = widgets.at(index).toObject();
        names.insert(key(item["名称"].toString()));
        auto id = qint64(item["编号"].toDouble());
        if (id)
            ids.insert(id);
    }
    auto clean = [&](Json &item) {
        auto children = item["子组件编号"].toArray();
        if (!children.isEmpty()) {
            List remaining;
            for (auto v : children)
                if (!ids.contains(qint64(v.toDouble())))
                    remaining.append(v);
            if (remaining.isEmpty())
                item.remove("子组件编号");
            else
                item["子组件编号"] = remaining;
        }
        for (auto field : {"数据源", "数据提供者"}) {
            if (names.contains(key(item.value(field).toString())) ||
                ids.contains(qint64(item.value(field).toDouble())))
                item.remove(field);
        }
    };
    List result;
    for (int i = 0; i < widgets.size(); ++i)
        if (!removed.contains(i)) {
            auto control = widgets.at(i).toObject();
            clean(control);
            result.append(control);
        }
    clean(form);
    form["组件"] = result;
}
} // namespace

Template::Template(Project &p, bool legacy) : project(p), legacyOutput(legacy) {
    qint64 size = 0, count = 0;
    for (const auto &file : p.editableSources()) {
        auto bytes = p.files.value(file);
        require((size += bytes.size()) <= maxSource && (count += bytes.count('\n') + 1) <= maxLines,
                "模板源码超过容量限制");
        auto lines = utf8(bytes).split('\n');
        for (auto &line : lines)
            if (line.endsWith('\r'))
                line.chop(1);
        code.insert(file, std::move(lines));
    }
    for (const auto &file : p.paths("窗口"))
        forms.insert(file, json(p.files.value(file)));
    checkSize();
}
void Template::checkSize() const {
    qint64 total = 0, lines = 0, chars = 0;
    for (const auto &sheet : code) {
        lines += sheet.size();
        for (const auto &line : sheet)
            chars += line.size() + 1;
    }
    require(lines <= maxLines && chars <= maxSource, "修改后的程序源码超出容量限制");
    for (auto it = project.files.cbegin(); it != project.files.cend(); ++it)
        if (!code.contains(it.key()) && !forms.contains(it.key()))
            total += it.value().size();
    for (const auto &form : forms)
        total += dump(form).size();
    require(total + chars <= maxInput, "修改后的程序超出容量限制");
}
void Template::apply(const QVector<Operation> &edits) {
    for (const auto &op : edits)
        if (op.kind == Method && (op.code == 2 || (op.code == 5 && op.property == Name)))
            explicitMethods.insert(key(op.target));
    for (const auto &op : edits) {
        switch (op.code) {
            case 0:
            case 2:
            case 5:
                if (op.kind == Window || op.kind == Widget)
                    form(op);
                else
                    source(op);
                break;
            case 1:
            case 3:
            case 7:
                statement(op);
                break;
            case 4:
                require(!key(op.target).isEmpty(), "程序项标记不能为空");
                removedMarkers.insert(key(op.target));
                break;
            case 6:
                form(op);
                break;
            case 8:
            case 9:
                information(op);
                break;
            case 10:
            case 11:
                checkName(op.target);
                if (op.code == 10)
                    variables.insert(key(op.target), op.value);
                else
                    variables.remove(key(op.target));
                break;
            case 14:
            case 15:
                module(op);
                break;
            default:
                fail("无效的向导操作");
        }
        if (op.code == 0 || op.code == 1 || op.code == 5 || op.code == 6 || op.code == 7 || op.code == 8)
            checkSize();
    }
    filterForms();
    filterSource();
    checkSize();
    for (auto it = code.cbegin(); it != code.cend(); ++it)
        project.files[it.key()] = it.value().join('\n').toUtf8();
    for (auto it = forms.cbegin(); it != forms.cend(); ++it)
        project.files[it.key()] = dump(it.value());
    qint64 total = projectText(project.index).size();
    for (const auto &data : project.files)
        total += data.size();
    require(total <= maxInput, "生成的工程超过 64 MiB");
}
void Template::module(const Operation &op) {
    auto path = normalized(op.target);
    bool system = path.startsWith('$');
    auto requested = system ? path.mid(1) : path;
    auto name = QFileInfo(requested).fileName();
    require(localPath(requested) && !name.isEmpty() && name.endsWith(".ec", Qt::CaseInsensitive) &&
                (!system || QDir::isRelativePath(requested)),
            "模块引用需要本地 .ec 路径");
    auto refs = project.index.value("模块").toArray();
    int found = -1;
    for (int i = 0; i < refs.size(); ++i)
        if (moduleName(refs.at(i)) == key(name)) {
            require(found < 0, "模板含多个同名模块 " + name);
            found = i;
        }
    if (op.code == 14) {
        require(found < 0, "模块引用已存在 " + name);
        refs.append(Json{{"名称", QFileInfo(requested).completeBaseName()}, {"路径", path}});
    } else {
        require(path == name, "请指定不带路径的模块文件名");
        require(found >= 0, "找不到模块引用 " + name);
        auto ref = refs.at(found).toObject();
        require(!ref.contains("原路径") && !ref.contains("接口") && !ref.contains("接口源码"),
                "模块附有原版接口记录，向导不能安全重排其编号");
        refs.removeAt(found);
    }
    if (refs.isEmpty())
        project.index.remove("模块");
    else
        project.index["模块"] = refs;
}

void Template::updateControl(Json &object, const Str &prop, const QVariant &value, bool window) {
    static const auto core = Library::load({}, "krnln");
    static const auto extra = nativeLibrary("iext");
    static const QSet<Str> common{"备注", "可停留焦点", "停留次序", "标记", "禁止",
                                  "可视", "左边",       "顶边",     "宽度", "高度"};
    static const QSet<Str> text{"标题",    "内容",       "备注",   "标记",       "密码遮盖字符",
                                "数据源",  "数据提供者", "数据列", "帮助文件名", "窗口类名",
                                "查询SQL", "文件名",     "目录",   "过滤器"};
    static const QSet<Str> flags{
        "可视",         "禁止",         "可停留焦点",   "选中",         "是否自动折行",   "控制按钮",
        "最大化按钮",   "最小化按钮",   "是否允许多行", "可否移动",     "隐藏选择",       "自动排序",
        "多列",         "单选",         "允许选择多项", "除去重复",     "允许多行表头",   "只读",
        "允许添加",     "允许删除",     "平面",         "标题居左",     "禁止调整列宽",   "禁止调整行高",
        "允许选择块",   "显示标尺",     "显示空表格线", "允许粘贴扩展", "在任务条中显示", "总在最前",
        "回车下移焦点", "Esc键关闭",    "F1键打开帮助", "随意移动",     "保持标题条激活", "播放动画",
        "允许选择",     "允许拖动跟踪", "上边线",       "列表方式",     "允许多行",       "尺寸调节器"};
    static const QSet<Str> binary{"图片",       "字体",       "底图",        "背景音乐",
                                  "图标",       "图片组",     "热点图片组",  "禁止图片组",
                                  "表头图片组", "状态图片组", "检查框图片组"};
    auto type = window ? Str("窗口") : object.value("类型").toString();
    auto id = core.types.indexOf(type) + 1;
    auto properties = id ? core.props.value(id) : extra.props.value(extra.types.indexOf(type) + 1);
    require(!prop.isEmpty() && (common.contains(prop) || properties.contains(prop)),
            "没有可修改的 " + type + " 属性 " + prop);
    auto field = prop == "类型" ? Str("类型值") : prop;
    if (prop == "工具条按钮" || prop == "项目" || prop == "表项" || prop == "报表列") {
        require(value.type() == QVariant::ByteArray && value.toByteArray().size() <= 4 * 1024 * 1024,
                prop + " 需要不超过 4 MiB 的项目数据");
        auto data = value.toByteArray();
        if (type == "状态条") {
            wire::Reader r(data);
            auto count = r.left() ? r.u32() : 0;
            require(count <= 4096, "状态条栏目过多");
            List rows;
            for (Id i = 0; i < count; ++i)
                rows.append(Json{{"宽度", qint32(r.u32())},
                                 {"类型", qint32(r.u32())},
                                 {"图片", qint32(r.u32())},
                                 {"文本", r.zstr()},
                                 {"提示", r.zstr()}});
            r.done();
            object["栏目"] = rows;
        } else
            object[field] = wire::unpackRows(prop, data);
    } else if (text.contains(prop) || (object.value(field).isString() && !binary.contains(prop))) {
        require(value.type() == QVariant::String && !value.toString().contains(QChar::Null),
                prop + " 需要文本型");
        object[field] = value.toString();
    } else if (flags.contains(prop) || object.value(field).isBool()) {
        require(value.type() == QVariant::Bool, prop + " 需要逻辑型");
        object[field] = value.toBool();
    } else if (binary.contains(prop)) {
        require(value.type() == QVariant::ByteArray, prop + " 需要字节集");
        auto data = value.toByteArray();
        if (prop == "字体") {
            require(data.isEmpty() || data.size() == 60, "字体数据长度无效");
            object["字体数据"] = wire::bin(data);
        } else if (data.isEmpty())
            object.remove(field);
        else {
            auto path = project.uniquePath("资源", object.value("名称").toString() + "_" + prop, ".bin");
            project.add("资源", path, data);
            object[field] = path;
        }
    } else {
        bool ok = false;
        auto number = value.toLongLong(&ok);
        require(ok && value.type() != QVariant::String && value.type() != QVariant::Bool &&
                    number >= std::numeric_limits<int>::min() && number <= std::numeric_limits<int>::max(),
                prop + " 需要整数型");
        require((prop != "宽度" && prop != "高度") || number >= 0, "组件尺寸不能为负数");
        object[field] = int(number);
    }
}

void Template::form(const Operation &op) {
    auto parts = op.target.split('.');
    Str prop;
    if (op.code == 6) {
        require(parts.size() == 2 || parts.size() == 3, "请指定窗口名.属性或窗口名.组件名.属性");
        prop = parts.takeLast();
    }
    bool window = op.code == 6 ? parts.size() == 1 : op.kind == Window;
    require(parts.size() == 1 || (!window && parts.size() == 2), "组件名格式错误 " + op.target);
    Str path;
    int index = -1;
    for (auto it = forms.cbegin(); it != forms.cend(); ++it) {
        if (window || parts.size() == 2) {
            if (key(it->value("名称").toString()) != key(parts.first()))
                continue;
        }
        if (window) {
            require(path.isEmpty(), "窗口名不唯一 " + op.target);
            path = it.key();
        } else {
            auto controls = it->value("组件").toArray();
            for (int i = 0; i < controls.size(); ++i) {
                if (key(controls.at(i).toObject().value("名称").toString()) != key(parts.last()))
                    continue;
                require(path.isEmpty(), "组件名不唯一，请指定窗口名 " + op.target);
                path = it.key();
                index = i;
            }
        }
    }
    require(!path.isEmpty(), "找不到模板窗口或组件 " + op.target);
    auto &win = forms[path];
    auto controls = win.value("组件").toArray();
    auto object = window ? win : controls.at(index).toObject();
    auto unit = win.value("程序集").toString();
    auto original = object.value("名称").toString();
    if (op.code == 6 || (op.code == 5 && op.property == Note)) {
        updateControl(object, op.code == 6 ? prop : Str("备注"), op.value, window);
        if (window)
            win = object;
        else {
            controls[index] = object;
            win["组件"] = controls;
        }
        return;
    }
    if (op.code == 2) {
        if (window) {
            if (!unit.isEmpty())
                source(Operation{2, Unit, 0, unit, {}, {}});
            forms.remove(path);
            removeFile(project, "窗口", path);
        } else
            prune(win, {index});
        return;
    }
    require(op.code == 0 || op.property == Name, "窗口和组件仅能修改名称或备注");
    auto name = op.value.toString();
    checkName(name);
    if (op.code == 5 && original == name)
        return;
    if (window) {
        for (auto it = forms.cbegin(); it != forms.cend(); ++it)
            require((op.code == 5 && it.key() == path) || key(it->value("名称").toString()) != key(name),
                    "窗口名称重复 " + name);
    } else {
        for (int i = 0; i < controls.size(); ++i)
            require((op.code == 5 && i == index) ||
                        key(controls.at(i).toObject()["名称"].toString()) != key(name),
                    "组件名称重复 " + name);
    }
    if (op.code == 0) {
        Hierarchy tree(controls);
        require(tree.valid, "组件包含循环或缺失父组件");
        object = detached(object, index, controls, tree);
        object["名称"] = name;
        if (!window) {
            controls.append(object);
            win["组件"] = controls;
            return;
        }
        if (!unit.isEmpty()) {
            auto copiedUnit = "窗口程序集_" + name;
            source(Operation{0, Unit, 0, unit, {}, copiedUnit});
            unit = copiedUnit;
            object["程序集"] = unit;
        }
        List copies;
        for (int i = 0; i < controls.size(); ++i)
            copies.append(detached(controls.at(i).toObject(), i, controls, tree));
        object["组件"] = copies;
        auto dest = project.uniquePath("窗口", name, ".efrm");
        project.add("窗口", dest, {});
        forms.insert(dest, object);
    } else {
        auto owner = unit.isEmpty() ? Item{} : find(Unit, unit);
        auto windowName = win.value("名称").toString();
        replaceUsages(
            Item{window ? Window : Widget, owner.start, owner.end, owner.file, windowName, original}, name);
        if (window)
            win["名称"] = name;
        else {
            object["名称"] = name;
            controls[index] = object;
            for (int i = 0; i < controls.size(); ++i) {
                auto entry = controls.at(i).toObject();
                for (auto field : {"父组件", "数据源", "数据提供者"})
                    if (key(entry.value(field).toString()) == key(original))
                        entry[field] = name;
                controls[i] = entry;
            }
            win["组件"] = controls;
        }
    }
    // Event procedures in the target unit follow the control's name. A
    // copied window has a new private unit and keeps its own event handlers.
    if (!unit.isEmpty()) {
        auto prefix = "_" + original + "_";
        for (const auto &method : items()) {
            if (method.kind != Method || method.scope != unit ||
                !method.name.startsWith(prefix, Qt::CaseInsensitive))
                continue;
            // Original application wizards can explicitly rename or delete
            // the old event after changing the owner. Let that edit win.
            if (op.code == 5 && (explicitMethods.contains(key(method.name)) ||
                                 explicitMethods.contains(key(method.qualified()))))
                continue;
            rename(method, "_" + name + "_" + method.name.mid(prefix.size()));
        }
    }
}
void Template::filterForms() {
    for (const auto &file : forms.keys()) {
        auto &window = forms[file];
        auto note = window.value("备注").toString();
        if (!keep(note)) {
            auto unit = window.value("程序集").toString();
            bool found = false;
            if (!unit.isEmpty())
                for (const auto &item : items())
                    if (item.kind == Unit && item.name == unit) {
                        found = true;
                        break;
                    }
            if (found)
                source(Operation{2, Unit, 0, unit, {}, {}});
            forms.remove(file);
            removeFile(project, "窗口", file);
            continue;
        }
        if (window.contains("备注"))
            window["备注"] = note;
        auto widgets = window.value("组件").toArray();
        QSet<int> remove;
        for (int i = 0; i < widgets.size(); ++i) {
            auto item = widgets.at(i).toObject();
            auto label = item.value("备注").toString();
            if (!keep(label))
                remove.insert(i);
            else if (item.contains("备注")) {
                item["备注"] = label;
                widgets[i] = item;
            }
        }
        window["组件"] = widgets;
        prune(window, remove);
    }
}

void Template::information(const Operation &op) {
    auto layout = project.index.value("原格式").toObject();
    auto order = layout.value("段序").toArray();
    int user = -1, system = -1;
    for (int i = 0; i < order.size(); ++i) {
        auto tag = order.at(i).toObject().value("段").toInt();
        if (tag == 1)
            user = i;
        if (tag == 2)
            system = i;
    }
    auto put = [&](int index, const Bytes &bytes) {
        auto record = order.at(index).toObject();
        record["内容"] = wire::bin(bytes);
        order[index] = record;
        layout["段序"] = order;
        project.index["原格式"] = layout;
    };
    if (op.code == 8 && op.property == 1) {
        int kind = op.value.toInt();
        require(kind == 1 || kind == 2 || (kind == 5 && !legacyOutput),
                "本向导仅生成普通窗口或控制台应用，Linux 控制台请输出 .eproj");
        project.index["程序类型"] = kind;
        if (system >= 0 && kind != 5) {
            auto data = wire::bytes(order.at(system).toObject()["内容"]);
            require(data.size() >= 28, "程序系统信息段不完整");
            data.replace(24, 4, wire::dword(kind - 1));
            put(system, data);
        }
        return;
    }
    if (op.code == 8 && op.property == 4) {
        require(op.value.type() == QVariant::ByteArray, "程序图标需要字节集");
        auto icon = op.value.toByteArray();
        if (!icon.isEmpty()) {
            wire::Reader r(icon);
            require(r.u16() == 0 && r.u16() == 1, "程序图标需要 ICO 文件");
            auto count = r.u16();
            require(count > 0 && 6 + count * 16 <= icon.size(), "图标文件目录不完整");
            for (int i = 0; i < count; ++i) {
                r.skip(8);
                auto size = r.u32(), offset = r.u32();
                require(size && offset >= 6u + 16u * count && qint64(offset) + size <= icon.size(),
                        "图标文件内容不完整");
            }
        }
        // The first blob of the program configuration is the entire ICO
        // file. Preserve the startup ID and the separate debugger argument.
        wire::Reader config(layout.contains("程序配置") ? wire::bytes(layout["程序配置"]) : Bytes(16, 0));
        auto prefix = config.take(8);
        config.blob();
        auto argument = config.blob();
        config.done();
        layout["程序配置"] = wire::bin(prefix + wire::blob(icon) + wire::blob(argument));
        project.index["原格式"] = layout;
        if (legacyOutput)
            return;
        if (icon.isEmpty())
            project.index.remove("图标");
        else {
            auto path = project.uniquePath("资源", "程序图标", ".ico");
            project.add("资源", path, icon);
            project.index["图标"] = path;
        }
        return;
    }
    auto value = op.value.toString();
    require(!value.contains(QChar::Null), "程序信息不能包含空字符");
    int field = -1;
    Bytes version;
    if (op.code == 9) {
        require(op.property >= 0 && op.property < 8, "无效作者信息字段");
        auto author = project.index.value("作者信息").toObject();
        author[op.target] = value;
        project.index["作者信息"] = author;
        field = 2 + op.property;
    } else {
        if (op.property == 0)
            field = 0;
        else if (op.property == 2)
            field = 1;
        else if (op.property == 3) {
            static const QRegularExpression numbers(R"(^([0-9]{1,9})\.([0-9]{1,9})$)");
            auto m = numbers.match(value);
            require(m.hasMatch(), "程序版本需要主版本号.次版本号");
            version = wire::dword(m.captured(1).toUInt()) + wire::dword(m.captured(2).toUInt());
        } else
            fail("无效程序信息字段");
        project.index[op.target] = value;
    }
    if (user < 0) {
        if (!legacyOutput)
            return;
        user = order.size() - 1;
        require(user >= 0, "原版工程缺少程序信息段");
        auto info = wire::string(project.index.value("名称").toString()) + Bytes(36, 0) + wire::dword(1) +
                    Bytes(44, 0);
        order.insert(user, Json{{"段", 1}, {"内容", wire::bin(info)}});
    }
    // Original user record: ten length-prefixed GB strings, four version
    // numbers, then version-specific fields which must stay byte-identical.
    wire::Reader r(wire::bytes(order.at(user).toObject()["内容"]));
    Bytes bytes;
    for (int i = 0; i < 10; ++i) {
        auto data = r.blob();
        if (i == field) {
            if (field == 1) {
                const auto separator = toGb("\r\n@备注:\r\n");
                int pos = data.indexOf(separator);
                if (pos >= 0)
                    data = data.left(pos + separator.size()) + toGb(value);
                else
                    data = toGb(value);
            } else
                data = toGb(value);
        }
        bytes += wire::blob(data);
    }
    auto old = r.take(8);
    bytes += version.isEmpty() ? old : version;
    put(user, bytes + r.take(r.left()));
}
} // namespace e::wizard
