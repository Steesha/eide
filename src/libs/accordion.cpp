#include "accordion.hpp"
#include "drawing.hpp"
#include "images.hpp"
#include "variant.hpp"
#include <QtEndian>
#include <array>

namespace e::rt {
namespace {
const QStringList imageKeys{"项目图标图片组", "项目列表图片组", "菜单图标图片组", "菜单背景图片组"};
const QStringList fontKeys{"菜单字体", "项目字体"};
const QStringList colors{"菜单底色",   "菜单下按色",     "菜单悬停色",     "菜单选中色",
                         "菜单文本色", "菜单下按文本色", "菜单悬停文本色", "菜单选中文本色",
                         "项目文本色", "项目悬停文本色", "项目选中文本色", "亮边框色",
                         "暗边框色"};
const QStringList options{"菜单高度", "菜单滚动速度", "平面", "XP风格", "闪烁选中项目"};
const QStringList flags{"平面", "闪烁选中项目", "显示菜单图标", "显示菜单文本"};
const QStringList eventNames{"项目被选择", "菜单被改变", "项目名称被改变", "菜单名称被改变", "项目被拖动",
                             "菜单被单击", "菜单被右击", "项目被右击",     "项目被双击"};
constexpr int maxMenus = 4096, maxItems = 131072, maxBytes = 64 * 1024 * 1024;

struct Item {
    QString name, tip;
    int icon = -1, value = 0;
    bool disabled = false, hidden = false;
};
struct Folder : Item {
    QVector<Item> items;
    std::array<int, 4> background{{-1, -1, -1, -1}};
    int reserved = 0;
    bool embedded = false;
    QPointer<QWidget> widget, originalParent;
    QRect geometry;
    bool wasHidden = false;
    void detach() const {
        if (!widget || !originalParent)
            return;
        auto w = widget;
        auto box = geometry;
        bool hidden = wasHidden;
        w->setParent(originalParent);
        if (w)
            w->setGeometry(box);
        if (w)
            w->setVisible(!hidden);
    }
};

struct Reader {
    const QByteArray &data;
    int at = 0;
    bool good = true;
    int number() {
        if (!good || data.size() - at < 4) {
            good = false;
            return 0;
        }
        at += 4;
        return qFromLittleEndian<qint32>(data.constData() + at - 4);
    }
    QByteArray block(int n) {
        if (!good || n < 0 || n > data.size() - at) {
            good = false;
            return {};
        }
        at += n;
        return data.mid(at - n, n);
    }
    QByteArray field() { return block(number()); }
    QString string() { return decode(field()); }
    bool done() const { return good && at == data.size(); }
};

// Version 5 starts with the folder count. Version 6 prefixes -1 and adds
// length-prefixed tooltips. There is no alignment padding after a GBK string.
bool parseItems(const QByteArray &raw, QVector<Folder> &out, bool &hasTips) {
    if (raw.isEmpty())
        return true;
    if (raw.size() > maxBytes)
        return false;
    Reader r{raw};
    int count = r.number();
    hasTips = count == -1;
    if (hasTips)
        count = r.number();
    if (!r.good || count < 0 || count > maxMenus)
        return false;
    int remaining = maxItems;
    for (int i = 0; i < count; ++i) {
        Folder folder;
        folder.name = r.string();
        folder.value = r.number();
        folder.icon = r.number();
        for (auto &picture : folder.background)
            picture = r.number();
        folder.reserved = r.number();
        if (hasTips)
            folder.tip = r.string();
        int items = r.number();
        if (!r.good || items < 0 || items > remaining)
            return false;
        remaining -= items;
        for (int j = 0; j < items; ++j) {
            Item item;
            item.name = r.string();
            item.icon = r.number();
            item.value = r.number();
            if (hasTips)
                item.tip = r.string();
            if (!r.good)
                return false;
            folder.items.append(std::move(item));
        }
        out.append(std::move(folder));
    }
    return r.done();
}

QByteArray encodeItems(const QVector<Folder> &folders, bool tips) {
    QByteArray out;
    bool full = false;
    auto number = [&](qint32 v) {
        if (out.size() > maxBytes - 4) {
            full = true;
            return;
        }
        auto n = qToLittleEndian(v);
        out.append(reinterpret_cast<const char *>(&n), 4);
    };
    auto string = [&](const QString &s) {
        if (s.size() > maxBytes) {
            full = true;
            return;
        }
        auto bytes = ansi(s);
        number(bytes.size());
        if (bytes.size() > maxBytes - out.size()) {
            full = true;
            return;
        }
        out.append(bytes);
    };
    if (tips)
        number(-1);
    number(folders.size());
    for (const auto &folder : folders) {
        string(folder.name);
        number(folder.value);
        number(folder.icon);
        for (auto picture : folder.background)
            number(picture);
        number(folder.reserved);
        if (tips)
            string(folder.tip);
        number(folder.items.size());
        for (const auto &item : folder.items) {
            string(item.name);
            number(item.icon);
            number(item.value);
            if (tips)
                string(item.tip);
            if (full)
                return {};
        }
        if (full)
            return {};
    }
    return out;
}

// Commit the decoded settings only if all variable-length fields fit. Explicit
// project values override the imported designer record.
QJsonObject initialSettings(QJsonObject fields) {
    auto raw = QByteArray::fromBase64(fields.take("原属性").toString().toLatin1());
    Reader r{raw};
    QJsonObject values;
    values["现行选中菜单"] = r.number();
    values["现行选中项目"] = r.number();
    values["背景颜色"] = r.number();
    int version = r.number();
    if (version != 5 && version != 6)
        return fields;
    values["排列方式"] = r.number();
    auto block = [&](const QString &key, int n = -1) {
        auto data = n == -1 ? r.field() : r.block(n);
        if (!fields.contains(key))
            values[key] = QString::fromLatin1(data.toBase64());
    };
    block(imageKeys[0]);
    block(imageKeys[1]);
    block("项目");
    for (const auto &key : colors)
        values[key] = r.number();
    r.number(); // unused colour between 暗边框色 and the first LOGFONT
    for (const auto &key : fontKeys)
        block(key, 60);
    for (const auto &key : options)
        values[key] = r.number();
    block(imageKeys[2]);
    block(imageKeys[3]);
    values["显示菜单文本"] = r.number();
    values["显示菜单图标"] = r.number();
    if (!r.done())
        return fields;
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
        values[it.key()] = it.value();
    return values;
}

class Accordion final : public QWidget {
    struct Hit {
        int menu = -1, item = -1;
        bool operator==(const Hit &h) const { return menu == h.menu && item == h.item; }
    };
    QVector<Folder> folders;
    QMap<QString, int> values{{"菜单高度", 23},       {"菜单滚动速度", 30}, {"排列方式", 0},
                              {"背景颜色", 0x808080}, {"前景颜色", 0},      {"平面", 1},
                              {"XP风格", 1},          {"闪烁选中项目", 1},  {"显示菜单文本", 1},
                              {"显示菜单图标", 1}};
    QMap<QString, QByteArray> data;
    std::array<QVector<QPixmap>, 4> images;
    QFont folderFont, itemFont;
    QVector<int> visibleFolders, visibleItems;
    int active = -1, selected = -1, totalItems = 0, first = 0;
    bool hasTips = true, dragging = false, flash = false;
    quint64 revision = 0;
    Hit hover, pressed;
    QPoint origin;
    QTimer blink;
    QVariantAnimation transition;
    QPointer<QLineEdit> editor;
    int previous = -1;

