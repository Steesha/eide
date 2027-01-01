#include "advancedtabs.hpp"
#include "advancedtabs_format.hpp"
#include "drawing.hpp"
#include "extensions.hpp"
#include "images.hpp"
#include "variant.hpp"
#include "window.hpp"

namespace e::rt {
namespace {
const QStringList events{"子夹被改变", "将改变子夹", "子夹头被单击", "子夹头被点燃", "子夹头被右击"};
// The three states in each group are normal, hovered (点燃) and selected.
enum { Icon = 0, Value = 4, Background = 7, Color = 11, Visible = 16, Enabled = 17 };

struct Embedded {
    QPointer<QWidget> widget, parent;
    QRect original;
    bool hidden = false;
    void restore() const {
        auto w = widget;
        if (!w || !parent)
            return;
        auto box = original;
        bool hide = hidden;
        w->setParent(parent);
        if (w)
            w->setGeometry(box);
        if (w)
            w->setVisible(!hide);
    }
};
struct Tab {
    tabdata::Page record;
    bool fixed = true;
    QVector<Embedded> children;
};
struct Layout {
    QVector<QRect> headers;
    QRect page, strip, back, next;
    bool canBack = false, canNext = false;
    int hit(QPoint at) const {
        if (!strip.contains(at))
            return -1;
        for (int i = 0; i < headers.size(); ++i)
            if (headers[i].contains(at))
                return i;
        return -1;
    }
};

// Keep QTabWidget's page ownership and native focus traversal. The header
// geometry is custom: iext3 can wrap rows and draw upright vertical glyphs.
class AdvancedTabs final : public QTabWidget {
    QVector<Tab> tabs;
    int pageVersion = 3;
    QMap<QString, int> props;
    std::array<QVector<QPixmap>, 3> groups;
    std::array<QByteArray, 4> assets;
    QImage pagePicture;
    Layout layout;
    int hovered = -1, scroll = 0, arrow = 0, pressed = 0;
    bool ready = false, arranging = false;
    quint64 revision = 0;

