#include "items.hpp"
#include "iext_rows.hpp"
#include "images.hpp"
#include "drawing.hpp"
#include "../rt.hpp"

namespace e::rt {
namespace {
using Json = QJsonObject;
using List = QJsonArray;
int num(const QVariantList &args, int index, int fallback = 0, int batch = -1) {
    auto value = args.value(index);
    if (batch >= 0 && value.type() == QVariant::List) {
        auto values = value.toList();
        value = values.value(qMin(batch, values.size() - 1));
    }
    return value.isValid() ? value.toInt() : fallback;
}
Qt::Alignment alignment(int n) {
    return Qt::AlignVCenter | (n == 1 ? Qt::AlignHCenter : n == 2 ? Qt::AlignRight : Qt::AlignLeft);
}
class Settings {
public:
    Json options;
    QMap<QString, EventHandler> events;
    QMap<QString, QVector<QPixmap>> images;
    explicit Settings(Json settings) : options(std::move(settings)) {
        for (auto it = options.constBegin(); it != options.constEnd(); ++it)
            if (it.key().endsWith("图片组"))
                images[it.key()] = imageList(QByteArray::fromBase64(it.value().toString().toLatin1()));
    }
    virtual ~Settings() = default;
    int notify(const QString &event, QVariantList values = {}) {
        auto handler = events.value(event);
        return handler ? handler(&values) : -1;
    }
    bool flag(const QString &key, bool def = false) const { return options[key].toBool(def); }
    int option(const QString &key, int def = 0) const { return options[key].toInt(def); }
    QPixmap iconAt(int index, const QString &key = "图片组") const {
        return images.value(key).value(index);
    }
    virtual QVariant execCommand(int op, const QVariantList &args) = 0;
    virtual void updateOptions() = 0;
    virtual List rows(const QString &key) const = 0;
    virtual void load(const QString &key, const List &items) = 0;
};
// One direct child keeps QToolBar::actionAt usable for tooltip associations.
// The application handles the arrow itself, so no implicit QMenu is opened.
class SplitButton final : public QToolButton {
    QAction *dropdown;
    QStyleOptionToolButton splitStyle() const {
        QStyleOptionToolButton option;
        initStyleOption(&option);
        option.features &= ~QStyleOptionToolButton::PopupDelay;
        option.features |= QStyleOptionToolButton::HasMenu | QStyleOptionToolButton::MenuButtonPopup;
        option.subControls |= QStyle::SC_ToolButtonMenu;
        return option;
    }
    bool pressed = false;

protected:
    void paintEvent(QPaintEvent *) override {
        auto option = splitStyle();
        if (pressed) {
            option.activeSubControls = QStyle::SC_ToolButtonMenu;
            option.state |= QStyle::State_Sunken;
        }
        QStylePainter painter(this);
        painter.drawComplexControl(QStyle::CC_ToolButton, option);
    }
    void mousePressEvent(QMouseEvent *event) override {
        auto option = splitStyle();
        auto arrow =
            style()->subControlRect(QStyle::CC_ToolButton, &option, QStyle::SC_ToolButtonMenu, this);
        if (arrow.isEmpty() || arrow.width() >= width() / 2)
            arrow = QRect(width() - arrowWidth(), 0, arrowWidth(), height());
        if (event->button() == Qt::LeftButton && arrow.contains(event->pos())) {
            pressed = true;
            update();
            event->accept();
            return;
        }
        QToolButton::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (pressed && event->button() == Qt::LeftButton) {
            pressed = false;
            update();
            event->accept();
            if (rect().contains(event->pos()))
                dropdown->trigger();
            return;
        }
        QToolButton::mouseReleaseEvent(event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Down) {
            event->accept();
            dropdown->trigger();
            return;
        }
        QToolButton::keyPressEvent(event);
    }

public:
    explicit SplitButton(QAction *action, QWidget *parent) : QToolButton(parent), dropdown(action) {}
    int arrowWidth() const { return qMax(12, style()->pixelMetric(QStyle::PM_MenuButtonIndicator)); }
    QSize sizeHint() const override { return QToolButton::sizeHint() + QSize(arrowWidth(), 0); }
};
class Toolbar final : public QToolBar, public Settings {
    struct Button {
        QAction *action;
        QWidget *item;
        QToolButton *body;
        int kind, image, state, extraStyle;
    };
    QVector<Button> buttons;
    bool arranging = false;
    void appearance(const Button &b) {
        auto a = b.action;
        a->setVisible(!(b.state & 8));
        a->setEnabled(!(b.state & 4));
        if (a->isCheckable())
            a->setChecked(b.state & 1);
        b.item->setVisible(a->isVisible());
        if (!b.body)
            return;
        bool flat = flag("平面", true);
        QIcon icon;
        for (auto pair :
             {std::make_pair("图片组", QIcon::Normal), std::make_pair("禁止图片组", QIcon::Disabled),
              std::make_pair("热点图片组", QIcon::Active)}) {
            if (pair.second == QIcon::Active && !flat)
                continue;
            auto p = iconAt(b.image, pair.first);
            if (!p.isNull())
                icon.addPixmap(p, pair.second);
        }
        a->setIcon(icon);
        auto tip = a->property("tip").toString();
        if (Qt::mightBeRichText(tip))
            tip = Qt::convertFromPlainText(tip);
        b.body->setAutoRaise(flat);
        b.body->setToolTip(tip);
        b.body->setStyleSheet((b.state & 16) ? "color:grey" : "");
        if (b.kind == 3) {
            b.body->setText(a->text());
            b.body->setIcon(icon);
            b.body->setIconSize(iconSize());
            b.body->setToolButtonStyle(toolButtonStyle());
        }
        b.body->setDown(b.kind == 0 && (b.state & 2));
    }
    void selectRadio(int i) {
        if (buttons[i].kind != 2)
            return;
        for (int delta : {-1, 1}) {
            for (int j = i + delta; j >= 0 && j < buttons.size() && buttons.at(j).kind == 2; j += delta) {
                if (!(buttons[j].state & 1))
                    continue;
                buttons[j].state &= ~1;
                appearance(buttons[j]);
            }
        }
    }
    void clicked(QAction *action, bool drop) {
        int i = actions().indexOf(action);
        if (i < 0 || i >= buttons.size() || !action->isEnabled() || !action->isVisible())
            return;
        auto &b = buttons[i];
        if (b.kind == 1 || b.kind == 2) {
            selectRadio(i);
            b.state = (b.state & ~1) | int(b.kind == 2 || action->isChecked());
            appearance(b);
        }
        if (drop) {
            auto p = b.item->mapToGlobal(QPoint(0, b.item->height()));
            notify("被下拉", {i, p.x(), p.y()});
        } else if (b.kind != 4)
            notify("被单击", {i});
    }
    int insert(int index, int kind, int picture, const QString &title, const QString &tip, int state,
               int extraStyle = 0) {
        if (index == -1)
            index = buttons.size();
        if (index < 0 || index > buttons.size() || kind < 0 || kind > 4)
            return -1;
        QAction *action;
        if (kind == 3) {
            auto split = new QWidgetAction(this);
            auto body = new SplitButton(split, this);
            split->setDefaultWidget(body);
            action = split;
            connect(body, &QToolButton::clicked, this, [this, action] { clicked(action, false); });
        } else
            action = new QAction(this);
        action->setText(title);
        action->setSeparator(kind == 4);
        action->setCheckable(kind == 1 || kind == 2);
        action->setToolTip(tip);
        action->setProperty("tip", tip);
        insertAction(index < buttons.size() ? buttons.at(index).action : nullptr, action);
        auto item = widgetForAction(action);
        auto body = qobject_cast<QToolButton *>(item);
        buttons.insert(index, {action, item, body, kind, picture, state, extraStyle});
        appearance(buttons[index]);
        connect(action, &QAction::triggered, this, [this, action, kind] { clicked(action, kind == 3); });
        return index;
    }
    void remove(int index) {
        auto action = buttons.takeAt(index).action;
        removeAction(action);
        action->deleteLater();
    }

protected:
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (obj == parentWidget() && event->type() == QEvent::Resize)
            arrange();
        return QToolBar::eventFilter(obj, event);
    }
    bool event(QEvent *e) override {
        if (e->type() == QEvent::ParentAboutToChange && parentWidget())
            parentWidget()->removeEventFilter(this);
        if (e->type() == QEvent::ParentChange && parentWidget())
            parentWidget()->installEventFilter(this);
        auto result = QToolBar::event(e);
        if (e->type() == QEvent::Show || e->type() == QEvent::FontChange || e->type() == QEvent::Resize ||
            e->type() == QEvent::LayoutRequest)
            arrange();
        return result;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        auto bg = option("背景颜色", defaultColor);
        p.fillRect(rect(), bg < 0 ? palette().color(QPalette::Button) : rgbOf(bg));
        if (flag("上边线", true)) {
            p.setPen(palette().color(QPalette::Dark));
            p.drawLine(0, 0, width() - 1, 0);
            p.setPen(palette().color(QPalette::Light));
            p.drawLine(0, 1, width() - 1, 1);
        }
    }

public:
    Toolbar(const Json &settings, QWidget *parent) : QToolBar(parent), Settings(settings) {
        // QToolBar's built-in layout can only collapse excess actions into
        // an extension menu. Keep its actions and child widgets for tooltip
        // association, and arrange visible buttons in rows as in the SDK.
        layout()->setEnabled(false);
        setMovable(false);
        if (parent)
            parent->installEventFilter(this);
        if (!options.contains("背景颜色"))
            options["背景颜色"] = defaultColor;
        updateOptions();
        load("工具条按钮", options["工具条按钮"].toArray());
    }
    void arrange() {
        if (arranging)
            return;
        QScopedValueRollback<bool> busy(arranging, true);
        auto host = parentWidget();
        int position = option("位置");
        bool dock = host && position != 2;
        bool wrap = flag("允许多行", true);
        int available = dock ? host->width() : width();
        int indent = qBound(0, option("起始空白"), 32768);
        int x = indent, y = flag("上边线", true) ? 2 : 0, h = 22;
        for (auto &button : buttons)
            if (!(button.state & 8) && button.kind != 4)
                h = qMax(h, button.item->sizeHint().height());
        for (auto &button : buttons) {
            if (button.state & 8)
                continue;
            auto w = qBound(1, button.item->sizeHint().width(), 32768);
            if (wrap && x > indent && x + w > available) {
                y = qMin(QWIDGETSIZE_MAX, y + h);
                x = indent;
            }
            button.item->setGeometry(x, y, w, h);
            x = qMin(QWIDGETSIZE_MAX, x + w);
        }
        if (dock) {
            auto height = qMin(QWIDGETSIZE_MAX, y + h);
            QRect target(0, position == 1 ? qMax(0, host->height() - height) : 0, available, height);
            if (geometry() != target)
                setGeometry(target);
        }
        update();
    }
    void updateOptions() override {
        setToolButtonStyle(flag("列表方式") ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonTextUnderIcon);
        auto pix = iconAt(0);
        setIconSize(pix.isNull() ? QSize(16, 16) : pix.size());
        for (auto &button : buttons)
            appearance(button);
        arrange();
    }
    void load(const QString &, const List &items) override {
        while (!buttons.isEmpty())
            remove(buttons.size() - 1);
        for (auto item : items) {
            auto f = item.toObject();
            insert(-1, f["类型"].toInt(), f["图片"].toInt(-1), f["标题"].toString(), f["提示"].toString(),
                   f["状态"].toInt(), f["附加样式"].toInt());
        }
        arrange();
    }
    List rows(const QString &) const override {
        List result;
        for (auto &b : buttons) {
            Json row{{"类型", b.kind},
                     {"图片", b.image},
                     {"标题", b.action->text()},
                     {"状态", b.state},
                     {"提示", b.action->property("tip").toString()}};
            if (b.extraStyle)
                row["附加样式"] = b.extraStyle;
            result.append(row);
        }
        return result;
    }
    QVariant execCommand(int op, const QVariantList &args) override {
        int i = num(args, 0, -1);
        if (op == 37) {
            int added = insert(i, num(args, 1), num(args, 2, -1), args.value(3).toString(),
                               args.value(4).toString(), num(args, 5));
            arrange();
            return added;
        }
        if (op == 39)
            return buttons.size();
        if (i < 0 || i >= buttons.size())
            return op == 40 || op == 41 ? QVariant() : QVariant(-1);
        auto &button = buttons[i];
        switch (op) {
            case 38:
                remove(i);
                arrange();
                return {};
            case 40:
                return button.action->text();
            case 41:
                return button.action->property("tip");
            case 42:
                return button.kind;
            case 43:
                return button.state;
            case 44:
                return button.image;
            case 45:
                button.action->setProperty("tip", args.value(1));
                button.action->setToolTip(args.value(1).toString());
                break;
            case 46:
                button.state |= num(args, 1);
                break;
            case 47:
                button.state &= ~num(args, 1);
                break;
            case 86:
                button.action->setText(args.value(1).toString());
                break;
        }
        if (op == 46 && (num(args, 1) & 1))
            selectRadio(i);
        appearance(button);
        arrange();
        return {};
    }
};
struct Row final : QTreeWidgetItem {
    int value = 0, indent = 0, selectedPicture = -1, statePicture = -1, checked = 0;
    bool bold = false;
    QString description;
    static constexpr int Picture = Qt::UserRole + 1;
    int picture(int col = 0) const {
        auto n = data(col, Picture);
        return n.isValid() ? n.toInt() : -1;
    }
};
class Items final : public QTreeWidget, public Settings {
    QVector<Row *> order;
    QVector<Json> columns;
    bool tree;
    int selecting = 0;
    QString editing;
    QListView *icons = nullptr;
    int mode() const { return option("类型值", 0); }
    bool report() const { return !tree && mode() == 3; }
    int index(QTreeWidgetItem *item) const {
        if (!item)
            return -1;
        return tree ? order.indexOf(static_cast<Row *>(item)) : indexOfTopLevelItem(item);
    }
    int size() const { return tree ? order.size() : topLevelItemCount(); }
    Row *row(int i) const {
        if (i < 0 || i >= size())
            return nullptr;
        return tree ? order[i] : static_cast<Row *>(topLevelItem(i));
    }
    static int level(const QTreeWidgetItem *item) {
        int depth = 0;
        while (item) {
            item = item->parent();
            ++depth;
        }
        return depth;
    }
    void drawImage(Row *r, int col = 0) {
        if (col < 0 || col >= columnCount())
            return;
        int pic = r->picture(col);
        if (tree && r->isSelected() && r->selectedPicture != -1)
            pic = r->selectedPicture;
        auto image = iconAt(pic);
        if (col == 0) {
            auto state = flag("是否有检查框") ? iconAt(r->checked, "检查框图片组")
                                              : iconAt(r->statePicture, "状态图片组");
            int left = qBound(0, r->indent, 100) * qMax(16, image.width());
            if (left || !state.isNull()) {
                int w = left + state.width() + image.width(), h = qMax(state.height(), image.height());
                if (w <= 8192 && h > 0 && qint64(w) * h <= 8000000) {
                    QPixmap combined(w, h);
                    combined.fill(Qt::transparent);
                    QPainter p(&combined);
                    p.drawPixmap(left, 0, state);
                    p.drawPixmap(left + state.width(), 0, image);
                    p.end();
                    image = combined;
                }
            }
        }
        r->setIcon(col, image.isNull() ? QIcon{} : QIcon(image));
    }
    void style(Row *r) {
        r->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsUserCheckable |
                    (flag("允许编辑") ? Qt::ItemIsEditable : Qt::NoItemFlags));
        auto f = font();
        f.setBold(r->bold);
        r->setFont(0, f);
        int height = option("行高", -1);
        if (height > 0 && height < 4096)
            r->setSizeHint(0, QSize(0, height));
        else
            r->setData(0, Qt::SizeHintRole, {});
        if (flag("是否有检查框") && images.value("检查框图片组").isEmpty())
            r->setCheckState(0, r->checked == 1 ? Qt::Checked
                                : r->checked    ? Qt::PartiallyChecked
                                                : Qt::Unchecked);
        else
            r->setData(0, Qt::CheckStateRole, {});
        for (int col = 0; col < columnCount(); ++col) {
            if (col < columns.size())
                r->setTextAlignment(col, alignment(columns[col]["对齐方式"].toInt()));
            drawImage(r, col);
        }
    }
    void setCheck(Row *r, int value) {
        value = qBound(0, value, 14);
        if (!r || !flag("是否有检查框") || value == r->checked)
            return;
        r->checked = value;
        if (!tree)
            r->statePicture = value;
        {
            QSignalBlocker blocked(this);
            if (images.value("检查框图片组").isEmpty())
                r->setCheckState(0, value == 1 ? Qt::Checked
                                    : value    ? Qt::PartiallyChecked
                                               : Qt::Unchecked);
            else
                drawImage(r);
        }
        notify("检查框状态被改变", {index(r), value});
    }
    void expansion(QTreeWidgetItem *item, bool value) {
        QPersistentModelIndex saved = indexFromItem(item);
        if (notify(value ? "即将扩展" : "即将收缩", {index(item)}) == 0 && saved.isValid()) {
            QSignalBlocker blocked(this);
            item->setExpanded(!value);
        }
    }
    void configureColumns() {
        setColumnCount(qMax(1, columns.size()));
        header()->setStretchLastSection(false);
        header()->setMinimumSectionSize(0);
        for (int i = 0; i < columns.size(); ++i) {
            auto &c = columns[i];
            headerItem()->setText(i, c["标题"].toString());
            headerItem()->setTextAlignment(i, alignment(c["对齐方式"].toInt()));
            auto icon = iconAt(c["图片"].toInt(-1), "表头图片组");
            headerItem()->setIcon(i, icon.isNull() ? QIcon{} : QIcon(icon));
            int width = c["宽度"].toInt(50);
            if (width >= 0)
                setColumnWidth(i, qMin(65535, width));
            else if (width == -1)
                resizeColumnToContents(i);
            else
                setColumnWidth(i, header()->sectionSizeHint(i));
        }
    }
    void choose(int i) {
        auto item = row(i);
        if (item) {
            setCurrentItem(item, 0, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            scrollToItem(item);
        } else if (i == -1) {
            clearSelection();
            setCurrentItem(nullptr);
        }
    }
    int selected() const {
        if (tree)
            return index(currentItem());
        for (int i = 0; i < size(); ++i)
            if (row(i)->isSelected())
                return i;
        return -1;
    }
    int nextIndex(int i) const {
        auto parent = row(i);
        if (!parent)
            return size();
        auto last = static_cast<QTreeWidgetItem *>(parent);
        while (last->childCount())
            last = last->child(last->childCount() - 1);
        return order.indexOf(static_cast<Row *>(last), i) + 1;
    }
    Row *create(const QString &title, int picture, int value) {
        auto r = new Row;
        r->setText(0, title);
        r->setData(0, Row::Picture, picture);
        r->value = value;
        return r;
    }
    int addTree(const QVariantList &args) {
        int parent = num(args, 0, -1);
        if (parent < -1 || parent >= size())
            return -1;
        auto title = args.value(1);
        bool batch = title.type() == QVariant::List;
        auto texts = batch ? title.toList() : QVariantList{title};
        auto root = row(parent);
        int first = nextIndex(parent);
        QSignalBlocker blocked(this);
        QVector<Row *> pending;
        pending.reserve(texts.size());
        for (int j = 0; j < texts.size(); ++j) {
            auto r = create(texts[j].toString(), num(args, 2, -1, j), num(args, 4, 0, j));
            r->selectedPicture = num(args, 3, -1, j);
            r->bold = num(args, 5, 0, j) != 0;
            r->checked = num(args, 6, 0, j);
            if (root)
                root->addChild(r);
            else
                addTopLevelItem(r);
            style(r);
            pending.append(r);
        }
        order.insert(first, pending.size(), nullptr);
        std::copy(pending.cbegin(), pending.cend(), order.begin() + first);
        return batch ? 0 : first;
    }
    QVariant treeCommand(int op, const QVariantList &args);
    QVariant reportCommand(int op, const QVariantList &args);
    QVariant columnCommand(int op, const QVariantList &args);
    void refreshView();

protected:
    void mousePressEvent(QMouseEvent *event) override {
        QScopedValueRollback<int> source(selecting, 1);
        QTreeWidget::mousePressEvent(event);
        if (event->button() == Qt::RightButton && itemAt(event->pos()))
            notify(tree ? "右键单击项目" : "右键单击表项");
    }
    void keyPressEvent(QKeyEvent *event) override {
        QScopedValueRollback<int> source(selecting, 2);
        QTreeWidget::keyPressEvent(event);
    }
    void resizeEvent(QResizeEvent *event) override {
        QTreeWidget::resizeEvent(event);
        if (icons)
            icons->setGeometry(rect());
    }
    bool edit(const QModelIndex &idx, EditTrigger trigger, QEvent *event) override {
        if (idx.column() != 0 || !flag("允许编辑"))
            return false;
        if ((trigger == AllEditTriggers || (trigger & editTriggers())) && idx.isValid() &&
            notify("开始编辑", {index(itemFromIndex(idx))}) == 0)
            return false;
        return QTreeWidget::edit(idx, trigger, event);
    }
    void commitData(QWidget *editor) override {
        auto field = qobject_cast<QLineEdit *>(editor);
        editing = field ? field->text() : QString{};
        if (notify("结束编辑", {index(currentItem())}) != 0)
            QTreeWidget::commitData(editor);
        editing.clear();
    }

public:
    Items(const Json &settings, QWidget *parent, bool isTree);
    void updateOptions() override;
    std::optional<QString> read(const QString &key) const;
    bool write(const QString &key, const QString &value);
    QVariant execCommand(int op, const QVariantList &args) override {
        return tree ? treeCommand(op, args) : reportCommand(op, args);
    }
    List rows(const QString &key) const override;
    void load(const QString &key, const List &items) override;
};

Items::Items(const Json &settings, QWidget *parent, bool isTree)
    : QTreeWidget(parent), Settings(settings), tree(isTree) {
    setUniformRowHeights(true);
    setExpandsOnDoubleClick(tree);
    setMouseTracking(true);
    if (!tree)
        load("报表列", settings["报表列"].toArray());
    auto key = tree ? "项目" : "表项";
    load(key, settings[key].toArray());
    updateOptions();
    choose(option("现行选中项", -1));
    connect(this, &QTreeWidget::currentItemChanged, this, [this](auto current, auto previous) {
        if (!tree)
            return;
        {
            QSignalBlocker guard(this);
            if (previous)
                drawImage(static_cast<Row *>(previous));
            if (current)
                drawImage(static_cast<Row *>(current));
        }
        notify("项目被选择", {selecting});
    });
    connect(this, &QTreeWidget::itemSelectionChanged, this, [this] {
        if (!tree)
            notify("当前表项被改变");
    });
    connect(this, &QTreeWidget::itemActivated, this, [this](auto, int) {
        if (!tree)
            notify("表项被激活");
    });
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](auto, int) {
        if (tree)
            notify("双击项目");
    });
    connect(this, &QTreeWidget::itemClicked, this, [this](auto, int) {
        if (!tree)
            notify("左键单击表项");
    });
    connect(this, &QTreeWidget::itemExpanded, this, [this](auto item) { expansion(item, true); });
    connect(this, &QTreeWidget::itemCollapsed, this, [this](auto item) { expansion(item, false); });
    connect(this, &QTreeWidget::itemChanged, this, [this](auto item, int col) {
        if (col || !item->data(0, Qt::CheckStateRole).isValid())
            return;
        auto state = item->checkState(0);
        setCheck(static_cast<Row *>(item), state == Qt::Checked            ? 1
                                           : state == Qt::PartiallyChecked ? 2
                                                                           : 0);
    });
    connect(header(), &QHeaderView::sectionClicked, this, [this](int i) { notify("表头被单击", {i}); });
    connect(header(), &QHeaderView::sectionResized, this, [this](int i, int, int width) {
        if (i >= 0 && i < columns.size())
            columns[i]["宽度"] = width;
    });
    connect(this, &QTreeWidget::itemEntered, this, [this](auto item, int) {
        if (!tree && flag("热点跟踪"))
            notify("表项跟踪", {index(item)});
    });
}
void Items::refreshView() {
    setRootIsDecorated(tree && flag("显示加减框", true));
    setItemsExpandable(tree);
    setHeaderHidden(!report() || flag("无表头"));
    header()->setSectionsClickable(flag("表头可单击", true));
    header()->setSectionsMovable(flag("表列可拖动"));
    setSelectionMode(tree || flag("单一选择", true) ? SingleSelection : ExtendedSelection);
    setSelectionBehavior(SelectRows);
    setEditTriggers(flag("允许编辑") ? EditTriggers(SelectedClicked | EditKeyPressed)
                                     : EditTriggers(NoEditTriggers));
    setFrameShape(option("边框", 1) == 0 ? QFrame::NoFrame : QFrame::StyledPanel);
    if (tree) {
        header()->setStretchLastSection(true);
        return;
    }
    if (report()) {
        if (icons)
            icons->hide();
        setStyleSheet(flag("显示表格线")
                          ? "QTreeView::item {border-right:1px solid #ddd;border-bottom:1px solid #ddd;}"
                          : "");
        return;
    }
    if (!icons) {
        icons = new QListView(this);
        icons->setModel(model());
        icons->setSelectionModel(selectionModel());
        icons->setResizeMode(QListView::Adjust);
        icons->setGeometry(rect());
        connect(icons, &QListView::clicked, this, [this] { notify("左键单击表项"); });
        connect(icons, &QListView::activated, this, [this] { notify("表项被激活"); });
        connect(icons, &QListView::entered, this, [this](const QModelIndex &idx) {
            if (flag("热点跟踪"))
                notify("表项跟踪", {idx.row()});
        });
    }
    icons->setViewMode(mode() == 0 ? QListView::IconMode : QListView::ListMode);
    icons->setMovement(flag("自动排列图标", true) ? QListView::Static : QListView::Free);
    icons->setFlow(mode() == 0 || mode() == 1 ? QListView::LeftToRight : QListView::TopToBottom);
    icons->setWrapping(true);
    icons->setIconSize(iconSize().isValid() ? iconSize() : mode() == 0 ? QSize(32, 32) : QSize(16, 16));
    icons->setEditTriggers(editTriggers());
    icons->setSelectionMode(selectionMode());
    icons->setWordWrap(flag("标题自动换行", true));
    icons->show();
    icons->raise();
}
void Items::updateOptions() {
    QSignalBlocker guard(this);
    auto pal = palette();
    for (auto role : {QPalette::Text, QPalette::Base}) {
        int v = role == QPalette::Text ? option("文本颜色") : option("背景颜色", 0xffffff);
        if (v >= 0)
            pal.setColor(role, QColor(v & 255, (v >> 8) & 255, (v >> 16) & 255));
    }
    setPalette(pal);
    auto pix = iconAt(0);
    if (!pix.isNull())
        setIconSize(pix.size());
    refreshView();
    if (!tree)
        configureColumns();
    for (int i = 0; i < size(); ++i)
        style(row(i));
    if (!tree && option("排序方式"))
        sortItems(0, option("排序方式") == 1 ? Qt::AscendingOrder : Qt::DescendingOrder);
}
std::optional<QString> Items::read(const QString &key) const {
    if (key == "现行选中项")
        return QString::number(selected());
    if (key == "结束编辑文本")
        return editing;
    if (key == "行高" && option(key, -1) < 0)
        return QString::number(fontMetrics().height() + 2);
    return {};
}
bool Items::write(const QString &key, const QString &value) {
    if (key == "现行选中项") {
        choose(value.toInt());
        return true;
    }
    return false;
}
List Items::rows(const QString &key) const {
    // Report properties return the last assigned design data. Live changes
    // are observable via 取标题 / 取列数 and the other commands.
    if (!tree)
        return options[key].toArray();
    List result;
    for (int i = 0; i < size(); ++i) {
        auto r = row(i);
        Json item{{"图片", r->picture()},   {"数值", r->value}, {"选中图片", r->selectedPicture},
                  {"文本", r->text(0)},     {"层次", level(r)}, {"加粗", r->bold},
                  {"扩展", r->isExpanded()}};
        if (flag("是否有检查框"))
            item["检查框状态"] = qBound(0, r->checked, 14);
        result.append(item);
    }
    return result;
}
void Items::load(const QString &key, const List &items) {
    QSignalBlocker blocked(this);
    if (!tree)
        options[key] = items;
    if (key == "报表列") {
        columns.clear();
        for (auto value : items)
            columns.append(value.toObject());
        configureColumns();
        return;
    }
    order.clear();
    clear();
    QVector<Row *> path;
    for (auto v : items) {
        auto item = v.toObject();
        auto r =
            create(item[tree ? "文本" : "标题"].toString(), item["图片"].toInt(-1), item["数值"].toInt());
        if (tree) {
            r->selectedPicture = item["选中图片"].toInt(-1);
            r->bold = item["加粗"].toBool();
            int depth = qBound(1, item["层次"].toInt(1), qMin(1024, path.size() + 1));
            path.resize(depth - 1);
            if (path.isEmpty())
                addTopLevelItem(r);
            else
                path.last()->addChild(r);
            path << r;
            order << r;
            r->setExpanded(item["扩展"].toBool());
        } else {
            r->description = item["说明"].toString();
            r->setToolTip(0, r->description);
            r->indent = item["缩进"].toInt();
            r->statePicture = item["状态图片"].toInt(-1);
            addTopLevelItem(r);
            r->setSelected(item["选中"].toBool());
        }
        r->checked = item["检查框状态"].toInt(tree ? 0 : qMax(0, r->statePicture));
        style(r);
    }
}
QVariant Items::treeCommand(int op, const QVariantList &args) {
    int i = num(args, 0, -1);
    if (op == 0)
        return size();
    if (op == 16)
        return addTree(args);
    if (op == 18) {
        order.clear();
        clear();
        return {};
    }
    auto r = row(i);
    if (op == 89) {
        bool children = num(args, 2) != 0;
        if (!r && !(i == -1 && children))
            return {};
        int end = children ? nextIndex(i) : i + 1;
        for (int j = qMax(0, i); j < end && j < size(); ++j)
            setCheck(row(j), num(args, 1));
        return {};
    }
    if (!r)
        return (op == 3 || op == 4 || op == 83) ? QVariant(-1) : op == 2 ? QVariant() : QVariant(0);
    switch (op) {
        case 1:
            return level(r);
        case 2:
            return r->text(0);
        case 3:
            return r->picture();
        case 4:
            return r->selectedPicture;
        case 5:
            return r->value;
        case 6:
            r->setText(0, args.value(1).toString());
            return true;
        case 7:
            r->setData(0, Row::Picture, num(args, 1, -1));
            drawImage(r);
            return true;
        case 8:
            r->selectedPicture = num(args, 1, -1);
            drawImage(r);
            return true;
        case 9:
            r->value = num(args, 1);
            return true;
        case 10:
        case 11:
            r->bold = op == 10;
            style(r);
            break;
        case 12:
        case 13:
            r->setExpanded(op == 12);
            break;
        case 14:
            scrollToItem(r);
            break;
        case 15:
            editItem(r);
            break;
        case 17:
            order.remove(i, nextIndex(i) - i);
            delete r;
            return true;
        case 83:
            return index(r->parent());
        case 84:
            return r->childCount() != 0;
        case 85:
            return r->isExpanded();
        case 87:
            return r->bold;
        case 88:
            return r->checked;
    }
    return {};
}
QVariant Items::columnCommand(int op, const QVariantList &args) {
    int i = num(args, 0, -1);
    if (op == 79)
        return columns.size();
    if (op == 80 || op == 81) {
        const bool insert = op == 80;
        if (insert && i == -1)
            i = columns.size();
        if (i < 0 || i > columns.size() || (!insert && i == columns.size()))
            return -1;
        int old = columns.size();
        if (insert) {
            if (columns.size() >= 4096)
                return -1;
            columns.insert(i, Json{{"标题", args.value(1).toString()},
                                   {"宽度", num(args, 2, 50)},
                                   {"对齐方式", num(args, 3)},
                                   {"图片", num(args, 4, -1)},
                                   {"图片居右", num(args, 5) != 0}});
        } else
            columns.remove(i);
        QSignalBlocker guard(this);
        if (insert)
            configureColumns();
        if (old > 0)
            for (int n = 0; n < size(); ++n) {
                auto r = row(n);
                for (int j = insert ? old : i; insert ? j > i : j < old - 1; j += insert ? -1 : 1) {
                    int src = j + (insert ? -1 : 1);
                    r->setText(j, r->text(src));
                    r->setData(j, Row::Picture, r->picture(src));
                }
                if (old > 1 || insert) {
                    auto blank = insert ? i : old - 1;
                    r->setText(blank, {});
                    r->setData(blank, Row::Picture, -1);
                    r->setIcon(blank, {});
                }
            }
        if (!insert)
            configureColumns();
        for (int n = 0; n < size(); ++n)
            style(row(n));
        return i;
    }
    if (i < 0 || i >= columns.size())
        return op == 71 ? QVariant() : op == 74 ? QVariant(-1) : QVariant(0);
    auto &c = columns[i];
    switch (op) {
        case 71:
            return c["标题"].toString();
        case 72:
            return c["对齐方式"].toInt();
        case 73:
            return columnWidth(i);
        case 74:
            return c["图片"].toInt(-1);
        case 75:
            return c["图片居右"].toBool();
        case 76:
            c["标题"] = args.value(1).toString();
            break;
        case 77:
            c["宽度"] = num(args, 1, 50);
            break;
        case 78:
            c["图片"] = num(args, 1, -1);
            break;
    }
    configureColumns();
    return {};
}
QVariant Items::reportCommand(int op, const QVariantList &args) {
    int i = num(args, 0, -1);
    if (op >= 71 && op <= 81)
        return columnCommand(op, args);
    switch (op) {
        case 58: {
            QVariantList result;
            for (int j = 0; j < size(); ++j)
                if (row(j)->isSelected())
                    result << j;
            return result;
        }
        case 59:
            return selectedItems().size();
        case 63:
            return size();
        case 64: {
            if (i == -1 || mode() < 2)
                i = size();
            if (i < 0 || i > size())
                return -1;
            auto r = create(args.value(1).toString(), num(args, 2, -1), num(args, 5));
            r->statePicture = num(args, 3, -1);
            r->indent = num(args, 4);
            r->checked = qMax(0, r->statePicture);
            insertTopLevelItem(i, r);
            style(r);
            if (option("排序方式"))
                sortItems(0, option("排序方式") == 1 ? Qt::AscendingOrder : Qt::DescendingOrder);
            return index(r);
        }
        case 66:
            clear();
            return {};
        case 67: {
            auto needle = args.value(0).toString();
            bool exact = num(args, 2, 1);
            int col = num(args, 3);
            for (int j = qMax(0, num(args, 1)); j < size(); ++j)
                for (int k = 0; k < columnCount(); ++k)
                    if (col == -1 || col == k) {
                        auto s = row(j)->text(k);
                        if (exact ? s.compare(needle, Qt::CaseInsensitive) == 0
                                  : s.startsWith(needle, Qt::CaseInsensitive))
                            return j;
                    }
            return -1;
        }
        case 68:
            for (int j = qMax(0, num(args, 0)); j < size(); ++j)
                if (row(j)->value == num(args, 1))
                    return j;
            return -1;
        case 70:
            if (icons)
                icons->doItemsLayout();
            else
                doItemsLayout();
            return {};
    }
    auto r = row(i);
    if (!r)
        return op == 48 ? QVariant() : (op == 49 || op == 50) ? QVariant(-1) : QVariant(0);
    int col = num(args, 1);
    if ((op == 48 || op == 49 || op == 53 || op == 54) && (col < 0 || col >= columnCount()))
        return op == 49 ? QVariant(-1) : QVariant();
    switch (op) {
        case 48:
            return r->text(col);
        case 49:
            return r->picture(col);
        case 50:
            return flag("是否有检查框") ? r->checked : r->statePicture;
        case 51:
            return r->indent;
        case 52:
            return r->value;
        case 53:
            r->setText(col, args.value(2).toString());
            break;
        case 54:
            r->setData(col, Row::Picture, num(args, 2, -1));
            drawImage(r, col);
            break;
        case 55:
            if (flag("是否有检查框"))
                setCheck(r, qMax(0, num(args, 1)));
            else {
                r->statePicture = num(args, 1, -1);
                drawImage(r);
            }
            break;
        case 56:
            r->indent = num(args, 1);
            drawImage(r);
            break;
        case 57:
            r->value = num(args, 1);
            break;
        case 60:
            return r->isSelected();
        case 61:
            if (selectionMode() == SingleSelection)
                clearSelection();
            r->setSelected(true);
            break;
        case 62:
            r->setSelected(false);
            break;
        case 65:
            delete r;
            break;
        case 69:
            if (icons && !report())
                icons->scrollTo(indexFromItem(r));
            else
                scrollToItem(r);
            break;
        case 82:
            editItem(r);
            break;
    }
    return {};
}

