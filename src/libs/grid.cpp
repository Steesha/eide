#include "grid.hpp"
#include "printer.hpp"
#include "variant.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace e::rt {
extern "C" i32 e_load_image(Object *, i32);
extern "C" void e_free_image(i32);
namespace {
using Json = QJsonObject;
using Key = QPair<int, int>; // row, column

int number(const QVariantList &args, int i, int fallback = 0) {
    return args.value(i).isValid() ? args.at(i).toInt() : fallback;
}
bool truth(const QVariant &value) {
    return value.toString() == "真" || value.toString().compare("true", Qt::CaseInsensitive) == 0 ||
           value.toInt() != 0;
}
bool numeric(int type) {
    return type == 2 || type == 7;
}
Qt::Alignment alignment(int value) {
    return Qt::AlignVCenter | (value == 2 ? Qt::AlignHCenter : value == 3 ? Qt::AlignRight : Qt::AlignLeft);
}
const QSet<QString> logical{"允许调整行高",   "允许调整列宽", "是否可编辑",     "显示打印对话框",
                            "允许选择块",     "显示打印按钮", "响应表头被单击", "选择整行",
                            "打印缩放至页宽", "单元格显示零"};
const QMap<QString, int> defaults{{"表格线颜色", 0xc0c0c0},
                                  {"背景颜色", 0xffffff},
                                  {"文字颜色", 0},
                                  {"点燃色", 0},
                                  {"显示表格线", 3},
                                  {"允许调整行高", 1},
                                  {"允许调整列宽", 1},
                                  {"行高", 22},
                                  {"列宽", 72},
                                  {"行数", 10},
                                  {"列数", 5},
                                  {"表头行数", 1},
                                  {"表头列数", 1},
                                  {"是否可编辑", 1},
                                  {"显示打印对话框", 1},
                                  {"允许选择块", 1},
                                  {"显示打印按钮", 1},
                                  {"表头背景颜色", 0xf0f0f0},
                                  {"打印页码", 0},
                                  {"打印日期", 0},
                                  {"回车键功能", 0},
                                  {"响应表头被单击", 1},
                                  {"选择整行", 0},
                                  {"选择区背景", 0x800000},
                                  {"打印缩放至页宽", 1},
                                  {"表格线宽度", 1},
                                  {"选择区文字颜色", 0xffffff},
                                  {"单元格显示零", 1},
                                  {"客户区背景颜色", 0xffffff},
                                  {"边框", 1}};
constexpr int maxSections = 262144, maxSectionSize = 4096;
bool validSize(int size) {
    return size > 0 && size <= maxSectionSize;
}
bool validShape(int rows, int cols) {
    return rows >= 0 && cols >= 0 && rows <= maxSections && cols <= maxSections &&
           i64(rows) * cols <= 32000000;
}
struct Cell {
    QVariant value;
    QImage image;
    Json style;
    void clear() {
        value.clear();
        image = {};
    }
};
struct Column {
    int type = 1, date = 1, currency = 1, picture = 5, precision = -1;
    QString prefix;
    QStringList choices;
};
struct Formula {
    int a, b, operation;
};
struct Sum {
    int first, last, dest;
};

// Store only cells with data or explicit formatting. Frozen headers share
// the same zero-based coordinate space as ordinary cells.
struct Sheet {
    QMap<QString, int> settings = defaults;
    QVector<int> heights, widths;
    QVector<Column> columns;
    QMap<Key, Cell> cells;
    QVector<QRect> merges;
    QMap<int, Formula> formulas;
    QMap<int, Sum> totals;
    QStringList choices;
    QString title, titleFamily;
    int titleSize = 20, titleAlign = 2;
    bool titleBold = true;
    QVector<int> margins{100, 100, 100, 100, 60, 60, 30};
    mutable QMap<Key, QString> calculated;

