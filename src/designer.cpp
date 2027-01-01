#include "classic.hpp"
#include "formassets.hpp"
#include "libs/advancedtabs.hpp"
#include "libs/menu_design.hpp"
#include "libs/extensions.hpp"
#include "libs/items.hpp"
#include "libs/lists.hpp"
#include "libs/window.hpp"
#include "libs/animation.hpp"
#include "libs/extra.hpp"
#include "libs/canvas.hpp"
#include "libs/picture.hpp"
#include "libs/datecontrols.hpp"
#include "libs/datasource.hpp"
#include "libs/range.hpp"

namespace e::ide {
namespace {
// Only construct extensions that support inert previews. In particular a
// designer must not follow an imported path or start audio/video playback.
const QHash<Str, QStringList> &previewExtensions() {
    static const auto supported = [] {
        QHash<Str, QStringList> result;
        for (auto name : {"iext2", "iext3", "iext6"}) {
            auto api = nativeLibrary(name);
            for (int index : api.widgetTypes) {
                auto props = api.props.value(index), types = api.propTypes.value(index);
                auto &assets = result[api.types.value(index - 1)];
                for (int i = 8; i < props.size(); ++i)
                    if (types.value(i) == "字节集")
                        assets << props.at(i);
            }
        }
        return result;
    }();
    return supported;
}
void edge(QPainter &p, QRect r, bool up = true) {
    p.setPen(up ? Qt::white : QColor("#555555"));
    p.drawLine(r.bottomLeft(), r.topLeft());
    p.drawLine(r.topLeft(), r.topRight());
    p.setPen(up ? QColor("#555555") : Qt::white);
    p.drawLine(r.topRight(), r.bottomRight());
    p.drawLine(r.bottomRight(), r.bottomLeft());
    r.adjust(1, 1, -1, -1);
    p.setPen(up ? QColor("#ccc") : QColor("#777"));
    p.drawLine(r.topRight(), r.bottomRight());
    p.drawLine(r.bottomRight(), r.bottomLeft());
}
QVector<QPoint> handles(QRect r) {
    return {r.topLeft(),     {r.center().x(), r.top()},    r.topRight(),   {r.right(), r.center().y()},
            r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
}
QVector<QRect> headings(const Json &c, QRect r, const QFontMetrics &font) {
    QVector<QRect> result;
    int x = r.left() + 2;
    for (auto item : c["页标题"].toArray()) {
        int width = qBound(34, font.horizontalAdvance(item.toString()) + 18, 512);
        result.append(QRect(x, r.top() + 1, width, 21));
        x += width;
    }
    return result;
}
QRect box(const Json &c) {
    return {qBound(-10000, c["左边"].toInt(), 10000), qBound(-10000, c["顶边"].toInt(), 10000),
            qBound(1, c["宽度"].toInt(), 16384), qBound(1, c["高度"].toInt(), 16384)};
}
void setBox(Json &j, QRect r, bool move = true) {
    if (move) {
        j["左边"] = r.left();
        j["顶边"] = r.top();
    }
    j["宽度"] = r.width();
    j["高度"] = r.height();
}
bool provider(const Str &kind) {
    return kind == "通用提供者" || kind == "数据库提供者" || kind == "外部数据提供者";
}
// The preview can display the initial shape of an in-memory provider. It
// must never instantiate a database provider or access a connection string.
QSize previewShape(const Json &form, const Json &table) {
    auto items = form["组件"].toArray();
    auto source = table["数据源"].toString();
    if (source.isEmpty())
        return {};
    Str name;
    for (auto item : items) {
        auto c = item.toObject();
        if (c["类型"] == "数据源" && c["名称"] == source) {
            name = c["数据提供者"].toString();
            break;
        }
    }
    if (!name.isEmpty())
        for (auto item : items) {
            auto c = item.toObject();
            if (c["类型"] == "通用提供者" && c["名称"] == name)
                return {qBound(0, c["初始列数"].toInt(), 128), qBound(0, c["初始行数"].toInt(), 512)};
        }
    return {};
}
} // namespace
Designer::Designer(Json f) : form(std::move(f)) {
    setObjectName("designer");
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    horizontalScrollBar()->setSingleStep(8);
    verticalScrollBar()->setSingleStep(8);
    refresh();
}
Json Designer::selected() const {
    return current < 0 ? form : form["组件"].toArray().at(current).toObject();
}
void Designer::setSelected(Json j) {
    if (current < 0)
        form = j;
    else {
        auto controls = form["组件"].toArray();
        if (current >= controls.size())
            return;
        controls[current] = j;
        form["组件"] = controls;
    }
    refresh();
}
void Designer::select(int i) {
    current = i < 0 || i >= form["组件"].toArray().size() ? -1 : i;
    selection.clear();
    if (current >= 0)
        selection.insert(current);
    if (selectionChanged)
        selectionChanged();
    viewport()->update();
}
void Designer::beginEdit() {
    before = form;
}
void Designer::endEdit() {
    if (before != form) {
        if (past.size() >= 60)
            past.removeFirst();
        past << before;
        future.clear();
        if (changed)
            changed();
        refresh();
    }
    before = {};
    if (selectionChanged)
        selectionChanged();
}
void Designer::setPropertyValue(const Str &name, const QJsonValue &value) {
    auto j = selected();
    if (name == "名称") {
        auto s = value.toString();
        require(s.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")),
                "名称必须以文字或下划线开头");
        auto a = form["组件"].toArray();
        for (int i = -1; i < a.size(); ++i)
            if (i != current) {
                auto other = i == -1 ? form : a.at(i).toObject();
                require(other["名称"].toString().compare(s, Qt::CaseInsensitive) != 0, "名称重复 " + s);
            }
    }
    if (name == "宽度" || name == "高度")
        require(value.toInt() >= 1 && value.toInt() <= 16384, "尺寸必须在 1 到 16384 之间");
    if (j.value("类型") == "通用提供者" && (name == "初始行数" || name == "初始列数")) {
        auto rows = name == "初始行数" ? value.toInt() : j.value("初始行数").toInt();
        auto columns = name == "初始列数" ? value.toInt() : j.value("初始列数").toInt();
        require(rows >= 0 && rows <= 100000 && columns >= 0 && columns <= 256 &&
                    qint64(rows) * columns <= 500000,
                "初始尺寸最多 100000 行、256 列，单元格总数不能超过 500000");
    }
    if (j.value("类型") == "超级菜单") {
        if (name == "配色方案") {
            require(value.toInt() >= 0 && value.toInt() <= 6, "超级菜单配色方案范围为 0 到 6");
            if (value.toInt()) {
                auto &colors = menu::schemes[value.toInt() - 1];
                for (int i = 0; i < menu::colors.size(); ++i)
                    j[menu::colors.at(i)] = colors[i];
            }
        } else if (menu::colors.contains(name))
            j["配色方案"] = 0;
        else if (name == "菜单条底图")
            require(value.toInt() >= -32768 && value.toInt() <= 32767, "菜单条底图超出原版编号范围");
    }
    if (j.value("类型") == "表格" && name == "缩放比")
        require(value.toInt() >= 5 && value.toInt() <= 500, "表格缩放比应在 5 到 500 之间");
    if (name == "现行子夹")
        require(value.toInt() >= 0 && value.toInt() < j["页标题"].toArray().size(), "现行子夹超出范围");
    if (name == "页标题") {
        require(!value.toArray().isEmpty() && value.toArray().size() <= 4096, "子夹数量超出范围");
        for (auto node : hierarchy.nodes)
            if (node.parent == current)
                require(node.page < value.toArray().size(), "要移除的子夹中仍有组件");
    }
    beginEdit();
    if (name == "名称" && current >= 0) {
        auto list = form["组件"].toArray();
        auto type = j["类型"].toString();
        auto link = type == "数据源" ? Str("数据源") : provider(type) ? Str("数据提供者") : Str();
        for (int i = 0; i < list.size(); ++i) {
            auto child = list.at(i).toObject();
            if (hierarchy.nodes[i].parent == current && child.contains("父组件")) {
                child["父组件"] = value;
                list[i] = child;
            }
            if (type == "菜单" && child["类型"] == "超级菜单" && child.contains("菜单项图片索引")) {
                auto rows = child["菜单项图片索引"].toArray();
                for (int n = 0; n < rows.size(); ++n) {
                    auto row = rows.at(n).toObject();
                    if (row["菜单名"] == j.value("名称")) {
                        row["菜单名"] = value;
                        rows[n] = row;
                    }
                }
                child["菜单项图片索引"] = rows;
                list[i] = child;
            }
            if (!link.isEmpty() && child.value(link) == j.value("名称")) {
                child[link] = value;
                list[i] = child;
            }
        }
        form["组件"] = list;
    }
    j[name] = value;
    if (name == "列表项目" && j["现行选中项"].toInt(-1) >= value.toArray().size())
        j["现行选中项"] = -1;
    if (name == "页标题" && j["现行子夹"].toInt() >= value.toArray().size())
        j["现行子夹"] = 0;
    setSelected(j);
    endEdit();
}
void Designer::setTool(const Str &s) {
    addType = s == "指针" ? Str{} : s;
    viewport()->setCursor(addType.isEmpty() ? Qt::ArrowCursor : Qt::CrossCursor);
}
void Designer::attach(Json &c, QRect bounds) const {
    auto point = frame().topLeft() + QPoint(3, contentTop) + bounds.topLeft();
    auto controls = form["组件"].toArray();
    for (auto it = hierarchy.order.crbegin(); it != hierarchy.order.crend(); ++it) {
        int index = *it;
        auto parent = controls.at(index).toObject();
        if (!parent.contains("页标题") && parent["类型"] != "分组框")
            continue;
        auto rect = rectFor(index);
        if (!hierarchy.nodes[index].active || !clipFor(index).contains(point))
            continue;
        if (parent["类型"] == "高级选择夹") {
            if (!previewImage(parent).page.contains(point - rect.topLeft()))
                continue;
        } else if (parent.contains("页标题") && point.y() < rect.top() + 22)
            continue;
        c["父组件"] = parent["名称"];
        if (parent.contains("页标题"))
            c["所属子夹"] = parent["现行子夹"].toInt();
        bounds.moveTopLeft(point - rect.topLeft());
        break;
    }
    setBox(c, bounds);
}
void Designer::add(const Str &type, QRect r) {
    beginEdit();
    auto a = form["组件"].toArray();
    QSet<Str> names;
    for (auto v : a)
        names.insert(v.toObject()["名称"].toString());
    int index = 1;
    while (names.contains(type + Str::number(index)))
        ++index;
    Json c{{"名称", type + Str::number(index)}, {"类型", type}, {"备注", ""}};
    if (type == "列表框" || type == "选择列表框" || type == "组合框") {
        c["列表项目"] = List{};
        c["项目数值"] = List{};
        c["现行选中项"] = -1;
        if (type == "组合框") {
            c["内容"] = "";
            c["类型值"] = 1;
        } else if (r.width() < 5 || r.height() < 5)
            r.setSize({120, 96});
    } else if (type == "树型框" || type == "超级列表框") {
        c["现行选中项"] = -1;
        if (type == "树型框")
            c["项目"] = List{};
        else {
            c["类型值"] = 3;
            c["报表列"] = List{Json{{"标题", "第一列"}, {"宽度", 100}}};
            c["表项"] = List{};
        }
        if (r.width() < 5 || r.height() < 5)
            r.setSize({192, 128});
    } else if (rt::range::supports(type)) {
        auto fields = rt::range::designDefaults(type);
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
            c[it.key()] = it.value();
        if (r.width() < 5 || r.height() < 5) {
            if (type == "纵向滚动条")
                r.setSize({18, 144});
            else
                r.setSize({144, type == "滑块条" ? 38 : 18});
        } else if (type == "滑块条" || type == "进度条")
            c["方向"] = int(r.height() > r.width());
    } else if (type == "工具条" || type == "状态条") {
        c[type == "工具条" ? "工具条按钮" : "栏目"] = List{};
        c["位置"] = 0;
        c["背景颜色"] = -16777216;
        if (type == "状态条")
            c["尺寸调节器"] = false;
        else {
            c["平面"] = true;
            c["上边线"] = true;
            c["列表方式"] = false;
            c["允许多行"] = true;
            c["起始空白"] = 0;
        }
        if (r.width() < 5 || r.height() < 5)
            r.setSize({256, type == "工具条" ? 32 : 22});
    } else if (type == "选择夹" || type == "高级选择夹") {
        c["页标题"] = List{"子夹1", "子夹2"};
        c["现行子夹"] = 0;
        if (r.width() < 5 || r.height() < 5)
            r.setSize({232, 144});
    } else if (type == "超级按钮")
        c["标题"] = type;
    else if (type == "超级编辑框" || type == "高级影像框" || type == "卷帘式菜单") {
        if (r.width() < 5 || r.height() < 5)
            r.setSize({176, 128});
    } else if (type == "IP编辑框") {
        c["地址"] = "";
        if (r.width() < 5 || r.height() < 5)
            r.setSize({156, 24});
    } else if (type == "分隔条") {
        if (r.width() < 5 && r.height() < 5)
            r.setSize({176, 6});
        c["方向"] = int(r.height() > r.width());
    } else if (type == "编辑框") {
        c["内容"] = "";
        c["边框"] = 1;
        c["文本颜色"] = 0;
        c["背景颜色"] = 0xffffff;
        c["隐藏选择"] = true;
        c["是否允许多行"] = false;
        c["密码遮盖字符"] = "*";
        c["调节器上限值"] = 100;
        for (auto k : {"最大允许长度", "滚动条", "对齐方式", "输入方式", "转换方式", "调节器方式",
                       "调节器底限值", "起始选择位置", "被选择字符数"})
            c[k] = 0;
    } else if (type == "标签") {
        c["标题"] = "标签";
        const auto &defaults = rt::labelDefaults();
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
            c[it.key()] = it.value();
    } else if (type == "透明标签") {
        c["标题"] = type;
        c["效果"] = 0;
        c["文本颜色"] = 0;
        c["横向对齐方式"] = 0;
        c["纵向对齐方式"] = 1;
        c["是否自动折行"] = false;
    } else if (type == "表格") {
        c["数据源"] = "";
        c["表格线颜色"] = 0;
        c["背景颜色"] = 0xffffff;
        c["缩放比"] = 100;
        for (auto key : {"允许选择块", "显示标尺", "显示空表格线", "允许粘贴扩展"})
            c[key] = true;
        c["禁止调整行高"] = false;
        c["禁止调整列宽"] = false;
        if (r.width() < 5 || r.height() < 5)
            r.setSize({316, 168});
    } else if (type == "数据源" || type == "外部数据库" || provider(type)) {
        c["可视"] = false;
        if (type == "数据源") {
            c["数据提供者"] = "";
            c["只读"] = false;
            c["允许添加"] = true;
            c["允许删除"] = true;
        } else if (type == "通用提供者") {
            c["初始行数"] = 0;
            c["初始列数"] = 0;
        } else if (type == "数据库提供者") {
            c["数据库文件名"] = "";
            c["字节集字段处理"] = 0;
        } else if (type == "外部数据提供者") {
            c["连接文本"] = "";
            c["查询SQL"] = "";
        }
        r.setSize({36, 36});
    } else if (type == "超级菜单") {
        c["可视"] = false;
        c["配色方案"] = 1;
        for (int i = 0; i < menu::colors.size(); ++i)
            c[menu::colors.at(i)] = menu::schemes[0][i];
        c["菜单项图片索引"] = List{};
        c["菜单条底图"] = 0;
        r.setSize({40, 40});
    } else if (type == "时钟")
        c["时钟周期"] = 1000;
    else if (type == "打印机") {
        c["可视"] = false;
        c["绘画单位"] = 1;
        c["画笔类型"] = 1;
        c["画出方式"] = 12;
        c["刷子类型"] = 1;
        c["刷子颜色"] = 0xffffff;
        c["文本背景颜色"] = -16777216;
        c["打印作业名"] = "";
        c["打印份数"] = 1;
        c["首页页号"] = 1;
        for (auto k : {"最小页号", "最大页号", "末页页号", "打印选择区"})
            c[k] = -1;
        for (auto k : {"左边空", "顶边空", "右边空", "底边空"})
            c[k] = 200;
        r.setSize({36, 36});
    } else if (type == "通用对话框") {
        c["类型值"] = 0;
        c["过滤器"] = "所有文件 (*.*)|*.*";
        r.setSize({36, 36});
    } else if (type == "目录框" || type == "文件框" || type == "驱动器框") {
        if (type == "驱动器框")
            c["类型值"] = 0;
        if (type == "文件框")
            c["通配符"] = "*.*";
        if (r.width() < 5 || r.height() < 5)
            r.setSize({168, type == "驱动器框" ? 25 : 112});
    } else
        c["标题"] = QStringList{"按钮", "选择框", "单选框", "分组框"}.contains(type) ? type : Str{};
    if (r.width() < 5 || r.height() < 5)
        r.setSize(type == "时钟" ? QSize(36, 36) : type == "画板" ? QSize(176, 120) : QSize(88, 32));
    attach(c, r);
    a.append(c);
    form["组件"] = a;
    select(a.size() - 1);
    endEdit();
    setTool({});
    if (toolDone)
        toolDone();
}
void Designer::removeSelected() {
    if (current < 0)
        return;
    beginEdit();
    auto a = form["组件"].toArray();
    QSet<qint64> removed;
    QSet<Str> removedSources, removedProviders;
    for (int i : hierarchy.order) {
        if (selection.contains(hierarchy.nodes[i].parent))
            selection.insert(i);
        auto id = qint64(a.at(i).toObject()["编号"].toDouble());
        if (id && selection.contains(i))
            removed.insert(id);
        if (selection.contains(i)) {
            auto item = a.at(i).toObject();
            if (item["类型"] == "数据源")
                removedSources.insert(item["名称"].toString());
            if (provider(item["类型"].toString()))
                removedProviders.insert(item["名称"].toString());
        }
    }
    for (int i = a.size() - 1; i >= 0; --i) {
        if (selection.contains(i)) {
            a.removeAt(i);
            continue;
        }
        auto c = a.at(i).toObject();
        if (removedSources.contains(c.value("数据源").toString())) {
            c["数据源"] = "";
            a[i] = c;
        }
        if (removedProviders.contains(c.value("数据提供者").toString())) {
            c["数据提供者"] = "";
            a[i] = c;
        }
        auto children = c["子组件编号"].toArray();
        if (children.isEmpty())
            continue;
        for (int j = children.size() - 1; j >= 0; --j)
            if (removed.contains(qint64(children.at(j).toDouble())))
                children.removeAt(j);
        c["子组件编号"] = children;
        a[i] = c;
    }
    form["组件"] = a;
    select(-1);
    endEdit();
}
void Designer::paste(Json c) {
    auto type = c["类型"].toString();
    require(!type.isEmpty(), "剪贴板中没有组件");
    auto area = box(c).translated(8, 8);
    setBox(c, area);
    auto a = form["组件"].toArray();
    QSet<Str> names;
    for (auto v : a)
        names.insert(v.toObject()["名称"].toString());
    int n = 1;
    while (names.contains(type + Str::number(n)))
        ++n;
    c["名称"] = type + Str::number(n);
    for (auto key : {"原格式", "编号", "子组件编号", "父组件编号", "父组件", "所属子夹"})
        c.remove(key);
    if (current >= 0)
        area.translate(hierarchy.nodes[current].offset);
    attach(c, area);
    beginEdit();
    a.append(c);
    form["组件"] = a;
    select(a.size() - 1);
    endEdit();
}
void Designer::undo() {
    if (past.isEmpty())
        return;
    future << form;
    form = past.takeLast();
    select(-1);
    refresh();
    if (changed)
        changed();
}
void Designer::redo() {
    if (future.isEmpty())
        return;
    past << form;
    form = future.takeLast();
    select(-1);
    refresh();
    if (changed)
        changed();
}
void Designer::align(int action) {
    if (current < 0)
        return;
    beginEdit();
    auto list = form["组件"].toArray();
    auto anchor = box(selected());
    auto area = frame().size() - QSize(6, 29);
    auto chosen = selection.values();
    if (chosen.size() > 2 && (action == 10 || action == 11))
        std::sort(chosen.begin(), chosen.end(), [&](int a, int b) {
            auto p = box(list[a].toObject()), q = box(list[b].toObject());
            return action == 10 ? p.x() < q.x() : p.y() < q.y();
        });
    for (int i : chosen) {
        auto c = list[i].toObject();
        auto r = box(c);
        switch (action) {
            case 1:
                r.moveLeft(anchor.left());
                break;
            case 2:
                r.moveRight(anchor.right());
                break;
            case 3:
                r.moveTop(anchor.top());
                break;
            case 4:
                r.moveBottom(anchor.bottom());
                break;
            case 5:
                r.moveLeft((area.width() - r.width()) / 2);
                break;
            case 6:
                r.moveTop((area.height() - r.height()) / 2);
                break;
            case 7:
                r.setWidth(anchor.width());
                break;
            case 8:
                r.setHeight(anchor.height());
                break;
            case 9:
                r.setSize(anchor.size());
                break;
            case 10:
            case 11:
                if (chosen.size() > 2) {
                    auto p = box(list[chosen.first()].toObject()), q = box(list[chosen.last()].toObject());
                    auto point =
                        p.topLeft() + (q.topLeft() - p.topLeft()) * chosen.indexOf(i) / (chosen.size() - 1);
                    if (action == 10)
                        r.moveLeft(point.x());
                    else
                        r.moveTop(point.y());
                }
                break;
            case 12:
                r.moveLeft(anchor.center().x() - r.width() / 2);
                break;
            case 13:
                r.moveTop(anchor.center().y() - r.height() / 2);
                break;
        }
        setBox(c, r);
        list[i] = c;
    }
    form["组件"] = list;
    endEdit();
}
QRect Designer::frame() const {
    auto size = box(form).size();
    return QRect(12 - horizontalScrollBar()->value(), 12 - verticalScrollBar()->value(), size.width(),
                 size.height());
}
QRect Designer::rectFor(int i) const {
    if (i < 0)
        return frame();
    auto list = form["组件"].toArray();
    if (list.at(i).toObject()["类型"] == "菜单") {
        int x = frame().left() + 4;
        for (int j = 0; j <= i; ++j) {
            auto c = list.at(j).toObject();
            if (c["类型"] != "菜单" || c["层次"].toInt() != 0 || !c["可视"].toBool(true))
                continue;
            int width = fontMetrics().horizontalAdvance(c["标题"].toString().remove('&')) + 20;
            if (i == j)
                return {x, frame().top() + 26, width, 21};
            x += width;
        }
        return {};
    }
    return box(list.at(i).toObject())
        .translated(frame().topLeft() + QPoint(3, contentTop) + hierarchy.nodes.value(i).offset);
}
QRect Designer::clipFor(int i) const {
    auto r = rectFor(i);
    if (form["组件"].toArray().at(i).toObject()["类型"] == "菜单")
        return r;
    for (int j = hierarchy.nodes[i].parent; j >= 0; j = hierarchy.nodes[j].parent) {
        auto parent = rectFor(j);
        auto c = form["组件"].toArray().at(j).toObject();
        if (c["类型"] == "高级选择夹")
            parent = previewImage(c).page.translated(parent.topLeft());
        else if (c.contains("页标题"))
            parent.adjust(2, 22, -2, -2);
        r = r.intersected(parent);
    }
    return r.intersected(frame().adjusted(3, contentTop, -3, -3));
}
int Designer::hit(QPoint p) const {
    for (auto it = hierarchy.order.crbegin(); it != hierarchy.order.crend(); ++it)
        if (hierarchy.nodes[*it].active && clipFor(*it).contains(p))
            return *it;
    return -1;
}
int Designer::handleAt(QPoint p) const {
    if (current >= 0 && selected()["类型"] == "菜单")
        return -1;
    auto points = handles(rectFor(current).adjusted(-4, -4, 4, 4));
    for (int i = 0; i < points.size(); ++i)
        if ((points[i] - p).manhattanLength() <= 6)
            return i;
    return -1;
}
void Designer::refresh() {
    hierarchy = Hierarchy(form["组件"].toArray());
    contentTop = 26;
    for (auto item : form["组件"].toArray()) {
        auto c = item.toObject();
        if (c["类型"] == "菜单" && !c["层次"].toInt() && c["可视"].toBool(true)) {
            contentTop = 47;
            break;
        }
    }
    horizontalScrollBar()->setPageStep(viewport()->width());
    verticalScrollBar()->setPageStep(viewport()->height());
    auto size = box(form).size() + QSize(32, 32);
    horizontalScrollBar()->setRange(0, qMax(0, size.width() - viewport()->width()));
    verticalScrollBar()->setRange(0, qMax(0, size.height() - viewport()->height()));
    viewport()->update();
}
void Designer::resizeEvent(QResizeEvent *e) {
    QAbstractScrollArea::resizeEvent(e);
    refresh();
}
void Designer::drawHandles(QPainter &p, const QRect &rect) const {
    auto points = handles(rect.adjusted(-4, -4, 4, 4));
    p.setPen(Qt::white);
    for (int i = 0; i < 8; ++i) {
        p.setBrush((current < 0 && (i < 3 || i > 5)) ? QColor("#888888") : QColor("#000080"));
        p.drawRect(QRect(points[i] - QPoint(3, 3), QSize(6, 6)));
    }
}
QWidget *Designer::previewControl(Json c, QWidget *parent) const {
    auto kind = c["类型"].toString(), title = c["标题"].toString();
    auto extension = previewExtensions().constFind(kind);
    if (extension != previewExtensions().cend()) {
        try {
            restoreControlAttributes(c, [&](const Str &ref) { return resource ? resource(ref) : Bytes{}; });
        } catch (const Error &) {
            return nullptr;
        }
        if (kind == "高级影像框") {
            c["播放"] = 1;
            c["影像文件名"] = "";
        }
        if (resource)
            for (const auto &field : *extension) {
                auto path = c.value(field).toString();
                if (!path.isEmpty())
                    c[field] = Str::fromLatin1(resource(path).toBase64());
            }
    } else if (resource)
        for (auto field :
             {"图片", "底图", "正常图片", "点燃图片", "按下图片", "禁止图片", "背景图片", "图片组",
              "热点图片组", "禁止图片组", "检查框图片组", "表头图片组", "状态图片组"}) {
            auto path = c.value(field).toString();
            if (!path.isEmpty())
                c[field] = Str::fromLatin1(resource(path).toBase64());
        }
    QWidget *w = nullptr;
    if (kind == "表格") {
        auto size = previewShape(form, c);
        auto name = "#表格预览_" + c["名称"].toString();
        c["数据源"] = name;
        w = rt::makeExtension(kind, c, parent);
        auto source = rt::makeDataSource("数据源", {}, w);
        source->setObjectName(name);
        if (!size.isEmpty())
            rt::dataSourceCommand(source, 501, {size.height(), size.width()});
        rt::dataSourceCommand(w, 528, {});
    } else if (kind == "按钮")
        w = new QPushButton(title, parent);
    else if (kind == "选择框")
        w = new QCheckBox(title, parent);
    else if (kind == "单选框")
        w = new QRadioButton(title, parent);
    else if (kind == "分组框")
        w = new QGroupBox(title, parent);
    else if (rt::range::supports(kind))
        w = rt::range::make(kind, c, parent);
    else if (kind == "画板")
        w = new rt::Canvas(c, parent);
    else if (kind == "选择夹") {
        auto tabs = new QTabWidget(parent);
        for (auto label : c["页标题"].toArray())
            tabs->addTab(new QWidget, label.toString());
        tabs->setCurrentIndex(c["现行子夹"].toInt());
        w = tabs;
    }
    if (!w && extension != previewExtensions().cend()) {
        w = rt::makeExtension(kind, c, parent);
        if (w)
            w->setProperty("_ecc_preview", true);
    }
    if (!w)
        w = rt::makeItems(kind, c, parent);
    if (!w)
        w = rt::makeListControl(kind, c, parent);
    if (!w)
        w = rt::makePicture(kind, c, parent, true);
    if (!w)
        w = rt::makeAnimation(kind, c, parent, true);
    if (kind == "状态条")
        c["_ecc_resizable"] = bool(form["边框"].toInt(2) & 1);
    if (!w)
        w = rt::makeExtraControl(kind, c, parent);
    if (!w)
        w = rt::makeDateControl(kind, c, parent);
    if (!w)
        return nullptr;
    if (c.contains("字体数据"))
        w->setFont(rt::logFont(Bytes::fromHex(c["字体数据"].toString().toLatin1()), w->font()));
    if (auto b = qobject_cast<QAbstractButton *>(w)) {
        b->setChecked(c["选中"].toBool());
        if (c.contains("图片"))
            rt::setPictureData(w, "图片", Bytes::fromBase64(c["图片"].toString().toLatin1()));
    }
    w->setObjectName(c["名称"].toString());
    w->setEnabled(!c["禁止"].toBool());
    return w;
}
void Designer::preview() {
    QDialog dialog(this);
    dialog.setObjectName("windowPreview");
    dialog.setWindowTitle(form["标题"].toString());
    // A child window in a regular dialog keeps Escape and the close button
    // available even for borderless, disabled or always-on-top designs.
    rt::Window shell(form);
    shell.setParent(&dialog, Qt::Widget);
    auto layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(&shell);
    auto items = form["组件"].toArray();
    int maxDepth = 0;
    for (auto item : items)
        if (item.toObject()["类型"] == "菜单") {
            auto depth = item.toObject()["层次"].toInt();
            require(depth >= 0 && depth <= maxDepth && depth <= 256, "菜单层次无效");
            maxDepth = depth + 1;
        }
    shell.menus(items);
    QVector<QWidget *> controls(items.size());
    for (auto i : hierarchy.order) {
        auto c = items.at(i).toObject();
        auto kind = c["类型"].toString();
        if (!c["可视"].toBool(true) || kind == "菜单" || kind == "动画物体")
            continue;
        auto node = hierarchy.nodes[i];
        auto parent = node.parent >= 0 ? controls[node.parent] : shell.client();
        auto bounds = box(c);
        if (auto tabs = qobject_cast<QTabWidget *>(parent)) {
            parent = tabs->widget(node.page);
            if (parent && items[node.parent].toObject()["类型"] == "高级选择夹")
                bounds.translate(-parent->mapTo(tabs, QPoint()));
            else
                bounds.translate(-2, -tabs->tabBar()->sizeHint().height());
        }
        if (parent && (controls[i] = previewControl(c, parent)))
            controls[i]->setGeometry(bounds);
    }
    dialog.resize(box(form).width(), qMax(1, box(form).height() - 26));
    dialog.exec();
}
Designer::Preview Designer::previewImage(Json settings) const {
    auto size = box(settings).size();
    Preview result;
    result.page = QRect(QPoint(), size).adjusted(2, 22, -2, -2);
    if (size.width() > 2048 || size.height() > 2048)
        return result;
    for (auto field : {"左边", "顶边", "备注"})
        settings.remove(field);
    if (settings["类型"] == "表格") {
        auto shape = previewShape(form, settings);
        settings["预览行数"] = shape.height();
        settings["预览列数"] = shape.width();
    }
    if (!previewExtensions().contains(settings["类型"].toString()))
        settings.remove("原格式");
    auto key = Str::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Compact));
    if (auto cached = previews.object(key))
        return *cached;
    QWidget parent;
    parent.setFont(font());
    parent.resize(size);
    auto w = previewControl(settings, &parent);
    if (!w)
        return result;
    w->resize(size);
    w->ensurePolished();
    if (auto tree = qobject_cast<QTreeWidget *>(w)) {
        tree->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tree->doItemsLayout();
    }
    result.picture = QPixmap(size);
    if (settings["类型"] == "透明标签") {
        result.picture.fill(Qt::transparent);
        w->render(&result.picture, {}, QRegion(), QWidget::DrawChildren);
    } else {
        result.picture.fill(QColor("#efefef"));
        w->render(&result.picture);
    }
    rt::advancedTabsGeometry(w, result.page, result.headers);
    auto cost = 1 + (qint64(size.width()) * size.height() * 4 + qint64(key.size()) * 2 +
                     result.headers.size() * int(sizeof(QRect))) /
                        1024;
    if (cost <= previews.maxCost())
        previews.insert(key, new Preview(result), int(cost));
    return result;
}
void Designer::drawControl(QPainter &p, const Json &c, const QRect &r) const {
    auto kind = c["类型"].toString(), text = c["标题"].toString();
    p.save();
    p.setClipRect(r, Qt::IntersectClip);
    p.setPen(Qt::black);
    if (kind != "透明标签")
        p.fillRect(r, QColor("#efefef"));
    static const auto native =
        Str("编辑框 标签 图片框 图形按钮 超级链接框 画板 动画物体 动画框 树型框 超级列表框 状态条 工具条 外形框 分隔条 超级编辑框 超级按钮 IP编辑框 透明标签 月历 日期框 农历月历 农历日期框")
            .split(' ');
    if ((kind == "表格" || rt::range::supports(kind) || native.contains(kind) ||
         previewExtensions().contains(kind)) &&
        r.width() <= 2048 && r.height() <= 2048) {
        p.drawPixmap(r.topLeft(), previewImage(c).picture);
    } else if (kind == "按钮" || kind == "图形按钮") {
        edge(p, r);
        p.setPen(Qt::black);
        p.drawText(r, Qt::AlignCenter | Qt::TextShowMnemonic, text);
    } else if (kind == "编辑框" || kind == "列表框" || kind == "选择列表框" || kind == "组合框" ||
               kind == "画板") {
        p.fillRect(r, Qt::white);
        edge(p, r, false);
        auto items = c["列表项目"].toArray();
        int current = c["现行选中项"].toInt(-1);
        if (kind == "列表框" || kind == "选择列表框") {
            int h = qMax(16, p.fontMetrics().height() + 2);
            for (int i = 0; i < items.size() && i * h < r.height() - 4; ++i) {
                QRect row(r.left() + 3, r.top() + 2 + i * h, r.width() - 6, h);
                if (i == current)
                    p.fillRect(row, QColor("#000080"));
                p.setPen(i == current ? Qt::white : Qt::black);
                if (kind == "选择列表框") {
                    p.drawRect(row.left() + 1, row.center().y() - 5, 10, 10);
                    row.setLeft(row.left() + 15);
                }
                p.drawText(row.adjusted(2, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft,
                           items.at(i).toString());
            }
        } else {
            auto value = c["内容"].toString();
            if (value.isEmpty() && kind == "组合框")
                value = items.at(current).toString();
            p.setPen(Qt::black);
            p.drawText(r.adjusted(4, 3, -4, -3), Qt::AlignTop, value);
        }
        if (kind == "组合框") {
            auto b = QRect(r.right() - 16, r.top() + 2, 15, qMin(r.height() - 4, 19));
            p.fillRect(b, QColor("#eee"));
            edge(p, b);
            p.setPen(Qt::black);
            p.drawText(b, Qt::AlignCenter, "▼");
        }
    } else if (kind == "标签")
        p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, text);
    else if (kind == "分组框") {
        p.setPen(QColor("#999"));
        p.drawRect(r.adjusted(1, 8, -1, -1));
        p.setPen(Qt::black);
        p.setBackgroundMode(Qt::OpaqueMode);
        p.setBackground(QColor("#efefef"));
        p.drawText(r.adjusted(10, 0, -1, -1), Qt::AlignTop, " " + text + " ");
    } else if (kind == "选择框" || kind == "单选框") {
        QStyleOptionButton o;
        o.rect = QRect(r.left(), r.center().y() - 7, 14, 14);
        o.state = QStyle::State_Enabled | (c["选中"].toBool() ? QStyle::State_On : QStyle::State_Off);
        style()->drawPrimitive(
            kind == "选择框" ? QStyle::PE_IndicatorCheckBox : QStyle::PE_IndicatorRadioButton, &o, &p);
        p.drawText(r.adjusted(18, 0, -1, 0), Qt::AlignVCenter, text);
    } else if (kind == "选择夹" || kind == "高级选择夹") {
        auto body = r.adjusted(0, 21, 0, 0);
        edge(p, body);
        auto titles = c["页标题"].toArray();
        auto tabs = headings(c, r, p.fontMetrics());
        for (int i = 0; i < tabs.size(); ++i) {
            auto tab = tabs.at(i);
            bool active = i == c["现行子夹"].toInt();
            if (!active)
                tab.adjust(0, 2, 0, -1);
            p.fillRect(tab, active ? QColor("#efefef") : QColor("#ddd"));
            edge(p, tab);
            if (active)
                p.fillRect(tab.adjusted(2, tab.height() - 2, -2, 1), QColor("#efefef"));
            p.setPen(Qt::black);
            p.drawText(tab, Qt::AlignCenter, titles.at(i).toString());
        }
    } else {
        edge(p, r);
        art().widget(kind).paint(&p, r.adjusted(3, 3, -3, -3), Qt::AlignCenter);
    }
    p.restore();
}
void Designer::paintEvent(QPaintEvent *) {
    QPainter p(viewport());
    p.fillRect(viewport()->rect(), QColor("#a0a0a0"));
    auto f = frame();
    p.fillRect(f, QColor("#efefef"));
    p.setPen(QColor("#004570"));
    p.drawRect(f.adjusted(0, 0, -1, -1));
    p.setPen(QColor("#99bbdd"));
    p.drawRect(f.adjusted(1, 1, -2, -2));
    auto title = f.adjusted(2, 2, -2, 0);
    title.setHeight(24);
    QLinearGradient grad(title.topLeft(), title.bottomLeft());
    grad.setColorAt(0, QColor("#99b6d1"));
    grad.setColorAt(1, QColor("#dbeaf7"));
    p.fillRect(title, grad);
    p.setPen(Qt::black);
    p.drawText(title.adjusted(6, 0, -104, 0), Qt::AlignVCenter, form["标题"].toString());
    for (int n = 0; n < 3; ++n) {
        auto r = QRect(title.right() - 33 - 34 * n, title.top() + 3, 31, 16);
        p.setPen(QColor("#576778"));
        p.setBrush(n ? QColor("#c2d7ef") : QColor("#bb4934"));
        p.drawRoundedRect(r, 2, 2);
        p.setPen(n ? QColor("#20364d") : Qt::white);
        p.drawText(r, Qt::AlignCenter, n == 0 ? "✕" : n == 1 ? "□" : "▁");
    }
    auto area = f.adjusted(3, contentTop, -3, -3);
    if (contentTop != 26) {
        auto items = form["组件"].toArray();
        for (int i = 0; i < items.size(); ++i) {
            auto menu = items[i].toObject();
            if (menu["类型"] != "菜单")
                continue;
            auto rect = rectFor(i);
            if (rect.isEmpty())
                continue;
            if (i == current)
                p.fillRect(rect, QColor("#000080"));
            p.setPen(i == current ? Qt::white : menu["禁止"].toBool() ? Qt::gray : Qt::black);
            p.drawText(rect, Qt::AlignCenter | Qt::TextShowMnemonic, menu["标题"].toString());
        }
        p.setPen(QColor("#808080"));
        p.drawLine(area.topLeft(), area.topRight());
    }
    p.save();
    p.setClipRect(area);
    auto visible = area.intersected(viewport()->rect());
    p.setPen(QColor("#505050"));
    for (int x = area.left() + ((visible.left() - area.left()) / 8) * 8; x <= visible.right(); x += 8)
        for (int y = area.top() + ((visible.top() - area.top()) / 8) * 8; y <= visible.bottom(); y += 8)
            p.drawPoint(x, y);
    auto a = form["组件"].toArray();
    for (auto i : hierarchy.order) {
        if (!hierarchy.nodes[i].active || a.at(i).toObject()["类型"] == "菜单")
            continue;
        auto clip = clipFor(i);
        if (!visible.intersects(clip))
            continue;
        p.save();
        p.setClipRect(clip, Qt::IntersectClip);
        drawControl(p, a.at(i).toObject(), rectFor(i));
        p.restore();
    }
    p.restore();
    if (selection.isEmpty())
        drawHandles(p, frame());
    else
        for (int i : selection)
            if (hierarchy.nodes.value(i).active && a.at(i).toObject()["类型"] != "菜单")
                drawHandles(p, rectFor(i));
    if (dragging == 10) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::black, 1, Qt::DashLine));
        p.drawRect(geometry);
    }
}
void Designer::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton)
        return;
    setFocus();
    start = e->pos();
    if (contentTop != 26 && start.y() >= frame().top() + 26 && start.y() < frame().top() + contentTop &&
        frame().contains(start)) {
        select(hit(start));
        if (current >= 0) {
            QMenu menu;
            auto entries = form["组件"].toArray();
            for (int i = current + 1; i < entries.size(); ++i) {
                auto c = entries[i].toObject();
                if (c["类型"] != "菜单")
                    continue;
                int level = c["层次"].toInt();
                if (level == 0)
                    break;
                auto text = c["标题"].toString();
                auto action = menu.addAction(Str(qBound(0, level - 1, 24) * 3, ' ') +
                                             (text == "-" ? "────────" : text));
                action->setCheckable(c["选中"].toBool());
                action->setChecked(c["选中"].toBool());
                connect(action, &QAction::triggered, this, [this, i] { select(i); });
            }
            menu.addSeparator();
            menu.addAction("菜单编辑器...", this, [this] { editCollection("菜单"); });
            menu.exec(viewport()->mapToGlobal(rectFor(current).bottomLeft()));
        }
        return;
    }
    if (!addType.isEmpty()) {
        dragging = 10;
        geometry = QRect(start, start);
        return;
    }
    dragging = handleAt(start);
    if (current < 0 && (dragging < 3 || dragging > 5))
        dragging = -1;
    if (dragging < 0) {
        auto i = hit(start);
        if (i >= 0 && e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) {
            if (selection.contains(i))
                selection.remove(i);
            else
                selection.insert(i);
            current = selection.contains(i) ? i : selection.isEmpty() ? -1 : *selection.begin();
            viewport()->update();
            if (selectionChanged)
                selectionChanged();
            return;
        }
        select(i);
        if (i < 0 || selected()["类型"] == "菜单")
            return;
        if (selected().contains("页标题")) {
            QVector<QRect> tabs;
            auto control = selected();
            if (control["类型"] == "高级选择夹" && rectFor(i).width() <= 2048 &&
                rectFor(i).height() <= 2048) {
                tabs = previewImage(control).headers;
                for (auto &rect : tabs)
                    if (!rect.isEmpty())
                        rect.translate(rectFor(i).topLeft());
            } else
                tabs = headings(control, rectFor(i), fontMetrics());
            int pages = qMin(tabs.size(), control["页标题"].toArray().size());
            for (int page = 0; page < pages; ++page)
                if (tabs[page].contains(start)) {
                    setPropertyValue("现行子夹", page);
                    return;
                }
        }
        dragging = 8;
    }
    beginEdit();
    geometry = box(selected());
}
void Designer::mouseMoveEvent(QMouseEvent *e) {
    auto delta = e->pos() - start;
    if (dragging == 10) {
        geometry = QRect(start, e->pos()).normalized();
        viewport()->update();
        return;
    }
    if (dragging == -1) {
        auto n = handleAt(e->pos());
        static const Qt::CursorShape cursors[]{Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor,
                                               Qt::SizeHorCursor};
        viewport()->setCursor(!addType.isEmpty()   ? Qt::CrossCursor
                              : n >= 0             ? cursors[n % 4]
                              : hit(e->pos()) >= 0 ? Qt::SizeAllCursor
                                                   : Qt::ArrowCursor);
        return;
    }
    auto r = geometry;
    if (!(e->modifiers() & Qt::AltModifier))
        delta = QPoint(qRound(delta.x() / 8.) * 8, qRound(delta.y() / 8.) * 8);
    int n = dragging;
    if (n == 8)
        r.translate(delta);
    else {
        if (n == 0 || n == 6 || n == 7)
            r.setLeft(r.left() + delta.x());
        if (n == 0 || n == 1 || n == 2)
            r.setTop(r.top() + delta.y());
        if (n >= 2 && n <= 4)
            r.setRight(r.right() + delta.x());
        if (n >= 4 && n <= 6)
            r.setBottom(r.bottom() + delta.y());
        if (r.width() < (current < 0 ? 120 : 4) || r.height() < (current < 0 ? 44 : 4))
            return;
    }
    Json c = selected();
    setBox(c, r, current >= 0);
    setSelected(c);
}
void Designer::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton)
        return;
    if (dragging == 10) {
        auto r = geometry.translated(-frame().topLeft() - QPoint(3, contentTop));
        if (r.left() >= 0 && r.top() >= 0)
            add(addType, r);
    } else if (dragging >= 0)
        endEdit();
    dragging = -1;
    viewport()->update();
}
void Designer::mouseDoubleClickEvent(QMouseEvent *e) {
    dragging = -1;
    select(hit(e->pos()));
    auto c = selected();
    auto kind = c["类型"].toString();
    if (editEvent)
        editEvent(Library::primaryEvent(current < 0 ? "窗口" : kind));
}
void Designer::raiseSelection() {
    if (current < 0 || selected()["类型"] == "菜单")
        return;
    auto list = form["组件"].toArray();
    auto original = list;
    auto node = hierarchy.nodes[current];
    QVector<int> siblings;
    for (int i = 0; i < list.size(); ++i) {
        auto other = hierarchy.nodes[i];
        if (node.parent == other.parent && node.page == other.page &&
            list.at(i).toObject()["类型"] != "菜单")
            siblings << i;
    }
    // The first sibling is painted last. Keep menu order and other pages intact.
    auto order = siblings;
    std::stable_partition(order.begin(), order.end(), [&](int i) { return selection.contains(i); });
    beginEdit();
    for (int i = 0; i < order.size(); ++i)
        list[siblings[i]] = original.at(order[i]);
    form["组件"] = list;
    current = siblings[order.indexOf(current)];
    auto chosen = selection;
    for (int i : order)
        selection.remove(i);
    for (int i = 0; i < order.size(); ++i)
        if (chosen.contains(order[i]))
            selection.insert(siblings[i]);
    endEdit();
}
void Designer::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Escape) {
        setTool({});
        select(-1);
        if (toolDone)
            toolDone();
        return;
    }
    if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) {
        removeSelected();
        return;
    }
    bool resize = e->modifiers() & Qt::ShiftModifier;
    if ((current < 0 && !resize) || selected()["类型"] == "菜单") {
        QAbstractScrollArea::keyPressEvent(e);
        return;
    }
    auto n = e->modifiers() & Qt::ControlModifier ? 8 : 1;
    QPoint delta;
    if (e->key() == Qt::Key_Left)
        delta.setX(-n);
    else if (e->key() == Qt::Key_Right)
        delta.setX(n);
    else if (e->key() == Qt::Key_Up)
        delta.setY(-n);
    else if (e->key() == Qt::Key_Down)
        delta.setY(n);
    else {
        QAbstractScrollArea::keyPressEvent(e);
        return;
    }
    beginEdit();
    auto adjust = [&](Json &j) {
        auto r = box(j);
        if (resize) {
            r.setWidth(qBound(1, r.width() + delta.x(), 16384));
            r.setHeight(qBound(1, r.height() + delta.y(), 16384));
        } else
            r.translate(delta);
        setBox(j, r, !resize);
    };
    if (current < 0)
        adjust(form);
    else {
        auto list = form["组件"].toArray();
        for (int i : selection) {
            auto j = list.at(i).toObject();
            if (j["类型"] != "菜单") {
                adjust(j);
                list[i] = j;
            }
        }
        form["组件"] = list;
    }
    endEdit();
}
} // namespace e::ide