    bool valid(int i) const { return i >= 0 && i < tabs.size(); }
    int value(const QString &key) const { return props.value(key); }
    bool visible(int i) const { return tabs[i].record.state[Visible] || value("显示隐藏子夹"); }
    bool enabled(int i) const { return tabs[i].record.state[Enabled] || value("启用禁止子夹"); }
    bool vertical() const { return value("表头方向") >= 2; }
    bool upright() const { return vertical() && value("竖排子夹名称"); }
    int notify(const QString &event, int i = -1) {
        auto fn = handlers.value(event);
        if (!fn)
            return -1;
        if (i < 0)
            return fn(nullptr);
        QVariantList args{i};
        return fn(&args);
    }
    bool changePage(int i, bool clicked = false) {
        if (!valid(i) || !visible(i) || (clicked && !enabled(i)))
            return false;
        auto before = revision;
        QPointer<AdvancedTabs> guard(this);
        if (clicked) {
            notify("子夹头被单击", i);
            if (!guard || revision != before)
                return false;
        }
        if (i == currentIndex())
            return true;
        if (!notify("将改变子夹", i) || !guard || revision != before)
            return false;
        ++revision;
        setCurrentIndex(i);
        if (!guard)
            return false;
        arrange(true);
        notify("子夹被改变");
        return guard && currentIndex() == i;
    }
    int adjacent(int start, int step, bool user) const {
        for (int j = 1; j < tabs.size(); ++j) {
            int i = (start + j * step + tabs.size()) % tabs.size();
            if (visible(i) && (!user || enabled(i)))
                return i;
        }
        return -1;
    }
    int tabWidth(int i, int extent) const {
        auto &state = tabs[i].record.state;
        int icon = 0;
        for (int k = 0; k < 3; ++k) {
            auto pix = groups[0].value(state[Icon + k]);
            if (!pix.isNull())
                icon = qMax(icon, qMin(qMax(1, extent - 3), pix.width()) + 4);
        }
        auto title = tabText(i);
        int text = upright() ? qMin(4096, title.size()) * fontMetrics().height()
                             : fontMetrics().horizontalAdvance(title.left(4096));
        return qBound(14, text + icon + 14 + (value("表头样式") ? extent / 2 : 0), 32768);
    }
    Layout measure(bool reveal) {
        Layout out;
        out.headers.resize(tabs.size());
        bool plain = value("隐藏自身"), side = vertical();
        out.page = plain ? rect() : rect().adjusted(1, 1, -1, -1);
        if (plain || value("隐藏表头"))
            return out;
        int length = side ? width() : height(), span = side ? height() : width();
        int extent = qBound(1, value("子夹头高度"), 4096);
        int along = qMax(1, span - 2);
        QVector<int> widths, indices;
        int used = 0, lines = 1;
        for (int i = 0; i < tabs.size(); ++i) {
            if (!visible(i))
                continue;
            int n = qMin(along, tabWidth(i, extent));
            if (used && used + n > along) {
                ++lines;
                used = 0;
            }
            used += n;
            widths.append(n);
            indices.append(i);
        }
        if (indices.isEmpty())
            return out;
        bool scrollable = lines > 1 && (!value("允许多行表头") || extent * lines > length - 4);
        if (scrollable)
            lines = 1;
        int thick = qMin(length, extent * lines + 2);
        int direction = value("表头方向");
        int start = direction % 2 ? length - thick : 0;
        auto region = [&](int x, int y, int w, int h) {
            return side ? QRect(start + y, x, h, w) : QRect(x, start + y, w, h);
        };
        switch (direction) {
            case 0:
                out.page.adjust(0, thick, 0, 0);
                break;
            case 1:
                out.page.adjust(0, 0, 0, -thick);
                break;
            case 2:
                out.page.adjust(thick, 0, 0, 0);
                break;
            case 3:
                out.page.adjust(0, 0, -thick, 0);
                break;
        }
        out.strip = region(0, 0, span, thick);
        if (out.page.isEmpty())
            out.page = QRect(out.page.topLeft(), QSize(0, 0));
        if (scrollable) {
            int edge = qMin(qMin(20, extent), along / 3);
            along -= edge * 2;
            int top = qMax(0, (thick - edge) / 2);
            out.back = region(along + 1, top, edge, edge);
            out.next = region(along + edge + 1, top, edge, edge);
            scroll = qBound(0, scroll, indices.size() - 1);
            int target = indices.indexOf(currentIndex());
            if (reveal && target >= 0) {
                if (target < scroll)
                    scroll = target;
                int occupied = 0;
                for (int k = scroll; k <= target; ++k)
                    occupied += widths[k];
                while (occupied > along && scroll < target)
                    occupied -= widths[scroll++];
            }
            out.canBack = scroll > 0;
        } else
            scroll = 0;
        int x = 0, row = 0;
        for (int k = scroll; k < indices.size(); ++k) {
            int n = qMin(along, widths[k]);
            if (x + n > along) {
                if (scrollable) {
                    out.canNext = true;
                    break;
                }
                ++row;
                x = 0;
            }
            out.headers[indices[k]] = region(1 + x, 1 + row * extent, n, extent).intersected(out.strip);
            x += n;
        }
        return out;
    }
    void arrange(bool reveal = false) {
        if (!ready || arranging || count() != tabs.size())
            return;
        QScopedValueRollback<bool> changing(arranging, true);
        layout = measure(reveal);
        if (tabBar()->isVisible())
            tabBar()->hide();
        if (auto page = widget(0); page && page->parentWidget()) {
            auto stack = page->parentWidget();
            if (stack != this && stack->geometry() != layout.page)
                stack->setGeometry(layout.page);
            // The form builder places children before showEvent, including
            // controls on inactive pages whose first resize is still pending.
            for (int i = 0; i < count(); ++i) {
                auto child = widget(i);
                if (child && child->geometry() != stack->rect())
                    child->setGeometry(stack->rect());
            }
        }
        update();
    }
    QColor color(int n, QColor fallback) const {
        return n == defaultColor || n == -1 ? fallback : rgbOf(n);
    }
    QColor tone(int mode) const {
        static const QRgb colors[][3] = {{0xefefef, 0xf8f8f8, 0xffffff},
                                         {0xdce8fb, 0xeef7ff, 0xffffff},
                                         {0xe1e7cc, 0xf6f9df, 0xffffff},
                                         {0xe7e6ef, 0xf7f6ff, 0xffffff}};
        return QColor::fromRgb(colors[value("界面风格")][mode]);
    }
    void paintHeader(QPainter &p, int i) const {
        auto box = layout.headers[i];
        if (box.isEmpty())
            return;
        bool current = i == currentIndex();
        bool hover = i == hovered && enabled(i) && !(current && value("不点燃选中子夹"));
        int mode = hover ? 1 : current ? 2 : 0;
        auto &fields = tabs.at(i).record.state;
        auto image = [&](int group, int base) {
            int ix = fields[base + mode];
            return groups[group].value(ix < 0 ? fields[base] : ix);
        };
        auto background = image(1, Background), icon = image(0, Icon);
        bool themed = value("界面风格") != 0;
        auto body = themed ? tone(mode) : color(value(tabdata::options[1 + mode]), tone(mode));
        if (fields[Color] != -1)
            body = color(fields[Color + mode], color(fields[Color], body));
        QColor line = color(value("边框颜色"), palette().color(QPalette::Mid));
        auto ink = color(value(tabdata::options[5 + mode]), Qt::black);
        p.save();
        p.setClipRect(box);
        p.translate(box.topLeft());
        int width = box.width(), height = box.height();
        if (vertical()) {
            p.translate(0, height);
            p.rotate(-90);
            std::swap(width, height);
        }
        auto rect = QRect(0, 0, width, height);
        auto outline = rect.adjusted(0, 0, -1, -1);
        int slant = !themed && value("表头样式") ? qMin(width / 3, height / 3) : 0;
        QPainterPath path;
        if (!slant)
            path.addRect(outline);
        else {
            path.moveTo(0, height - 1);
            path.lineTo(slant, 0);
            path.lineTo(width - 1 - slant, 0);
            path.lineTo(width - 1, height - 1);
            path.closeSubpath();
        }
        if (!background.isNull()) {
            p.save();
            p.setClipPath(path, Qt::IntersectClip);
            p.drawPixmap(rect, background);
            p.restore();
        } else if (themed || value("表头底色渐变")) {
            QLinearGradient gradient(0, 0, 0, height);
            auto start = body.lighter(116);
            if (!themed && value("指定渐变起始色"))
                start = color(value(tabdata::options[19 + mode]), start);
            gradient.setColorAt(0, start);
            gradient.setColorAt(1, body);
            p.fillPath(path, gradient);
        } else
            p.fillPath(path, body);
        p.setPen(line);
        p.drawPath(path);
        if (themed && (current || hover))
            p.fillRect(1, 0, width - 2, 2, QColor(243, 166, 60));
        if (!enabled(i))
            p.setOpacity(0.43);
        auto area = rect.adjusted(slant + 4, 1, -slant - 4, -1);
        p.setPen(ink);
        if (!icon.isNull()) {
            auto size = icon.size().boundedTo(area.size());
            int x = upright() ? area.right() - size.width() : area.left();
            p.drawPixmap(QRect(QPoint(x, (height - size.height()) / 2), size), icon);
            if (upright())
                area.adjust(0, 0, -size.width() - 3, 0);
            else
                area.adjust(size.width() + 3, 0, 0, 0);
        }
        auto title = tabText(i);
        if (!area.isEmpty() && upright()) {
            p.translate(width, 0);
            p.rotate(90);
            int h = fontMetrics().height();
            int y = width - area.right();
            for (auto ch : title) {
                if (y + h > width)
                    break;
                p.drawText(QRect(0, y, height, h), Qt::AlignCenter, QString(ch));
                y += h;
            }
        } else if (!area.isEmpty()) {
            int alignment = value("标题对齐方式") ? Qt::AlignLeft : Qt::AlignHCenter;
            p.drawText(area, alignment | Qt::AlignVCenter,
                       fontMetrics().elidedText(title, Qt::ElideRight, area.width()));
        }
        p.restore();
    }
    void paintArrow(QPainter &p, int dir) const {
        auto r = dir < 0 ? layout.back : layout.next;
        if (r.isEmpty())
            return;
        bool active = dir < 0 ? layout.canBack : layout.canNext;
        int mode = !active ? 3 : pressed == dir ? 2 : arrow == dir ? 1 : 0;
        auto pix = groups[2].value((dir < 0 ? 0 : 4) + mode);
        if (!pix.isNull())
            return p.drawPixmap(r, pix);
        p.save();
        p.fillRect(r, tone(qMin(mode, 2)));
        p.setPen(Qt::gray);
        p.drawRect(r.adjusted(0, 0, -1, -1));
        p.translate(r.center());
        if (vertical())
            p.rotate(90);
        int n = qMax(1, r.width() / 5);
        p.setBrush(active ? Qt::black : Qt::gray);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygon({QPoint(-dir * n, -n), QPoint(dir * n, 0), QPoint(-dir * n, n)}));
        p.restore();
    }