    int rows() const { return heights.size(); }
    int cols() const { return widths.size(); }
    int fixedRows() const { return qMin(rows(), settings.value("表头行数")); }
    int fixedCols() const { return qMin(cols(), settings.value("表头列数")); }
    bool header(int r, int c) const { return r < fixedRows() || c < fixedCols(); }
    bool valid(int r, int c) const { return r >= 0 && c >= 0 && r < rows() && c < cols(); }
    bool valid(const QRect &range) const {
        return range.isValid() && valid(range.top(), range.left()) && valid(range.bottom(), range.right());
    }
    QRect span(int r, int c) const {
        for (auto rect : merges)
            if (rect.contains(c, r))
                return rect;
        return {c, r, 1, 1};
    }
    const Cell &at(int r, int c) const {
        static const Cell empty;
        auto it = cells.constFind({r, c});
        return it == cells.cend() ? empty : it.value();
    }
    int type(int r, int c) const {
        if (header(r, c))
            return 1;
        auto value = at(r, c).value.type();
        if (value == QVariant::Bool)
            return 5;
        if (value == QVariant::ByteArray)
            return 6;
        return columns.at(c).type;
    }
    bool computed(int r, int c) const {
        return !header(r, c) && (formulas.contains(c) || (totals.contains(c) && totals.value(c).dest == r));
    }
    bool writable(int r, int c) const {
        return valid(r, c) && !header(r, c) && !at(r, c).style["只读"].toBool() &&
               settings.value("是否可编辑") && !computed(r, c);
    }
    void resize(int nr, int nc) {
        int oldRows = rows(), oldCols = cols();
        heights.resize(nr);
        widths.resize(nc);
        columns.resize(nc);
        for (int r = oldRows; r < nr; ++r)
            heights[r] = settings.value("行高");
        for (int c = oldCols; c < nc; ++c)
            widths[c] = settings.value("列宽");
        settings["行数"] = nr;
        settings["列数"] = nc;
        calculated.clear();
        if (nr >= oldRows && nc >= oldCols)
            return;
        for (auto i = cells.begin(); i != cells.end();)
            if (!valid(i.key().first, i.key().second))
                i = cells.erase(i);
            else
                ++i;
        for (auto i = formulas.begin(); i != formulas.end();)
            if (i.key() >= nc || i->a >= nc || i->b >= nc)
                i = formulas.erase(i);
            else
                ++i;
        for (auto i = totals.begin(); i != totals.end();)
            if (i.key() >= nc || i->last >= nr || i->dest >= nr)
                i = totals.erase(i);
            else
                ++i;
        for (int i = merges.size() - 1; i >= 0; --i)
            if (!valid(merges[i]))
                merges.removeAt(i);
    }
    bool changeAxis(bool row, int index, bool insert, const QString &label = {}) {
        int delta = insert ? 1 : -1;
        int n = row ? rows() : cols();
        if (index < 0 || index >= n + int(insert) ||
            !validShape(rows() + (row ? delta : 0), cols() + (row ? 0 : delta)))
            return false;
        auto adjust = [&](int v) {
            if (!insert && v == index)
                return -1;
            return v >= index ? v + delta : v;
        };
        if (row) {
            if (insert)
                heights.insert(index, settings.value("行高"));
            else
                heights.removeAt(index);
        } else {
            if (insert) {
                widths.insert(index, settings.value("列宽"));
                columns.insert(index, Column{});
            } else {
                widths.removeAt(index);
                columns.removeAt(index);
            }
            QMap<int, Formula> moved;
            for (auto i = formulas.cbegin(); i != formulas.cend(); ++i) {
                int a = adjust(i->a), b = adjust(i->b), dest = adjust(i.key());
                if (a >= 0 && b >= 0 && dest >= 0)
                    moved[dest] = {a, b, i->operation};
            }
            formulas = std::move(moved);
        }
        QMap<int, Sum> newTotals;
        for (auto i = totals.cbegin(); i != totals.cend(); ++i) {
            auto sum = i.value();
            int col = i.key();
            if (row) {
                sum.dest = adjust(sum.dest);
                if (index < sum.first || (insert && index == sum.first))
                    sum.first += delta;
                if (index <= sum.last)
                    sum.last += delta;
            } else
                col = adjust(col);
            if (sum.dest >= 0 && col >= 0 && sum.first <= sum.last)
                newTotals[col] = sum;
        }
        totals = std::move(newTotals);
        QMap<Key, Cell> moved;
        for (auto i = cells.cbegin(); i != cells.cend(); ++i) {
            auto key = i.key();
            auto &pos = row ? key.first : key.second;
            pos = adjust(pos);
            if (pos >= 0)
                moved.insert(key, i.value());
        }
        cells = std::move(moved);
        for (int i = merges.size() - 1; i >= 0; --i) {
            auto &area = merges[i];
            int first = row ? area.top() : area.left(), last = row ? area.bottom() : area.right();
            if (index < first || (insert && index == first))
                first += delta;
            if (index <= last)
                last += delta;
            if (row) {
                area.setTop(first);
                area.setBottom(last);
            } else {
                area.setLeft(first);
                area.setRight(last);
            }
            if (!area.isValid() || area.size() == QSize(1, 1))
                merges.removeAt(i);
        }
        if (insert && !label.isEmpty() && rows() && cols())
            cells[{row ? index : 0, row ? 0 : index}].value = label;
        settings["行数"] = rows();
        settings["列数"] = cols();
        calculated.clear();
        return true;
    }
    bool setFormula(int dest, int a, int b, int op) {
        if (op < 1 || op > 4)
            return false;
        for (int c : {dest, a, b})
            if (c < 0 || c >= cols() || !numeric(columns[c].type))
                return false;
        // Reject dependency cycles before changing an existing expression.
        QSet<int> visited;
        QVector<int> pending{a, b};
        while (!pending.isEmpty()) {
            int c = pending.takeLast();
            if (c == dest)
                return false;
            if (visited.contains(c))
                continue;
            visited.insert(c);
            auto it = formulas.constFind(c);
            if (it != formulas.cend())
                pending << it->a << it->b;
        }
        formulas[dest] = {a, b, op};
        calculated.clear();
        return true;
    }
    bool setTotal(int col, int first, int last, int dest) {
        if (!valid(first, col) || !valid(last, col) || !valid(dest, col) || !numeric(columns[col].type) ||
            first > last || (dest >= first && dest <= last))
            return false;
        totals[col] = {first, last, dest};
        calculated.clear();
        return true;
    }
    QString result(int r, int c, int depth = 0) const {
        if (!computed(r, c))
            return valueString(at(r, c).value);
        Key key{r, c};
        auto found = calculated.constFind(key);
        if (found != calculated.cend())
            return *found;
        if (depth >= 256)
            return {};
        // Reused empty expressions and division by zero must be memoized
        // too, otherwise a chain of A+A references can grow exponentially.
        calculated.insert(key, {});
        double value = 0;
        auto it = totals.constFind(c);
        if (it != totals.cend() && it->dest == r) {
            for (int i = it->first; i <= it->last; ++i)
                value += result(i, c, depth + 1).toDouble();
        } else {
            auto f = formulas.value(c);
            auto x = result(r, f.a, depth + 1), y = result(r, f.b, depth + 1);
            if (x.isEmpty() && y.isEmpty())
                return {};
            auto a = x.toDouble(), b = y.toDouble();
            switch (f.operation) {
                case 1:
                    value = a + b;
                    break;
                case 2:
                    value = a - b;
                    break;
                case 3:
                    value = a * b;
                    break;
                case 4:
                    if (b == 0)
                        return {};
                    value = a / b;
                    break;
            }
        }
        auto text = std::isfinite(value) ? QString::number(value, 'g', 15) : QString{};
        calculated.insert(key, text);
        return text;
    }
    QVariant data(int r, int c) const {
        if (!valid(r, c))
            return false;
        switch (type(r, c)) {
            case 5:
                return truth(at(r, c).value);
            case 6:
                return at(r, c).value.toByteArray();
            default:
                return result(r, c);
        }
    }
    bool setData(int r, int c, int kind, const QVariant &value) {
        if (!valid(r, c) || (kind != 1 && kind != 5 && kind != 6))
            return false;
        QVariant stored;
        QImage picture;
        if (kind == 1 || header(r, c))
            stored = valueString(value);
        else if (kind == 5)
            stored = truth(value);
        else if (kind == 6) {
            QByteArray bytes;
            if (value.type() == QVariant::ByteArray)
                bytes = value.toByteArray();
            else {
                QFile file(value.toString());
                if (!file.open(QIODevice::ReadOnly) || file.size() > 128 * 1024 * 1024)
                    return false;
                bytes = file.readAll();
            }
            picture = decodeImage(bytes);
            if (picture.isNull())
                return false;
            stored = bytes;
        } else
            return false;
        auto &cell = cells[{r, c}];
        cell.value = std::move(stored);
        cell.image = std::move(picture);
        calculated.clear();
        return true;
    }
    QString display(int r, int c) const {
        auto raw = result(r, c);
        if (raw.isEmpty())
            return {};
        if (at(r, c).style["密码"].toBool())
            return QString(raw.size(), '*');
        auto kind = type(r, c);
        const auto &col = columns.at(c);
        if (numeric(kind)) {
            bool ok = false;
            auto number = raw.toDouble(&ok);
            if (!ok)
                return raw;
            if (!number && !settings.value("单元格显示零"))
                return {};
            if (col.precision >= 0)
                raw = QString::number(number, 'f', col.precision);
            if (kind == 7) {
                static const QStringList prefixes{"", "￥", "$", "€", "£"};
                raw = (col.currency == 5 ? col.prefix : prefixes.value(col.currency)) + raw;
            }
        } else if (kind == 3) {
            static const QStringList formats{"",         "yyyy年M月d日", "yyyy-M-d",
                                             "yyyy/M/d", "yyyy.MM.dd",   "M/d/yyyy",
                                             "MM/dd/yy", "MMM d, yyyy",  "MMMM d, yyyy"};
            auto date = parseDate(raw).date();
            if (date.isValid())
                raw = date.toString(formats.value(col.date));
        }
        return raw;
    }
};

class Grid final : public QAbstractScrollArea, public Sheet {
    QVector<int> xs, ys;
    QPoint caret{-1, -1}, anchor, dragStart;
    QRect selected;
    int dragRow = -1, dragCol = -1, initialSize = 0;
    bool selecting = false, preparing = false;
    QPointer<QWidget> editor;
    QFont editFont;
    QColor editFg, editBg;
    int zebra = 0, odd = 0, even = 0;