    bool valid(int m) const { return m >= 0 && m < folders.size(); }
    bool valid(int m, int i) const { return valid(m) && i >= 0 && i < folders[m].items.size(); }
    bool enabled(Hit h) const {
        if (!valid(h.menu))
            return false;
        auto &f = folders[h.menu];
        if (f.hidden || f.disabled)
            return false;
        return h.item < 0 ||
               (valid(h.menu, h.item) && !f.items[h.item].disabled && !f.items[h.item].hidden);
    }
    int notify(const QString &name, QVariantList args) {
        auto fn = events.value(name);
        return fn ? fn(&args) : -1;
    }
    bool rename(Hit h, const QString &text) {
        if (!valid(h.menu) || (h.item != -1 && !valid(h.menu, h.item)))
            return false;
        QPointer<Accordion> guard(this);
        auto before = revision;
        if (!notify(h.item == -1 ? "菜单名称被改变" : "项目名称被改变", {text}) || !guard ||
            revision != before)
            return false;
        if (h.item == -1)
            folders[h.menu].name = text;
        else
            folders[h.menu].items[h.item].name = text;
        update();
        return true;
    }
    int headerHeight() const {
        int limit = height() / qMax(1, visibleFolders.size());
        return qMax(1, qMin(limit, values.value("菜单高度")));
    }
    int gap() const { return qMax(0, height() - headerHeight() * visibleFolders.size()); }
    int headerY(int index) const {
        int id = visibleFolders[index];
        int y = index * headerHeight();
        auto offset = [&](int m) {
            return id > m && m != -1 ? gap() : 0;
        };
        int target = offset(active);
        if (transition.state() == QVariantAnimation::Running)
            return y + qRound(offset(previous) +
                              (target - offset(previous)) * transition.currentValue().toReal());
        return y + target;
    }
    QRect header(int index) const { return {0, headerY(index), width(), headerHeight()}; }
    QRect panel() const {
        int at = visibleFolders.indexOf(active);
        if (at < 0)
            return {};
        int y = headerY(at) + headerHeight();
        int end = at + 1 < visibleFolders.size() ? headerY(at + 1) : height();
        return QRect(0, y, width(), qMax(0, end - y));
    }
    int rowHeight() const {
        int mode = values.value("排列方式");
        auto &icons = images[mode];
        int icon = icons.isEmpty() ? 0 : qMin(2048, icons.first().height() + 4);
        int text = QFontMetrics(itemFont).height() + 6;
        return mode ? qMax(text, icon) : text + icon + 6;
    }
    int pageSize() const { return qMax(1, panel().height() / rowHeight()); }
    int maxFirst() const { return qMax(0, visibleItems.size() - pageSize()); }
    void ensureVisible() {
        int row = visibleItems.indexOf(selected);
        if (row >= 0)
            first = qBound(row - pageSize() + 1, first, row);
        first = qBound(0, first, maxFirst());
    }
    QRect rowBox(int row) const {
        auto area = panel();
        return {area.x(), area.y() + (row - first) * rowHeight(), area.width(), rowHeight()};
    }
    Hit hit(QPoint pos) const {
        if (!rect().contains(pos))
            return {};
        for (int i = 0; i < visibleFolders.size(); ++i)
            if (header(i).contains(pos))
                return {visibleFolders[i], -1};
        auto box = panel();
        if (box.contains(pos)) {
            int row = first + (pos.y() - box.top()) / rowHeight();
            if (row < visibleItems.size())
                return {active, visibleItems[row]};
        }
        return {};
    }
    void positionWidgets() {
        auto area = panel();
        auto before = revision;
        QPointer<Accordion> guard(this);
        for (int i = 0; i < folders.size(); ++i) {
            auto w = folders.at(i).widget;
            if (!w || w->parentWidget() != this)
                continue;
            if (i == active)
                w->setGeometry(area);
            if (!guard || before != revision)
                return;
            if (w)
                w->setVisible(i == active && !area.isEmpty());
            if (!guard || before != revision)
                return;
        }
    }
    void updateTimer() {
        blink.stop();
        flash = false;
        if (values.value("闪烁选中项目") && selected >= 0 && isVisible())
            blink.start(480);
    }
    void rebuild() {
        ++revision;
        if (editor) {
            // Hiding a focused QLineEdit emits editingFinished synchronously.
            // Its former index may no longer refer to the item being edited.
            auto input = editor;
            editor = nullptr;
            input->hide();
            input->deleteLater();
        }
        hover = pressed = {};
        dragging = false;
        transition.stop();
        visibleFolders.clear();
        visibleItems.clear();
        for (int i = 0; i < folders.size(); ++i)
            if (!folders.at(i).hidden)
                visibleFolders.append(i);
        if (!visibleFolders.contains(active))
            active = visibleFolders.value(0, -1);
        if (valid(active)) {
            auto &items = folders.at(active).items;
            for (int i = 0; i < items.size(); ++i)
                if (!items[i].hidden)
                    visibleItems.append(i);
        }
        if (!visibleItems.contains(selected))
            selected = -1;
        ensureVisible();
        updateTimer();
        update();
        positionWidgets();
    }
    void chooseMenu(int m, bool animate = true) {
        if (!valid(m) || folders.at(m).hidden || m == active)
            return;
        previous = active;
        active = m;
        selected = -1;
        first = 0;
        rebuild();
        int speed = values.value("菜单滚动速度");
        if (animate && speed >= headerHeight() && previous >= 0 && gap() > 0 && isVisible()) {
            transition.setDuration(qBound(50, 16 * (gap() / speed), 520));
            transition.start();
        }
        notify("菜单被改变", {m});
    }
    void chooseItem(int item, bool clicked = false) {
        if (item != -1 && (!valid(active, item) || folders.at(active).items[item].hidden))
            return;
        selected = item;
        ensureVisible();
        updateTimer();
        update();
        if (clicked && item >= 0)
            notify("项目被选择", {active, item});
    }

