#pragma once
// Included in wedb.cpp after the WEDB model. Work against a detached snapshot
// until the user accepts the dialog, including when inserting or deleting rows.
class TableEditorModel final : public QAbstractTableModel {
    QVector<int> fields;
    int mode = 0, initial = 0;
    QLabel *notice;
    void warn(const QString &message) const { notice->setText(message); }

public:
    Table snapshot;
    bool changed = false;
    TableEditorModel(const Table &db, const QVector<int> &fields, int flags, QLabel *status,
                     QObject *parent)
        : QAbstractTableModel(parent), fields(fields), mode(db.readOnly ? 7 : flags), initial(db.count()),
          notice(status), snapshot(db) {}
    int rowCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : snapshot.count();
    }
    int columnCount(const QModelIndex &parent = {}) const override {
        return parent.isValid() ? 0 : fields.size();
    }
    bool addEnabled() const { return !(mode & 2); }
    bool deleteEnabled() const { return !(mode & 4); }
    bool valid(const QModelIndex &index) const {
        return index.isValid() && index.row() < rowCount() && index.column() < columnCount();
    }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        if (role != Qt::DisplayRole || section < 0)
            return {};
        if (orientation == Qt::Horizontal) {
            if (section >= fields.size())
                return {};
            return snapshot.columns.at(fields.at(section)).name;
        }
        if (section >= rowCount())
            return {};
        auto n = QString::number(section + 1);
        return snapshot.label(section + 1) < 0 ? "× " + n : n;
    }
    Qt::ItemFlags flags(const QModelIndex &index) const override {
        if (!valid(index))
            return {};
        auto f = Qt::ItemIsSelectable | Qt::ItemIsEnabled;
        if (!(mode & 1) || index.row() >= initial) {
            if (snapshot.columns.at(fields.at(index.column())).type == Bool)
                f |= Qt::ItemIsUserCheckable;
            else
                f |= Qt::ItemIsEditable;
        }
        return f;
    }
    QVariant data(const QModelIndex &index, int role) const override {
        if (!valid(index))
            return {};
        int row = index.row() + 1;
        int field = fields.at(index.column());
        auto &col = snapshot.columns.at(field);
        if (role == Qt::ForegroundRole && snapshot.label(row) < 0)
            return QColor(Qt::darkRed);
        if (role == Qt::FontRole && snapshot.label(row) < 0) {
            QFont f;
            f.setStrikeOut(true);
            return f;
        }
        if (role == Qt::TextAlignmentRole && col.type <= Double)
            return int(Qt::AlignRight | Qt::AlignVCenter);
        if (role != Qt::EditRole && role != Qt::DisplayRole && role != Qt::CheckStateRole)
            return {};
        if ((role == Qt::CheckStateRole) != (col.type == Bool))
            return {};
        try {
            auto value = snapshot.readField(row, field);
            if (col.type == Bool)
                return int(value.toBool() ? Qt::Checked : Qt::Unchecked);
            if (col.type == Binary) {
                auto raw = value.toByteArray();
                if (role == Qt::DisplayRole && raw.size() > 80)
                    return QString("字节集 (%1 字节)").arg(raw.size());
                return QString::fromLatin1(raw.toHex(' ').toUpper());
            }
            if (col.type == Date)
                return value.toDateTime().toString("yyyy-MM-dd HH:mm:ss");
            if (col.type == Float || col.type == Double)
                return QString::number(value.toDouble(), 'g', col.type == Float ? 9 : 17);
            return valueString(value);
        } catch (const Failure &error) {
            return error.message;
        }
    }
    bool setData(const QModelIndex &index, const QVariant &value, int role) override {
        if (!valid(index) || !(flags(index) & (Qt::ItemIsEditable | Qt::ItemIsUserCheckable)))
            return false;
        int field = fields.at(index.column());
        const auto &col = snapshot.columns.at(field);
        QVariant next = value;
        if (col.type == Bool && role == Qt::CheckStateRole)
            next = value.toInt() == Qt::Checked;
        else if (role != Qt::EditRole)
            return false;
        if (col.type == Binary) {
            auto hex = value.toString();
            hex.remove(QRegularExpression("\\s+"));
            if (hex.size() % 2 || hex.contains(QRegularExpression("[^0-9A-Fa-f]"))) {
                warn("字节集需要成对的十六进制数字。");
                return false;
            }
            next = QByteArray::fromHex(hex.toLatin1());
        } else if (col.type == TextField && ansi(value.toString()).size() > col.width) {
            warn(QString("%1 超出字段长度 %2 字节。").arg(col.name).arg(col.width));
            return false;
        } else if (col.type <= Date && value.toString().isEmpty())
            next = {};
        try {
            snapshot.put(index.row() + 1, field, next);
        } catch (const Failure &error) {
            warn(error.message);
            return false;
        }
        changed = true;
        warn({});
        Q_EMIT dataChanged(index, index);
        return true;
    }
    void append() {
        if (!addEnabled())
            return;
        int count = rowCount();
        auto next = snapshot;
        try {
            next.append();
        } catch (const Failure &error) {
            warn(error.message);
            return;
        }
        beginInsertRows({}, count, count);
        snapshot = std::move(next);
        endInsertRows();
        changed = true;
    }
    void toggle(int row) {
        if (!deleteEnabled() || row < 0 || row >= rowCount())
            return;
        write<i32>(snapshot.rows, snapshot.offset(row + 1), -snapshot.label(row + 1));
        changed = true;
        Q_EMIT headerDataChanged(Qt::Vertical, row, row);
        Q_EMIT dataChanged(index(row, 0), index(row, columnCount() - 1));
    }
};

class TableEditorDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override {
        auto w = QStyledItemDelegate::createEditor(parent, option, index);
        if (auto line = qobject_cast<QLineEdit *>(w))
            line->setMaxLength(maxFile);
        return w;
    }
};

void showTableEditor(const QString &title, int mode, Arguments fields) {
    std::shared_ptr<Table> source;
    Table original;
    QString alias;
    {
        QMutexLocker lock(&mutex);
        source = session.open.value(session.current);
        if (!source)
            fail("未设置当前数据库");
        source->refresh();
        if (source->access)
            source->access->checkAll(1, source->count());
        original = *source;
        alias = session.current;
    }
    auto selected = Selection(original, fields).fields;
    QDialog dialog;
    dialog.setWindowTitle(title.isEmpty() ? "编辑数据库  " + original.alias : title);
    dialog.resize(760, 460);
    auto *layout = new QVBoxLayout(&dialog);
    auto *table = new QTableView(&dialog);
    auto *notice = new QLabel(&dialog);
    notice->setTextFormat(Qt::PlainText);
    auto *model = new TableEditorModel(original, selected, mode, notice, &dialog);
    table->setModel(model);
    table->setItemDelegate(new TableEditorDelegate(table));
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setDefaultSectionSize(130);
    table->verticalHeader()->setDefaultSectionSize(24);
    table->setCurrentIndex(
        model->index(qBound(0, original.position - 1, qMax(0, original.count() - 1)), 0));
    layout->addWidget(table);
    layout->addWidget(notice);
    auto *buttons = new QDialogButtonBox(&dialog);
    auto *add = buttons->addButton("添加记录", QDialogButtonBox::ActionRole);
    auto *toggle = buttons->addButton("删除或恢复", QDialogButtonBox::ActionRole);
    add->setEnabled(model->addEnabled());
    toggle->setEnabled(model->deleteEnabled());
    buttons->addButton(original.readOnly ? "关闭" : "保存", QDialogButtonBox::AcceptRole);
    if (!original.readOnly)
        buttons->addButton("取消", QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);
    QObject::connect(add, &QPushButton::clicked, &dialog, [=] {
        model->append();
        table->setCurrentIndex(model->index(model->rowCount() - 1, 0));
        table->setFocus();
    });
    QObject::connect(toggle, &QPushButton::clicked, &dialog,
                     [=] { model->toggle(table->currentIndex().row()); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        table->setFocus();
        if (model->changed && !original.readOnly) {
            try {
                QMutexLocker lock(&mutex);
                if (source != session.open.value(alias) || source->revision != original.revision)
                    fail("数据库已关闭或修改，请取消后重新编辑");
                model->snapshot.commit(*source);
                *source = model->snapshot;
                ++source->revision;
            } catch (const Failure &error) {
                notice->setText(error.message);
                return;
            }
        }
        dialog.accept();
    });
    dialog.exec();
    QMutexLocker lock(&mutex);
    if (source == session.open.value(alias))
        source->position = 1;
}