    int notify(const QString &event, QVariantList values = {}, int fallback = 0) {
        auto handler = events.value(event);
        return handler ? handler(&values) : fallback;
    }
    int option(const QString &key) const { return settings.value(key); }
    void scrollRange() {
        auto size = viewport()->size();
        auto adjust = [](QScrollBar *bar, int total, int fixed, int extent) {
            bar->setPageStep(qMax(1, extent - fixed));
            bar->setRange(0, total > fixed ? qMax(0, total - extent) : 0);
        };
        adjust(horizontalScrollBar(), xs.last(), xs[fixedCols()], size.width());
        adjust(verticalScrollBar(), ys.last(), ys[fixedRows()], size.height());
    }
    void rebuild() {
        auto accumulate = [](QVector<int> &offsets, const QVector<int> &sizes) {
            offsets.resize(sizes.size() + 1);
            offsets[0] = 0;
            for (int i = 0; i < sizes.size(); ++i)
                offsets[i + 1] = offsets[i] + sizes[i];
        };
        accumulate(xs, widths);
        accumulate(ys, heights);
        if (!valid(caret.y(), caret.x())) {
            caret = {-1, -1};
            selected = {};
        }
        if (!valid(selected))
            selected = {};
        scrollRange();
        if (editor)
            editor->setGeometry(screenRect(caret.y(), caret.x()));
        viewport()->update();
    }
    QRect pixels(const QRect &area) const {
        return {xs[area.left()], ys[area.top()], xs[area.right() + 1] - xs[area.left()],
                ys[area.bottom() + 1] - ys[area.top()]};
    }
    QRect screenRect(int r, int c) const {
        if (!valid(r, c))
            return {};
        auto area = span(r, c);
        return pixels(area).translated(area.left() < fixedCols() ? 0 : -horizontalScrollBar()->value(),
                                       area.top() < fixedRows() ? 0 : -verticalScrollBar()->value());
    }
    static int indexAt(const QVector<int> &offset, int pos) {
        return int(std::upper_bound(offset.cbegin(), offset.cend(), pos) - offset.cbegin()) - 1;
    }
    QPoint cellAt(QPoint point) const {
        int x = point.x(), y = point.y();
        if (x >= xs[fixedCols()])
            x += horizontalScrollBar()->value();
        if (y >= ys[fixedRows()])
            y += verticalScrollBar()->value();
        int row = indexAt(ys, y), col = indexAt(xs, x);
        return valid(row, col) ? QPoint(col, row) : QPoint(-1, -1);
    }
    void focusCell(QPoint pos, QRect range = {}, bool reveal = true) {
        if (editor && pos != caret)
            endEdit(true);
        if (!valid(pos.y(), pos.x())) {
            pos = {-1, -1};
            range = {};
        } else {
            auto merged = span(pos.y(), pos.x());
            pos = merged.topLeft();
            if (!range.isValid())
                range = merged;
            if (reveal) {
                auto rect = screenRect(pos.y(), pos.x());
                auto show = [](QScrollBar *bar, int first, int last, int frozen, int limit) {
                    if (first < frozen)
                        bar->setValue(bar->value() + first - frozen);
                    else if (last >= limit)
                        bar->setValue(bar->value() + last - limit + 1);
                };
                if (pos.x() >= fixedCols())
                    show(horizontalScrollBar(), rect.left(), rect.right(), xs[fixedCols()],
                         viewport()->width());
                if (pos.y() >= fixedRows())
                    show(verticalScrollBar(), rect.top(), rect.bottom(), ys[fixedRows()],
                         viewport()->height());
            }
        }
        if (pos == caret && range == selected)
            return;
        caret = pos;
        selected = range;
        viewport()->update();
        notify("光标位置改变");
    }
    void select(QPoint pos, bool extend) {
        if (!valid(pos.y(), pos.x()))
            return;
        if (!extend || !valid(anchor.y(), anchor.x()))
            anchor = pos;
        auto range = span(anchor.y(), anchor.x()).united(span(pos.y(), pos.x()));
        if (option("选择整行")) {
            range.setLeft(0);
            range.setRight(cols() - 1);
        }
        focusCell(pos, range);
    }
    QFont cellFont(int r, int c) const {
        const auto &s = at(r, c).style;
        QFont f = font();
        if (s.contains("字体名"))
            f.setFamily(s["字体名"].toString());
        if (auto size = s["字号"].toInt(); size > 0 && size <= 1024)
            f.setPointSize(size);
        if (s.contains("字体属性")) {
            int flags = s["字体属性"].toInt();
            f.setBold(flags & 1);
            f.setItalic(flags & 2);
            f.setUnderline(flags & 4);
            f.setStrikeOut(flags & 8);
        }
        return f;
    }
    int textColor(int r, int c) const { return at(r, c).style["文字颜色"].toInt(option("文字颜色")); }
    int background(int r, int c) const {
        int value = option("背景颜色");
        if (header(r, c))
            value = option("表头背景颜色");
        else if (zebra)
            value = (zebra == 1 ? r : c) % 2 ? odd : even;
        return at(r, c).style["背景颜色"].toInt(value);
    }
    int align(int r, int c) const {
        return at(r, c).style["对齐"].toInt(header(r, c) ? 2 : numeric(type(r, c)) ? 3 : 1);
    }
    void paintCell(QPainter &p, const QRect &area, QRect rect, bool printing) const {
        int r = area.top(), c = area.left(), kind = type(r, c);
        const auto &cell = at(r, c);
        const auto &s = cell.style;
        bool current = !printing && area.contains(caret);
        bool selectedCell = !printing && selected.intersects(area) && (!current || selected != area);
        auto fg = rgbOf(selectedCell ? option("选择区文字颜色")
                        : current    ? option("点燃色")
                                     : textColor(r, c));
        auto bg = rgbOf(selectedCell ? option("选择区背景") : background(r, c));
        bool fixed = header(r, c);
        p.fillRect(rect, bg);
        p.save();
        p.setClipRect(rect, Qt::IntersectClip);
        int lines = option("显示表格线"), width = option("表格线宽度");
        if (fixed) {
            p.setPen(bg.lighter(125));
            p.drawLine(rect.topLeft(), rect.topRight());
            p.drawLine(rect.topLeft(), rect.bottomLeft());
        }
        p.setPen(QPen(rgbOf(option("表格线颜色")), width));
        if (lines & 1)
            p.drawLine(rect.bottomLeft(), rect.bottomRight());
        if (lines & 2)
            p.drawLine(rect.topRight(), rect.bottomRight());
        int line = s["线条"].toInt();
        if (line)
            p.drawLine(rect.topLeft(), rect.bottomRight());
        if (line == 2)
            p.drawLine(rect.topLeft(), rect.bottomLeft() + QPoint(rect.width() / 2, 0));
        if (line == 3)
            p.drawLine(rect.bottomLeft(), rect.topRight());
        int pad = qRound(qBound(0, s["边距"].toInt(9), 10000) * logicalDpiX() / 254.);
        auto inner = rect.adjusted(pad, 1, -pad, -1);
        p.setPen(fg);
        if (kind == 5) {
            QStyleOptionButton check;
            check.rect = QRect(0, 0, 14, 14);
            check.rect.moveCenter(rect.center());
            check.state =
                (truth(cell.value) ? QStyle::State_On : QStyle::State_Off) | QStyle::State_Enabled;
            style()->drawPrimitive(QStyle::PE_IndicatorCheckBox, &check, &p, this);
        } else if (kind == 6 && !cell.image.isNull()) {
            const auto &image = cell.image;
            auto target = rect.adjusted(1, 1, -1, -1);
            switch (columns[c].picture) {
                case 1:
                    p.drawTiledPixmap(target, QPixmap::fromImage(image));
                    break;
                case 2:
                    p.drawImage(target, image);
                    break;
                case 3:
                    p.drawImage(target.center() - QPoint(image.width() / 2, image.height() / 2), image);
                    break;
                case 4:
                    p.drawImage(target.topLeft(), image);
                    break;
                default: {
                    QRect fit(QPoint{}, image.size().scaled(target.size(), Qt::KeepAspectRatio));
                    fit.moveCenter(target.center());
                    p.drawImage(fit, image);
                    break;
                }
            }
        } else if (kind != 6 && inner.isValid()) {
            p.setFont(cellFont(r, c));
            auto wrap = s["换行"].toBool();
            p.drawText(inner, int(alignment(align(r, c))) | (wrap ? Qt::TextWordWrap : Qt::TextSingleLine),
                       display(r, c));
        }
        if (current) {
            p.setPen(QPen(rgbOf(option("点燃色")), 2));
            p.drawRect(rect.adjusted(1, 1, -1, -1));
        }
        p.restore();
    }
    // The four clipped passes share cell coordinates. A fixed row or
    // column therefore remains visible while the body scrolls underneath.
    void paintBlock(QPainter &p, QRect clip, QPoint shift, bool printing = false) const {
        if (!clip.isValid())
            return;
        auto region = clip.translated(-shift);
        int top = qMax(0, indexAt(ys, region.top())), left = qMax(0, indexAt(xs, region.left()));
        p.save();
        p.setClipRect(clip, Qt::IntersectClip);
        for (int r = top; r < rows() && ys[r] <= region.bottom(); ++r)
            for (int c = left; c < cols() && xs[c] <= region.right(); ++c) {
                auto area = span(r, c);
                if (r != qMax(top, area.top()) || c != qMax(left, area.left()))
                    continue;
                paintCell(p, area, pixels(area).translated(shift), printing);
            }
        p.restore();
    }
    void paintEvent(QPaintEvent *event) override {
        QPainter p(viewport());
        p.fillRect(event->rect(), rgbOf(option("客户区背景颜色")));
        int w = viewport()->width(), h = viewport()->height();
        int l = qMin(xs[fixedCols()], w), t = qMin(ys[fixedRows()], h);
        int dx = -horizontalScrollBar()->value(), dy = -verticalScrollBar()->value();
        paintBlock(p, event->rect().intersected({l, t, w - l, h - t}), {dx, dy});
        paintBlock(p, event->rect().intersected({0, t, l, h - t}), {0, dy});
        paintBlock(p, event->rect().intersected({l, 0, w - l, t}), {dx, 0});
        paintBlock(p, event->rect().intersected({0, 0, l, t}), {});
    }
    void resizeEvent(QResizeEvent *event) override {
        QAbstractScrollArea::resizeEvent(event);
        if (!xs.isEmpty())
            scrollRange();
    }
    void scrollContentsBy(int, int) override {
        if (editor)
            editor->setGeometry(screenRect(caret.y(), caret.x()));
        viewport()->update();
    }
    void beginEdit(const QString &initial = {});
    void endEdit(bool commit);
    bool eventFilter(QObject *, QEvent *) override;
    bool focusNextPrevChild(bool next) override;
    void keyPressEvent(QKeyEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    QPoint resizeHandle(QPoint pos) const;
    void clipboard(int op);
    void step(bool row, int delta = 1, bool extend = false);
    bool store(const QString &path) const;
    bool restore(const QString &path);
    QImage page(int number, int *pages = nullptr) const;
    void print(Printer *target = nullptr);
    QByteArray preview();

public:
    QMap<QString, EventHandler> events;
    Grid(const Json &options, QWidget *parent) : QAbstractScrollArea(parent) {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        viewport()->setMouseTracking(true);
        setFrameStyle(QFrame::Panel | QFrame::Sunken);
        Sheet::resize(option("行数"), option("列数"));
        rebuild();
        for (auto i = options.constBegin(); i != options.constEnd(); ++i)
            write(i.key(), i.value().toVariant());
    }
    bool write(const QString &key, const QVariant &value);
    std::optional<QVariant> command(int op, const QVariantList &args);
};

void Grid::beginEdit(const QString &initial) {
    int r = caret.y(), c = caret.x();
    if (editor || preparing || !writable(r, c))
        return;
    int kind = type(r, c);
    if (kind == 5) {
        setData(r, c, 5, !truth(at(r, c).value));
        viewport()->update();
        return;
    }
    if (kind == 6)
        return;
    QScopedValueRollback<bool> guard(preparing, true);
    if (!notify("可否被编辑", {}, 1) || !writable(r, c) || caret != QPoint(c, r))
        return;
    editFont = cellFont(r, c);
    editFg = rgbOf(textColor(r, c));
    editBg = rgbOf(background(r, c));
    notify("将被编辑");
    if (!writable(r, c) || caret != QPoint(c, r))
        return;
    auto value = initial.isNull() ? result(r, c) : initial;
    bool masked = at(r, c).style["密码"].toBool();
    if ((kind == 4 || kind == 8) && !masked) {
        auto combo = new QComboBox(viewport());
        combo->setEditable(kind == 4);
        combo->addItems(columns[c].choices);
        combo->setCurrentText(value);
        editor = combo;
        connect(combo, QOverload<int>::of(&QComboBox::activated), this, [this, combo, r, c](int) {
            if (editor != combo)
                return;
            auto text = combo->currentText();
            endEdit(true);
            notify("列表项被选择", {r, c, text});
        });
    } else if (kind == 3 && !masked) {
        auto date = new QDateEdit(viewport());
        auto day = parseDate(value).date();
        date->setDate(day.isValid() ? day : QDate::currentDate());
        date->setDisplayFormat("yyyy-MM-dd");
        date->setCalendarPopup(true);
        editor = date;
    } else if (at(r, c).style["换行"].toBool() && !masked && !numeric(kind)) {
        auto edit = new QPlainTextEdit(viewport());
        edit->setPlainText(value);
        if (initial.isNull())
            edit->selectAll();
        editor = edit;
    } else {
        auto edit = new QLineEdit(value, viewport());
        edit->setAlignment(alignment(align(r, c)));
        if (masked)
            edit->setEchoMode(QLineEdit::Password);
        if (numeric(kind)) {
            auto validator = new QDoubleValidator(edit);
            validator->setLocale(QLocale::c());
            if (columns[c].precision >= 0)
                validator->setDecimals(columns[c].precision);
            edit->setValidator(validator);
        }
        if (initial.isNull())
            edit->selectAll();
        else
            edit->setCursorPosition(value.size());
        editor = edit;
    }
    auto palette = editor->palette();
    palette.setColor(QPalette::Base, editBg);
    palette.setColor(QPalette::Text, editFg);
    editor->setPalette(palette);
    editor->setFont(editFont);
    editor->setGeometry(screenRect(r, c));
    editor->installEventFilter(this);
    editor->show();
    editor->setFocus();
    if (auto combo = qobject_cast<QComboBox *>(editor.data()); combo && initial.isNull())
        combo->showPopup();
}
void Grid::endEdit(bool commit) {
    if (!editor)
        return;
    auto widget = editor.data();
    editor = nullptr;
    widget->removeEventFilter(this);
    QString value;
    if (auto line = qobject_cast<QLineEdit *>(widget)) {
        value = line->text();
        if (!value.isEmpty() && !line->hasAcceptableInput())
            commit = false;
    } else if (auto text = qobject_cast<QPlainTextEdit *>(widget))
        value = text->toPlainText();
    else if (auto date = qobject_cast<QDateEdit *>(widget))
        value = date->date().toString("yyyy-MM-dd");
    else if (auto combo = qobject_cast<QComboBox *>(widget))
        value = combo->currentText();
    if (commit && writable(caret.y(), caret.x()))
        setData(caret.y(), caret.x(), 1, value);
    widget->hide();
    widget->deleteLater();
    viewport()->update();
    notify("结束编辑");
}
bool Grid::eventFilter(QObject *object, QEvent *event) {
    if (object == editor && event->type() == QEvent::KeyPress) {
        auto key = static_cast<QKeyEvent *>(event);
        bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        bool tab = key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab;
        if (enter && qobject_cast<QPlainTextEdit *>(editor.data()) && key->modifiers() & Qt::ShiftModifier)
            return false;
        if (enter || tab || key->key() == Qt::Key_Escape) {
            endEdit(enter || tab);
            setFocus();
            if (tab)
                focusNextPrevChild(key->key() != Qt::Key_Backtab);
            else if (enter && (option("回车键功能") == 1 || option("回车键功能") == 2))
                step(option("回车键功能") == 2);
            return true;
        }
    }
    if (object == editor && event->type() == QEvent::FocusOut) {
        // Opening the list or calendar moves focus to a popup. Wait for Qt
        // to establish the new focus owner before committing the old value.
        QTimer::singleShot(0, this, [this, previous = editor] {
            if (!previous || previous != editor)
                return;
            auto focus = QApplication::focusWidget();
            if (focus == editor || (focus && editor->isAncestorOf(focus)))
                return;
            if (auto combo = qobject_cast<QComboBox *>(editor.data()); combo && combo->view()->isVisible())
                return;
            if (auto date = qobject_cast<QDateEdit *>(editor.data());
                date && date->calendarWidget() && date->calendarWidget()->isVisible())
                return;
            endEdit(true);
        });
    }
    return QAbstractScrollArea::eventFilter(object, event);
}
bool Grid::focusNextPrevChild(bool next) {
    if (!hasFocus() || editor || fixedRows() >= rows() || fixedCols() >= cols())
        return QAbstractScrollArea::focusNextPrevChild(next);
    if (!valid(caret.y(), caret.x())) {
        select({fixedCols(), fixedRows()}, false);
        return true;
    }
    auto area = span(caret.y(), caret.x());
    if ((next && area.right() + 1 < cols()) || (!next && area.left() > fixedCols()))
        step(false, next ? 1 : -1);
    else if ((next && area.bottom() + 1 < rows()) || (!next && area.top() > fixedRows()))
        select(next ? QPoint(fixedCols(), area.bottom() + 1) : QPoint(cols() - 1, area.top() - 1), false);
    else
        return QAbstractScrollArea::focusNextPrevChild(next);
    return true;
}
void Grid::step(bool row, int delta, bool extend) {
    if (fixedRows() >= rows() || fixedCols() >= cols())
        return;
    if (!valid(caret.y(), caret.x())) {
        select({fixedCols(), fixedRows()}, false);
        return;
    }
    auto area = span(caret.y(), caret.x());
    auto pos = caret;
    if (row)
        pos.setY(qBound(fixedRows(), (delta > 0 ? area.bottom() : area.top()) + delta, rows() - 1));
    else
        pos.setX(qBound(fixedCols(), (delta > 0 ? area.right() : area.left()) + delta, cols() - 1));
    select(pos, extend);
}
void Grid::clipboard(int op) {
    if (op == 13) {
        if (!valid(caret.y(), caret.x()))
            return;
        auto lines = QApplication::clipboard()->text().replace("\r\n", "\n").split('\n');
        if (lines.size() > 1 && lines.last().isEmpty())
            lines.removeLast();
        for (int i = 0; i < lines.size() && i + caret.y() < rows(); ++i) {
            auto fields = lines.at(i).split('\t');
            for (int j = 0; j < fields.size() && j + caret.x() < cols(); ++j) {
                int r = i + caret.y(), c = j + caret.x();
                if (writable(r, c) && type(r, c) != 6)
                    setData(r, c, type(r, c) == 5 ? 5 : 1, fields.at(j));
            }
        }
    } else if (valid(selected)) {
        QStringList lines;
        for (int r = selected.top(); r <= selected.bottom(); ++r) {
            QStringList fields;
            for (int c = selected.left(); c <= selected.right(); ++c) {
                auto kind = type(r, c);
                fields << (kind == 6 ? QString{} : display(r, c));
                if (op == 11 && kind != 6 && writable(r, c))
                    cells[{r, c}].clear();
            }
            lines << fields.join('\t');
        }
        calculated.clear();
        QApplication::clipboard()->setText(lines.join("\r\n"));
    }
    viewport()->update();
}
void Grid::keyPressEvent(QKeyEvent *event) {
    bool extend = option("允许选择块") && (event->modifiers() & Qt::ShiftModifier);
    if (event->matches(QKeySequence::Copy)) {
        clipboard(12);
        return;
    }
    if (event->matches(QKeySequence::Cut)) {
        clipboard(11);
        return;
    }
    if (event->matches(QKeySequence::Paste)) {
        clipboard(13);
        return;
    }
    if (event->matches(QKeySequence::SelectAll)) {
        command(2, {});
        return;
    }
    switch (event->key()) {
        case Qt::Key_Down:
            step(true, 1, extend);
            return;
        case Qt::Key_Up:
            step(true, -1, extend);
            return;
        case Qt::Key_Right:
            step(false, 1, extend);
            return;
        case Qt::Key_Left:
            step(false, -1, extend);
            return;
        case Qt::Key_Home:
            select({fixedCols(), qMax(fixedRows(), caret.y())}, extend);
            return;
        case Qt::Key_End:
            select({cols() - 1, qMax(fixedRows(), caret.y())}, extend);
            return;
        case Qt::Key_PageDown:
        case Qt::Key_PageUp:
            step(true,
                 (event->key() == Qt::Key_PageDown ? 1 : -1) *
                     qMax(1, viewport()->height() / option("行高")),
                 extend);
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (!option("回车键功能"))
                beginEdit();
            else if (option("回车键功能") != 3)
                step(option("回车键功能") == 2);
            return;
        case Qt::Key_F2:
            beginEdit();
            return;
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            if (valid(selected)) {
                for (auto it = cells.begin(); it != cells.end(); ++it)
                    if (selected.contains(it.key().second, it.key().first) &&
                        writable(it.key().first, it.key().second))
                        it->clear();
                calculated.clear();
                viewport()->update();
            }
            return;
        default:
            break;
    }
    if (!event->text().isEmpty() && event->text().at(0).isPrint() &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        beginEdit(event->text());
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}
QPoint Grid::resizeHandle(QPoint p) const {
    if (p.y() < ys[fixedRows()] && option("允许调整列宽")) {
        auto adjacent = cellAt(p - QPoint(3, 0));
        if (adjacent.x() >= 0 && qAbs(screenRect(adjacent.y(), adjacent.x()).right() - p.x()) <= 3)
            return {span(adjacent.y(), adjacent.x()).right(), -1};
    }
    if (p.x() < xs[fixedCols()] && option("允许调整行高")) {
        auto adjacent = cellAt(p - QPoint(0, 3));
        if (adjacent.y() >= 0 && qAbs(screenRect(adjacent.y(), adjacent.x()).bottom() - p.y()) <= 3)
            return {-1, span(adjacent.y(), adjacent.x()).bottom()};
    }
    return {-1, -1};
}
void Grid::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton) {
        QAbstractScrollArea::mousePressEvent(event);
        return;
    }
    endEdit(true);
    setFocus();
    auto p = event->pos();
    auto handle = resizeHandle(p);
    dragStart = p;
    dragCol = handle.x();
    dragRow = handle.y();
    if (dragCol >= 0) {
        initialSize = widths.at(dragCol);
        return;
    }
    if (dragRow >= 0) {
        initialSize = heights.at(dragRow);
        return;
    }
    auto cell = cellAt(p);
    int r = cell.y(), c = cell.x();
    if (valid(r, c) && header(r, c)) {
        if (!notify("表头被单击", {r, c}) && option("响应表头被单击") && valid(r, c)) {
            bool top = r < fixedRows(), left = c < fixedCols();
            int firstCol = left ? fixedCols() : c, firstRow = top ? fixedRows() : r;
            focusCell({firstCol, firstRow}, QRect(QPoint(firstCol, firstRow),
                                                  QPoint(left ? cols() - 1 : c, top ? rows() - 1 : r)));
        }
    } else if (valid(r, c)) {
        selecting = true;
        select(cell, option("允许选择块") && (event->modifiers() & Qt::ShiftModifier));
        if (valid(r, c) && type(r, c) == 5 && qAbs(screenRect(r, c).center().x() - p.x()) <= 9)
            beginEdit();
    }
    notify("被单击", {p.x(), p.y()});
}
void Grid::mouseMoveEvent(QMouseEvent *event) {
    auto p = event->pos();
    if (dragRow >= 0 && dragRow < rows()) {
        heights[dragRow] = qBound(1, initialSize + p.y() - dragStart.y(), maxSectionSize);
        rebuild();
    } else if (dragCol >= 0 && dragCol < cols()) {
        widths[dragCol] = qBound(1, initialSize + p.x() - dragStart.x(), maxSectionSize);
        rebuild();
    } else if (selecting && option("允许选择块"))
        select(cellAt(p), true);
    else {
        auto handle = resizeHandle(p);
        viewport()->setCursor(handle.x() >= 0   ? Qt::SplitHCursor
                              : handle.y() >= 0 ? Qt::SplitVCursor
                                                : Qt::ArrowCursor);
    }
}
void Grid::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton)
        return;
    selecting = false;
    auto r = dragRow, c = dragCol;
    dragRow = dragCol = -1;
    if (r >= 0 && r < rows() && initialSize != heights[r])
        notify("行高被改变", {r});
    if (c >= 0 && c < cols() && initialSize != widths[c])
        notify("列宽被改变", {c});
}
void Grid::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton)
        return;
    auto cell = cellAt(event->pos());
    if (!valid(cell.y(), cell.x()))
        return;
    if (header(cell.y(), cell.x()))
        notify("表头被双击", {cell.y(), cell.x()});
    else if (type(cell.y(), cell.x()) != 5) {
        focusCell(cell);
        beginEdit();
    }
}

