#include "office.hpp"
#include <QTextBoundaryFinder>

namespace e::office {
namespace {
const QString documentName = "word/document.xml";
const QString pictureNs = "http://schemas.openxmlformats.org/drawingml/2006/picture";
const QString anchorNs = "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing";
const QString vmlNs = "urn:schemas-microsoft-com:vml";
const QMap<QString, QString> toggles{
    {"大写格式", "caps"}, {"字体加粗", "b"},         {"双删除线", "dstrike"}, {"阳文", "emboss"},
    {"阴文", "imprint"},  {"字体隐藏", "vanish"},    {"倾斜", "i"},           {"空心", "outline"},
    {"阴影", "shadow"},   {"小写字母", "smallCaps"}, {"删除线", "strike"}};
const QMap<QString, QString> margins{
    {"下页边距", "bottom"}, {"页脚距离", "footer"},  {"额外页边距", "gutter"}, {"页眉距离", "header"},
    {"左边界距离", "left"}, {"右边界距离", "right"}, {"顶边界距离", "top"}};
const QStringList alignments{"left",          "center", "right",       "both",       "distribute",
                             "mediumKashida", "numTab", "highKashida", "lowKashida", "thaiDistribute"};
const QStringList underlines{"none",  "single", "words",   "double",     "dotted",
                             "thick", "dash",   "dotDash", "dotDotDash", "wave"};
const QStringList markings{"none", "dot", "comma", "circle", "underDot"};
const QStringList effects{"none",      "lights",  "blinkBackground", "sparkle",
                          "antsBlack", "antsRed", "shimmer"};
const QStringList sections{"continuous", "nextColumn", "nextPage", "evenPage", "oddPage"};
const QStringList verticals{"top", "center", "both", "bottom"};
const QStringList fontKeys{"字体名",     "东亚字体名",   "字体大小", "字体颜色", "文字位置",
                           "字体缩放比", "字符间距",     "上标",     "下标",     "下划线",
                           "下划线颜色", "字体动态效果", "着重号"};

Element first(Element parent, const QString &name) {
    auto value = child(parent, name.section(':', -1));
    if (value.isNull()) {
        value = parent.ownerDocument().createElement(name);
        parent.insertBefore(value, parent.firstChild());
    }
    return value;
}
void property(Element parent, const QString &label, const QString &value) {
    ensure(parent, "w:" + label).setAttribute("w:val", value);
}
QString attr(Element parent, const QString &label, const QString &fallback = {}) {
    return child(parent, label).attribute("w:val", fallback);
}
bool on(const QString &value) {
    return value != "0" && value != "false" && value != "off" && value != "none";
}
bool fontKey(const QString &key) {
    return toggles.contains(key) || fontKeys.contains(key);
}
QVariant fontValue(Element format, const QString &key) {
    if (toggles.contains(key)) {
        auto tag = toggles.value(key);
        return int(!child(format, tag).isNull() && on(attr(format, tag)));
    }
    if (key == "字体名")
        return child(format, "rFonts").attribute("w:ascii", "Calibri");
    if (key == "东亚字体名")
        return child(format, "rFonts").attribute("w:eastAsia", "宋体");
    if (key == "字体大小")
        return attr(format, "sz", "22").toInt() / 2;
    if (key == "字体颜色")
        return colorValue(attr(format, "color", "000000"));
    if (key == "文字位置")
        return attr(format, "position").toInt() / 2;
    if (key == "字体缩放比")
        return attr(format, "w", "100").toInt();
    if (key == "字符间距")
        return attr(format, "spacing").toInt() / 20;
    if (key == "上标" || key == "下标")
        return int(attr(format, "vertAlign") == (key == "上标" ? "superscript" : "subscript"));
    if (key == "下划线")
        return underlines.indexOf(attr(format, "u", "none"));
    if (key == "下划线颜色")
        return colorValue(child(format, "u").attribute("w:color", "000000"));
    if (key == "字体动态效果")
        return effects.indexOf(attr(format, "effect", "none"));
    if (key == "着重号")
        return markings.indexOf(attr(format, "em", "none"));
    return {};
}
void writeFont(Element format, const QString &key, const QVariant &value) {
    int n = value.toInt();
    if (toggles.contains(key))
        property(format, toggles.value(key), n ? "1" : "0");
    else if (key == "字体名" || key == "东亚字体名") {
        auto fonts = first(format, "w:rFonts");
        auto family = value.toString().left(255);
        if (key == "字体名") {
            fonts.setAttribute("w:ascii", family);
            fonts.setAttribute("w:hAnsi", family);
        } else
            fonts.setAttribute("w:eastAsia", family);
    } else if (key == "字体大小")
        property(format, "sz", QString::number(2 * qBound(1, n, 819)));
    else if (key == "字体颜色")
        property(format, "color", colorName(n));
    else if (key == "文字位置")
        property(format, "position", QString::number(2 * qBound(-819, n, 819)));
    else if (key == "字体缩放比")
        property(format, "w", QString::number(qBound(1, n, 600)));
    else if (key == "字符间距")
        property(format, "spacing", QString::number(20 * qBound(-1584, n, 1584)));
    else if (key == "上标" || key == "下标")
        property(format, "vertAlign", n ? (key == "上标" ? "superscript" : "subscript") : "baseline");
    else if (key == "下划线")
        property(format, "u", underlines.value(n, n ? "single" : "none"));
    else if (key == "下划线颜色")
        ensure(format, "w:u").setAttribute("w:color", colorName(n));
    else if (key == "字体动态效果")
        property(format, "effect", effects.value(n, "none"));
    else if (key == "着重号")
        property(format, "em", markings.value(n, "none"));
}
QString normal(QString value) {
    return value.replace("\r\n", "\n").replace('\r', '\n');
}
Element textRun(Element p, const QString &value, Element style = {}) {
    auto run = append(p, "w:r");
    if (!style.isNull() && style.hasChildNodes())
        run.appendChild(style.cloneNode());
    int begin = 0;
    for (int i = 0; i <= value.size(); ++i) {
        if (i < value.size() && value.at(i) != '\t' && value.at(i) != '\n')
            continue;
        if (i > begin)
            setText(append(run, "w:t", {{"xml:space", "preserve"}}), value.mid(begin, i - begin));
        if (i < value.size())
            append(run, value.at(i) == '\t' ? "w:tab" : "w:br");
        begin = i + 1;
    }
    return run;
}
struct Run {
    Element element;
    int begin = 0, end = 0;
};
struct Block {
    Element element;
    int begin = 0, end = 0;
    QVector<Run> runs;
    bool editable = true;
};
struct WordFile {
    Package package;
    QString text;
    QVector<Block> blocks;
    int a = 0, b = 0;
    Element typing;
    Element root() const { return package.root(documentName); }
    Element body() const { return child(root(), "body"); }
    int index(int position) const {
        auto it = std::lower_bound(blocks.cbegin(), blocks.cend(), position,
                                   [](const Block &block, int pos) { return block.end < pos; });
        return qMin(blocks.size() - 1, int(it - blocks.cbegin()));
    }
    int snap(int pos) const {
        int v = qBound(0, pos, text.size());
        return v && v < text.size() && text.at(v).isLowSurrogate() ? v - 1 : v;
    }
    void select(int left, int right) {
        a = snap(qMin(left, right));
        b = snap(qMax(left, right));
        typing = {};
    }
    Element style() const {
        if (!typing.isNull())
            return typing;
        auto &block = blocks.at(index(a));
        for (const auto &r : block.runs)
            if (r.end > a || (a == b && a == r.end))
                return child(r.element, "rPr");
        return child(child(block.element, "pPr"), "rPr");
    }
    void scan(Element node) {
        for (auto e : children(node)) {
            auto name = localName(e);
            if (name != "p") {
                if (name == "tbl" || name == "tr" || name == "tc" || name == "sdt" || name == "sdtContent")
                    scan(e);
                continue;
            }
            if (!blocks.isEmpty())
                text += '\n';
            Block block;
            block.element = e;
            block.begin = text.size();
            for (auto run : children(e)) {
                auto type = localName(run);
                if (type == "pPr")
                    continue;
                int at = text.size();
                if (type == "r") {
                    for (auto item : children(run)) {
                        auto kind = localName(item);
                        if (kind == "t")
                            text += item.text();
                        else if (kind == "tab")
                            text += '\t';
                        else if (kind == "br" || kind == "cr")
                            text += '\n';
                        else if (kind != "rPr" && kind != "pict" && kind != "drawing")
                            block.editable = false;
                    }
                } else {
                    text += joinedText(run);
                    if (text.size() != at)
                        block.editable = false;
                }
                block.runs.append({run, at, text.size()});
            }
            block.end = text.size();
            blocks.append(block);
        }
    }
    void reindex() {
        blocks.clear();
        text.clear();
        scan(body());
        if (blocks.isEmpty()) {
            auto p = body().ownerDocument().createElement("w:p");
            body().insertBefore(p, child(body(), "sectPr"));
            scan(body());
        }
        a = snap(a);
        b = snap(b);
    }
    bool create(const QString &value = {}) {
        if (value.size() > maxPartBytes || value.count('\n') >= 50000 || value.count('\t') >= 100000)
            return false;
        auto doc = xml("w:document", {{"xmlns:w", wordNs}, {"xmlns:r", relNs}});
        auto body = append(doc.documentElement(), "w:body");
        for (const auto &line : value.split('\n')) {
            auto p = append(body, "w:p");
            if (!line.isEmpty())
                textRun(p, line);
        }
        auto sec = append(body, "w:sectPr");
        append(sec, "w:pgSz", {{"w:w", "11906"}, {"w:h", "16838"}});
        append(sec, "w:pgMar",
               {{"w:top", "1440"},
                {"w:bottom", "1440"},
                {"w:left", "1440"},
                {"w:right", "1440"},
                {"w:header", "720"},
                {"w:footer", "720"},
                {"w:gutter", "0"}});
        package.init(documentName, doc, officeMime + "wordprocessingml.document.main+xml");
        reindex();
        return true;
    }
    bool open(const QString &file) {
        if (extension(file) == "txt") {
            QString value;
            return readText(file, value) && create(normal(value));
        }
        if (extension(file) != "docx" || !package.open(file, documentName) ||
            localName(root()) != "document" || body().isNull() || root().attribute("xmlns:w") != wordNs)
            return false;
        reindex();
        return blocks.size() <= 50000 && text.size() <= maxPartBytes;
    }
    // Editing a span never flattens the rest of a document. Retain run and
    // paragraph properties, untouched XML and zero-length drawing anchors.
    void fragment(Element p, const Run &r, int begin, int end, Element fmt = {}) {
        begin = qMax(begin, r.begin);
        end = qMin(end, r.end);
        if (begin >= end)
            return;
        if (fmt.isNull() && begin == r.begin && end == r.end)
            p.appendChild(r.element.cloneNode());
        else
            textRun(p, text.mid(begin, end - begin), fmt.isNull() ? child(r.element, "rPr") : fmt);
    }
    bool replace(const QString &value) {
        if (value.size() > maxPartBytes - text.size() + (b - a) ||
            blocks.size() + value.count('\n') > 50000 || value.count('\t') > 100000)
            return false;
        const int first = index(a), last = index(b);
        auto start = blocks.at(first).element, parent = start.parentNode().toElement();
        for (int i = first; i <= last; ++i) {
            const auto &block = blocks.at(i);
            if (!block.editable || block.element.parentNode() != parent)
                return false;
        }
        auto fmt = style();
        auto newParagraph = [&](Element original) {
            auto p = original.cloneNode(false).toElement();
            p.removeAttribute("w14:paraId");
            p.removeAttribute("w14:textId");
            auto style = child(original, "pPr");
            if (!style.isNull())
                p.appendChild(style.cloneNode());
            parent.insertBefore(p, start);
            return p;
        };
        auto p = newParagraph(start);
        for (const auto &r : blocks.at(first).runs)
            fragment(p, r, 0, a);
        int line = 0;
        for (const auto &part : value.split('\n')) {
            if (line++)
                p = newParagraph(blocks.at(last).element);
            if (!part.isEmpty())
                textRun(p, part, fmt);
        }
        for (int i = first; i <= last; ++i)
            for (const auto &r : blocks.at(i).runs)
                if (r.begin == r.end)
                    p.appendChild(r.element.cloneNode());
        for (const auto &r : blocks.at(last).runs)
            fragment(p, r, b, text.size());
        for (int i = first; i <= last; ++i)
            parent.removeChild(blocks.at(i).element);
        b = a = a + value.size();
        typing = fmt;
        reindex();
        return true;
    }
    bool format(const QString &name, const QVariant &value) {
        if (a == b) {
            auto current = style();
            typing = current.isNull() ? body().ownerDocument().createElement("w:rPr")
                                      : current.cloneNode().toElement();
            writeFont(typing, name, value);
            return true;
        }
        int first = index(a), last = index(b);
        for (int i = first; i <= last; ++i)
            if (!blocks.at(i).editable)
                return false;
        for (int i = first; i <= last; ++i) {
            auto p = blocks.at(i).element;
            for (const auto &r : blocks.at(i).runs) {
                if (r.end <= a || r.begin >= b || r.begin == r.end)
                    continue;
                if (r.begin >= a && r.end <= b) {
                    writeFont(e::office::first(r.element, "w:rPr"), name, value);
                    continue;
                }
                auto span = p.ownerDocument().createElement("w:p");
                auto style = child(r.element, "rPr").cloneNode().toElement();
                if (style.isNull())
                    style = p.ownerDocument().createElement("w:rPr");
                writeFont(style, name, value);
                fragment(span, r, 0, a);
                fragment(span, r, a, b, style);
                fragment(span, r, b, text.size());
                for (auto item : children(span))
                    p.insertBefore(item, r.element);
                p.removeChild(r.element);
            }
        }
        reindex();
        return true;
    }
};

class Documents final : public Node {
    QVector<std::shared_ptr<WordFile>> docs;
    int active = -1, page = 0;
    bool closing = false;
    std::shared_ptr<WordFile> file() const { return docs.value(active); }
    bool open(const QString &name = {}) {
        if (docs.size() >= 64)
            return failed("请先关闭不再使用的文档");
        auto incoming = std::make_shared<WordFile>();
        if (name.isEmpty()) {
            if (!incoming->create())
                return false;
        } else if (!incoming->open(name))
            return failed("只支持本地静态 DOCX 和 TXT，请检查宏、外部链接和文档格式");
        active = docs.size();
        docs.append(incoming);
        page = 0;
        focus();
        return true;
    }
    bool move(int op, const QVariantList &args);
    bool jump(const QVariantList &args);

public:
    Documents() : Node(Kind::Documents) {}
    bool initialize(bool add) override { return !add || open(); }
    void clear() override {
        docs.clear();
        active = -1;
        page = 0;
    }
    int pageCount() const override { return file() ? (file()->blocks.size() + 39) / 40 : 0; }
    int pageIndex() const override { return page; }
    bool go(int i) override {
        if (i < 0 || i >= pageCount())
            return false;
        page = i;
        return true;
    }
    void draw(QPainter &p, const QRectF &rect, int index) const override;
    bool shape(int op, const QVariantList &args);
    QVariant get(const QString &name) const override;
    bool set(const QString &name, const QVariant &value) override;
    bool execute(int op, const QVariantList &args) override;
};

QVariant Documents::get(const QString &name) const {
    if (name == "文档数量")
        return docs.size();
    if (name == "文档索引")
        return active + 1;
    auto d = file();
    if (!d)
        return Node::get(name);
    if (name == "首选定")
        return d->a;
    if (name == "尾选定")
        return d->b;
    if (name == "内容")
        return d->text.mid(d->a, d->b - d->a);
    if (name == "内容总长度")
        return d->b - d->a;
    if (fontKey(name))
        return fontValue(d->style(), name);
    auto pPr = child(d->blocks.at(d->index(d->a)).element, "pPr");
    if (name == "对齐方式")
        return alignments.indexOf(attr(pPr, "jc", "left"));
    if (name == "阅读顺序")
        return int(!child(pPr, "bidi").isNull() && on(attr(pPr, "bidi")));
    auto section = child(d->body(), "sectPr"), size = child(section, "pgSz");
    if (name == "页面方向")
        return int(size.attribute("w:orient") == "landscape");
    if (name == "页宽" || name == "页高")
        return qRound(size.attribute(name == "页宽" ? "w:w" : "w:h").toDouble() / 20.);
    if (margins.contains(name))
        return qRound(child(section, "pgMar").attribute("w:" + margins.value(name)).toDouble() / 20.);
    if (name == "分节符类型")
        return sections.indexOf(attr(section, "type", "nextPage"));
    if (name == "垂直对齐方式")
        return verticals.indexOf(attr(section, "vAlign", "top"));
    if (name == "首页送纸盒" || name == "其他页送纸盒")
        return child(section, "paperSrc").attribute(name == "首页送纸盒" ? "w:first" : "w:other").toInt();
    if (name == "纸张大小")
        return size.attribute("w:code").toInt();
    return Node::get(name);
}
bool Documents::set(const QString &name, const QVariant &value) {
    errorMessage.clear();
    int n = value.toInt();
    auto d = file();
    if (name == "文档索引") {
        if (n < 1 || n > docs.size())
            return failed("文档编号无效");
        active = n - 1;
        page = 0;
    } else if (!d)
        return Node::set(name, value);
    else if (name == "首选定")
        d->select(n, qMax(n, d->b));
    else if (name == "尾选定")
        d->select(qMin(n, d->a), n);
    else if (name == "内容") {
        int at = d->a;
        if (!d->replace(normal(value.toString())))
            return failed("无法改写跨表格或含复杂字段的选区");
        d->select(at, d->b);
    } else if (fontKey(name)) {
        if (!d->format(name, value))
            return failed("无法修改含复杂字段的选区格式");
    } else if (name == "对齐方式" || name == "阅读顺序") {
        for (int i = d->index(d->a); i <= d->index(d->b); ++i) {
            auto p = first(d->blocks.at(i).element, "w:pPr");
            if (name == "对齐方式")
                property(p, "jc", alignments.value(n, "left"));
            else
                property(p, "bidi", n ? "1" : "0");
        }
    } else if (margins.contains(name) || name == "页高" || name == "页宽" || name == "页面方向" ||
               name == "纸张大小" || name == "分节符类型" || name == "垂直对齐方式" ||
               name == "首页送纸盒" || name == "其他页送纸盒") {
        auto section = ensure(d->body(), "w:sectPr");
        auto size = ensure(section, "w:pgSz");
        if (name == "页宽" || name == "页高")
            size.setAttribute(name == "页宽" ? "w:w" : "w:h", qBound(1, n, 1584) * 20);
        else if (name == "页面方向") {
            auto width = size.attribute("w:w", "11906"), height = size.attribute("w:h", "16838");
            if ((width.toInt() > height.toInt()) != bool(n)) {
                size.setAttribute("w:w", height);
                size.setAttribute("w:h", width);
            }
            size.setAttribute("w:orient", n ? "landscape" : "portrait");
        } else if (name == "分节符类型")
            property(section, "type", sections.value(n, "nextPage"));
        else if (name == "垂直对齐方式")
            property(section, "vAlign", verticals.value(n, "top"));
        else if (name == "首页送纸盒" || name == "其他页送纸盒")
            ensure(section, "w:paperSrc").setAttribute(name == "首页送纸盒" ? "w:first" : "w:other", n);
        else if (name == "纸张大小")
            size.setAttribute("w:code", qBound(0, n, 65535));
        else
            ensure(section, "w:pgMar").setAttribute("w:" + margins.value(name), 20 * qBound(0, n, 1584));
    } else
        return Node::set(name, value);
    if (auto activeFile = file())
        page = activeFile->index(activeFile->a) / 40;
    changed();
    return true;
}
bool Documents::move(int op, const QVariantList &args) {
    auto d = file();
    int unit = arg(args, 0), count = qBound(-1000000, arg(args, 1), 1000000);
    bool extend = arg(args, 2) != 0, back = op == 21 || op == 23;
    if (count < 0) {
        count = -count;
        back = !back;
    }
    int at = extend ? (back ? d->a : d->b) : d->b;
    if (unit == 1 || unit == 2 || unit == 3) {
        QTextBoundaryFinder finder(unit == 1   ? QTextBoundaryFinder::Grapheme
                                   : unit == 2 ? QTextBoundaryFinder::Word
                                               : QTextBoundaryFinder::Sentence,
                                   d->text);
        finder.setPosition(at);
        while (count > 0) {
            int next = back ? finder.toPreviousBoundary() : finder.toNextBoundary();
            if (next < 0) {
                at = back ? 0 : d->text.size();
                break;
            }
            at = next;
            if (unit != 2 || finder.boundaryReasons().testFlag(QTextBoundaryFinder::StartOfItem))
                --count;
        }
    } else if (unit == 4 || unit == 5 || unit == 7 || unit == 10 || unit == 12) {
        int block = d->index(at), offset = unit == 5 ? at - d->blocks.at(block).begin : 0;
        int target = block + (back ? -1 : 1) * count * (unit == 7 ? 40 : 1);
        if (target < 0)
            at = 0;
        else if (target >= d->blocks.size())
            at = d->text.size();
        else
            at = qMin(d->blocks.at(target).end, d->blocks.at(target).begin + offset);
    } else if (unit == 6)
        at = back ? 0 : d->text.size();
    else
        return failed("仅支持按字符、词、句子、段落或行移动");
    if (extend)
        d->select(back ? d->b : d->a, at);
    else
        d->select(at, at);
    return true;
}
bool Documents::jump(const QVariantList &args) {
    auto d = file();
    auto kind = arg(args, 0), direction = arg(args, 1), n = qBound(1, arg(args, 2), 1000000);
    int at = 0;
    if (kind == 12)
        at = qRound(d->text.size() * qBound(0, arg(args, 2), 100) / 100.);
    else if (kind == -1) {
        bool found = false;
        for (const auto &block : qAsConst(d->blocks)) {
            for (auto entry : children(block.element, "bookmarkStart"))
                if (entry.attribute("w:name") == string(args, 3)) {
                    at = block.begin;
                    found = true;
                    break;
                }
            if (found)
                break;
        }
        if (!found)
            return failed("标签不存在");
    } else if (kind == 0 || kind == 1 || kind == 3) {
        int stride = kind == 1 ? 40 : 1;
        int pos = (n - 1) * stride;
        if (direction == -1)
            pos = d->blocks.size() - 1 - pos;
        else if (direction == 2 || direction == 3)
            pos = d->index(d->a) + (direction == 3 ? -n : n) * stride;
        at = d->blocks.at(qBound(0, pos, d->blocks.size() - 1)).begin;
    } else
        return failed("仅支持转到标签、段落、页面、行或百分比");
    d->select(at, at);
    return true;
}
bool Documents::execute(int op, const QVariantList &args) {
    if (op == 11)
        return open();
    if (op == 12)
        return !path(args).isEmpty() && open(path(args));
    auto d = file();
    if (!d)
        return failed("请先添加或打开文档");
    switch (op) {
        case 13: {
            auto name = path(args);
            if (extension(name) == "txt")
                return saveLocal(name, d->text.toUtf8()) || failed("无法保存 UTF-8 文本");
            if (extension(name) != "docx")
                return failed("仅支持保存 DOCX 和 TXT，不写入旧式 DOC 文件");
            return d->package.save(name) || failed("无法保存 DOCX 文档");
        }
        case 14:
            return print(1, 0, {}, 1, false, true);
        case 15:
            hide();
            return true;
        case 17:
            focus();
            return true;
        case 18: {
            auto mode = arg(args, 0);
            if (mode < 0 || mode > 2)
                return failed("输入类型应为文本、回车或退格");
            if (mode == 2 && d->a == d->b && d->a > 0)
                move(21, {1, 1, 1});
            if (!d->replace(mode == 0 ? normal(string(args, 1)) : mode == 1 ? "\n" : ""))
                return failed("无法改写跨表格或含复杂字段的选区");
            break;
        }
        case 19:
            d->select(0, d->text.size());
            break;
        case 20:
            if (!jump(args))
                return false;
            break;
        case 21:
        case 22:
        case 23:
        case 24:
            if (!move(op, args))
                return false;
            break;
        case 32: {
            if (closing)
                return false;
            QScopedValueRollback<bool> guard(closing, true);
            fire("文档即将关闭");
            docs.removeOne(d);
            active = qMin(active, docs.size() - 1);
            page = 0;
            if (docs.isEmpty())
                hide();
            return true;
        }
        default:
            return false;
    }
    page = d->index(d->a) / 40;
    return true;
}

bool Documents::shape(int op, const QVariantList &args) {
    auto d = file();
    if (!d)
        return failed("请先添加文档");
    auto root = d->root();
    auto p = d->blocks.at(d->index(d->a)).element;
    int index = descendants(root, "pict").size() + descendants(root, "drawing").size() + 1;
    if (index > maxShapes || string(args).size() > 65536)
        return failed("图形数量或文本长度超限");
    auto id = QString::number(index);
    if (op == 28) {
        if (arg(args, 1) || !arg(args, 2))
            return failed("只支持嵌入本地图片");
        auto rid = d->package.addPicture(documentName, path(args));
        if (rid.isEmpty())
            return failed("未能读取本地图片");
        root.setAttribute("xmlns:r", relNs);
        root.setAttribute("xmlns:a", drawNs);
        root.setAttribute("xmlns:pic", pictureNs);
        root.setAttribute("xmlns:wp", anchorNs);
        auto rect = position(args, 3);
        auto drawing = append(append(p, "w:r"), "w:drawing");
        auto anchor = append(drawing, "wp:anchor",
                             {{"simplePos", "0"},
                              {"relativeHeight", id},
                              {"behindDoc", "0"},
                              {"locked", "0"},
                              {"layoutInCell", "1"},
                              {"allowOverlap", "1"}});
        append(anchor, "wp:simplePos", {{"x", "0"}, {"y", "0"}});
        setText(append(append(anchor, "wp:positionH", {{"relativeFrom", "page"}}), "wp:posOffset"),
                emu(rect.left()));
        setText(append(append(anchor, "wp:positionV", {{"relativeFrom", "page"}}), "wp:posOffset"),
                emu(rect.top()));
        Attrs size{{"cx", emu(rect.width())}, {"cy", emu(rect.height())}};
        append(anchor, "wp:extent", size);
        append(anchor, "wp:wrapNone");
        append(anchor, "wp:docPr", {{"id", id}, {"name", "图片 " + id}});
        auto graphic = append(append(anchor, "a:graphic"), "a:graphicData", {{"uri", pictureNs}});
        auto pic = append(graphic, "pic:pic"), nv = append(pic, "pic:nvPicPr");
        append(nv, "pic:cNvPr", {{"id", id}, {"name", "图片 " + id}});
        append(nv, "pic:cNvPicPr");
        auto fill = append(pic, "pic:blipFill");
        append(fill, "a:blip", {{"r:embed", rid}});
        append(append(fill, "a:stretch"), "a:fillRect");
        auto shape = append(pic, "pic:spPr"), xfrm = append(shape, "a:xfrm");
        append(xfrm, "a:off", {{"x", "0"}, {"y", "0"}});
        append(xfrm, "a:ext", size);
        append(append(shape, "a:prstGeom", {{"prst", "rect"}}), "a:avLst");
    } else {
        if (op < 29 || op > 31)
            return false;
        auto rect = position(args, op == 29 ? 1 : op == 30 ? 2 : 6);
        auto text = string(args);
        int size = qBound(1, arg(args, 3), 409);
        if (op == 31)
            rect.setSize(QSizeF(qBound(20., text.size() * size * .9, 1500.), size * 1.5));
        root.setAttribute("xmlns:v", vmlNs);
        auto group = append(append(p, "w:r"), "w:pict");
        auto style =
            QString("position:absolute;margin-left:%1pt;margin-top:%2pt;width:%3pt;height:%4pt;"
                    "mso-position-horizontal-relative:page;mso-position-vertical-relative:page")
                .arg(number(rect.left()), number(rect.top()), number(rect.width()), number(rect.height()));
        auto tag = op == 29 && arg(args, 0) == 9   ? "v:oval"
                   : op == 29 && arg(args, 0) == 5 ? "v:roundrect"
                                                   : "v:rect";
        auto shape = append(group, tag,
                            {{"id", "shape" + id},
                             {"style", style},
                             {"filled", op == 29 ? "t" : "f"},
                             {"stroked", op == 29 ? "t" : "f"}});
        if (op == 29)
            shape.setAttribute("fillcolor", "#4472C4");
        else {
            auto box = append(shape, "v:textbox");
            if (op == 30 && arg(args, 1) >= 2 && arg(args, 1) <= 5)
                box.setAttribute("style", "layout-flow:vertical");
            auto content = append(append(box, "w:txbxContent"), "w:p");
            auto fmt = p.ownerDocument().createElement("w:rPr");
            if (op == 31) {
                writeFont(fmt, "字体名", string(args, 2));
                writeFont(fmt, "字体大小", size);
                writeFont(fmt, "字体加粗", arg(args, 4));
                writeFont(fmt, "倾斜", arg(args, 5));
                writeFont(fmt, "阴影", 1);
            }
            textRun(content, normal(text), fmt);
        }
    }
    d->reindex();
    changed();
    return true;
}
class Shapes final : public Node {
public:
    Shapes() : Node(Kind::Shapes) {}
    bool execute(int op, const QVariantList &args) override {
        auto docs = std::static_pointer_cast<Documents>(owner);
        return docs->shape(op, args) || failed(docs->errorMessage);
    }
};

void Documents::draw(QPainter &p, const QRectF &rect, int index) const {
    auto d = file();
    if (!d || index < 0 || index >= pageCount() || rect.isEmpty())
        return;
    auto size = child(child(d->body(), "sectPr"), "pgSz");
    auto width = qBound(50., size.attribute("w:w", "11906").toDouble() / 20., 1584.);
    auto height = qBound(50., size.attribute("w:h", "16838").toDouble() / 20., 1584.);
    auto scale = qMin(rect.width() / width, rect.height() / height);
    p.save();
    p.translate(rect.center() - QPointF(width, height) * (scale / 2));
    p.scale(scale, scale);
    p.setClipRect(QRectF(0, 0, width, height));
    p.fillRect(QRectF(0, 0, width, height), Qt::white);
    auto left = qBound(0, get("左边界距离").toInt(), int(width * .4));
    auto right = qBound(0, get("右边界距离").toInt(), int(width * .4));
    auto top = qBound(0, get("顶边界距离").toInt(), int(height * .4));
    double y = top;
    int budget = 64;
    for (int i = index * 40; i < qMin(d->blocks.size(), index * 40 + 40); ++i) {
        const auto &block = d->blocks.at(i);
        double x = left;
        for (const auto &r : block.runs) {
            if (r.end > r.begin && x < width - right) {
                auto fmt = child(r.element, "rPr");
                if (fontValue(fmt, "字体隐藏").toBool())
                    continue;
                QFont font(fontValue(fmt, "字体名").toString());
                font.setPixelSize(qBound(1, fontValue(fmt, "字体大小").toInt(), 256));
                font.setBold(fontValue(fmt, "字体加粗").toBool());
                font.setItalic(fontValue(fmt, "倾斜").toBool());
                font.setUnderline(fontValue(fmt, "下划线").toInt() > 0);
                font.setStrikeOut(fontValue(fmt, "删除线").toBool());
                p.setFont(font);
                p.setPen(QColor("#" + colorName(fontValue(fmt, "字体颜色").toInt())));
                auto text = d->text.mid(r.begin, qMin(4096, r.end - r.begin));
                p.drawText(QRectF(x, y, width - right - x, font.pixelSize() * 1.5),
                           Qt::TextSingleLine | Qt::AlignTop, text);
                x += p.fontMetrics().horizontalAdvance(text);
            }
            if (budget > 0)
                for (auto drawing : children(r.element, "drawing")) {
                    if (--budget < 0)
                        break;
                    auto anchor = drawing.firstChildElement();
                    auto size = child(anchor, "extent");
                    auto image = d->package.image(
                        documentName, descendants(anchor, "blip").value(0).attribute("r:embed"));
                    double h = points(child(anchor, "positionH").text()),
                           v = points(child(anchor, "positionV").text());
                    p.drawImage(QRectF(h, v, points(size.attribute("cx")), points(size.attribute("cy"))),
                                image);
                }
        }
        y += (height - top * 2.) / 40;
    }
    p.restore();
}
} // namespace

std::shared_ptr<Node> wordNode(Kind kind) {
    if (kind == Kind::Shapes)
        return std::make_shared<Shapes>();
    return std::make_shared<Documents>();
}
} // namespace e::office
