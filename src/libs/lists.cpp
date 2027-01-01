#include "lists.hpp"
#include <limits>
#include "../rt.hpp"

namespace e::rt {
namespace {
class Combo final : public QComboBox {
public:
    using QComboBox::QComboBox;
    EventHandler opening = nullptr, closing = nullptr, clicked = nullptr;
    void showPopup() override {
        if (opening)
            opening(nullptr);
        QComboBox::showPopup();
    }
    void hidePopup() override {
        bool shown = view()->isVisible();
        QComboBox::hidePopup();
        if (shown && closing)
            closing(nullptr);
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        QComboBox::mouseDoubleClickEvent(e);
        if (clicked)
            clicked(nullptr);
    }
};
class Items final : public QListWidget {
public:
    using QListWidget::QListWidget;
    bool checkable = false, single = false;
    EventHandler checked = nullptr;
    void trackCheck() {
        connect(this, &QListWidget::itemChanged, this, [this](QListWidgetItem *entry) {
            if (!checkable || !entry || entry->data(Qt::UserRole + 1).toInt() == int(entry->checkState()))
                return;
            int index = row(entry);
            bool yes = entry->checkState() == Qt::Checked;
            {
                QSignalBlocker blocker(this);
                entry->setData(Qt::UserRole + 1, int(entry->checkState()));
                if (single && yes)
                    for (int i = 0; i < count(); ++i)
                        if (index != i) {
                            item(i)->setCheckState(Qt::Unchecked);
                            item(i)->setData(Qt::UserRole + 1, 0);
                        }
            }
            if (checked) {
                QVariantList args{index, yes};
                checked(&args);
            }
        });
    }
};
struct List {
    Items *items;
    Combo *combo;
    QAbstractItemView *view;
    explicit List(QObject *obj)
        : items(dynamic_cast<Items *>(obj)), combo(dynamic_cast<Combo *>(obj)),
          view(combo ? combo->view() : static_cast<QAbstractItemView *>(items)) {}
    int size() const { return combo ? combo->count() : items->count(); }
    bool valid(int i) const { return i >= 0 && i < size(); }
    QString textAt(int i) const { return combo ? combo->itemText(i) : items->item(i)->text(); }
    int current() const { return combo ? combo->currentIndex() : items->currentRow(); }
    int number(int i) const {
        return combo ? combo->itemData(i).toInt() : items->item(i)->data(Qt::UserRole).toInt();
    }
    void select(int i) const {
        if (combo)
            combo->setCurrentIndex(i);
        else
            items->setCurrentRow(i);
    }
    int insert(int pos, const QString &label, int value) const {
        if (pos == -1)
            pos = size();
        if (pos < 0 || pos > size())
            return -1;
        auto owner = combo ? static_cast<QWidget *>(combo) : static_cast<QWidget *>(items);
        if (owner->property("sorted").toBool()) {
            pos = 0;
            while (pos < size() && QString::localeAwareCompare(textAt(pos), label) <= 0)
                ++pos;
        }
        QSignalBlocker block(owner);
        if (combo) {
            bool unselected = combo->currentIndex() < 0;
            auto edit = combo->currentText();
            combo->insertItem(pos, label, value);
            if (unselected) {
                combo->setCurrentIndex(-1);
                if (combo->isEditable())
                    combo->setEditText(edit);
            }
        } else {
            auto item = new QListWidgetItem(label);
            item->setData(Qt::UserRole, value);
            if (items->checkable) {
                item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                item->setCheckState(Qt::Unchecked);
            }
            items->insertItem(pos, item);
        }
        return pos;
    }
};
} // namespace
QWidget *makeListControl(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    QWidget *object;
    if (kind == "组合框") {
        auto combo = new Combo(parent);
        combo->setEditable(settings["类型值"].toInt() != 2);
        if (auto editor = combo->lineEdit()) {
            auto maximum = settings["最大文本长度"].toInt();
            editor->setMaxLength(maximum > 0 ? maximum : std::numeric_limits<int>::max());
        }
        object = combo;
    } else if (kind == "列表框" || kind == "选择列表框") {
        auto items = new Items(parent);
        items->checkable = kind == "选择列表框";
        items->single = settings["单选"].toBool();
        if (settings["允许选择多项"].toBool())
            items->setSelectionMode(QAbstractItemView::ExtendedSelection);
        if (items->checkable)
            items->trackCheck();
        object = items;
    } else
        return nullptr;
    object->setProperty("sorted", settings["自动排序"].toBool());
    List list(object);
    auto numbers = settings["项目数值"].toArray();
    auto entries = settings["列表项目"].toArray();
    QByteArray raw, values;
    QDataStream names(&raw, QIODevice::WriteOnly), payload(&values, QIODevice::WriteOnly);
    names.setByteOrder(QDataStream::LittleEndian);
    payload.setByteOrder(QDataStream::LittleEndian);
    names << quint16(qMin(65535, entries.size()));
    for (int i = 0; i < entries.size() && i < 65535; ++i) {
        auto title = entries.at(i).toString();
        auto bytes = ansi(title);
        names << quint32(bytes.size());
        names.writeRawData(bytes.constData(), bytes.size());
        list.insert(-1, title, numbers.at(i).toInt());
    }
    for (auto number : numbers)
        payload << qint32(number.toInt());
    object->setProperty("_ecc_list", raw);
    object->setProperty("_ecc_values", values);
    list.select(settings["现行选中项"].toInt(-1));
    if (list.combo && list.combo->isEditable() && !settings["内容"].toString().isEmpty())
        list.combo->setEditText(settings["内容"].toString());
    return object;
}
// The original component retains two independent design-time blobs. Its
// commands mutate live rows only. Writing either blob rebuilds the live list.
std::optional<QByteArray> listBytes(QObject *object, const QString &key) {
    if (!List(object).view)
        return {};
    if (key == "列表项目")
        return object->property("_ecc_list").toByteArray();
    if (key == "项目数值")
        return object->property("_ecc_values").toByteArray();
    return {};
}
bool setListBytes(QObject *object, const QString &key, const QByteArray &data) {
    List list(object);
    if (!list.view || (key != "列表项目" && key != "项目数值"))
        return false;
    auto raw = key == "列表项目" ? data : object->property("_ecc_list").toByteArray();
    auto values = key == "项目数值" ? data : object->property("_ecc_values").toByteArray();
    if (raw.isEmpty())
        raw = QByteArray(2, 0);
    QDataStream in(raw), v(values);
    in.setByteOrder(QDataStream::LittleEndian);
    v.setByteOrder(QDataStream::LittleEndian);
    quint16 count = 0;
    in >> count;
    QStringList titles;
    for (int i = 0; i < count; ++i) {
        quint32 length = 0;
        in >> length;
        if (in.status() != QDataStream::Ok || length > quint32(in.device()->bytesAvailable()))
            return true;
        titles << decode(in.device()->read(length));
    }
    if (in.status() != QDataStream::Ok)
        return true;
    object->setProperty("_ecc_list", raw);
    object->setProperty("_ecc_values", values);
    QSignalBlocker guard(object);
    if (list.items)
        list.items->clear();
    else
        list.combo->clear();
    for (auto &s : titles) {
        qint32 number = 0;
        if (v.device()->bytesAvailable() >= 4)
            v >> number;
        list.insert(-1, s, number);
    }
    list.select(-1);
    return true;
}
bool bindListControl(QObject *object, const QString &event, EventHandler handler) {
    auto run = [handler] {
        handler(nullptr);
    };
    if (auto items = dynamic_cast<Items *>(object)) {
        if (event == "双击选择")
            QObject::connect(items, &QListWidget::itemDoubleClicked, run);
        else if (event == "选中状态被改变")
            items->checked = handler;
        else if (event == "列表项被选择")
            QObject::connect(items, &QListWidget::itemSelectionChanged, run);
        else
            return false;
        return true;
    }
    if (auto combo = dynamic_cast<Combo *>(object)) {
        if (event == "列表项被选择")
            QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), run);
        else if (event == "编辑内容被改变" || event == "内容被改变")
            QObject::connect(combo, &QComboBox::editTextChanged, run);
        else if (event == "将弹出列表")
            combo->opening = handler;
        else if (event == "列表被关闭")
            combo->closing = handler;
        else if (event == "双击选择")
            combo->clicked = handler;
        else
            return false;
        return true;
    }
    return false;
}
std::optional<QString> readList(QObject *object, const QString &key) {
    List list(object);
    if (!list.view)
        return {};
    if (key == "现行选中项")
        return QString::number(list.current());
    if (key == "项目数")
        return QString::number(list.size());
    if (key == "列表项目" || key == "项目数值") {
        QStringList values;
        for (int i = 0; i < list.size(); ++i)
            values << (key == "列表项目" ? list.textAt(i) : QString::number(list.number(i)));
        return values.join('\n');
    }
    if (key == "自动排序")
        return object->property("sorted").toBool() ? "真" : "假";
    if (list.items) {
        if (key == "单选")
            return list.items->single ? "真" : "假";
        if (key == "允许选择多项")
            return list.items->selectionMode() != QAbstractItemView::SingleSelection ? "真" : "假";
    }
    if (list.combo && key == "内容")
        return list.combo->currentText();
    return {};
}
bool writeList(QObject *object, const QString &key, const QString &value) {
    List list(object);
    if (!list.view)
        return false;
    bool yes = value == "真" || value.toInt() != 0;
    if (key == "现行选中项")
        list.select(value.toInt());
    else if (key == "自动排序")
        object->setProperty("sorted", yes);
    else if (key == "单选" && list.items)
        list.items->single = yes;
    else if (key == "允许选择多项" && list.items)
        list.items->setSelectionMode(yes ? QAbstractItemView::ExtendedSelection
                                         : QAbstractItemView::SingleSelection);
    else if (key == "内容" && list.combo)
        list.combo->setCurrentText(value);
    else
        return false;
    return true;
}