bool Grid::write(const QString &key, const QVariant &value) {
    if (!defaults.contains(key))
        return false;
    int n = logical.contains(key) ? int(truth(value)) : value.toInt();
    if (key == "行数" || key == "列数") {
        int nr = key == "行数" ? n : rows(), nc = key == "列数" ? n : cols();
        if (!validShape(nr, nc))
            return true;
        endEdit(true);
        Sheet::resize(nr, nc);
    } else if (key == "行高" || key == "列宽") {
        if (!validSize(n))
            return true;
        (key == "行高" ? heights : widths).fill(n);
    } else if (key == "表头行数" || key == "表头列数") {
        n = qBound(0, n, maxSections);
        calculated.clear();
    } else if (key == "表格线宽度")
        n = qBound(1, n, 256);
    else if (key == "边框") {
        static const int styles[]{QFrame::NoFrame,
                                  QFrame::Panel | QFrame::Sunken,
                                  QFrame::Panel | QFrame::Raised,
                                  QFrame::StyledPanel | QFrame::Sunken,
                                  QFrame::Box | QFrame::Raised,
                                  QFrame::Box | QFrame::Plain};
        n = qBound(0, n, 5);
        setFrameStyle(styles[n]);
    } else if (key == "显示表格线" || key == "回车键功能" || key == "打印页码" || key == "打印日期")
        n = qBound(0, n, 3);
    settings[key] = n;
    rebuild();
    return true;
}

