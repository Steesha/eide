#include "office.hpp"
#include <cmath>

namespace e::office {
namespace {
const QString deck = "ppt/presentation.xml";
const QString presentationMime = officeMime + "presentationml.";
const Attrs namespaces{{"xmlns:p", slideNs}, {"xmlns:a", drawNs}, {"xmlns:r", relNs}};
const QStringList layouts{"",
                          "title",
                          "tx",
                          "twoColTx",
                          "tbl",
                          "txAndChart",
                          "chartAndTx",
                          "dgm",
                          "chart",
                          "txAndClipArt",
                          "clipArtAndTx",
                          "titleOnly",
                          "blank",
                          "txAndObj",
                          "objAndTx",
                          "objOnly",
                          "obj",
                          "txAndMedia",
                          "mediaAndTx",
                          "objOverTx",
                          "txOverObj",
                          "txAndTwoObj",
                          "twoObjAndTx",
                          "twoObjOverTx",
                          "fourObj",
                          "vertTx",
                          "clipArtAndVertTx",
                          "vertTitleAndTx",
                          "vertTitleAndTxOverChart"};
const QStringList patterns{"pct5",     "pct10",    "pct20",     "pct25",   "pct30",  "pct40",    "pct50",
                           "pct60",    "pct70",    "pct75",     "pct80",   "pct90",  "dkDnDiag", "dkUpDiag",
                           "ltDnDiag", "ltUpDiag", "smCheck",   "lgCheck", "smGrid", "lgGrid",   "dnDiag",
                           "upDiag",   "cross",    "diagCross", "horz",    "vert",   "dashHorz", "dashVert",
                           "zigZag",   "wave",     "horzBrick", "weave",   "plaid",  "sphere"};
const QStringList alignment{"", "l", "ctr", "r", "just", "dist", "thaiDist", "justLow"};
const QMap<int, QString> geometries{
    {1, "rect"},         {2, "parallelogram"}, {3, "trapezoid"},  {4, "diamond"},
    {5, "roundRect"},    {6, "octagon"},       {7, "triangle"},   {8, "rtTriangle"},
    {9, "ellipse"},      {10, "hexagon"},      {11, "cross"},     {12, "pentagon"},
    {13, "can"},         {14, "cube"},         {15, "bevel"},     {16, "foldedCorner"},
    {17, "smileyFace"},  {19, "donut"},        {21, "heart"},     {33, "rightArrow"},
    {34, "leftArrow"},   {35, "upArrow"},      {36, "downArrow"}, {37, "leftRightArrow"},
    {38, "upDownArrow"}, {92, "star4"},        {93, "star5"},     {94, "star8"},
    {95, "star16"},      {96, "star24"},       {97, "star32"}};

Element solid(Element parent, const QString &rgb) {
    return append(append(parent, "a:solidFill"), "a:srgbClr", {{"val", rgb}});
}
void blip(Element fill, const QString &id) {
    append(fill, "a:blip", {{"r:embed", id}});
    append(append(fill, "a:stretch"), "a:fillRect");
}
void baseShapeTree(Element root) {
    auto tree = append(append(root, "p:cSld"), "p:spTree");
    auto nv = append(tree, "p:nvGrpSpPr");
    append(nv, "p:cNvPr", {{"id", "1"}, {"name", ""}});
    append(nv, "p:cNvGrpSpPr");
    append(nv, "p:nvPr");
    append(tree, "p:grpSpPr");
}
void masterColorMapping(Element root) {
    append(append(root, "p:clrMapOvr"), "a:masterClrMapping");
}
Document theme() {
    auto doc = xml("a:theme", {{"xmlns:a", drawNs}, {"name", "易语言"}});
    auto elements = append(doc.documentElement(), "a:themeElements");
    auto colors = append(elements, "a:clrScheme", {{"name", "易语言"}});
    const QStringList values{"000000", "FFFFFF", "17365D", "F0F0F0", "4472C4", "ED7D31",
                             "A5A5A5", "FFC000", "5B9BD5", "70AD47", "0563C1", "954F72"};
    int index = 0;
    for (auto key : {"dk1", "lt1", "dk2", "lt2", "accent1", "accent2", "accent3", "accent4", "accent5",
                     "accent6", "hlink", "folHlink"})
        append(append(colors, QString("a:") + key), "a:srgbClr", {{"val", values.at(index++)}});
    auto fonts = append(elements, "a:fontScheme", {{"name", "易语言"}});
    for (auto group : {"a:majorFont", "a:minorFont"}) {
        auto font = append(fonts, group);
        append(font, "a:latin", {{"typeface", "Calibri"}});
        append(font, "a:ea", {{"typeface", "宋体"}});
        append(font, "a:cs", {{"typeface", "Arial"}});
    }
    auto styles = append(elements, "a:fmtScheme", {{"name", "易语言"}});
    auto fills = append(styles, "a:fillStyleLst"), lines = append(styles, "a:lnStyleLst");
    auto effects = append(styles, "a:effectStyleLst"), backs = append(styles, "a:bgFillStyleLst");
    for (int i = 1; i <= 3; ++i) {
        for (auto parent : {fills, append(lines, "a:ln", {{"w", emu(i)}}), backs})
            append(append(parent, "a:solidFill"), "a:schemeClr", {{"val", "phClr"}});
        append(append(effects, "a:effectStyle"), "a:effectLst");
    }
    return doc;
}
struct Slide {
    QString part;
    Element id, root;
    Element common() const { return child(root, "cSld"); }
    Element tree() const { return child(common(), "spTree"); }
    Elements shapes() const {
        Elements items;
        for (auto element : children(tree())) {
            auto name = localName(element);
            if (name == "pic" || name == "sp" || name == "graphicFrame" || name == "cxnSp" ||
                name == "grpSp")
                items.append(element);
        }
        return items;
    }
    bool hidden() const { return root.attribute("show") == "0" || root.attribute("show") == "false"; }
};
class Slides final : public Node {
    Package package;
    QVector<Slide> pages;
    QString readOnlySource;
    int active = -1, selected = -1;
    Element root() const { return package.root(deck); }
    Element size() const { return child(root(), "sldSz"); }
    Slide current() const { return pages.value(active); }
    Element shape() const { return current().shapes().value(selected); }
    QString layout(int index);
    bool changeLayout(Slide page, int index);
    bool insert(int index, int style);
    bool remove(int index);
    bool open(const QVariantList &args);
    bool save(const QVariantList &args);
    bool addShape(int op, const QVariantList &args);
    bool fill(int op, const QVariantList &args);

public:
    Slides() : Node(Kind::Slides) {
        props["字体名"] = "Calibri";
        props["远东字体名"] = "宋体";
        props["字体大小"] = 18;
        props["对齐方式"] = 1;
    }
    bool initialize(bool add) override;
    void clear() override {
        package = {};
        pages.clear();
        readOnlySource.clear();
        active = -1;
        selected = -1;
    }
    int pageCount() const override { return pages.size(); }
    int pageIndex() const override { return active; }
    bool hidden(int i) const { return pages.value(i).hidden(); }
    bool go(int index) override {
        if (index < 0 || index >= pages.size())
            return false;
        active = index;
        selected = -1;
        changed();
        return true;
    }
    QSizeF dimensions() const {
        return {qBound(72., points(size().attribute("cx", "9144000")), 4032.),
                qBound(72., points(size().attribute("cy", "6858000")), 4032.)};
    }
    void draw(QPainter &p, const QRectF &rect, int index) const override;
    bool execute(int op, const QVariantList &args) override;
    QVariant get(const QString &key) const override;
    bool set(const QString &key, const QVariant &value) override;
};
bool Slides::initialize(bool add) {
    clear();
    if (!add)
        return true;
    auto doc = xml("p:presentation", namespaces);
    package.init(deck, doc, presentationMime + "presentation.main+xml");
    auto master = xml("p:sldMaster", namespaces);
    const QString masterName = "ppt/slideMasters/slideMaster1.xml", themeName = "ppt/theme/theme1.xml";
    auto base = master.documentElement();
    baseShapeTree(base);
    Attrs map{{"bg1", "lt1"}, {"bg2", "lt2"}, {"tx1", "dk1"}, {"tx2", "dk2"}};
    for (auto name :
         {"accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"})
        map[name] = name;
    append(base, "p:clrMap", map);
    append(base, "p:sldLayoutIdLst");
    package.put(masterName, master, presentationMime + "slideMaster+xml");
    package.put(themeName, theme(), officeMime + "theme+xml");
    package.link(masterName, "theme", themeName);
    append(append(root(), "p:sldMasterIdLst"), "p:sldMasterId",
           {{"id", "2147483648"}, {"r:id", package.link(deck, "slideMaster", masterName)}});
    append(root(), "p:sldIdLst");
    append(root(), "p:sldSz", {{"cx", emu(720)}, {"cy", emu(540)}, {"type", "screen4x3"}});
    append(root(), "p:notesSz", {{"cx", emu(540)}, {"cy", emu(720)}});
    if (layout(12).isEmpty())
        return false;
    fire("新文稿");
    return true;
}
QString Slides::layout(int index) {
    if (index < 1 || index >= layouts.size())
        return {};
    auto master = package.byType(deck, "slideMaster");
    if (master.isEmpty() || package.root(master).isNull())
        return {};
    auto list = ensure(package.root(master), "p:sldLayoutIdLst");
    QSet<quint32> ids;
    for (auto entry : children(list, "sldLayoutId")) {
        auto part = package.target(master, entry.attribute("r:id"));
        if (package.root(part).attribute("type") == layouts.at(index))
            return part;
        ids.insert(entry.attribute("id").toUInt());
    }
    auto name = package.unused("ppt/slideLayouts/slideLayout%1.xml");
    if (name.isEmpty())
        return {};
    auto doc = xml("p:sldLayout", namespaces);
    auto r = doc.documentElement();
    r.setAttribute("type", layouts.at(index));
    r.setAttribute("preserve", 1);
    baseShapeTree(r);
    masterColorMapping(r);
    package.put(name, doc, presentationMime + "slideLayout+xml");
    quint32 id = 2147483649u;
    while (ids.contains(id))
        ++id;
    append(list, "p:sldLayoutId",
           {{"id", QString::number(id)}, {"r:id", package.link(master, "slideLayout", name)}});
    package.link(name, "slideMaster", master);
    return name;
}
bool Slides::changeLayout(Slide page, int index) {
    auto name = layout(index);
    if (name.isEmpty())
        return false;
    auto prev = package.byType(page.part, "slideLayout");
    if (prev == name)
        return true;
    if (!prev.isEmpty())
        package.unlink(page.part, package.link(page.part, "slideLayout", prev));
    package.link(page.part, "slideLayout", name);
    return true;
}
bool Slides::insert(int ordinal, int style) {
    int index = ordinal == -1 ? pages.size() : ordinal > 0 ? ordinal - 1 : -1;
    if (index < 0 || index > pages.size() || pages.size() >= maxPages)
        return failed("幻灯片索引无效或页数超限");
    auto layoutName = layout(style);
    if (layoutName.isEmpty())
        return failed("无效的幻灯片版式");
    auto name = package.unused("ppt/slides/slide%1.xml");
    if (name.isEmpty())
        return false;
    auto doc = xml("p:sld", namespaces);
    baseShapeTree(doc.documentElement());
    masterColorMapping(doc.documentElement());
    package.put(name, doc, presentationMime + "slide+xml");
    package.link(name, "slideLayout", layoutName);
    auto list = child(root(), "sldIdLst");
    if (list.isNull()) {
        list = root().ownerDocument().createElement("p:sldIdLst");
        root().insertBefore(list, size());
    }
    QSet<int> ids;
    for (const auto &page : qAsConst(pages))
        ids.insert(page.id.attribute("id").toInt());
    int number = 256;
    while (ids.contains(number))
        ++number;
    auto id = append(list, "p:sldId",
                     {{"id", QString::number(number)}, {"r:id", package.link(deck, "slide", name)}});
    if (index < pages.size())
        list.insertBefore(id, pages.at(index).id);
    pages.insert(index, Slide{name, id, doc.documentElement()});
    return go(index);
}
bool Slides::remove(int index) {
    if (index < 0 || index >= pages.size())
        return false;
    auto page = pages.takeAt(index);
    page.id.parentNode().removeChild(page.id);
    package.unlink(deck, page.id.attribute("r:id"));
    package.remove(page.part);
    selected = -1;
    active = qMin(active - (index < active), pages.size() - 1);
    return true;
}
bool Slides::open(const QVariantList &args) {
    auto name = path(args);
    Package incoming;
    if (extension(name) != "pptx" || !incoming.open(name, deck))
        return failed("只支持本地静态 PPTX 文稿，请检查宏、外部链接和文稿格式");
    auto root = incoming.root(deck);
    if (localName(root) != "presentation" || root.attribute("xmlns:p") != slideNs)
        return false;
    QVector<Slide> list;
    QSet<QString> names;
    for (auto id : children(child(root, "sldIdLst"), "sldId")) {
        auto part = incoming.target(deck, id.attribute("r:id"));
        Slide slide{part, id, incoming.root(part)};
        if (list.size() >= maxPages || names.contains(part) || localName(slide.root) != "sld" ||
            slide.tree().isNull() || slide.shapes().size() > maxShapes)
            return false;
        names.insert(part);
        list.append(slide);
    }
    clear();
    package = std::move(incoming);
    pages = std::move(list);
    if (arg(args, 1))
        readOnlySource = QFileInfo(name).canonicalFilePath();
    go(0);
    focus();
    if (arg(args, 3) && qobject_cast<QApplication *>(QCoreApplication::instance()))
        display();
    return true;
}
bool Slides::save(const QVariantList &args) {
    auto name = path(args);
    if (!localDocumentPath(name))
        return failed("请指定本地文件");
    if (!readOnlySource.isEmpty() && readOnlySource == QFileInfo(name).canonicalFilePath())
        return failed("只读文稿请选择另存为");
    int format = arg(args, 1);
    if (arg(args, 2))
        return failed("不支持嵌入字体文件");
    auto ext = extension(name);
    if (ext == "pptx" && (format == 1 || format == 11 || format == 24))
        return package.save(name) || failed("无法保存 PPTX 文稿");
    if ((ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "bmp") && active >= 0) {
        if (!qobject_cast<QApplication *>(QCoreApplication::instance()))
            return failed("图像导出需要窗口程序");
        if (format != 11 && format != (ext == "png" ? 18 : ext == "bmp" ? 19 : 17))
            return failed("导出格式与扩展名不一致");
        auto size = dimensions().scaled(QSizeF(1920, 1080), Qt::KeepAspectRatio).toSize();
        QImage frame(size, QImage::Format_RGB32);
        frame.fill(Qt::white);
        QPainter p(&frame);
        draw(p, frame.rect(), active);
        p.end();
        QBuffer bytes;
        return bytes.open(QIODevice::WriteOnly) && frame.save(&bytes, ext.toLatin1().constData()) &&
               saveLocal(name, bytes.data());
    }
    return failed("仅支持保存 PPTX 文稿和导出当前页 PNG、JPEG 或 BMP 图片");
}

const QStringList textProperties{"字体名", "远东字体名", "字体加粗", "字体倾斜", "字体大小", "字体颜色",
                                 "下划线", "基准线偏移", "上标",     "下标",     "对齐方式"};
void formatText(Element style, const QString &name, const QVariant &value) {
    auto n = value.toInt();
    if (name == "字体名" || name == "远东字体名")
        ensure(style, name == "字体名" ? "a:latin" : "a:ea")
            .setAttribute("typeface", value.toString().left(255));
    else if (name == "字体大小")
        style.setAttribute("sz", qBound(1, n, 4000) * 100);
    else if (name == "字体加粗")
        style.setAttribute("b", int(n != 0));
    else if (name == "字体倾斜")
        style.setAttribute("i", int(n != 0));
    else if (name == "下划线")
        style.setAttribute("u", n ? "sng" : "none");
    else if (name == "基准线偏移")
        style.setAttribute("baseline", qBound(-100, n, 100) * 1000);
    else if (name == "上标" || name == "下标")
        style.setAttribute("baseline", n ? (name == "下标" ? -25000 : 30000) : 0);
    else if (name == "字体颜色") {
        auto fill = ensure(style, "a:solidFill");
        removeChildren(fill);
        append(fill, "a:srgbClr", {{"val", colorName(n)}});
        if (fill != style.firstChild())
            style.insertBefore(fill, style.firstChild());
    }
}
QVariant Slides::get(const QString &key) const {
    if (key == "幻灯片数量")
        return pages.size();
    if (key == "幻灯片索引")
        return active + 1;
    if (key == "图形索引")
        return selected + 1;
    if (key == "隐藏幻灯片" || key == "切换隐藏")
        return current().hidden();
    if (key == "幻灯片宽度")
        return dimensions().width();
    if (key == "幻灯片高度")
        return dimensions().height();
    if (key == "幻灯片打印方向")
        return dimensions().width() > dimensions().height() ? 2 : 1;
    if (key == "首幻灯片索引")
        return root().attribute("firstSlideNum", "1").toInt();
    if (key == "幻灯片版式") {
        auto type = package.root(package.byType(current().part, "slideLayout")).attribute("type");
        int index = layouts.indexOf(type);
        return index > 0 ? index : 12;
    }
    auto transition = child(current().root, "transition");
    if (key == "单击切换")
        return transition.attribute("advClick", "1") != "0";
    if (key == "定时切换")
        return transition.hasAttribute("advTm");
    if (key == "切换间隔")
        return transition.attribute("advTm").toInt() / 1000;
    if (key == "切换速度")
        return QStringList{"", "slow", "med", "fast"}.indexOf(transition.attribute("spd", "fast"));
    if (key == "字体可否嵌入" || key == "字体已嵌入")
        return false;
    if (textProperties.contains(key) && selected >= 0) {
        auto p = child(child(shape(), "txBody"), "p"), r = child(child(p, "r"), "rPr");
        if (key == "对齐方式")
            return alignment.indexOf(child(p, "pPr").attribute("algn", "l"));
        if (key == "字体名")
            return child(r, "latin").attribute("typeface", label(key));
        if (key == "远东字体名")
            return child(r, "ea").attribute("typeface", label(key));
        if (key == "字体大小")
            return r.attribute("sz", "1800").toInt() / 100;
        if (key == "字体颜色")
            return colorValue(child(child(r, "solidFill"), "srgbClr").attribute("val", "000000"));
        if (key == "字体加粗" || key == "字体倾斜")
            return r.attribute(key == "字体加粗" ? "b" : "i") == "1";
        if (key == "下划线")
            return r.attribute("u", "none") != "none";
        if (key == "上标")
            return r.attribute("baseline").toInt() > 0;
        if (key == "下标")
            return r.attribute("baseline").toInt() < 0;
        if (key == "基准线偏移")
            return r.attribute("baseline").toInt() / 1000;
    }
    return Node::get(key);
}
bool Slides::set(const QString &key, const QVariant &value) {
    errorMessage.clear();
    int n = value.toInt();
    if (key == "幻灯片索引")
        return (n > 0 && go(n - 1)) || failed("幻灯片索引无效");
    if (key == "图形索引") {
        if (n < 0 || n > current().shapes().size())
            return failed("图形索引无效");
        selected = n - 1;
    } else if (key == "幻灯片版式") {
        if (active < 0 || !changeLayout(current(), n))
            return failed("请检查幻灯片和版式");
    } else if (key == "隐藏幻灯片" || key == "切换隐藏") {
        if (active < 0)
            return false;
        current().root.setAttribute("show", int(n == 0));
    } else if (key == "首幻灯片索引")
        root().setAttribute("firstSlideNum", qBound(1, n, 65535));
    else if (key == "幻灯片宽度" || key == "幻灯片高度") {
        if (value.toDouble() < 72 || value.toDouble() > 4032)
            return failed("幻灯片尺寸应在 72 到 4032 磅之间");
        size().setAttribute(key == "幻灯片宽度" ? "cx" : "cy", emu(value.toDouble()));
        size().setAttribute("type", "custom");
    } else if (key == "幻灯片打印方向") {
        auto dim = dimensions();
        if ((dim.width() > dim.height()) != (n == 2)) {
            size().setAttribute("cx", emu(dim.height()));
            size().setAttribute("cy", emu(dim.width()));
            size().setAttribute("type", "custom");
        }
    } else if (key == "切换间隔" || key == "单击切换" || key == "定时切换" || key == "切换速度") {
        if (active < 0)
            return false;
        auto transition = ensure(current().root, "p:transition");
        if (key == "切换间隔")
            transition.setAttribute("advTm", 1000 * qBound(0, n, 86400));
        else if (key == "单击切换")
            transition.setAttribute("advClick", int(n != 0));
        else if (key == "切换速度")
            transition.setAttribute("spd", QStringList{"fast", "slow", "med", "fast"}.value(n, "fast"));
        else if (n == 0)
            transition.removeAttribute("advTm");
        else if (!transition.hasAttribute("advTm"))
            transition.setAttribute("advTm", 5000);
    } else if (textProperties.contains(key)) {
        auto text = child(shape(), "txBody");
        if (key == "对齐方式") {
            for (auto p : children(text, "p")) {
                auto style = ensure(p, "a:pPr");
                style.setAttribute("algn", alignment.value(qMax(n, 1), "l"));
                if (style != p.firstChild())
                    p.insertBefore(style, p.firstChild());
            }
        } else
            for (auto r : descendants(text, "r")) {
                auto style = ensure(r, "a:rPr");
                if (style != r.firstChild())
                    r.insertBefore(style, r.firstChild());
                formatText(style, key, value);
            }
        props[key] = value;
    } else if (key == "切换声音文件名" || key == "动画声音文件名" || key.startsWith("动画") ||
               key.startsWith("剪辑") || key == "切换音效" || key == "切换效果")
        return failed("静态文稿不执行动画或播放外部媒体");
    else
        return Node::set(key, value);
    changed();
    return true;
}
bool Slides::addShape(int op, const QVariantList &args) {
    auto slide = current();
    auto tree = slide.tree();
    auto items = slide.shapes();
    if (tree.isNull() || items.size() >= maxShapes)
        return failed("未选定幻灯片或图形数量超限");
    auto rect = position(args, op == 23 ? 3 : op == 24 ? 1 : op == 25 ? 6 : 2);
    QString imageId;
    auto text = op == 25 ? string(args, 1) : op == 26 ? string(args) : QString();
    if (text.size() > 65536 || text.count('\n') > 4096)
        return failed("文本过长");
    if (op == 23) {
        if (arg(args, 1) || !arg(args, 2))
            return failed("只支持嵌入本地图片");
        imageId = package.addPicture(slide.part, path(args));
        if (imageId.isEmpty())
            return failed("未能读取本地图片");
    }
    if (op == 25) {
        int size = qBound(1, arg(args, 3), 4000);
        rect.setSize(QSizeF(qBound(1., text.size() * size * .85, 4032.), size * 1.5));
    }
    QSet<int> ids;
    for (auto e : descendants(tree, "cNvPr"))
        ids.insert(e.attribute("id").toInt());
    int id = 2;
    while (ids.contains(id))
        ++id;
    auto index = QString::number(id);
    auto shape = append(tree, op == 23 ? "p:pic" : "p:sp");
    auto nv = append(shape, op == 23 ? "p:nvPicPr" : "p:nvSpPr");
    append(nv, "p:cNvPr",
           {{"id", index},
            {"name", QString(op == 23   ? "图片 "
                             : op == 24 ? "图形 "
                                        : "文本框 ") +
                         index}});
    auto type = append(nv, op == 23 ? "p:cNvPicPr" : "p:cNvSpPr");
    if (op >= 25)
        type.setAttribute("txBox", 1);
    append(nv, "p:nvPr");
    if (op == 23)
        blip(append(shape, "p:blipFill"), imageId);
    auto style = append(shape, "p:spPr"), xfrm = append(style, "a:xfrm");
    append(xfrm, "a:off", {{"x", emu(rect.x())}, {"y", emu(rect.y())}});
    append(xfrm, "a:ext", {{"cx", emu(rect.width())}, {"cy", emu(rect.height())}});
    auto geometry = op == 24 ? geometries.value(arg(args, 0), "rect") : QString("rect");
    append(append(style, "a:prstGeom", {{"prst", geometry}}), "a:avLst");
    if (op == 24)
        solid(style, "4472C4");
    if (op >= 25) {
        append(style, "a:noFill");
        auto body = append(shape, "p:txBody"), bodyPr = append(body, "a:bodyPr");
        if (op == 25) {
            auto warp = append(bodyPr, "a:prstTxWarp", {{"prst", "textPlain"}});
            append(warp, "a:avLst");
        } else {
            auto orientation =
                QStringList{"horz", "horz", "vert270", "vert", "eaVert", "vert", "horz"}.value(arg(args, 1),
                                                                                               "horz");
            bodyPr.setAttribute("vert", orientation);
            bodyPr.setAttribute("wrap", arg(args, 11) ? "square" : "none");
            bodyPr.setAttribute("anchorCtr", int(arg(args, 12) == 2));
            bodyPr.setAttribute("anchor", arg(args, 13) == 3 ? "ctr" : arg(args, 13) == 4 ? "b" : "t");
            int i = 7;
            for (auto key : {"lIns", "rIns", "tIns", "bIns"})
                bodyPr.setAttribute(key, emu(arg(args, i++)));
            if (arg(args, 6))
                append(bodyPr, "a:spAutoFit");
        }
        append(body, "a:lstStyle");
        for (const auto &line : text.replace("\r\n", "\n").replace('\r', '\n').split('\n')) {
            auto p = append(body, "a:p");
            append(p, "a:pPr", {{"algn", alignment.value(qMax(1, integer("对齐方式")), "l")}});
            auto run = append(p, "a:r"), format = append(run, "a:rPr");
            for (const auto &name : textProperties)
                if (props.contains(name))
                    formatText(format, name, props.value(name));
            if (op == 25) {
                formatText(format, "字体名", string(args, 2));
                formatText(format, "字体大小", arg(args, 3));
                formatText(format, "字体加粗", arg(args, 4));
                formatText(format, "字体倾斜", arg(args, 5));
            }
            setText(append(run, "a:t"), line);
        }
    }
    selected = items.size();
    return true;
}

bool Slides::fill(int op, const QVariantList &args) {
    auto slide = current();
    auto base = slide.common();
    QString image;
    if (op == 32) {
        image = package.addPicture(slide.part, path(args));
        if (image.isEmpty())
            return failed("背景图需要有效的本地图片");
    }
    removeChildren(base, "bg");
    auto background = base.ownerDocument().createElement("p:bg");
    base.insertBefore(background, base.firstChild());
    auto style = append(background, "p:bgPr");
    if (op == 32)
        blip(append(style, "a:blipFill"), image);
    else if (op == 30 || op == 31) {
        int n = qBound(1, arg(args, 0), 10000) - 1;
        auto pattern = patterns.at(n % patterns.size());
        auto fill = append(style, "a:pattFill", {{"prst", pattern}});
        append(append(fill, "a:fgClr"), "a:srgbClr", {{"val", op == 30 ? "4472C4" : "B7AD97"}});
        append(append(fill, "a:bgClr"), "a:srgbClr", {{"val", "FFFFFF"}});
    } else if (op == 27 && !arg(args, 1))
        solid(style, colorName(arg(args, 0)));
    else {
        auto color = op == 27 ? colorName(arg(args, 0)) : colorName(arg(args, 1));
        auto other = colorName(arg(args, 2));
        if (op == 27) {
            double degree = qBound(0., args.value(3).toDouble(), 1.);
            QColor c("#" + color);
            other =
                QColor::fromRgbF(c.redF() * degree, c.greenF() * degree, c.blueF() * degree).name().mid(1);
        }
        if (op == 29) {
            const QStringList palette{"2869AB", "F4A044", "18744F", "9146A6",
                                      "ED693F", "4E90BA", "F2EBBD", "593982"};
            int i = qBound(1, arg(args, 1), 10000) - 1;
            color = palette.at(i % palette.size());
            other = palette.at((i + 1) % palette.size());
        }
        int direction = arg(args, op == 27 ? 1 : 0);
        if (arg(args, op == 28 ? 3 : 2) == 2)
            color.swap(other);
        auto gradient = append(style, "a:gradFill"), stops = append(gradient, "a:gsLst");
        append(append(stops, "a:gs", {{"pos", "0"}}), "a:srgbClr", {{"val", color}});
        append(append(stops, "a:gs", {{"pos", "100000"}}), "a:srgbClr", {{"val", other}});
        if (direction >= 5)
            append(append(gradient, "a:path", {{"path", "circle"}}), "a:fillToRect",
                   {{"l", "50000"}, {"r", "50000"}, {"t", "50000"}, {"b", "50000"}});
        else
            append(gradient, "a:lin",
                   {{"ang", QString::number(direction == 2   ? 5400000
                                            : direction == 3 ? 18900000
                                            : direction == 4 ? 2700000
                                                             : 0)}});
    }
    return true;
}
bool Slides::execute(int op, const QVariantList &args) {
    if (op == 14)
        return open(args);
    if (root().isNull())
        return failed("请先新建或打开 PPTX 文稿");
    switch (op) {
        case 15:
            return save(args);
        case 16:
            hide();
            clear();
            return true;
        case 17:
            return print(arg(args, 0), arg(args, 1), path(args, 2), arg(args, 3), arg(args, 4), false);
        case 19:
            return insert(arg(args, 0), arg(args, 1));
        case 20:
            return arg(args, 0) > 0 && remove(arg(args, 0) - 1);
        case 21:
            while (!pages.isEmpty())
                remove(pages.size() - 1);
            return true;
        default:
            if (active < 0)
                return failed("未选定幻灯片");
            if (op >= 23 && op <= 26)
                return addShape(op, args);
            if (op >= 27 && op <= 32)
                return fill(op, args);
            return false;
    }
}

void frame(QPainter &p, const QRectF &rect, QSizeF size) {
    double scale = qMin(rect.width() / size.width(), rect.height() / size.height());
    p.translate(rect.center() - QPointF(size.width(), size.height()) * scale / 2.);
    p.scale(scale, scale);
    p.setClipRect(QRectF(QPointF(), size));
}
QColor rgb(Element parent, const QString &fallback = "000000") {
    return QColor("#" + child(parent, "srgbClr").attribute("val", fallback));
}
QRectF bounds(Element shape) {
    auto transform = child(child(shape, "spPr"), "xfrm"), offset = child(transform, "off"),
         extent = child(transform, "ext");
    auto distance = [](Element e, QString key) {
        return qBound(-100000., points(e.attribute(key)), 100000.);
    };
    return {distance(offset, "x"), distance(offset, "y"), distance(extent, "cx"), distance(extent, "cy")};
}
void drawText(QPainter &p, const QRectF &rect, Element body) {
    auto bodyPr = child(body, "bodyPr");
    auto margin = [&](QString k) {
        return qBound(-1000., points(bodyPr.attribute(k)), 1000.);
    };
    auto box = rect.adjusted(margin("lIns"), margin("tIns"), -margin("rIns"), -margin("bIns"));
    if (box.isEmpty())
        return;
    p.save();
    p.setClipRect(box, Qt::IntersectClip);
    int budget = 4096;
    double top = box.top();
    for (auto line : children(body, "p")) {
        if (--budget < 0 || top >= box.bottom())
            break;
        auto style = child(child(line, "r"), "rPr");
        auto text = joinedText(line).left(8192);
        auto sz = qBound(1, style.attribute("sz", "1800").toInt() / 100, 512);
        auto family = child(style, "latin").attribute("typeface", "Calibri");
        QFont font(family);
        font.setPixelSize(sz);
        font.setBold(style.attribute("b") == "1");
        font.setItalic(style.attribute("i") == "1");
        font.setUnderline(style.attribute("u", "none") != "none");
        p.setFont(font);
        p.setPen(rgb(child(style, "solidFill")));
        auto align = child(line, "pPr").attribute("algn");
        int flags = align == "ctr" ? Qt::AlignHCenter : align == "r" ? Qt::AlignRight : Qt::AlignLeft;
        if (bodyPr.attribute("wrap") != "none")
            flags |= Qt::TextWordWrap;
        if (bodyPr.attribute("anchor") == "ctr")
            flags |= Qt::AlignVCenter;
        if (bodyPr.attribute("anchor") == "b")
            flags |= Qt::AlignBottom;
        QRectF ink;
        p.drawText(QRectF(box.left(), top, box.width(), box.bottom() - top), flags, text, &ink);
        top += qMax(double(sz), ink.height());
    }
    p.restore();
}
void Slides::draw(QPainter &p, const QRectF &rect, int index) const {
    if (index < 0 || index >= pages.size() || rect.isEmpty())
        return;
    auto page = pages.at(index);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto size = dimensions();
    frame(p, rect, size);
    QRectF box(QPointF(), size);
    auto bg = child(child(page.common(), "bg"), "bgPr");
    auto grad = child(bg, "gradFill"), image = child(bg, "blipFill"), pattern = child(bg, "pattFill");
    p.fillRect(box, rgb(child(bg, "solidFill"), "FFFFFF"));
    if (!image.isNull())
        p.drawImage(box, package.image(page.part, child(image, "blip").attribute("r:embed")));
    if (!grad.isNull()) {
        double angle =
            child(grad, "lin").attribute("ang").toDouble() * (3.14159265358979323846 / 10800000.);
        QPointF vector(size.width() * .5 * std::cos(angle), size.height() * .5 * std::sin(angle));
        QLinearGradient linear(box.center() - vector, box.center() + vector);
        QRadialGradient radial(box.center(), qMax(size.width(), size.height()) * .5);
        for (auto stop : children(child(grad, "gsLst"), "gs")) {
            auto pos = qBound(0., stop.attribute("pos").toDouble() / 100000., 1.);
            linear.setColorAt(pos, rgb(stop));
            radial.setColorAt(pos, rgb(stop));
        }
        p.fillRect(box, child(grad, "path").isNull() ? QBrush(linear) : QBrush(radial));
    }
    if (!pattern.isNull()) {
        p.fillRect(box, rgb(child(pattern, "bgClr"), "FFFFFF"));
        p.fillRect(box, QBrush(rgb(child(pattern, "fgClr")), Qt::Dense5Pattern));
    }
    int images = 64;
    for (auto shape : page.shapes()) {
        auto area = bounds(shape);
        if (!area.intersects(box))
            continue;
        if (localName(shape) == "pic") {
            if (--images >= 0)
                p.drawImage(
                    area,
                    package.image(page.part, child(child(shape, "blipFill"), "blip").attribute("r:embed")));
            continue;
        }
        auto style = child(shape, "spPr"), fill = child(style, "solidFill");
        if (!fill.isNull()) {
            p.setPen(Qt::NoPen);
            p.setBrush(rgb(fill, "4472C4"));
            auto kind = child(style, "prstGeom").attribute("prst");
            if (kind == "ellipse")
                p.drawEllipse(area);
            else if (kind == "roundRect")
                p.drawRoundedRect(area, 6, 6);
            else if (kind == "triangle")
                p.drawPolygon(QPolygonF(QVector<QPointF>{area.bottomLeft(), area.bottomRight(),
                                                         QPointF(area.center().x(), area.top())}));
            else
                p.drawRect(area);
        }
        drawText(p, area, child(shape, "txBody"));
    }
    p.restore();
}

class Show final : public Node {
    struct Ink {
        QColor color;
        int width = 1;
        QLineF line;
    };
    QMap<int, QVector<Ink>> annotations;
    bool playing = false;
    int pointer = 1;
    std::shared_ptr<Slides> deck() const { return std::static_pointer_cast<Slides>(owner); }
    int start() const { return qMax(1, integer("起始幻灯片")) - 1; }
    int end() const {
        int limit = integer("结束幻灯片");
        return limit > 0 ? qMin(pageCount(), limit) - 1 : pageCount() - 1;
    }
    bool advance(int index, int step) {
        auto a = start(), b = end();
        if (!playing || a > b)
            return false;
        for (int i = a; i <= b; ++i) {
            if (index < a || index > b) {
                if (!flag("循环放映"))
                    return false;
                index = step > 0 ? a : b;
            }
            if (!deck()->hidden(index))
                return deck()->go(index);
            index += step;
        }
        return false;
    }

public:
    Show() : Node(Kind::Show) {
        props["画笔颜色"] = 255;
        props["放映类型"] = 1;
        props["起始幻灯片"] = 1;
        props["高级模式"] = 1;
    }
    int pageCount() const override { return owner ? owner->pageCount() : 0; }
    int pageIndex() const override { return owner ? owner->pageIndex() : -1; }
    void clear() override {
        playing = false;
        annotations.clear();
        pointer = 1;
    }
    bool go(int i) override { return advance(i, i < pageIndex() ? -1 : 1); }
    void draw(QPainter &p, const QRectF &rect, int index) const override {
        if (!owner)
            return;
        p.fillRect(rect, Qt::black);
        owner->draw(p, rect, index);
        p.save();
        frame(p, rect, deck()->dimensions());
        for (const auto &ink : annotations.value(index)) {
            p.setPen(QPen(ink.color, ink.width, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(ink.line);
        }
        p.restore();
    }
    bool execute(int op, const QVariantList &args) override {
        if (op == 39) {
            hide();
            clear();
            return true;
        }
        if (op == 38) {
            playing = true;
            if (!advance(start(), 1)) {
                playing = false;
                return failed("放映范围内没有可见幻灯片");
            }
            if (qobject_cast<QApplication *>(QCoreApplication::instance()))
                return display(integer("放映类型") != 2);
            // A console program may drive the same slide and pen state without
            // a native window. No presentation is ever sent to another app.
            return true;
        }
        if (!playing || pageIndex() < 0)
            return failed("请先放映文稿");
        switch (op) {
            case 40:
                return arg(args, 0) > 0 && deck()->go(arg(args, 0) - 1);
            case 41:
                return advance(start(), 1);
            case 42:
                return advance(end(), -1);
            case 43:
                return advance(pageIndex() + 1, 1);
            case 44:
                return advance(pageIndex() - 1, -1);
            case 45:
                pointer = arg(args, 0);
                props["画笔颜色"] = arg(args, 1);
                if (preview)
                    preview->setCursor(pointer == 0 || pointer == 3 ? Qt::BlankCursor
                                       : pointer == 2               ? Qt::CrossCursor
                                                                    : Qt::ArrowCursor);
                return true;
            case 46:
                annotations.remove(pageIndex());
                return true;
            case 47: {
                auto &ink = annotations[pageIndex()];
                if (ink.size() >= maxShapes)
                    return false;
                ink.push_back({QColor("#" + colorName(integer("画笔颜色"))), qBound(1, arg(args, 4), 1024),
                               QLineF(arg(args, 0), arg(args, 1), arg(args, 2), arg(args, 3))});
                return true;
            }
            default:
                return false;
        }
    }
};
} // namespace

std::shared_ptr<Node> powerPointNode(Kind kind) {
    if (kind == Kind::Show)
        return std::make_shared<Show>();
    return std::make_shared<Slides>();
}
} // namespace e::office