    void setImage(int ix, const QByteArray &bytes) {
        assets[ix] = bytes;
        if (ix < 3)
            groups[ix] = imageList(bytes);
        else
            pagePicture = decodeImage(bytes);
    }
    void normalize(const QString &key, int n) {
        if (key == "界面风格" || key == "表头方向")
            n = qBound(0, n, 3);
        if (key == "子夹头高度")
            n = qBound(1, n, 4096);
        if (key == "表头样式" || key == "标题对齐方式")
            n = qBound(0, n, 1);
        props[key] = n;
    }
    bool remove(int index) {
        if (!valid(index) || tabs[index].fixed || tabs.size() == 1)
            return false;
        int next = adjacent(index, 1, false);
        if (visible(index) && next == -1)
            return false;
        if (index == currentIndex() && !changePage(next))
            return false;
        if (!valid(index) || tabs[index].fixed)
            return false;
        ++revision;
        auto page = widget(index);
        auto old = tabs.takeAt(index);
        removeTab(index);
        for (const auto &child : qAsConst(old.children))
            child.restore();
        page->deleteLater();
        hovered = -1;
        arrange(true);
        return true;
    }
    bool embed(int i, QWidget *component, int x, int y) {
        if (!valid(i) || !component || component == this || component->isWindow() ||
            component->window() != window() || component->isAncestorOf(this) || isAncestorOf(component))
            return false;
        Embedded owner{component, component->parentWidget(), component->geometry(), component->isHidden()};
        tabs[i].children.append(owner);
        component->setParent(widget(i));
        if (owner.widget)
            owner.widget->move(x, y);
        if (owner.widget)
            owner.widget->setVisible(!owner.hidden);
        return owner.widget != nullptr;
    }
    bool hideTab(int i, bool hide) {
        if (!valid(i))
            return false;
        if (hide && tabs[i].record.state[Visible]) {
            int next = -1;
            for (int j = 1; j < tabs.size(); ++j) {
                int k = (i + j) % tabs.size();
                if (tabs[k].record.state[Visible]) {
                    next = k;
                    break;
                }
            }
            if (next < 0)
                return false;
            if (currentIndex() == i && !value("显示隐藏子夹") && !changePage(next))
                return false;
        }
        if (!valid(i))
            return false;
        tabs[i].record.state[Visible] = !hide;
        ++revision;
        hovered = -1;
        arrange(true);
        return true;
    }
    void scrollBy(int dir) {
        if ((dir < 0 && layout.canBack) || (dir > 0 && layout.canNext)) {
            scroll += dir;
            arrange();
        }
    }

protected:
    bool event(QEvent *event) override {
        if (ready && event->type() == QEvent::ToolTip) {
            auto help = static_cast<QHelpEvent *>(event);
            int i = layout.hit(help->pos());
            auto tip = valid(i) ? decode(tabs.at(i).record.tip) : QString();
            if (tip.isEmpty())
                QToolTip::hideText();
            else
                QToolTip::showText(help->globalPos(), Qt::convertFromPlainText(tip), this);
            return true;
        }
        bool handled = QTabWidget::event(event);
        if (ready && (event->type() == QEvent::LayoutRequest || event->type() == QEvent::StyleChange ||
                      event->type() == QEvent::Show || event->type() == QEvent::Polish))
            arrange();
        return handled;
    }
    void changeEvent(QEvent *event) override {
        QTabWidget::changeEvent(event);
        if (ready && event->type() == QEvent::FontChange) {
            normalize("子夹头高度", fontMetrics().height() + 5);
            arrange(true);
        }
    }
    void resizeEvent(QResizeEvent *event) override {
        QTabWidget::resizeEvent(event);
        arrange(true);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        auto paper = color(value("背景颜色"), palette().color(QPalette::Window));
        p.fillRect(rect(), paper);
        if (!value("隐藏自身")) {
            p.setPen(color(value("边框颜色"), Qt::gray));
            p.drawRect(layout.page.adjusted(-1, -1, 0, 0));
            p.fillRect(layout.page, color(value("页面底色"), paper));
            for (int i = 0; i < layout.headers.size(); ++i)
                paintHeader(p, i);
            paintArrow(p, -1);
            paintArrow(p, 1);
        }
        if (!pagePicture.isNull())
            p.drawImage(layout.page, pagePicture);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        auto pt = event->pos();
        int prev = hovered;
        hovered = layout.hit(pt);
        arrow = layout.back.contains(pt) ? -1 : layout.next.contains(pt) ? 1 : 0;
        update();
        if (valid(hovered) && prev != hovered && enabled(hovered))
            notify("子夹头被点燃", hovered);
    }
    void leaveEvent(QEvent *) override {
        hovered = -1;
        arrow = 0;
        update();
    }
    void mousePressEvent(QMouseEvent *event) override {
        auto pt = event->pos();
        int i = layout.hit(pt);
        if (event->button() == Qt::LeftButton) {
            pressed = layout.back.contains(pt) ? -1 : layout.next.contains(pt) ? 1 : 0;
            update();
            if (pressed)
                scrollBy(pressed);
            else if (valid(i))
                changePage(i, true);
        } else if (event->button() == Qt::RightButton && valid(i) && enabled(i))
            notify("子夹头被右击", i);
    }
    void mouseReleaseEvent(QMouseEvent *) override {
        pressed = 0;
        update();
    }
    void wheelEvent(QWheelEvent *event) override {
        if (event->angleDelta().y())
            changePage(adjacent(currentIndex(), event->angleDelta().y() < 0 ? 1 : -1, true));
        else
            event->ignore();
    }
    void keyPressEvent(QKeyEvent *event) override {
        int key = event->key();
        if (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down ||
            ((key == Qt::Key_Tab || key == Qt::Key_Backtab) && event->modifiers() & Qt::ControlModifier)) {
            bool prev = key == Qt::Key_Left || key == Qt::Key_Up || key == Qt::Key_Backtab;
            changePage(adjacent(currentIndex(), prev ? -1 : 1, true));
        } else
            QWidget::keyPressEvent(event);
    }

public:
    QMap<QString, EventHandler> handlers;
    explicit AdvancedTabs(const QJsonObject &input, QWidget *parent) : QTabWidget(parent) {
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setDocumentMode(true);
        tabBar()->hide();
        tabdata::Design design;
        tabdata::Design defaults;
        defaults.visit([&](const QString &key, int n) { normalize(key, n); });
        auto bytes = QByteArray::fromBase64(input.value("原属性").toString().toLatin1());
        if (!bytes.isEmpty() && !design.parse(bytes))
            design = defaults;
        design.visit([&](const QString &key, int n) { normalize(key, n); });
        for (auto it = input.constBegin(); it != input.constEnd(); ++it)
            if (props.contains(it.key())) {
                auto v = it.value().toVariant();
                normalize(it.key(), tabdata::flags.contains(it.key()) ? v.toBool() : v.toInt());
            }
        auto fontBytes = QByteArray::fromHex(input["字体数据"].toString().toLatin1());
        if (fontBytes.size() != 60)
            fontBytes = design.font;
        setProperty("_ecc_font", fontBytes);
        setFont(logFont(fontBytes, font()));
        for (int i = 0; i < tabdata::images.size(); ++i) {
            auto key = tabdata::images[i];
            setImage(i, input.contains(key) ? QByteArray::fromBase64(input[key].toString().toLatin1())
                                            : design.assets[i]);
        }
        auto names = input["页标题"].toArray();
        int n = qMax(1, qMax(design.pages.items.size(), names.size()));
        int sections = 1;
        for (auto v : input["子组件编号"].toArray())
            if (v.toDouble() == 0)
                ++sections;
        n = qMin(tabdata::maximum, qMax(n, sections));
        pageVersion = design.pages.version;
        for (int i = 0; i < n; ++i) {
            Tab tab;
            tab.record = design.pages.items.value(i);
            auto title =
                i < design.pages.items.size() ? decode(tab.record.name) : "子夹" + QString::number(i + 1);
            if (i < names.size())
                title = names.at(i).toString();
            if (decode(tab.record.name) != title)
                tab.record.name = ansi(title);
            tabs.append(tab);
            addTab(new QWidget(this), title);
        }
        auto current = qBound(0, value("现行子夹"), count() - 1);
        if (!visible(current)) {
            int fallback = adjacent(current, 1, false);
            if (fallback < 0)
                tabs[current].record.state[Visible] = 1;
            else
                current = fallback;
        }
        setCurrentIndex(current);
        resize(qBound(1, input["宽度"].toInt(200), 16384), qBound(1, input["高度"].toInt(160), 16384));
        ready = true;
        arrange(true);
    }
    void geometryForDesigner(QRect &page, QVector<QRect> &headers) const {
        page = layout.page;
        headers = layout.headers;
    }
    ~AdvancedTabs() override {
        ready = false;
        for (const auto &tab : qAsConst(tabs))
            for (const auto &child : tab.children)
                child.restore();
    }
    std::optional<QByteArray> readBytes(const QString &key) const {
        if (key == "子夹管理") {
            tabdata::Pages pages;
            pages.version = pageVersion;
            for (int i = 0; i < tabs.size(); ++i) {
                auto entry = tabs[i].record;
                if (decode(entry.name) != tabText(i))
                    entry.name = ansi(tabText(i));
                pages.items.append(entry);
            }
            return pages.bytes();
        }
        if (key == "字体")
            return property("_ecc_font").toByteArray();
        int ix = tabdata::images.indexOf(key);
        if (ix >= 0)
            return assets[ix];
        return std::nullopt;
    }
    bool writeBytes(const QString &key, const QByteArray &raw) {
        int ix = tabdata::images.indexOf(key);
        if (ix >= 0)
            setImage(ix, raw);
        else if (key == "字体") {
            if (raw.size() != 60)
                return true;
            setProperty("_ecc_font", raw);
            setFont(logFont(raw, font()));
        } else if (key == "子夹管理") {
            tabdata::Pages pages;
            if (!pages.parse(raw))
                return true;
            for (int i = pages.items.size(); i < tabs.size(); ++i)
                if (tabs[i].fixed)
                    return true;
            while (tabs.size() > pages.items.size())
                if (!remove(tabs.size() - 1))
                    return true;
            for (int i = 0; i < pages.items.size(); ++i) {
                auto title = decode(pages.items[i].name);
                if (i >= tabs.size()) {
                    tabs.append(Tab{pages.items[i], false, {}});
                    addTab(new QWidget(this), title);
                } else {
                    tabs[i].record = pages.items[i];
                    setTabText(i, title);
                }
            }
            pageVersion = pages.version;
            ++revision;
        } else
            return false;
        arrange(true);
        return true;
    }
    std::optional<QString> read(const QString &key) const {
        if (key == "现行子夹")
            return QString::number(currentIndex());
        if (key == "页面区左边")
            return QString::number(layout.page.left());
        if (key == "页面区顶边")
            return QString::number(layout.page.top());
        if (key == "页面区宽度")
            return QString::number(layout.page.width());
        if (key == "页面区高度")
            return QString::number(layout.page.height());
        if (tabdata::flags.contains(key))
            return value(key) ? "真" : "假";
        if (props.contains(key))
            return QString::number(value(key));
        return std::nullopt;
    }
    bool write(const QString &key, const QString &input) {
        int n = input.toInt();
        if (key == "现行子夹") {
            changePage(n);
            return true;
        }
        if (!props.contains(key))
            return false;
        if (tabdata::flags.contains(key))
            n = input == "真" || input == "true" || n != 0;
        normalize(key, n);
        if (key == "显示隐藏子夹" && !n && !visible(currentIndex())) {
            if (!changePage(adjacent(currentIndex(), 1, false)))
                normalize(key, 1);
        }
        hovered = -1;
        arrange(true);
        return true;
    }
    std::optional<QVariant> command(int op, const QVariantList &args) {
        auto number = [&](int at, int def = 0) {
            auto v = args.value(at);
            return v.isValid() ? v.toInt() : def;
        };
        auto send = [&](int at, int v) {
            if (auto slot = args.value(at).value<void *>())
                storeValue(slot, i32(v));
        };
        int i = number(0, -1);
        switch (op) {
            case 31: {
                if (count() >= tabdata::maximum)
                    return -1;
                int pos = number(1, count());
                if (pos < 0 || pos > count())
                    pos = count();
                Tab tab;
                auto title = args.value(0).toString();
                tab.fixed = false;
                tab.record.name = ansi(title);
                for (int k = 0; k < 3; ++k)
                    tab.record.state[Icon + k] = number(2 + k, -1);
                tabs.insert(pos, tab);
                insertTab(pos, new QWidget(this), title);
                ++revision;
                hovered = -1;
                arrange(true);
                return pos;
            }
            case 32:
                return remove(i);
            case 33:
                return embed(number(3, currentIndex()),
                             qobject_cast<QWidget *>(args.value(0).value<QObject *>()), number(1),
                             number(2));
            case 39:
                return count();
            case 40:
                return valid(i) ? tabText(i) : QString();
            case 41: {
                if (!valid(i))
                    return false;
                auto name = args.value(1).toString();
                tabs[i].record.name = ansi(name);
                setTabText(i, name);
                arrange(true);
                return true;
            }
            case 42:
            case 44:
            case 46:
            case 48: {
                if (!valid(i))
                    return 0;
                int base = op == 42 ? Icon : op == 44 ? Value : op == 46 ? Color : Background;
                for (int k = 0; k < 3; ++k)
                    send(k + 1, tabs.at(i).record.state[base + k]);
                return 1;
            }
            case 43:
            case 45:
            case 47:
            case 49: {
                bool all = op == 49 && i == -1;
                if (!all && !valid(i))
                    return 0;
                int base = op == 43 ? Icon : op == 45 ? Value : op == 47 ? Color : Background;
                for (int j = all ? 0 : i; j < (all ? tabs.size() : i + 1); ++j)
                    for (int k = 0; k < 3; ++k)
                        tabs[j].record.state[base + k] = number(k + 1, op == 45 || op == 47 ? 0 : -1);
                if (op == 43)
                    arrange(true);
                else if (op != 45)
                    update();
                return 1;
            }
            case 50:
                return valid(i) ? decode(tabs.at(i).record.tip) : QString();
            case 51:
                if (!valid(i))
                    return false;
                pageVersion = qMax(2, pageVersion);
                tabs[i].record.tip = ansi(args.value(1).toString());
                return true;
            case 60: {
                QRect r = i == -1 ? layout.strip : layout.headers.value(i);
                if (!r.isEmpty()) {
                    QWidget *base = window();
                    if (auto form = dynamic_cast<Window *>(base))
                        base = form->client();
                    r.moveTopLeft(mapTo(base, r.topLeft()));
                }
                send(1, r.x());
                send(2, r.y());
                send(3, r.width());
                send(4, r.height());
                return 1;
            }
            case 61:
                if (i == -1)
                    i = currentIndex();
                return valid(i) ? controlHandle(widget(i)) : 0;
            case 67:
                if (i == -1)
                    i = currentIndex();
                if (!valid(i))
                    return false;
                tabs[i].record.state[Enabled] = !number(1, 1);
                update();
                return true;
            case 68:
                if (i == -1)
                    i = currentIndex();
                return valid(i) && !tabs.at(i).record.state[Enabled];
            case 69:
                return hideTab(i, number(1, 1) != 0);
            case 70:
                if (i == -1)
                    i = currentIndex();
                return valid(i) && !tabs.at(i).record.state[Visible];
            case 71:
                arrange();
                repaint();
                if (currentWidget())
                    currentWidget()->repaint();
                return QVariant{};
            default:
                return std::nullopt;
        }
    }
};
} // namespace