std::optional<QVariant> Grid::command(int op, const QVariantList &args) {
    auto n = [&](int i, int def = 0) {
        return number(args, i, def);
    };
    auto str = [&](int i) {
        return args.value(i).toString();
    };
    int r = n(0), c = n(1);
    auto range = [&] {
        int lastRow = n(2, r), lastCol = n(3, c);
        if (!valid(r, c) || !valid(lastRow, lastCol))
            return QRect{};
        return QRect(QPoint(qMin(c, lastCol), qMin(r, lastRow)),
                     QPoint(qMax(c, lastCol), qMax(r, lastRow)));
    };
    auto format = [&](const QString &key, QJsonValue value) {
        auto area = range();
        if (!valid(area) || i64(area.width()) * area.height() > 1000000)
            return false;
        for (int row = area.top(); row <= area.bottom(); ++row)
            for (int col = area.left(); col <= area.right(); ++col)
                cells[{row, col}].style[key] = value;
        viewport()->update();
        return true;
    };
    auto changed = [&](bool ok) {
        if (ok)
            viewport()->update();
        return QVariant(ok);
    };
    switch (op) {
        case 0:
            anchor = {c, r};
            focusCell(anchor);
            break;
        case 1:
            if (auto area = range(); area.isValid()) {
                anchor = {c, r};
                focusCell(anchor, area);
            }
            break;
        case 2:
            anchor = {0, 0};
            focusCell(anchor, QRect(0, 0, cols(), rows()));
            break;
        case 3:
            return caret.y();
        case 4:
            return caret.x();
        case 5:
            return selected.isValid() ? selected.top() : -1;
        case 6:
            return selected.isValid() ? selected.left() : -1;
        case 7:
            return selected.isValid() ? selected.bottom() : -1;
        case 8:
            return selected.isValid() ? selected.right() : -1;
        case 9:
            return changed(setData(r, c, n(2), args.value(3)));
        case 10:
            return Sheet::data(r, c);
        case 11:
        case 12:
        case 13:
            clipboard(op);
            break;
        case 14:
            zebra = r == 1 || r == 2 ? r : 0;
            odd = c;
            even = n(2);
            viewport()->update();
            break;
        case 15:
            return valid(r, c) ? cellFont(r, c).family() : QString{};
        case 16:
            return format("字体名", str(4));
        case 17:
            return valid(r, c) ? cellFont(r, c).pointSize() : -1;
        case 18:
            return n(4) > 0 && n(4) <= 1024 && format("字号", n(4));
        case 19: {
            if (!valid(r, c))
                return -1;
            auto font = cellFont(r, c);
            return int(font.bold()) + 2 * font.italic() + 4 * font.underline() + 8 * font.strikeOut();
        }
        case 20:
            return n(4) >= 0 && n(4) <= 15 && format("字体属性", n(4));
        case 21:
            return valid(r, c) ? textColor(r, c) : -1;
        case 22:
            return format("文字颜色", n(4));
        case 23:
            return valid(r, c) ? background(r, c) : -1;
        case 24:
            return format("背景颜色", n(4));
        case 25:
            return n(4) >= 1 && n(4) <= 3 && format("对齐", n(4));
        case 26:
            print();
            break;
        case 27:
            return preview();
        case 28:
            choices.clear();
            break;
        case 29:
            choices << str(0);
            break;
        case 30: {
            if (r < 0 || r >= cols() || c < 1 || c > 8)
                return false;
            auto &column = columns[r];
            column.type = c;
            column.choices = c == 4 || c == 8 ? choices : QStringList{};
            if (!numeric(c)) {
                totals.remove(r);
                for (auto it = formulas.begin(); it != formulas.end();)
                    if (it.key() == r || it->a == r || it->b == r)
                        it = formulas.erase(it);
                    else
                        ++it;
            }
            calculated.clear();
            return changed(true);
        }
        case 31:
        case 32: {
            auto &sizes = op == 31 ? heights : widths;
            if (r < 0 || r >= sizes.size() || !validSize(c))
                return false;
            sizes[r] = c;
            rebuild();
            return true;
        }
        case 33:
        case 34:
        case 35:
        case 41:
        case 45: {
            if (r < 0 || r >= cols())
                return false;
            auto &column = columns[r];
            if (op == 33 && column.type == 3 && c >= 1 && c <= 8)
                column.date = c;
            else if (op == 34 && column.type == 7 && c >= 1 && c <= 5) {
                column.currency = c;
                column.prefix = str(2);
            } else if (op == 35 && column.type == 6 && c >= 1 && c <= 5)
                column.picture = c;
            else if (op == 41 && numeric(column.type) && c >= 0 && c <= 9)
                column.precision = c;
            else if (op == 45 && (column.type == 4 || column.type == 8))
                column.choices << str(1);
            else
                return false;
            return changed(true);
        }
        case 36:
        case 37:
        case 38:
        case 39: {
            endEdit(true);
            bool row = op == 36 || op == 38, insert = op >= 38;
            int index = insert ? n(1, row ? rows() : cols()) : r;
            if (!changeAxis(row, index, insert, str(0)))
                return false;
            auto &pos = row ? caret.ry() : caret.rx();
            if (pos >= index)
                pos = insert ? pos + 1 : qMax(0, pos - 1);
            selected = {};
            if (valid(caret.y(), caret.x()))
                selected = span(caret.y(), caret.x());
            anchor = caret;
            rebuild();
            return true;
        }
        case 40:
            return changed(setFormula(n(3), r, c, n(2)));
        case 42:
            return format("换行", bool(n(4, 1)));
        case 43:
            return heights.value(r, -1);
        case 44:
            return widths.value(r, -1);
        case 46:
            if (n(2, 20) < 0 || n(2, 20) > 100 || n(4, 2) < 1 || n(4, 2) > 3)
                return false;
            title = str(0);
            titleFamily = str(1);
            titleSize = n(2, 20);
            titleBold = n(3, 1);
            titleAlign = n(4, 2);
            return true;
        case 47:
        case 48:
            if (valid(r, c)) {
                cells[{r, c}].style["线条"] = op == 48 ? 0 : qBound(1, n(2, 1), 3);
                viewport()->update();
            }
            break;
        case 49:
            format("边距", qBound(0, n(4, 9), 10000));
            break;
        case 50:
            return valid(r, c) ? at(r, c).style["边距"].toInt(9) : -1;
        case 51:
            format("密码", bool(n(4)));
            break;
        case 52:
            return valid(r, c) && at(r, c).style["密码"].toBool();
        case 53:
            format("只读", bool(n(4)));
            break;
        case 54:
            return valid(r, c) && at(r, c).style["只读"].toBool();
        case 55:
            endEdit(true);
            return store(str(0));
        case 56:
            return restore(str(0));
        case 57:
            endEdit(false);
            cells.clear();
            merges.clear();
            formulas.clear();
            totals.clear();
            choices.clear();
            columns.fill(Column{});
            calculated.clear();
            zebra = 0;
            focusCell({-1, -1});
            viewport()->update();
            break;
        case 58:
        case 59: {
            if (!valid(r, c))
                break;
            auto area = op == 58 ? range() : span(r, c);
            if (!valid(area))
                break;
            for (int i = merges.size() - 1; i >= 0; --i)
                if (merges[i].intersects(area))
                    merges.removeAt(i);
            if (op == 58 && area.size() != QSize(1, 1))
                merges.append(area);
            if (area.contains(caret))
                focusCell(caret);
            viewport()->update();
            break;
        }
        case 60:
            if (auto printer = dynamic_cast<Printer *>(args.value(0).value<QObject *>()))
                print(printer);
            break;
        case 61:
            return r >= 0 && r < cols() ? columns.at(r).type : 0;
        case 62: {
            auto area = range();
            if (!valid(area))
                return false;
            for (auto i = cells.begin(); i != cells.end(); ++i)
                if (area.contains(i.key().second, i.key().first))
                    i->clear();
            calculated.clear();
            return changed(true);
        }
        case 63:
        case 64: {
            int row = n(0, caret.y()), col = n(1, caret.x());
            if (!valid(row, col))
                return -1;
            auto rect = pixels(span(row, col));
            return op == 63 ? rect.height() : rect.width();
        }
        case 65:
            if (r >= 1 && r <= margins.size() && c >= 0 && c <= 10000)
                margins[r - 1] = c;
            break;
        case 66:
            if (n(2) >= rows())
                return false;
            return changed(setTotal(r, c, n(2), n(3, n(2) + 1)));
        case 67:
            return valid(r, c) ? align(r, c) : -1;
        case 68:
            calculated.clear();
            viewport()->update();
            break;
        case 69:
            if (r == -1)
                totals.clear();
            else if (!totals.remove(r))
                return false;
            calculated.clear();
            return changed(true);
        case 70:
            if (args.value(0).isValid())
                write("客户区背景颜色", r);
            return option("客户区背景颜色");
        case 71:
            if (preparing) {
                if (args.value(0).isValid())
                    editFont = logFont(args.at(0).toByteArray(), editFont);
                if (args.value(1).isValid())
                    editFg = rgbOf(c);
                if (args.value(2).isValid())
                    editBg = rgbOf(n(2));
            }
            break;
        default:
            return std::nullopt;
    }
    return QVariant{};
}