    QColor color(const QString &key, QColor fallback) const {
        int value = values.value(key, defaultColor);
        return value == defaultColor ? fallback : rgbOf(value);
    }
    QColor theme(int mode) const {
        // Four tones per theme, in normal, pressed, hover, selected order.
        static const QRgb xp[][4] = {{0xefefef, 0xc5c5c5, 0xffffff, 0xd9d9d9},
                                     {0xdceafd, 0x90b8ec, 0xf0f8ff, 0xb3d4fa},
                                     {0xe3e9cb, 0xb7c682, 0xf8fce9, 0xcad8a6},
                                     {0xe9e8f1, 0xbab8cc, 0xfbfaff, 0xd2cfe6}};
        int style = values.value("XP风格");
        return QColor::fromRgb(xp[style < 4 ? style : 0][mode]);
    }
    void border(QPainter &p, QRect r, bool down) const {
        auto dark = color("暗边框色", Qt::darkGray), light = color("亮边框色", Qt::white);
        p.setPen(values.value("平面") || down ? dark : light);
        p.drawLine(r.topLeft(), r.topRight());
        p.drawLine(r.topLeft(), r.bottomLeft());
        p.setPen(values.value("平面") || !down ? dark : light);
        p.drawLine(r.topRight(), r.bottomRight());
        p.drawLine(r.bottomLeft(), r.bottomRight());
    }
    void drawHeader(QPainter &p, int index) const {
        int m = visibleFolders[index];
        auto &folder = folders[m];
        auto box = header(index);
        auto area = box.adjusted(5, 1, -5, -1);
        bool current = active == m, over = hover == Hit{m, -1} && !folder.disabled;
        bool down = over && pressed == hover;
        int mode = down ? 1 : over ? 2 : current ? 3 : 0;
        int picture = (current ? 1 : 0) + (over ? 2 : 0);
        auto bg = images[3].value(folder.background[picture]);
        if (bg.isNull())
            bg = images[3].value(folder.background[current ? 1 : 0]);
        if (bg.isNull())
            bg = images[3].value(folder.background[0]);
        p.save();
        p.setClipRect(box);
        if (!bg.isNull())
            p.drawPixmap(box, bg);
        else {
            auto base = color(colors[mode], theme(mode));
            if (values.value("XP风格") && values.value("XP风格") != 4) {
                QLinearGradient brush(box.topLeft(), box.bottomLeft());
                brush.setColorAt(0, base.lighter(109));
                brush.setColorAt(1, base.darker(105));
                p.fillRect(box, brush);
            } else
                p.fillRect(box, base);
            border(p, box, down);
        }
        if (down)
            area.translate(1, 1);
        p.setOpacity(folder.disabled ? 0.55 : 1.0);
        auto icon = images[2].value(folder.icon);
        bool drawIcon = !icon.isNull() && (bg.isNull() || values.value("显示菜单图标"));
        bool drawText = bg.isNull() || values.value("显示菜单文本");
        if (drawIcon) {
            auto extent = icon.size().boundedTo(area.size());
            int x = drawText ? area.left() : area.center().x() - extent.width() / 2;
            p.drawPixmap(QRect(QPoint(x, area.center().y() - extent.height() / 2), extent), icon);
            area.adjust(extent.width() + 5, 0, 0, 0);
        }
        if (drawText && !area.isEmpty()) {
            p.setFont(folderFont);
            p.setPen(color(colors[4 + mode], Qt::black));
            auto text = p.fontMetrics().elidedText(folder.name, Qt::ElideRight, area.width());
            p.drawText(area, Qt::AlignVCenter | (drawIcon ? Qt::AlignLeft : Qt::AlignHCenter), text);
        }
        p.restore();
    }
    void drawItem(QPainter &p, QRect box, int i) const {
        auto &item = folders[active].items[i];
        bool over = hover == Hit{active, i} && !item.disabled;
        bool down = over && pressed == hover;
        bool current = selected == i;
        int mode = over ? 1 : current ? 2 : 0;
        bool list = values.value("排列方式");
        auto icon = images[list ? 1 : 0].value(item.icon);
        auto text = box.adjusted(4, 2, -4, -2);
        p.save();
        p.setOpacity(item.disabled ? 0.48 : current && flash ? 0.72 : 1.0);
        if (list && (current || over))
            border(p, box.adjusted(1, 1, -1, -1), current || down);
        if (!icon.isNull()) {
            auto size = icon.size().boundedTo(text.size());
            int x = list ? text.left() : box.center().x() - size.width() / 2;
            int y = list ? box.center().y() - size.height() / 2 : text.top() + 2;
            QRect iconBox(QPoint(x, y), size);
            if (!list && (over || current))
                border(p, iconBox.adjusted(-2, -2, 2, 2), current || down);
            p.drawPixmap(iconBox.translated(down, down), icon);
            if (list)
                text.adjust(size.width() + 6, 0, 0, 0);
            else
                text.setTop(iconBox.bottom() + 2);
        }
        p.setPen(color(colors[8 + mode], Qt::white));
        p.setFont(itemFont);
        p.drawText(text, Qt::AlignVCenter | (list ? Qt::AlignLeft : Qt::AlignHCenter),
                   p.fontMetrics().elidedText(item.name, Qt::ElideRight, qMax(0, text.width())));
        if (dragging && over) {
            p.setPen(QPen(palette().color(QPalette::Highlight), 2));
            p.drawLine(box.topLeft(), box.topRight());
        }
        p.restore();
    }
    QRect scrollBox(int direction) const {
        auto content = panel();
        if (content.height() < 32 || content.width() < 20 ||
            (direction < 0 ? first == 0 : first >= maxFirst()))
            return {};
        return {content.right() - 16, direction < 0 ? content.top() + 2 : content.bottom() - 15, 14, 14};
    }
    void startEdit(Hit h) {
        if (editor || !enabled(h))
            return;
        int row = h.item == -1 ? visibleFolders.indexOf(h.menu) : visibleItems.indexOf(h.item);
        if (row < 0)
            return;
        auto box = h.item == -1 ? header(row) : rowBox(row).intersected(panel());
        auto input = editor = new QLineEdit(this);
        input->setGeometry(box);
        input->setFont(h.item < 0 ? folderFont : itemFont);
        input->setText(h.item < 0 ? folders.at(h.menu).name : folders.at(h.menu).items[h.item].name);
        input->selectAll();
        input->installEventFilter(this);
        connect(input, &QLineEdit::editingFinished, this, [this, input, h] {
            if (editor != input)
                return;
            editor = nullptr;
            auto value = input->text();
            input->hide();
            input->deleteLater();
            rename(h, value);
        });
        input->show();
        input->setFocus();
    }

protected:
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (editor && obj == editor && event->type() == QEvent::KeyPress &&
            static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            auto input = editor;
            editor = nullptr;
            input->hide();
            input->deleteLater();
            setFocus();
            return true;
        }
        return QWidget::eventFilter(obj, event);
    }
    bool event(QEvent *event) override {
        if (event->type() == QEvent::ToolTip) {
            auto help = static_cast<QHelpEvent *>(event);
            auto h = hit(help->pos());
            QString tip;
            if (valid(h.menu)) {
                auto &folder = folders.at(h.menu);
                tip = h.item < 0 ? folder.tip : folder.items[h.item].tip;
            }
            if (!tip.isEmpty())
                QToolTip::showText(help->globalPos(), Qt::convertFromPlainText(tip), this);
            else
                QToolTip::hideText();
            return true;
        }
        return QWidget::event(event);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), color("背景颜色", palette().color(QPalette::Window)));
        for (int i = 0; i < visibleFolders.size(); ++i)
            drawHeader(p, i);
        auto content = panel();
        if (content.isEmpty())
            return;
        p.setClipRect(content);
        int height = rowHeight();
        for (int row = first, y = content.top(); row < visibleItems.size() && y <= content.bottom();
             ++row, y += height)
            drawItem(p, QRect(content.left(), y, content.width(), height), visibleItems[row]);
        for (int dir : {-1, 1}) {
            auto box = scrollBox(dir);
            if (box.isEmpty())
                continue;
            p.fillRect(box, theme(0));
            border(p, box, false);
            auto pt = box.center();
            p.setBrush(Qt::black);
            p.setPen(Qt::NoPen);
            p.drawPolygon(
                QPolygon({pt + QPoint(-4, -2 * dir), pt + QPoint(4, -2 * dir), pt + QPoint(0, 3 * dir)}));
        }
    }
    void resizeEvent(QResizeEvent *) override {
        ensureVisible();
        positionWidgets();
    }
    void showEvent(QShowEvent *) override {
        updateTimer();
        positionWidgets();
    }
    void hideEvent(QHideEvent *) override {
        blink.stop();
        transition.stop();
        pressed = hover = {};
        dragging = false;
    }
    void leaveEvent(QEvent *) override {
        hover = {};
        update();
    }
    void mousePressEvent(QMouseEvent *event) override {
        auto point = event->pos();
        if (event->button() != Qt::LeftButton && event->button() != Qt::RightButton)
            return event->ignore();
        if (event->button() == Qt::LeftButton)
            for (int dir : {-1, 1}) {
                if (!scrollBox(dir).contains(point))
                    continue;
                first += dir;
                update();
                return;
            }
        auto h = hit(point);
        if (!enabled(h))
            return;
        if (event->button() == Qt::RightButton) {
            if (h.item == -1)
                notify("菜单被右击", {h.menu});
            else
                notify("项目被右击", {h.menu, h.item});
            return;
        }
        pressed = hover = h;
        origin = point;
        dragging = false;
        update();
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        hover = hit(event->pos());
        if (pressed.item >= 0 && event->buttons() & Qt::LeftButton &&
            (event->pos() - origin).manhattanLength() >= QApplication::startDragDistance())
            dragging = true;
        update();
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton)
            return;
        auto h = hit(event->pos()), start = pressed;
        bool drag = dragging;
        dragging = false;
        pressed = {};
        update();
        if (!enabled(h))
            return;
        QPointer<Accordion> guard(this);
        if (drag && start.menu == active && start.item >= 0 && h.item >= 0 && start.item != h.item) {
            auto before = revision;
            if (!notify("项目被拖动", {start.menu, start.item}) || !guard || before != revision)
                return;
            folders[active].items.move(start.item, h.item);
            if (selected == start.item)
                selected = h.item;
            else if (start.item < selected && selected <= h.item)
                --selected;
            else if (h.item <= selected && selected < start.item)
                ++selected;
            rebuild();
        } else if (start == h && !drag) {
            if (h.item < 0) {
                chooseMenu(h.menu);
                if (guard && active == h.menu)
                    notify("菜单被单击", {h.menu});
            } else
                chooseItem(h.item, true);
        }
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton)
            return;
        auto h = hit(event->pos());
        if (enabled(h) && h.item >= 0)
            notify("项目被双击", {h.menu, h.item});
    }
    void wheelEvent(QWheelEvent *event) override {
        int delta = event->angleDelta().y();
        if (!delta || !maxFirst())
            return event->ignore();
        first =
            qBound(0, first - (delta > 0 ? 1 : -1) * qMax(1, QApplication::wheelScrollLines()), maxFirst());
        update();
    }
    void keyPressEvent(QKeyEvent *event) override {
        int key = event->key();
        if (key == Qt::Key_F2)
            return startEdit({active, selected});
        if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
            if (enabled({active, selected}) && selected >= 0)
                chooseItem(selected, true);
            return;
        }
        bool horizontal = key == Qt::Key_Right || key == Qt::Key_Left;
        int step = horizontal ? (key == Qt::Key_Right ? 1 : -1)
                              : (key == Qt::Key_Up || key == Qt::Key_End ? -1 : 1);
        if (!horizontal && key != Qt::Key_Up && key != Qt::Key_Down && key != Qt::Key_Home &&
            key != Qt::Key_End)
            return QWidget::keyPressEvent(event);
        const auto &indices = horizontal ? visibleFolders : visibleItems;
        int row = indices.indexOf(horizontal ? active : selected);
        if (key == Qt::Key_Home)
            row = -1;
        if (key == Qt::Key_End || (row < 0 && step < 0))
            row = indices.size();
        for (row += step; row >= 0 && row < indices.size(); row += step) {
            int i = indices[row];
            if (!enabled(horizontal ? Hit{i, -1} : Hit{active, i}))
                continue;
            if (horizontal)
                chooseMenu(i);
            else
                chooseItem(i, true);
            break;
        }
    }

    bool replaceItems(const QByteArray &bytes) {
        QVector<Folder> next;
        bool tips = true;
        if (!parseItems(bytes, next, tips))
            return false;
        folders.swap(next);
        totalItems = 0;
        for (const auto &f : qAsConst(folders))
            totalItems += f.items.size();
        hasTips = tips;
        active = selected = -1;
        first = 0;
        for (const auto &old : qAsConst(next))
            old.detach();
        rebuild();
        return true;
    }
    bool addMenu(QString name, int pos, int value, QWidget *component = nullptr) {
        if (pos < 0 || pos > folders.size() || folders.size() >= maxMenus)
            return false;
        Folder f;
        f.name = std::move(name);
        f.value = value;
        if (component) {
            // Only a live sibling/descendant from this project window can be
            // embedded. A detached widget is restored to its original owner.
            if (component == this || component->isWindow() || component->window() != window() ||
                component->isAncestorOf(this) || isAncestorOf(component) ||
                dynamic_cast<Accordion *>(component->parentWidget()))
                return false;
            f.widget = component;
            f.embedded = true;
            f.originalParent = component->parentWidget();
            f.wasHidden = component->isHidden();
            f.geometry = component->geometry();
            component->setParent(this);
            if (!f.widget)
                return false;
        }
        folders.insert(pos, std::move(f));
        if (active >= pos)
            ++active;
        rebuild();
        return true;
    }
    bool removeMenu(int m) {
        if (!valid(m))
            return false;
        auto old = folders.takeAt(m);
        totalItems -= old.items.size();
        if (m == active) {
            active = qMin(m, folders.size() - 1);
            selected = -1;
            first = 0;
        } else if (m < active)
            --active;
        old.detach();
        rebuild();
        return true;
    }