QWidget *makeAdvancedTabs(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "高级选择夹" ? new AdvancedTabs(settings, parent) : nullptr;
}
bool advancedTabsGeometry(const QWidget *control, QRect &page, QVector<QRect> &headers) {
    auto tabs = dynamic_cast<const AdvancedTabs *>(control);
    if (!tabs)
        return false;
    tabs->geometryForDesigner(page, headers);
    return true;
}
bool bindAdvancedTabs(QObject *object, const QString &event, EventHandler handler) {
    auto tabs = dynamic_cast<AdvancedTabs *>(object);
    if (!tabs || !events.contains(event))
        return false;
    tabs->handlers[event] = std::move(handler);
    return true;
}
std::optional<QString> readAdvancedTabs(QObject *object, const QString &key) {
    auto tabs = dynamic_cast<AdvancedTabs *>(object);
    return tabs ? tabs->read(key) : std::nullopt;
}
bool writeAdvancedTabs(QObject *object, const QString &key, const QString &value) {
    auto tabs = dynamic_cast<AdvancedTabs *>(object);
    return tabs && tabs->write(key, value);
}
std::optional<QByteArray> readAdvancedTabsBytes(QObject *object, const QString &key) {
    auto tabs = dynamic_cast<AdvancedTabs *>(object);
    return tabs ? tabs->readBytes(key) : std::nullopt;
}
bool writeAdvancedTabsBytes(QObject *object, const QString &key, const QByteArray &value) {
    auto tabs = dynamic_cast<AdvancedTabs *>(object);
    return tabs && tabs->writeBytes(key, value);
}
std::optional<QVariant> advancedTabsCommand(QObject *object, int op, const QVariantList &args) {
    auto tabs = dynamic_cast<AdvancedTabs *>(object);
    return tabs ? tabs->command(op, args) : std::nullopt;
}
} // namespace e::rt