QJsonArray integers(const QVector<int> &values) {
    QJsonArray array;
    for (int n : values)
        array.append(n);
    return array;
}
bool Grid::store(const QString &path) const {
    // This is the native editable grid file. No UI object or process handle
    // is serialized, and image cells keep their original encoded bytes.
    Json options;
    for (auto i = settings.cbegin(); i != settings.cend(); ++i)
        options[i.key()] = i.value();
    QJsonArray cols, entries, spans, expressions, sums;
    for (const auto &col : columns)
        cols.append(QJsonArray{col.type, col.date, col.currency, col.picture, col.precision, col.prefix,
                               QJsonArray::fromStringList(col.choices)});
    for (auto i = cells.cbegin(); i != cells.cend(); ++i) {
        bool picture = i->value.type() == QVariant::ByteArray;
        auto value = picture ? QJsonValue(QString::fromLatin1(i->value.toByteArray().toBase64()))
                             : QJsonValue::fromVariant(i->value);
        entries.append(QJsonArray{i.key().first, i.key().second, value, picture, i->style});
    }
    for (const auto &area : merges)
        spans.append(QJsonArray{area.left(), area.top(), area.right(), area.bottom()});
    for (auto i = formulas.cbegin(); i != formulas.cend(); ++i)
        expressions.append(QJsonArray{i.key(), i->a, i->b, i->operation});
    for (auto i = totals.cbegin(); i != totals.cend(); ++i)
        sums.append(QJsonArray{i.key(), i->first, i->last, i->dest});
    Json doc{{"eGrid", 1},
             {"属性", options},
             {"行高", integers(heights)},
             {"列宽", integers(widths)},
             {"列", cols},
             {"单元格", entries},
             {"合并区域", spans},
             {"公式", expressions},
             {"累加", sums},
             {"斑马线", QJsonArray{zebra, odd, even}},
             {"下拉列表", QJsonArray::fromStringList(choices)},
             {"页边距", integers(margins)},
             {"打印表头", QJsonArray{title, titleFamily, titleSize, titleBold, titleAlign}}};
    auto bytes = QJsonDocument(doc).toJson(QJsonDocument::Compact);
    if (bytes.isEmpty() || bytes.size() > 128 * 1024 * 1024)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
bool Grid::restore(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 128 * 1024 * 1024)
        return false;
    auto doc = QJsonDocument::fromJson(file.readAll()).object();
    if (doc["eGrid"].toInt() != 1 || !doc["属性"].isObject())
        return false;
    for (auto key : {"行高", "列宽", "列", "单元格", "合并区域", "公式", "累加", "斑马线", "下拉列表",
                     "页边距", "打印表头"})
        if (!doc[key].isArray())
            return false;
    Sheet next;
    auto options = doc["属性"].toObject();
    for (auto i = next.settings.begin(); i != next.settings.end(); ++i) {
        if (!options[i.key()].isDouble())
            return false;
        i.value() = options[i.key()].toInt();
    }
    int nr = next.settings["行数"], nc = next.settings["列数"];
    if (!validShape(nr, nc) || !validSize(next.settings["行高"]) || !validSize(next.settings["列宽"]) ||
        next.settings["表头行数"] < 0 || next.settings["表头列数"] < 0 || next.settings["表格线宽度"] < 1 ||
        next.settings["表格线宽度"] > 256)
        return false;
    next.resize(nr, nc);
    auto sizes = [](const QJsonArray &input, QVector<int> &out) {
        if (input.size() != out.size())
            return false;
        for (int i = 0; i < out.size(); ++i) {
            out[i] = input.at(i).toInt();
            if (!validSize(out[i]))
                return false;
        }
        return true;
    };
    if (!sizes(doc["行高"].toArray(), next.heights) || !sizes(doc["列宽"].toArray(), next.widths))
        return false;
    auto cols = doc["列"].toArray();
    if (cols.size() != nc)
        return false;
    for (int c = 0; c < nc; ++c) {
        auto v = cols.at(c).toArray();
        if (v.size() != 7)
            return false;
        auto &col = next.columns[c];
        col = {v[0].toInt(),
               v[1].toInt(),
               v[2].toInt(),
               v[3].toInt(),
               v[4].toInt(),
               v[5].toString(),
               v.at(6).toVariant().toStringList()};
        if (col.type < 1 || col.type > 8 || col.date < 1 || col.date > 8 || col.currency < 1 ||
            col.currency > 5 || col.picture < 1 || col.picture > 5 || col.precision < -1 ||
            col.precision > 9)
            return false;
    }
    for (auto item : doc["单元格"].toArray()) {
        auto v = item.toArray();
        if (v.size() != 5 || !v.at(4).isObject())
            return false;
        int r = v[0].toInt(-1), c = v[1].toInt(-1);
        if (!next.valid(r, c) || next.cells.contains({r, c}))
            return false;
        auto &cell = next.cells[{r, c}];
        cell.style = v[4].toObject();
        if (v[3].toBool()) {
            auto data =
                QByteArray::fromBase64(v[2].toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            cell.image = decodeImage(data);
            if (cell.image.isNull())
                return false;
            cell.value = data;
        } else if (v[2].isString() || v[2].isBool())
            cell.value = v[2].toVariant();
        else if (!v[2].isNull())
            return false;
    }
    for (auto item : doc["合并区域"].toArray()) {
        auto v = item.toArray();
        if (v.size() != 4)
            return false;
        int l = v[0].toInt(-1), t = v[1].toInt(-1), right = v[2].toInt(-1), bottom = v[3].toInt(-1);
        if (!next.valid(t, l) || !next.valid(bottom, right) || right < l || bottom < t)
            return false;
        next.merges.append(QRect(QPoint(l, t), QPoint(right, bottom)));
    }
    for (auto item : doc["公式"].toArray()) {
        auto v = item.toArray();
        if (v.size() != 4 || !next.setFormula(v[0].toInt(-1), v[1].toInt(-1), v[2].toInt(-1), v[3].toInt()))
            return false;
    }
    for (auto item : doc["累加"].toArray()) {
        auto v = item.toArray();
        if (v.size() != 4 || !next.setTotal(v[0].toInt(-1), v[1].toInt(-1), v[2].toInt(-1), v[3].toInt(-1)))
            return false;
    }
    auto header = doc["打印表头"].toArray(), border = doc["页边距"].toArray(),
         stripe = doc["斑马线"].toArray();
    if (header.size() != 5 || border.size() != next.margins.size() || stripe.size() != 3)
        return false;
    next.title = header[0].toString();
    next.titleFamily = header[1].toString();
    next.titleSize = header[2].toInt();
    next.titleBold = header[3].toBool();
    next.titleAlign = header[4].toInt();
    if (next.titleSize < 0 || next.titleSize > 100 || next.titleAlign < 1 || next.titleAlign > 3)
        return false;
    for (int i = 0; i < border.size(); ++i) {
        next.margins[i] = border[i].toInt(-1);
        if (next.margins[i] < 0 || next.margins[i] > 10000)
            return false;
    }
    next.choices = doc["下拉列表"].toVariant().toStringList();
    // Commit only after the complete document and all embedded images pass.
    endEdit(false);
    static_cast<Sheet &>(*this) = std::move(next);
    zebra = stripe[0].toInt();
    odd = stripe[1].toInt();
    even = stripe[2].toInt();
    caret = anchor = {-1, -1};
    selected = {};
    write("边框", option("边框"));
    return true;
}

QImage Grid::page(int number, int *pages) const {
    QImage image = checkedImage({794, 1123}); // A4 at 96 dpi
    if (image.isNull())
        return {};
    image.fill(Qt::white);
    auto margin = [&](int i) {
        return qRound(margins[i] * 96. / 254.);
    };
    QRect printable = image.rect().adjusted(margin(0), margin(2), -margin(1), -margin(3));
    int titleHeight = title.isEmpty() ? 0 : qRound(titleSize * 96. / 72.) + margin(6);
    auto area = printable.adjusted(0, margin(4) + titleHeight, 0, -margin(5));
    if (!area.isValid())
        return {};
    double scale =
        option("打印缩放至页宽") && xs.last() > area.width() ? double(area.width()) / xs.last() : 1.;
    auto boundaries = [&](const QVector<int> &axis, int size) {
        QVector<int> starts{0};
        int extent = qMax(1, int(std::floor(qMin(double(INT_MAX), size / scale))));
        while (starts.last() < axis.last()) {
            int limit = starts.last() + qMin(extent, axis.last() - starts.last());
            int stop = axis.at(indexAt(axis, limit));
            starts << qMax(stop > starts.last() ? stop : limit, starts.last() + 1);
        }
        if (starts.size() == 1)
            starts << 0;
        return starts;
    };
    auto horizontal = boundaries(xs, area.width()), vertical = boundaries(ys, area.height());
    auto count = i64(horizontal.size() - 1) * (vertical.size() - 1);
    if (number < 0 || number >= count || count > INT_MAX)
        return {};
    if (pages)
        *pages = int(count);
    int col = number % (horizontal.size() - 1), row = number / (horizontal.size() - 1);
    QPainter p(&image);
    if (!title.isEmpty()) {
        auto f = font();
        if (!titleFamily.isEmpty())
            f.setFamily(titleFamily);
        f.setBold(titleBold);
        f.setPixelSize(qMax(1, qRound(titleSize * 96. / 72.)));
        p.setFont(f);
        p.drawText(QRect{area.left(), printable.top() + margin(4), area.width(), titleHeight},
                   alignment(titleAlign), title);
    }
    auto footer = font();
    footer.setPixelSize(12);
    p.setFont(footer);
    if (int where = option("打印日期"))
        p.drawText(QRect{area.left(), printable.top(), area.width(), margin(4)}, alignment(where),
                   QDate::currentDate().toString("yyyy-MM-dd"));
    if (int where = option("打印页码"))
        p.drawText(QRect{area.left(), area.bottom() + 1, area.width(), margin(5)}, alignment(where),
                   QString::number(number + 1));
    p.translate(area.topLeft());
    p.scale(scale, scale);
    paintBlock(p, {0, 0, horizontal[col + 1] - horizontal[col], vertical[row + 1] - vertical[row]},
               {-horizontal[col], -vertical[row]}, true);
    return image;
}
void Grid::print(Printer *target) {
    std::unique_ptr<Printer> local;
    if (!target) {
        local = std::make_unique<Printer>(Json{}, this, QCoreApplication::arguments());
        target = local.get();
        if (!title.isEmpty())
            target->write("打印作业名", title);
    }
    auto dimension = [&](const QString &key) {
        return target->read(key).value_or(QString{}).toInt();
    };
    bool start = dimension("打印区宽度") <= 0;
    if (start && !target->invoke(307, {option("显示打印对话框"), false}).toBool())
        return;
    int pages = 1;
    bool ok = true;
    for (int i = 0; i < pages; ++i) {
        if (i && !target->invoke(310, {}).toBool()) {
            ok = false;
            break;
        }
        Text bytes(bitmap(page(i, &pages), 24));
        int id = e_load_image(&bytes, 0);
        if (!id) {
            ok = false;
            break;
        }
        target->invoke(329, {id, 0, 0, dimension("打印区宽度"), dimension("打印区高度"), 0, false});
        e_free_image(id);
        if (target->read("打印被中止") == "真") {
            ok = false;
            break;
        }
    }
    if (start)
        target->invoke(ok ? 308 : 309, {});
}
QByteArray Grid::preview() {
    int count = 1;
    auto image = page(0, &count);
    auto platform = QGuiApplication::platformName();
    if (!image.isNull() && platform != "offscreen" && platform != "minimal" &&
        !QCoreApplication::arguments().contains("--ecc-test")) {
        auto dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle("打印预览");
        auto layout = new QVBoxLayout(dialog);
        auto preview = new QLabel;
        preview->setPixmap(QPixmap::fromImage(image));
        auto scroll = new QScrollArea;
        scroll->setWidget(preview);
        layout->addWidget(scroll);
        auto controls = new QHBoxLayout;
        layout->addLayout(controls);
        auto current = new QSpinBox;
        current->setRange(1, count);
        current->setSuffix(" / " + QString::number(count));
        controls->addWidget(current);
        connect(current, QOverload<int>::of(&QSpinBox::valueChanged), dialog,
                [this, preview](int n) { preview->setPixmap(QPixmap::fromImage(page(n - 1))); });
        controls->addStretch();
        if (option("显示打印按钮")) {
            auto button = new QPushButton("打印");
            controls->addWidget(button);
            connect(button, &QPushButton::clicked, dialog, [this] { print(); });
        }
        auto close = new QPushButton("关闭");
        controls->addWidget(close);
        connect(close, &QPushButton::clicked, dialog, &QDialog::accept);
        dialog->resize(860, 720);
        dialog->show();
    }
    return bitmap(image, 24);
}
} // namespace