public:
    QMap<QString, EventHandler> events;
    explicit Accordion(const QJsonObject &fields, QWidget *parent)
        : QWidget(parent), folderFont(font()), itemFont(font()) {
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        transition.setStartValue(0.0);
        transition.setEndValue(1.0);
        transition.setEasingCurve(QEasingCurve::OutCubic);
        connect(&transition, &QVariantAnimation::valueChanged, this, [this] {
            positionWidgets();
            update();
        });
        connect(&blink, &QTimer::timeout, this, [this] {
            flash = !flash;
            update(panel());
        });
        const int defaults[] = {defaultColor, defaultColor, defaultColor, defaultColor, 0,       0, 0, 0,
                                0xffffff,     0xff0000,     0xffff,       0xffffff,     0x733c00};
        for (int i = 0; i < colors.size(); ++i)
            values[colors[i]] = defaults[i];
        auto settings = initialSettings(fields);
        for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
            auto k = it.key();
            if (k == "项目" || imageKeys.contains(k) || fontKeys.contains(k))
                writeBytes(k, QByteArray::fromBase64(it.value().toString().toLatin1()));
            else if (values.contains(k))
                write(k, it.value().toVariant().toString());
        }
        active = settings.value("现行选中菜单").toInt(0);
        selected = settings.value("现行选中项目").toInt(-1);
        rebuild();
    }
    ~Accordion() override {
        // During destruction of the form, Qt has already cleared its guarded
        // pointer, and child widgets are destroyed normally with the form.
        for (const auto &f : qAsConst(folders))
            f.detach();
    }
    std::optional<QByteArray> readBytes(const QString &key) const {
        if (key == "项目")
            return encodeItems(folders, hasTips);
        if (imageKeys.contains(key) || fontKeys.contains(key))
            return data.value(key);
        return std::nullopt;
    }
    bool writeBytes(const QString &key, const QByteArray &value) {
        if (key == "项目") {
            replaceItems(value);
            return true;
        }
        int image = imageKeys.indexOf(key);
        if (image >= 0)
            images[image] = imageList(value);
        else if (key == "菜单字体")
            folderFont = logFont(value, font());
        else if (key == "项目字体")
            itemFont = logFont(value, font());
        else
            return false;
        data[key] = value;
        ensureVisible();
        update();
        return true;
    }
    std::optional<QString> read(const QString &key) const {
        if (key == "现行选中菜单")
            return QString::number(active);
        if (key == "现行选中项目")
            return QString::number(selected);
        if (flags.contains(key))
            return values.value(key) ? "真" : "假";
        if (values.contains(key))
            return QString::number(values.value(key));
        return std::nullopt;
    }
    bool write(const QString &key, const QString &value) {
        int n = value.toInt();
        if (key == "现行选中菜单") {
            chooseMenu(n);
            return true;
        }
        if (key == "现行选中项目") {
            chooseItem(n);
            return true;
        }
        if (!values.contains(key))
            return false;
        if (flags.contains(key))
            n = n != 0 || value == "真" || value == "true";
        if (key == "排列方式")
            n = qBound(0, n, 1);
        if (key == "菜单高度")
            n = qBound(1, n, 4096);
        if (key == "菜单滚动速度")
            n = qMax(0, n);
        if (key == "XP风格")
            n = qBound(0, n, 4);
        values[key] = n;
        if (key == "菜单高度" || key == "排列方式") {
            ensureVisible();
            positionWidgets();
        }
        if (key == "闪烁选中项目")
            updateTimer();
        update();
        return true;
    }
    std::optional<QVariant> command(int op, const QVariantList &args) {
        auto number = [&](int i, int fallback = 0) {
            auto v = args.value(i);
            return v.isValid() ? v.toInt() : fallback;
        };
        int a = number(0), b = number(1);
        switch (op) {
            case 1:
                return addMenu(args.value(0).toString(), number(1, folders.size()), number(2));
            case 2: {
                int m = number(1, active);
                if (!valid(m) || folders.at(m).embedded || totalItems >= maxItems)
                    return false;
                auto &items = folders[m].items;
                int pos = number(2, items.size());
                if (pos < 0 || pos > items.size())
                    return false;
                Item item;
                item.name = args.value(0).toString();
                item.icon = number(3, -1);
                item.value = number(4);
                items.insert(pos, item);
                ++totalItems;
                if (m == active && selected >= pos)
                    ++selected;
                // Appending a long imported list must not rebuild every previous
                // row or cause the selected item to blink again for each insert.
                if (pos + 1 == items.size()) {
                    ++revision;
                    if (m == active) {
                        visibleItems.append(pos);
                        update(panel());
                    }
                } else
                    rebuild();
                return true;
            }
            case 3:
                return removeMenu(a);
            case 4: {
                int m = number(1, active);
                if (!valid(m, a))
                    return false;
                folders[m].items.removeAt(a);
                --totalItems;
                if (m == active && selected >= a)
                    selected = selected == a ? -1 : selected - 1;
                rebuild();
                return true;
            }
            case 5:
                return folders.size();
            case 6: {
                int m = number(0, active);
                return valid(m) ? folders.at(m).items.size() : 0;
            }
            case 7:
                return valid(a) ? folders.at(a).name : QString();
            case 8: {
                int m = number(1, active);
                return valid(m, a) ? folders.at(m).items[a].name : QString();
            }
            case 9:
                return rename({a, -1}, args.value(1).toString());
            case 10:
                return a >= 0 && rename({number(2, active), a}, args.value(1).toString());
            case 11: {
                int m = number(0, active);
                return valid(m) ? folders.at(m).value : 0;
            }
            case 12:
            case 15: {
                int m = number(1, active);
                if (!valid(m, a))
                    return op == 12 ? 0 : -1;
                auto &item = folders.at(m).items[a];
                return op == 12 ? item.value : item.icon;
            }
            case 13:
                if (!valid(a))
                    return false;
                folders[a].value = b;
                return true;
            case 14:
            case 16: {
                int m = number(2, active);
                if (!valid(m, a))
                    return 0;
                auto &item = folders[m].items[a];
                if (op == 14)
                    item.value = b;
                else {
                    item.icon = b;
                    update();
                }
                return 1;
            }
            case 17:
                replaceItems({});
                return 0;
            case 18: {
                auto w = qobject_cast<QWidget *>(args.value(1).value<QObject *>());
                return w && addMenu(args.value(0).toString(), number(2, folders.size()), number(3), w);
            }
            case 19:
                if (!valid(a))
                    return 0;
                folders[a].icon = b;
                update();
                return 1;
            case 20:
                return valid(a) ? folders.at(a).icon : -1;
            case 21:
                if (!valid(a))
                    return false;
                for (int i = 0; i < 4; ++i)
                    folders[a].background[i] = number(i + 1, -1);
                update();
                return true;
            case 22:
                if (valid(a))
                    for (int i = 0; i < 4; ++i)
                        if (auto slot = args.value(i + 1).value<void *>())
                            storeValue(slot, i32(folders.at(a).background[i]));
                return 0;
            case 23:
                return valid(a) && folders.at(a).disabled;
            case 24:
                if (!valid(a))
                    return false;
                folders[a].disabled = b != 0;
                update();
                return true;
            case 25:
                return valid(a, b) && folders.at(a).items[b].disabled;
            case 26:
                if (!valid(a, b))
                    return false;
                folders[a].items[b].disabled = number(2) != 0;
                update();
                return true;
            case 27:
                return valid(a) && folders.at(a).hidden;
            case 28:
                if (!valid(a))
                    return false;
                folders[a].hidden = b != 0;
                if (a == active && b)
                    selected = -1;
                rebuild();
                return true;
            case 29:
                return valid(a, b) && folders.at(a).items[b].hidden;
            case 30:
                if (!valid(a, b))
                    return false;
                folders[a].items[b].hidden = number(2) != 0;
                rebuild();
                return true;
            case 91:
                return valid(a) ? folders.at(a).tip : QString();
            case 92:
                if (!valid(a))
                    return false;
                folders[a].tip = args.value(1).toString();
                hasTips = true;
                return true;
            case 93:
                return valid(a, b) ? folders.at(a).items[b].tip : QString();
            case 94:
                if (!valid(a, b))
                    return false;
                folders[a].items[b].tip = args.value(2).toString();
                hasTips = true;
                return true;
            default:
                return std::nullopt;
        }
    }
};
} // namespace

