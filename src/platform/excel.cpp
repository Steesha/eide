#include "office.hpp"
#include <cmath>

namespace e::office {
namespace {
const QString book = "xl/workbook.xml";
const QString sheetMime = officeMime + "spreadsheetml.worksheet+xml";
const QString xdr = "http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing";
const QString chartNs = "http://schemas.openxmlformats.org/drawingml/2006/chart";
constexpr int maxCells = 150000, maxRange = 65536;
struct Address {
    int row = 1, col = 1;
    bool valid() const { return row >= 1 && row <= 1048576 && col >= 1 && col <= 16384; }
    QString name(bool absolute = false) const {
        QString s;
        for (int n = col; n > 0; n = (n - 1) / 26)
            s.prepend(QChar('A' + (n - 1) % 26));
        if (absolute)
            s = "$" + s + "$";
        return s + QString::number(row);
    }
    static Address parse(QString name) {
        name = name.trimmed().toUpper().remove('$');
        if (name.size() < 2 || name.size() > 10)
            return {0, 0};
        int n = 0, i = 0;
        while (i < name.size() && name[i] >= 'A' && name[i] <= 'Z') {
            if (i == 3)
                return {0, 0};
            n = n * 26 + name.at(i++).unicode() - 'A' + 1;
        }
        if (i == name.size() || name.at(i) == '0')
            return {0, 0};
        for (int j = i; j < name.size(); ++j)
            if (name.at(j) < '0' || name.at(j) > '9')
                return {0, 0};
        return {name.mid(i).toInt(), n};
    }
};
struct Range {
    Address a, b;
    bool valid() const {
        return a.valid() && b.valid() && a.row <= b.row && a.col <= b.col &&
               qint64(b.row - a.row + 1) * (b.col - a.col + 1) <= maxRange;
    }
    QString name() const { return a.name() == b.name() ? a.name() : a.name() + ":" + b.name(); }
    bool intersects(const Range &s) const {
        return a.row <= s.b.row && a.col <= s.b.col && b.row >= s.a.row && b.col >= s.a.col;
    }
    static Range parse(const QString &name) {
        if (name.count(':') > 1)
            return {{0, 0}, {0, 0}};
        return {Address::parse(name.section(':', 0, 0)), Address::parse(name.section(':', -1))};
    }
};
void count(Element parent) {
    parent.setAttribute("count", children(parent).size());
}
Element field(Element parent, const QString &name, const QString &value) {
    return append(parent, name, {{"val", value}});
}
void makeStyles(Package &package, const QString &name) {
    auto doc = xml("styleSheet", {{"xmlns", sheetNs}});
    auto root = doc.documentElement();
    auto fonts = append(root, "fonts", {{"count", "1"}});
    auto normal = append(fonts, "font");
    field(normal, "sz", "11");
    field(normal, "name", "Calibri");
    auto fills = append(root, "fills", {{"count", "2"}});
    for (auto name : {"none", "gray125"})
        append(append(fills, "fill"), "patternFill", {{"patternType", name}});
    auto border = append(append(root, "borders", {{"count", "1"}}), "border");
    for (auto side : {"left", "right", "top", "bottom", "diagonal"})
        append(border, side);
    Attrs base{{"numFmtId", "0"}, {"fontId", "0"}, {"fillId", "0"}, {"borderId", "0"}};
    append(append(root, "cellStyleXfs", {{"count", "1"}}), "xf", base);
    base["xfId"] = "0";
    append(append(root, "cellXfs", {{"count", "1"}}), "xf", base);
    append(append(root, "cellStyles", {{"count", "1"}}), "cellStyle",
           {{"name", "Normal"}, {"xfId", "0"}, {"builtinId", "0"}});
    package.put(name, doc, officeMime + "spreadsheetml.styles+xml");
    package.link(book, "styles", name);
}
// Insert worksheet children in schema order, including when the source
// document contains a print setup, drawing or extension list.
Element section(Element sheet, QString name) {
    auto e = child(sheet, name);
    if (!e.isNull())
        return e;
    static const QStringList order =
        QString(
            "sheetPr dimension sheetViews sheetFormatPr cols sheetData sheetCalcPr "
            "sheetProtection protectedRanges scenarios autoFilter sortState dataConsolidate customSheetViews mergeCells "
            "phoneticPr conditionalFormatting dataValidations hyperlinks printOptions pageMargins pageSetup headerFooter "
            "rowBreaks colBreaks customProperties cellWatches ignoredErrors smartTags drawing legacyDrawing legacyDrawingHF "
            "picture oleObjects controls webPublishItems tableParts extLst")
            .split(' ');
    auto idx = order.indexOf(name);
    for (auto element : children(sheet))
        if (order.indexOf(localName(element)) > idx) {
            auto result = sheet.ownerDocument().createElement(name);
            sheet.insertBefore(result, element);
            return result;
        }
    return append(sheet, name);
}
struct Sheet {
    Element descriptor, root;
    QString path;
    QMap<int, Element> rows;
    QMap<int, QMap<int, Element>> cells;
    int maxRow = 0, maxCol = 0;
    QString name() const { return descriptor.attribute("name"); }
    Element find(Address a) const { return cells.value(a.row).value(a.col); }
    Element row(int index) {
        auto next = rows.lowerBound(index);
        if (next != rows.end() && next.key() == index)
            return next.value();
        auto parent = section(root, "sheetData");
        auto entry = root.ownerDocument().createElement("row");
        entry.setAttribute("r", index);
        if (next == rows.end())
            parent.appendChild(entry);
        else
            parent.insertBefore(entry, next.value());
        rows.insert(index, entry);
        return entry;
    }
    Element make(Address a) {
        auto &line = cells[a.row];
        auto next = line.lowerBound(a.col);
        if (next != line.end() && next.key() == a.col)
            return next.value();
        auto parent = row(a.row);
        auto entry = root.ownerDocument().createElement("c");
        entry.setAttribute("r", a.name());
        if (next == line.end())
            parent.appendChild(entry);
        else
            parent.insertBefore(entry, next.value());
        line.insert(a.col, entry);
        maxRow = qMax(a.row, maxRow);
        maxCol = qMax(a.col, maxCol);
        return entry;
    }
    bool load(int &total) {
        if (localName(root) != "worksheet")
            return false;
        int index = 0;
        for (auto row : children(child(root, "sheetData"), "row")) {
            index = row.attribute("r", QString::number(index + 1)).toInt();
            if (index <= 0 || index > 1048576 || rows.contains(index))
                return false;
            rows.insert(index, row);
            int col = 0;
            for (auto cell : children(row, "c")) {
                auto at =
                    cell.hasAttribute("r") ? Address::parse(cell.attribute("r")) : Address{index, col + 1};
                if (!at.valid() || at.row != index || cells[index].contains(at.col) || ++total > maxCells)
                    return false;
                col = at.col;
                cells[index][col] = cell;
                maxRow = qMax(index, maxRow);
                maxCol = qMax(col, maxCol);
            }
        }
        return true;
    }
    void setWidth(int first, int last, double size) {
        auto cols = section(root, "cols");
        auto entries = children(cols, "col");
        for (auto col : entries) {
            int a = col.attribute("min").toInt(), b = col.attribute("max").toInt();
            if (b < first || a > last)
                continue;
            if (a < first) {
                auto left = col.cloneNode().toElement();
                left.setAttribute("max", first - 1);
                cols.insertBefore(left, col);
            }
            if (b > last) {
                auto right = col.cloneNode().toElement();
                right.setAttribute("min", last + 1);
                cols.insertAfter(right, col);
            }
            cols.removeChild(col);
        }
        auto col = append(cols, "col",
                          {{"min", QString::number(first)},
                           {"max", QString::number(last)},
                           {"width", number(qBound(0., size, 255.))},
                           {"customWidth", "1"}});
        for (auto existing : children(cols, "col"))
            if (existing.attribute("min").toInt() > first) {
                cols.insertBefore(col, existing);
                break;
            }
    }
    double width(int column) const {
        for (auto col : children(child(root, "cols"), "col"))
            if (col.attribute("min").toInt() <= column && col.attribute("max").toInt() >= column)
                return col.attribute("width").toDouble();
        return child(root, "sheetFormatPr").attribute("defaultColWidth", "8.43").toDouble();
    }
};
class Workbook final : public Node {
    Package package;
    QVector<Sheet> sheets;
    QStringList shared;
    QString styles;
    int active = -1, total = 0;
    Address start;
    QString tail;
    Sheet *current() { return active >= 0 && active < sheets.size() ? &sheets[active] : nullptr; }
    const Sheet *current() const {
        return active >= 0 && active < sheets.size() ? &sheets.at(active) : nullptr;
    }
    Range area() const { return {start, tail.isEmpty() ? start : Address::parse(tail)}; }
    bool sheet(int index) {
        if (index < 0 || index >= sheets.size())
            return false;
        active = index;
        auto view = child(child(package.root(book), "bookViews"), "workbookView");
        if (!view.isNull())
            view.setAttribute("activeTab", active);
        return true;
    }
    bool addSheet() {
        if (sheets.size() >= maxPages)
            return false;
        auto name = package.unused("xl/worksheets/sheet%1.xml");
        if (name.isEmpty())
            return false;
        auto doc = xml("worksheet", {{"xmlns", sheetNs}, {"xmlns:r", relNs}});
        auto root = doc.documentElement();
        append(root, "sheetData");
        package.put(name, doc, sheetMime);
        auto id = package.link(book, "worksheet", name);
        int next = 1;
        QSet<QString> used;
        for (const auto &s : sheets) {
            auto val = s.descriptor.attribute("sheetId").toInt();
            if (val >= next && val < INT_MAX)
                next = val + 1;
            used.insert(s.name().toCaseFolded());
        }
        int index = sheets.size() + 1;
        while (used.contains("sheet" + QString::number(index)))
            ++index;
        auto desc = append(
            child(package.root(book), "sheets"), "sheet",
            {{"name", "Sheet" + QString::number(index)}, {"sheetId", QString::number(next)}, {"r:id", id}});
        Sheet s;
        s.descriptor = desc;
        s.root = root;
        s.path = name;
        sheets.append(s);
        return sheet(sheets.size() - 1);
    }
    QString read(const Element &cell) const {
        auto t = cell.attribute("t");
        if (t == "inlineStr")
            return joinedText(child(cell, "is"));
        auto value = child(cell, "v").text();
        if (t == "s")
            return shared.value(value.toInt());
        if (t == "b")
            return value == "1" ? "真" : "假";
        return value;
    }
    bool write(Element cell, const QString &value) {
        removeChildren(cell, "f");
        removeChildren(cell, "v");
        removeChildren(cell, "is");
        cell.removeAttribute("t");
        if (value.isEmpty())
            return true;
        static const QRegularExpression numeric("^-?(?:0|[1-9][0-9]*)(?:\\.[0-9]+)?(?:[Ee][+-]?[0-9]+)?$");
        if (value.size() <= 15 && numeric.match(value).hasMatch()) {
            setText(append(cell, "v"), value);
        } else {
            cell.setAttribute("t", "inlineStr");
            auto text = append(append(cell, "is"), "t", {{"xml:space", "preserve"}});
            setText(text, value);
        }
        return true;
    }
    Element cell(Sheet &s, Address at) {
        auto existing = s.find(at);
        if (!existing.isNull())
            return existing;
        if (total >= maxCells)
            return {};
        ++total;
        return s.make(at);
    }
    template <class F> bool updateRange(F visit) {
        auto region = area();
        auto s = current();
        if (!s || !region.valid())
            return failed("请选择有效的单元格区域，每次最多 65536 格");
        int additions = 0;
        for (int r = region.a.row; r <= region.b.row; ++r)
            for (int c = region.a.col; c <= region.b.col; ++c)
                if (s->find({r, c}).isNull())
                    ++additions;
        if (additions > maxCells - total)
            return failed("工作簿单元格数量超限");
        for (int r = region.a.row; r <= region.b.row; ++r)
            for (int c = region.a.col; c <= region.b.col; ++c)
                if (!visit(cell(*s, {r, c})))
                    return false;
        return true;
    }
    bool load(const QString &file);
    bool save(const QString &file);
    bool csv(const QString &file, bool reading);
    QVariant style(const QString &name, Element cell) const;
    bool format(const QString &name, const QVariant &value);
    Element drawing(QRectF rect, QString &source);
    bool addImage(const QVariantList &args);

public:
    Workbook() : Node(Kind::Workbook) {}
    bool initialize(bool add) override {
        clear();
        auto doc = xml("workbook", {{"xmlns", sheetNs}, {"xmlns:r", relNs}});
        append(append(doc.documentElement(), "bookViews"), "workbookView");
        append(doc.documentElement(), "sheets");
        package.init(book, doc, officeMime + "spreadsheetml.sheet.main+xml");
        styles = "xl/styles.xml";
        makeStyles(package, styles);
        return !add || addSheet();
    }
    void clear() override {
        package = {};
        sheets.clear();
        shared.clear();
        active = -1;
        total = 0;
        start = {};
        tail.clear();
    }
    int pageCount() const override { return sheets.size(); }
    QSize extent() const {
        auto s = current();
        return s ? QSize(s->maxCol, s->maxRow) : QSize();
    }
    int pageIndex() const override { return active; }
    bool go(int index) override { return sheet(index); }
    void draw(QPainter &, const QRectF &, int) const override;
    QVariant get(const QString &name) const override;
    bool set(const QString &name, const QVariant &value) override;
    bool execute(int op, const QVariantList &args) override;
    bool addChart(const QVariantMap &options, const QMap<int, QPair<QString, int>> &series);
};

bool Workbook::csv(const QString &file, bool reading) {
    QChar separator = extension(file) == "tsv" ? '\t' : ',';
    auto s = current();
    if (!s)
        return false;
    if (!reading) {
        if (qint64(s->maxRow) * s->maxCol > 1000000)
            return false;
        QByteArray output("\xef\xbb\xbf");
        for (int r = 1; r <= s->maxRow; ++r) {
            for (int c = 1; c <= s->maxCol; ++c) {
                if (c > 1)
                    output += separator.toLatin1();
                auto value = read(s->find({r, c}));
                if (value.contains('"') || value.contains(separator) || value.contains('\n') ||
                    value.contains('\r'))
                    value = '"' + value.replace("\"", "\"\"") + '"';
                output += value.toUtf8();
                if (output.size() > maxPartBytes)
                    return false;
            }
            output += "\r\n";
        }
        return saveLocal(file, output);
    }
    QString data;
    if (!readText(file, data))
        return false;
    Address at;
    bool quoted = false, closed = false;
    QString value;
    auto emitCell = [&] {
        if (!at.valid() || value.size() > 32767 || total >= maxCells)
            return false;
        if (!value.isEmpty() && !write(cell(*s, at), value))
            return false;
        value.clear();
        closed = false;
        ++at.col;
        return true;
    };
    for (int i = 0; i < data.size(); ++i) {
        auto c = data.at(i);
        if (quoted) {
            if (c != '"')
                value += c;
            else if (i + 1 < data.size() && data.at(i + 1) == '"') {
                value += '"';
                ++i;
            } else {
                quoted = false;
                closed = true;
            }
        } else if (c == separator || c == '\n' || c == '\r') {
            if (!emitCell())
                return false;
            if (c != separator) {
                if (c == '\r' && i + 1 < data.size() && data.at(i + 1) == '\n')
                    ++i;
                ++at.row;
                at.col = 1;
            }
        } else if (c == '"' && value.isEmpty() && !closed)
            quoted = true;
        else if (closed)
            return false;
        else
            value += c;
        if (value.size() > 32767)
            return false;
    }
    return !quoted && (value.isEmpty() || emitCell());
}
bool Workbook::load(const QString &file) {
    auto suffix = extension(file);
    Workbook incoming;
    if (suffix == "csv" || suffix == "tsv") {
        if (!incoming.initialize(true) || !incoming.csv(file, true))
            return failed("无法读取分隔文本表格");
    } else {
        if (suffix != "xlsx")
            return failed("仅支持本地 XLSX、CSV 和 TSV，不支持旧式 XLS 或宏工作簿");
        if (!incoming.package.open(file, book))
            return failed("无法读取工作簿，请检查文档格式、宏和外部关系");
        auto root = incoming.package.root(book);
        if (localName(root) != "workbook")
            return false;
        auto parts = children(child(root, "sheets"), "sheet");
        if (parts.isEmpty() || parts.size() > maxPages)
            return false;
        for (auto entry : parts) {
            Sheet s;
            s.path = incoming.package.target(book, entry.attribute("r:id"));
            s.descriptor = entry;
            s.root = incoming.package.root(s.path);
            if (!s.load(incoming.total))
                return false;
            incoming.sheets.append(std::move(s));
        }
        incoming.styles = incoming.package.byType(book, "styles");
        if (incoming.styles.isEmpty()) {
            incoming.styles = "xl/styles.xml";
            makeStyles(incoming.package, incoming.styles);
        }
        auto sharedRoot = incoming.package.root(incoming.package.byType(book, "sharedStrings"));
        for (auto item : children(sharedRoot, "si"))
            incoming.shared << joinedText(item);
        int index = child(child(root, "bookViews"), "workbookView").attribute("activeTab").toInt();
        incoming.active = qBound(0, index, incoming.sheets.size() - 1);
    }
    package = std::move(incoming.package);
    sheets = std::move(incoming.sheets);
    total = incoming.total;
    active = incoming.active;
    shared = std::move(incoming.shared);
    styles = incoming.styles;
    start = {};
    tail.clear();
    focus();
    fire("工作簿打开");
    return true;
}
bool Workbook::save(const QString &file) {
    if (!current())
        return failed("没有可保存的工作表");
    auto suffix = extension(file);
    if (suffix == "csv" || suffix == "tsv")
        return csv(file, false) || failed("无法保存分隔文本表格");
    if (suffix != "xlsx")
        return failed("仅支持保存 XLSX、CSV 或 TSV，不写入旧式 XLS 文件");
    for (auto &s : sheets) {
        auto last = Address{qMax(1, s.maxRow), qMax(1, s.maxCol)};
        section(s.root, "dimension").setAttribute("ref", "A1:" + last.name());
    }
    return package.save(file) || failed("无法保存 XLSX 工作簿");
}

const QMap<QString, QString> fontFlags{{"字体加粗", "b"},
                                       {"字体倾斜", "i"},
                                       {"字体阴影", "shadow"},
                                       {"字体穿透线", "strike"},
                                       {"字体下标线", "u"}};
const QStringList horizontal{"general", "left",    "center",           "right",
                             "fill",    "justify", "centerContinuous", "distributed"};
const QStringList vertical{"top", "center", "bottom", "justify", "distributed"};
QVariant Workbook::style(const QString &name, Element cell) const {
    auto table = package.root(styles);
    auto xf = children(child(table, "cellXfs"), "xf").value(cell.attribute("s").toInt());
    auto font = children(child(table, "fonts"), "font").value(xf.attribute("fontId").toInt());
    auto alignment = child(xf, "alignment");
    if (name == "内容格式") {
        int id = xf.attribute("numFmtId").toInt();
        for (auto fmt : children(child(table, "numFmts"), "numFmt"))
            if (fmt.attribute("numFmtId").toInt() == id)
                return fmt.attribute("formatCode");
        static const QMap<int, QString> builtins{{0, "General"},  {1, "0"},  {2, "0.00"}, {3, "#,##0"},
                                                 {4, "#,##0.00"}, {9, "0%"}, {49, "@"}};
        return builtins.value(id);
    }
    if (name == "字体名")
        return child(font, "name").attribute("val", "Calibri");
    if (name == "字体大小")
        return child(font, "sz").attribute("val", "11").toInt();
    if (name == "字体颜色")
        return colorValue(child(font, "color").attribute("rgb", "000000"));
    if (name == "字体上标" || name == "字体下标")
        return child(font, "vertAlign").attribute("val") ==
               (name == "字体上标" ? "superscript" : "subscript");
    if (fontFlags.contains(name)) {
        auto element = child(font, fontFlags[name]);
        return !element.isNull() && element.attribute("val", "1") != "0";
    }
    if (name == "缩进量")
        return alignment.attribute("indent").toInt();
    if (name == "是否缩进")
        return alignment.attribute("indent").toInt() > 0;
    if (name == "水平对齐方式")
        return horizontal.indexOf(alignment.attribute("horizontal", "general"));
    if (name == "垂直对齐方式")
        return vertical.indexOf(alignment.attribute("vertical", "bottom"));
    if (name == "是否适应列宽")
        return alignment.attribute("shrinkToFit") == "1";
    if (name == "是否自动换行")
        return alignment.attribute("wrapText") == "1";
    if (name == "阅读顺序")
        return alignment.attribute("readingOrder").toInt();
    return {};
}
bool Workbook::format(const QString &name, const QVariant &value) {
    auto root = package.root(styles);
    auto xfs = child(root, "cellXfs"), fonts = child(root, "fonts"), borders = child(root, "borders");
    auto formats = children(xfs, "xf"), fontItems = children(fonts, "font");
    if (formats.isEmpty() || fontItems.isEmpty())
        return false;
    QMap<int, int> mapping;
    return updateRange([&](Element cell) {
        int old = cell.attribute("s").toInt();
        if (!mapping.contains(old)) {
            if (formats.size() + mapping.size() >= 64000)
                return false;
            auto xf = formats.value(old, formats.first()).cloneNode().toElement();
            if (name == "内容格式") {
                auto set = child(root, "numFmts");
                if (set.isNull()) {
                    set = root.ownerDocument().createElement("numFmts");
                    root.insertBefore(set, root.firstChild());
                }
                int id = 164;
                for (auto entry : children(set, "numFmt")) {
                    int existing = entry.attribute("numFmtId").toInt();
                    if (existing >= id && existing < 65535)
                        id = existing + 1;
                }
                append(set, "numFmt",
                       {{"numFmtId", QString::number(id)}, {"formatCode", value.toString().left(255)}});
                count(set);
                xf.setAttribute("numFmtId", id);
                xf.setAttribute("applyNumberFormat", "1");
            } else if (name == "边框") {
                auto args = value.toList();
                auto border = append(borders, "border");
                for (auto side : {"left", "right", "top", "bottom"}) {
                    auto line = append(border, side);
                    if (arg(args, 0)) {
                        auto style = arg(args, 0) == -4119   ? "double"
                                     : arg(args, 0) == -4115 ? "dashed"
                                     : arg(args, 1) >= 4     ? "thick"
                                                             : "thin";
                        line.setAttribute("style", style);
                        append(line, "color", {{"rgb", "FF" + colorName(arg(args, 2))}});
                    }
                }
                append(border, "diagonal");
                count(borders);
                xf.setAttribute("borderId", children(borders, "border").size() - 1);
                xf.setAttribute("applyBorder", "1");
            } else if (name.startsWith("字体")) {
                auto font = fontItems.value(xf.attribute("fontId").toInt(), fontItems.first())
                                .cloneNode()
                                .toElement();
                if (fontFlags.contains(name)) {
                    auto label = fontFlags.value(name);
                    removeChildren(font, label);
                    if (value.toBool())
                        append(font, label);
                } else if (name == "字体名")
                    ensure(font, "name").setAttribute("val", value.toString().left(255));
                else if (name == "字体大小")
                    ensure(font, "sz").setAttribute("val", qBound(1, value.toInt(), 409));
                else if (name == "字体颜色") {
                    removeChildren(font, "color");
                    append(font, "color", {{"rgb", "FF" + colorName(value.toInt())}});
                } else if (name == "字体上标" || name == "字体下标") {
                    removeChildren(font, "vertAlign");
                    if (value.toBool())
                        field(font, "vertAlign", name == "字体上标" ? "superscript" : "subscript");
                }
                fonts.appendChild(font);
                count(fonts);
                xf.setAttribute("fontId", children(fonts, "font").size() - 1);
                xf.setAttribute("applyFont", "1");
            } else {
                auto alignment = ensure(xf, "alignment");
                if (name == "是否缩进")
                    alignment.setAttribute("indent", value.toBool() ? 1 : 0);
                if (name == "缩进量")
                    alignment.setAttribute("indent", qBound(0, value.toInt(), 250));
                if (name == "水平对齐方式")
                    alignment.setAttribute("horizontal", horizontal.value(value.toInt(), "general"));
                if (name == "垂直对齐方式")
                    alignment.setAttribute("vertical", vertical.value(value.toInt(), "bottom"));
                if (name == "是否适应列宽")
                    alignment.setAttribute("shrinkToFit", int(value.toBool()));
                if (name == "是否自动换行")
                    alignment.setAttribute("wrapText", int(value.toBool()));
                if (name == "阅读顺序")
                    alignment.setAttribute("readingOrder", qBound(0, value.toInt(), 2));
                xf.setAttribute("applyAlignment", "1");
            }
            int index = formats.size() + mapping.size();
            xfs.appendChild(xf);
            xfs.setAttribute("count", index + 1);
            mapping[old] = index;
        }
        cell.setAttribute("s", mapping[old]);
        return true;
    });
}

QVariant Workbook::get(const QString &name) const {
    if (name == "表格数量")
        return sheets.size();
    if (name == "表格序号")
        return active + 1;
    if (name == "首单元格")
        return start.name();
    if (name == "尾单元格")
        return tail;
    auto s = current();
    if (!s)
        return Node::get(name);
    if (name == "表格名")
        return s->name();
    auto entry = s->find(start);
    if (name == "内容")
        return read(entry);
    auto size = child(s->root, "sheetFormatPr");
    if (name == "默认宽度")
        return size.attribute("defaultColWidth", "8.43").toDouble();
    if (name == "默认高度")
        return size.attribute("defaultRowHeight", "15").toDouble();
    if (name == "列宽")
        return qRound(s->width(start.col));
    if (name == "行高")
        return qRound(
            s->rows.value(start.row).attribute("ht", size.attribute("defaultRowHeight", "15")).toDouble());
    auto value = style(name, entry);
    return value.isValid() ? value : Node::get(name);
}
bool Workbook::set(const QString &name, const QVariant &value) {
    errorMessage.clear();
    auto s = current();
    auto text = value.toString();
    auto range = area();
    if (name == "表格序号") {
        if (value.toInt() <= 0 || !sheet(value.toInt() - 1))
            return failed("工作表序号无效");
    } else if (name == "首单元格") {
        auto address = Range::parse(text);
        if (!address.valid())
            return failed("请使用 A1 格式的单元格地址");
        start = address.a;
        if (text.contains(':'))
            tail = address.b.name();
    } else if (name == "尾单元格") {
        auto address = Address::parse(text);
        if (!text.isEmpty() && !address.valid())
            return failed("尾单元格地址无效");
        tail = text.isEmpty() ? QString() : address.name();
    } else if (!s)
        return Node::set(name, value);
    else if (name == "表格名") {
        if (text.isEmpty() || text.size() > 31 || text.startsWith('\'') || text.endsWith('\'') ||
            text.contains(QRegularExpression("[\\[\\]:*?/\\\\]")))
            return failed("工作表名称无效");
        for (const auto &sheet : qAsConst(sheets))
            if (&sheet != s && !sheet.name().compare(text, Qt::CaseInsensitive))
                return failed("工作表名称重复");
        s->descriptor.setAttribute("name", text);
    } else if (name == "背景图") {
        if (text.isEmpty())
            removeChildren(s->root, "picture");
        else {
            auto id = package.addPicture(s->path, text);
            if (id.isEmpty())
                return failed("背景图需要有效的本地图片");
            s->root.setAttribute("xmlns:r", relNs);
            section(s->root, "picture").setAttribute("r:id", id);
        }
        props[name] = text;
    } else if (name == "默认宽度" || name == "默认高度") {
        auto size = section(s->root, "sheetFormatPr");
        if (!size.hasAttribute("defaultRowHeight"))
            size.setAttribute("defaultRowHeight", "15");
        bool width = name == "默认宽度";
        size.setAttribute(width ? "defaultColWidth" : "defaultRowHeight",
                          number(qBound(0., value.toDouble(), width ? 255. : 409.)));
    } else if (name == "行高" || name == "列宽") {
        if (!range.valid())
            return failed("单元格区域无效");
        if (name == "列宽")
            s->setWidth(range.a.col, range.b.col, value.toDouble());
        else
            for (int r = range.a.row; r <= range.b.row; ++r) {
                auto row = s->row(r);
                row.setAttribute("ht", qBound(0, value.toInt(), 409));
                row.setAttribute("customHeight", 1);
            }
    } else if (name == "内容") {
        if (!range.valid() || text.size() > 32767 ||
            qint64(text.size()) * (range.b.row - range.a.row + 1) * (range.b.col - range.a.col + 1) >
                maxPartBytes)
            return failed("单元格内容或区域超限");
        if (!updateRange([&](Element e) { return write(e, text); }))
            return false;
    } else if (style(name, s->find(start)).isValid()) {
        if (!format(name, value))
            return failed("单元格格式无效");
    } else
        return Node::set(name, value);
    changed();
    return true;
}

Element Workbook::drawing(QRectF rect, QString &source) {
    auto s = current();
    auto part = section(s->root, "drawing");
    source = package.target(s->path, part.attribute("r:id"));
    if (source.isEmpty()) {
        source = package.unused("xl/drawings/drawing%1.xml");
        if (source.isEmpty())
            return {};
        package.put(source, xml("xdr:wsDr"), officeMime + "drawing+xml");
        s->root.setAttribute("xmlns:r", relNs);
        part.setAttribute("r:id", package.link(s->path, "drawing", source));
    }
    auto root = package.root(source);
    if (root.isNull() || children(root).size() >= maxShapes)
        return {};
    root.setAttribute("xmlns:xdr", xdr);
    root.setAttribute("xmlns:a", drawNs);
    root.setAttribute("xmlns:r", relNs);
    auto anchor = append(root, "xdr:absoluteAnchor");
    append(anchor, "xdr:pos", {{"x", emu(rect.left())}, {"y", emu(rect.top())}});
    append(anchor, "xdr:ext", {{"cx", emu(rect.width())}, {"cy", emu(rect.height())}});
    return anchor;
}
int drawingId(Element anchor) {
    QSet<int> ids;
    for (auto el : descendants(anchor.parentNode(), "cNvPr"))
        ids.insert(el.attribute("id").toInt());
    int id = 1;
    while (ids.contains(id))
        ++id;
    return id;
}
bool Workbook::addImage(const QVariantList &args) {
    if (arg(args, 1) || !arg(args, 2))
        return failed("只支持嵌入本地图片");
    QString source;
    auto rect = position(args, 3);
    auto anchor = drawing(rect, source);
    if (anchor.isNull())
        return false;
    auto id = package.addPicture(source, path(args));
    if (id.isEmpty()) {
        anchor.parentNode().removeChild(anchor);
        return failed("无法读取图片");
    }
    auto index = QString::number(drawingId(anchor));
    auto pic = append(anchor, "xdr:pic"), info = append(pic, "xdr:nvPicPr");
    append(info, "xdr:cNvPr", {{"id", index}, {"name", "图片 " + index}});
    append(info, "xdr:cNvPicPr");
    auto fill = append(pic, "xdr:blipFill");
    append(fill, "a:blip", {{"r:embed", id}});
    append(append(fill, "a:stretch"), "a:fillRect");
    auto shape = append(pic, "xdr:spPr");
    auto transform = append(shape, "a:xfrm");
    append(transform, "a:off", {{"x", emu(rect.x())}, {"y", emu(rect.y())}});
    append(transform, "a:ext", {{"cx", emu(rect.width())}, {"cy", emu(rect.height())}});
    append(append(shape, "a:prstGeom", {{"prst", "rect"}}), "a:avLst");
    append(anchor, "xdr:clientData");
    return true;
}
bool Workbook::execute(int op, const QVariantList &args) {
    if (op == 14)
        return load(path(args));
    if (op == 15) {
        hide();
        return initialize(false);
    }
    if (op == 21)
        return addSheet();
    auto s = current();
    if (!s)
        return failed("请先创建或打开工作表");
    auto region = area();
    if (op >= 25 && !region.valid())
        return failed("单元格区域无效");
    switch (op) {
        case 16:
            return save(path(args));
        case 17:
            return print(1, -1, {}, 1, false, true);
        case 18:
            if (arg(args, 5) && path(args, 7).isEmpty())
                return failed("请指定本地 PDF 文件名");
            return print(arg(args, 0), arg(args, 1), arg(args, 5) ? path(args, 7) : QString(), arg(args, 2),
                         arg(args, 6), arg(args, 3));
        case 19:
        case 20:
            focus();
            return true;
        case 22:
            if (sheets.size() < 2)
                return failed("至少保留一张工作表");
            for (const auto &row : qAsConst(s->cells))
                total -= row.size();
            package.unlink(book, s->descriptor.attribute("r:id"));
            package.remove(s->path);
            s->descriptor.parentNode().removeChild(s->descriptor);
            sheets.removeAt(active);
            return sheet(qMin(active, sheets.size() - 1));
        case 23: {
            auto target = string(args);
            int index = target.isEmpty() ? sheets.size() : target.toInt();
            for (int i = 0; i < sheets.size(); ++i)
                if (!sheets.at(i).name().compare(target, Qt::CaseInsensitive))
                    index = i + 1;
            if (index < 1 || index > sheets.size())
                return false;
            if (index - 1 == active)
                return true;
            auto desc = s->descriptor, other = sheets.at(index - 1).descriptor;
            auto parent = desc.parentNode();
            if (index - 1 < active)
                parent.insertBefore(desc, other);
            else
                parent.insertAfter(desc, other);
            sheets.move(active, index - 1);
            return sheet(index - 1);
        }
        case 24:
            return addImage(args);
        case 25:
            return updateRange([&](Element cell) {
                cell.removeAttribute("s");
                return write(cell, {});
            });
        case 26:
        case 27: {
            auto merged = section(s->root, "mergeCells");
            for (auto entry : children(merged, "mergeCell"))
                if (region.intersects(Range::parse(entry.attribute("ref"))))
                    merged.removeChild(entry);
            if (op == 26 && region.name().contains(':')) {
                append(merged, "mergeCell", {{"ref", region.name()}});
                for (int r = region.a.row; r <= region.b.row; ++r)
                    for (int c = region.a.col; c <= region.b.col; ++c) {
                        auto entry = s->find({r, c});
                        if (!entry.isNull() && (r != start.row || c != start.col))
                            write(entry, {});
                    }
            }
            if (merged.hasChildNodes())
                count(merged);
            else
                s->root.removeChild(merged);
            return true;
        }
        case 28: {
            auto view = ensure(section(s->root, "sheetViews"), "sheetView");
            view.setAttribute("workbookViewId", 0);
            auto selection = ensure(view, "selection");
            selection.setAttribute("activeCell", start.name());
            selection.setAttribute("sqref", region.name());
            return true;
        }
        case 29: {
            if (region.b.col - region.a.col >= 1024)
                return failed("请每次最多调整 1024 列");
            for (int c = region.a.col; c <= region.b.col; ++c) {
                int n = 1;
                for (int r = region.a.row; r <= region.b.row; ++r) {
                    auto value = read(s->find({r, c})).left(255);
                    int width = 0;
                    for (auto ch : value)
                        width += ch.unicode() < 256 ? 1 : 2;
                    n = qMax(width, n);
                }
                s->setWidth(c, c, n + 2);
            }
            return true;
        }
        case 30:
            return format("边框", args);
        default:
            return false;
    }
}

void chartTitle(Element parent, const QString &title) {
    if (title.isEmpty())
        return;
    auto rich = append(append(append(parent, "c:title"), "c:tx"), "c:rich");
    append(rich, "a:bodyPr");
    append(rich, "a:lstStyle");
    setText(append(append(append(rich, "a:p"), "a:r"), "a:t"), title.left(1024));
}
bool Workbook::addChart(const QVariantMap &props, const QMap<int, QPair<QString, int>> &series) {
    auto s = current();
    if (!s)
        return failed("图表需要工作表");
    auto get = [&](const QString &name) {
        return props.value(name).toString();
    };
    auto range = [&](QString key) {
        auto a = Address::parse(get(key + "轴首")), b = Address::parse(get(key + "轴尾"));
        return Range{a, b.valid() ? b : a};
    };
    auto y = range("Y"), x = range("X");
    if (get("Y轴首").isEmpty())
        y = area();
    if (!y.valid() || (!get("X轴首").isEmpty() && !x.valid()))
        return failed("图表数据区域无效");
    auto orient = props.value("绘制方式").toInt();
    bool rows = orient == 1 || (orient == 0 && y.a.row == y.b.row);
    int n = rows ? y.b.row - y.a.row + 1 : y.b.col - y.a.col + 1;
    if (n > 255)
        return failed("图表系列数量超限");
    auto name = package.unused("xl/charts/chart%1.xml");
    if (name.isEmpty())
        return false;
    auto doc = xml("c:chartSpace", {{"xmlns:c", chartNs}, {"xmlns:a", drawNs}});
    auto chart = append(doc.documentElement(), "c:chart");
    chartTitle(chart, get("标题"));
    auto plot = append(chart, "c:plotArea");
    append(plot, "c:layout");
    int type = props.value("图表类型").toInt();
    bool pie = type == 5 || type == -4102 || type == 69;
    bool line = type == 4 || (type >= 63 && type <= 67);
    auto group = append(plot, pie ? "c:pieChart" : line ? "c:lineChart" : "c:barChart");
    if (!line && !pie)
        field(group, "c:barDir", type >= 57 && type <= 62 ? "bar" : "col");
    if (!pie)
        field(group, "c:grouping", line ? "standard" : "clustered");
    if (pie)
        field(group, "c:varyColors", "1");
    auto expression = [&](const Range &region) {
        return "'" + s->name().replace("'", "''") + "'!" + region.a.name(true) + ":" + region.b.name(true);
    };
    for (int i = 0; i < (pie ? 1 : n); ++i) {
        auto data = y;
        if (rows)
            data.a.row = data.b.row = y.a.row + i;
        else
            data.a.col = data.b.col = y.a.col + i;
        auto ser = append(group, "c:ser");
        field(ser, "c:idx", QString::number(i));
        field(ser, "c:order", QString::number(i));
        auto meta = series.value(i + 1);
        if (!meta.first.isEmpty())
            setText(append(append(ser, "c:tx"), "c:v"), meta.first.left(1024));
        if (meta.second && meta.second != -4142) {
            auto labels = append(ser, "c:dLbls");
            field(labels, "c:showVal", meta.second == 2 ? "0" : "1");
            if (meta.second == 2 || meta.second == 5)
                field(labels, "c:showPercent", "1");
            if (meta.second == 4 || meta.second == 5)
                field(labels, "c:showCatName", "1");
        }
        if (x.valid())
            setText(append(append(append(ser, "c:cat"), "c:strRef"), "c:f"), expression(x));
        setText(append(append(append(ser, "c:val"), "c:numRef"), "c:f"), expression(data));
    }
    if (!pie) {
        field(group, "c:axId", "10");
        field(group, "c:axId", "20");
        for (bool verticalAxis : {false, true}) {
            auto axis = append(plot, verticalAxis ? "c:valAx" : "c:catAx");
            field(axis, "c:axId", verticalAxis ? "20" : "10");
            field(append(axis, "c:scaling"), "c:orientation", "minMax");
            field(axis, "c:axPos", verticalAxis ? "l" : "b");
            chartTitle(axis, get(verticalAxis ? "Y轴标题" : "X轴标题"));
            field(axis, "c:crossAx", verticalAxis ? "10" : "20");
        }
    }
    field(append(chart, "c:legend"), "c:legendPos", "r");
    field(chart, "c:plotVisOnly", "1");
    QString source;
    auto rect = position({props.value("左"), props.value("顶"), props.value("宽"), props.value("高")}, 0);
    auto anchor = drawing(rect, source);
    if (anchor.isNull())
        return false;
    package.put(name, doc, officeMime + "drawingml.chart+xml");
    auto id = package.link(source, "chart", name), index = QString::number(drawingId(anchor));
    auto frame = append(anchor, "xdr:graphicFrame"), info = append(frame, "xdr:nvGraphicFramePr");
    append(info, "xdr:cNvPr", {{"id", index}, {"name", "图表 " + index}});
    append(info, "xdr:cNvGraphicFramePr");
    auto xfrm = append(frame, "xdr:xfrm");
    append(xfrm, "a:off", {{"x", "0"}, {"y", "0"}});
    append(xfrm, "a:ext", {{"cx", "0"}, {"cy", "0"}});
    auto graphic = append(append(frame, "a:graphic"), "a:graphicData", {{"uri", chartNs}});
    append(graphic, "c:chart", {{"xmlns:c", chartNs}, {"r:id", id}});
    append(anchor, "xdr:clientData");
    changed();
    return true;
}
class Chart final : public Node {
    QMap<int, QPair<QString, int>> series;

public:
    Chart() : Node(Kind::Chart) {
        props["宽"] = 360;
        props["高"] = 225;
        props["图表类型"] = 51;
    }
    void clear() override { series.clear(); }
    bool execute(int op, const QVariantList &args) override {
        if (op == 34) {
            int i = arg(args, 0);
            if (i < 0 || i > 255)
                return false;
            series[qMax(1, i)] = qMakePair(string(args, 1), arg(args, 2));
            return true;
        }
        if (op != 35)
            return false;
        auto ws = std::static_pointer_cast<Workbook>(owner);
        return ws->addChart(props, series) || failed(ws->errorMessage);
    }
};

void Workbook::draw(QPainter &p, const QRectF &rect, int index) const {
    if (index < 0 || index >= sheets.size() || rect.isEmpty())
        return;
    const auto &s = sheets.at(index);
    p.save();
    p.translate(rect.topLeft());
    auto scale = qMin(rect.width() / 860., rect.height() / 560.);
    p.scale(scale, scale);
    QFont font;
    font.setPixelSize(13);
    font.setBold(true);
    p.setFont(font);
    p.drawText(QRectF(15, 5, 830, 20), Qt::AlignCenter, s.name());
    font.setBold(false);
    p.setFont(font);
    double x = 15;
    for (int c = 1; c <= qMax(1, s.maxCol) && x < 845; ++c) {
        auto width = qMin(845. - x, qBound(25., s.width(c) * 8, 400.));
        double y = 32;
        for (int r = 1; r <= qMax(1, s.maxRow) && y < 545; ++r) {
            auto height = qBound(16., s.rows.value(r).attribute("ht", "15").toDouble() * 1.3, 140.);
            auto text = read(s.find({r, c})).left(1024);
            QRectF cell(x, y, width, height);
            p.setPen(QColor(180, 180, 180));
            p.drawRect(cell);
            p.setPen(Qt::black);
            p.drawText(cell.adjusted(3, 1, -3, -1), Qt::AlignVCenter | Qt::TextSingleLine,
                       p.fontMetrics().elidedText(text, Qt::ElideRight, qMax(0, int(width) - 6)));
            y += height;
        }
        x += width;
    }
    p.restore();
}
} // namespace

std::shared_ptr<Node> excelNode(Kind kind) {
    if (kind == Kind::Chart)
        return std::make_shared<Chart>();
    return std::make_shared<Workbook>();
}
QSize worksheetExtent(const std::shared_ptr<Node> &workbook) {
    auto sheet = std::dynamic_pointer_cast<Workbook>(workbook);
    return sheet ? sheet->extent() : QSize();
}
} // namespace e::office