QString propKey(const QString &key) {
    return key == "类型" ? "类型值" : key;
}
bool logic(const QString &key) {
    static const QStringList names =
        QString(
            "显示加减框 显示连线 显示根部线 允许编辑 始终显示选择项 是否有检查框 "
            "自动排列图标 标题自动换行 无表头 表头可单击 整行选择 显示表格线 表列可拖动 热点跟踪 手形指针 "
            "标注非热点 标注热点 平面滚动条 单一选择 平面 上边线 列表方式 允许多行")
            .split(' ');
    return names.contains(key);
}
bool numericProperty(const QString &key) {
    static const QStringList names{"行高",     "边框",         "文本颜色",     "文本背景色",
                                   "背景颜色", "检查框状态数", "图标对齐方式", "类型值",
                                   "排序方式", "位置",         "起始空白"};
    return names.contains(key);
}
} // namespace
QWidget *makeItems(const QString &kind, const Json &settings, QWidget *parent) {
    if (kind == "工具条")
        return new Toolbar(settings, parent);
    if (kind == "树型框" || kind == "超级列表框")
        return new Items(settings, parent, kind == "树型框");
    return nullptr;
}
bool bindItems(QObject *obj, const QString &event, EventHandler handler) {
    auto view = dynamic_cast<Settings *>(obj);
    if (!view)
        return false;
    static const QStringList itemEvents{"检查框状态被改变", "项目被选择",  "即将扩展",     "即将收缩",
                                        "开始编辑",         "结束编辑",    "表头被单击",   "表项跟踪",
                                        "当前表项被改变",   "表项被激活",  "左键单击表项", "右键单击表项",
                                        "双击项目",         "右键单击项目"};
    if (dynamic_cast<Toolbar *>(obj) ? event != "被单击" && event != "被下拉" : !itemEvents.contains(event))
        return false;
    view->events[event] = handler;
    return true;
}
std::optional<QString> readItems(QObject *obj, const QString &key) {
    auto view = dynamic_cast<Settings *>(obj);
    if (!view)
        return {};
    if (key == "左边" || key == "顶边" || key == "宽度" || key == "高度")
        if (auto toolbar = dynamic_cast<Toolbar *>(obj))
            toolbar->arrange();
    if (auto items = dynamic_cast<Items *>(obj))
        if (auto result = items->read(key))
            return result;
    if (logic(key)) {
        static const QStringList defaults{"单一选择",     "表头可单击",   "显示加减框", "显示连线",
                                          "自动排列图标", "标题自动换行", "手形指针",   "标注非热点",
                                          "标注热点",     "平面",         "上边线",     "允许多行"};
        return view->flag(key, defaults.contains(key)) ? "真" : "假";
    }
    if (numericProperty(propKey(key)))
        return QString::number(view->option(propKey(key), key == "检查框状态数" ? 2 : 0));
    return {};
}
bool writeItems(QObject *obj, const QString &key, const QString &value) {
    auto view = dynamic_cast<Settings *>(obj);
    if (!view)
        return false;
    if (auto items = dynamic_cast<Items *>(obj); items && items->write(key, value))
        return true;
    if (logic(key))
        view->options[key] = value == "真" || value.toInt() != 0;
    else if (numericProperty(propKey(key)))
        view->options[propKey(key)] = value.toInt();
    else
        return false;
    view->updateOptions();
    return true;
}
QByteArray readItemBytes(QObject *obj, const QString &key) {
    auto view = dynamic_cast<Settings *>(obj);
    if (!view)
        error("组件没有此字节集属性 " + key);
    if (key.endsWith("图片组"))
        return QByteArray::fromBase64(view->options[key].toString().toLatin1());
    try {
        auto rows = view->rows(key);
        if (key == "工具条按钮" && rows.isEmpty())
            return {};
        return wire::packRows(key, rows);
    } catch (const Error &e) {
        error(e.message);
    }
}
void writeItemBytes(QObject *obj, const QString &key, const QByteArray &value) {
    auto view = dynamic_cast<Settings *>(obj);
    if (!view)
        error("组件没有此字节集属性 " + key);
    if (key.endsWith("图片组")) {
        view->options[key] = QString::fromLatin1(value.toBase64());
        view->images[key] = imageList(value);
        view->updateOptions();
        return;
    }
    try {
        view->load(key, wire::unpackRows(key, value));
    } catch (const Error &e) {
        error(e.message);
    }
}
QVariant itemCommand(QObject *obj, int op, const QVariantList &args) {
    auto view = dynamic_cast<Settings *>(obj);
    if (!view)
        error("该命令需要树型框、超级列表框或工具条");
    return view->execCommand(op, args);
}
} // namespace e::rt