QWidget *makeGrid(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "高级表格" ? new Grid(settings, parent) : nullptr;
}
bool bindGrid(QObject *object, const QString &event, EventHandler handler) {
    static const QSet<QString> events{"光标位置改变", "将被编辑",  "结束编辑",     "行高被改变",
                                      "列宽被改变",   "被单击",    "列表项被选择", "可否被编辑",
                                      "表头被单击",   "表头被双击"};
    auto grid = dynamic_cast<Grid *>(object);
    if (!grid || !events.contains(event))
        return false;
    grid->events[event] = std::move(handler);
    return true;
}
std::optional<QString> readGrid(QObject *object, const QString &key) {
    auto grid = dynamic_cast<Grid *>(object);
    if (!grid || !grid->settings.contains(key))
        return std::nullopt;
    int value = grid->settings.value(key);
    if (logical.contains(key))
        return value ? "真" : "假";
    if (key == "表头行数")
        value = grid->fixedRows();
    if (key == "表头列数")
        value = grid->fixedCols();
    return QString::number(value);
}
bool writeGrid(QObject *object, const QString &key, const QString &value) {
    auto grid = dynamic_cast<Grid *>(object);
    return grid && grid->write(key, value);
}
std::optional<QVariant> gridCommand(QObject *object, int op, const QVariantList &args) {
    auto grid = dynamic_cast<Grid *>(object);
    if (!grid)
        return std::nullopt;
    return grid->command(op, args);
}
} // namespace e::rt