QVariant listCommand(QObject *object, int op, int i, const QString &value, int number) {
    List list(object);
    if (!list.view)
        error("此命令需要列表框、选择列表框或组合框");
    auto items = list.items;
    auto combo = list.combo;
    auto item = (list.valid(i) && items) ? items->item(i) : nullptr;
    switch (op) {
        case 236:
            return list.size();
        case 237:
            return list.valid(i) ? list.number(i) : -1;
        case 238:
            if (!list.valid(i))
                return false;
            if (combo)
                combo->setItemData(i, number);
            else
                item->setData(Qt::UserRole, number);
            return true;
        case 239:
            return list.valid(i) ? list.textAt(i) : QString{};
        case 240:
            if (!list.valid(i))
                return false;
            if (combo)
                combo->setItemText(i, value);
            else
                item->setText(value);
            return true;
        case 241:
            return list.insert(-1, value, number);
        case 242:
            return list.insert(i, value, number);
        case 243:
            if (!list.valid(i))
                return false;
            if (combo)
                combo->removeItem(i);
            else
                delete items->takeItem(i);
            return true;
        case 244:
            if (combo)
                combo->clear();
            else
                items->clear();
            return {};
        case 245:
            if (items && items->selectionMode() != QAbstractItemView::SingleSelection)
                return -1;
            for (int row = 0; row < list.size(); ++row)
                if (list.textAt(row).startsWith(value, Qt::CaseInsensitive)) {
                    list.select(row);
                    return row;
                }
            return -1;
        case 246:
            return list.view->indexAt(QPoint(1, 1)).row();
        case 247:
            if (!list.valid(i))
                return false;
            list.view->scrollTo(list.view->model()->index(i, 0), QAbstractItemView::PositionAtTop);
            return true;
        case 253:
            return list.view->selectionModel()->selectedRows().size();
        case 254: {
            QVariantList result;
            auto model = list.view->selectionModel();
            for (int row = 0; row < list.size(); ++row)
                if (model->isRowSelected(row, QModelIndex()))
                    result << row;
            return result;
        }
        case 255:
            return item && item->isSelected();
        case 256:
            if (!item)
                return false;
            if (items->selectionMode() == QAbstractItemView::SingleSelection) {
                if (number || i == list.current())
                    list.select(number ? i : -1);
            } else
                item->setSelected(number);
            return true;
        case 257:
            return list.current();
        case 258:
            if (!list.valid(i))
                return false;
            if (items && items->selectionMode() != QAbstractItemView::SingleSelection)
                items->setCurrentRow(i, QItemSelectionModel::NoUpdate);
            else
                list.select(i);
            return true;
        case 276:
            return item && item->checkState() == Qt::Checked;
        case 277:
            if (!item || !items->checkable)
                return false;
            item->setCheckState(number ? Qt::Checked : Qt::Unchecked);
            return true;
        case 278:
            return item && item->flags().testFlag(Qt::ItemIsEnabled);
        case 279:
            if (!item)
                return false;
            item->setFlags(item->flags().setFlag(Qt::ItemIsEnabled, number));
            return true;
    }
    error("未知列表命令");
}
} // namespace e::rt