QWidget *makeAccordion(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "卷帘式菜单" ? new Accordion(settings, parent) : nullptr;
}
bool bindAccordion(QObject *object, const QString &event, EventHandler handler) {
    auto bar = dynamic_cast<Accordion *>(object);
    if (!bar || !eventNames.contains(event))
        return false;
    bar->events[event] = std::move(handler);
    return true;
}
std::optional<QString> readAccordion(QObject *object, const QString &key) {
    auto bar = dynamic_cast<Accordion *>(object);
    return bar ? bar->read(key) : std::nullopt;
}
bool writeAccordion(QObject *object, const QString &key, const QString &value) {
    auto bar = dynamic_cast<Accordion *>(object);
    return bar && bar->write(key, value);
}
std::optional<QByteArray> readAccordionBytes(QObject *object, const QString &key) {
    auto bar = dynamic_cast<Accordion *>(object);
    return bar ? bar->readBytes(key) : std::nullopt;
}
bool writeAccordionBytes(QObject *object, const QString &key, const QByteArray &value) {
    auto bar = dynamic_cast<Accordion *>(object);
    return bar && bar->writeBytes(key, value);
}
std::optional<QVariant> accordionCommand(QObject *object, int op, const QVariantList &args) {
    auto bar = dynamic_cast<Accordion *>(object);
    return bar ? bar->command(op, args) : std::nullopt;
}
} // namespace e::rt
