#include "classic.hpp"

namespace e::ide {
namespace {
struct Column {
    Str key;
    QJsonValue initial;
    int width;
    QStringList choices;
    Column(Str k, QJsonValue value = {}, int w = 76, QStringList labels = {})
        : key(std::move(k)), initial(value), width(w), choices(std::move(labels)) {}
};
QVector<Column> columns(const Str &key) {
    if (key == "菜单项图片索引")
        return {{"菜单名", "", 228}, {"图片索引", -1, 124}};
    if (key == "菜单")
        return {{"标题", "", 152},  {"名称", "", 138},   {"层次", 0, 50},    {"快捷键", 0, 64},
                {"可视", true, 50}, {"禁止", false, 50}, {"选中", false, 50}};
    if (key == "项目")
        return {{"文本", "", 162},    {"层次", 1, 50},     {"数值", 0},         {"图片", -1, 54},
                {"选中图片", -1, 72}, {"加粗", false, 50}, {"扩展", false, 50}, {"检查框状态", 0, 90}};
    if (key == "表项")
        return {{"标题", "", 166}, {"说明", "", 130}, {"数值", 0},        {"图片", -1},
                {"状态图片", -1},  {"缩进", 0, 56},   {"选中", false, 52}};
    if (key == "报表列")
        return {{"标题", "", 192},
                {"宽度", 100},
                {"对齐方式", 0, 98, {"左对齐", "中间对齐", "右对齐"}},
                {"图片", -1},
                {"图片居右", false, 82}};
    if (key == "工具条按钮")
        return {{"标题", "", 124},
                {"提示", "", 152},
                {"类型", 0, 112, {"普通按钮", "多选按钮", "单选按钮", "下拉按钮", "分隔条"}},
                {"图片", -1},
                {"状态", 0}};
    return {{"文本", "", 158},
            {"提示", "", 138},
            {"宽度", 100},
            {"类型", 0, 105, {"凹入", "无边框", "凸出"}},
            {"图片", -1}};
}
Str help(const Str &key) {
    if (key == "菜单项图片索引")
        return "填写本窗口中的菜单名称，图片组索引从 0 开始，-1 表示无图片。";
    if (key == "菜单")
        return "顶层菜单的层次为 0，子菜单逐层加 1。标题填 - 表示分隔线。快捷键 1 到 26 对应 Ctrl+A 到 Ctrl+Z。";
    if (key == "项目")
        return "根项目的层次为 1。子项目紧跟父项目，层次加 1。图片索引从 0 开始，-1 表示无图片。";
    if (key == "工具条按钮")
        return "状态值可相加，1 选中，2 按下，4 禁止，8 隐藏，16 变灰。";
    if (key == "报表列")
        return "报表列用于报表型超级列表框。将组件属性“类型值”设为 3 即可显示表头。";
    return "图片索引从 0 开始。可直接编辑单元格，使用右侧按钮调整顺序。";
}
} // namespace
void Designer::editCollection(const Str &key) {
    bool menus = key == "菜单";
    auto components = form["组件"].toArray();
    auto source = selected()[key].toArray();
    QSet<Str> names{form["名称"].toString().toCaseFolded()};
    if (menus) {
        source = {};
        for (auto item : components) {
            auto c = item.toObject();
            if (c["类型"] == "菜单")
                source.append(c);
            else
                names.insert(c["名称"].toString().toCaseFolded());
        }
    }
    auto fields = columns(key);
    QDialog dialog(this);
    dialog.setWindowTitle(menus ? Str("菜单编辑器") : selected()["名称"].toString() + "  －  编辑" + key);
    dialog.setObjectName("collectionEditor");
    dialog.resize(746, 374);
    auto main = new QVBoxLayout(&dialog);
    auto tip = new QLabel(help(key));
    tip->setWordWrap(true);
    main->addWidget(tip);
    auto body = new QHBoxLayout;
    main->addLayout(body, 1);
    auto table = new QTableWidget(0, fields.size());
    table->setObjectName("collectionTable");
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                           QAbstractItemView::SelectedClicked | QAbstractItemView::AnyKeyPressed);
    table->verticalHeader()->setDefaultSectionSize(23);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    for (int i = 0; i < fields.size(); ++i) {
        table->setHorizontalHeaderItem(i, new QTableWidgetItem(fields[i].key));
        table->setColumnWidth(i, fields[i].width);
    }
    body->addWidget(table, 1);
    auto side = new QVBoxLayout;
    body->addLayout(side);
    auto insertRow = [&](int row, Json value) {
        table->insertRow(row);
        for (int i = 0; i < fields.size(); ++i) {
            auto f = fields[i];
            auto v = value.contains(f.key) ? value[f.key] : f.initial;
            auto cell = new QTableWidgetItem;
            if (!i)
                cell->setData(Qt::UserRole, value);
            if (!f.choices.isEmpty()) {
                auto combo = new QComboBox;
                combo->addItems(f.choices);
                auto n = v.toInt();
                if (n < 0 || n >= combo->count()) {
                    combo->addItem(QString::number(n));
                    n = combo->count() - 1;
                }
                combo->setCurrentIndex(n);
                cell->setData(Qt::UserRole + 1, v.toInt());
                cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
                table->setCellWidget(row, i, combo);
            } else if (f.initial.isBool()) {
                cell->setFlags((cell->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
                cell->setCheckState(v.toBool() ? Qt::Checked : Qt::Unchecked);
            } else
                cell->setText(v.toVariant().toString());
            table->setItem(row, i, cell);
        }
    };
    auto read = [&](int row) {
        auto out = table->item(row, 0)->data(Qt::UserRole).toJsonObject();
        if (menus)
            out["类型"] = "菜单";
        for (int i = 0; i < fields.size(); ++i) {
            auto f = fields[i];
            auto cell = table->item(row, i);
            QJsonValue next;
            if (!f.choices.isEmpty()) {
                int ix = static_cast<QComboBox *>(table->cellWidget(row, i))->currentIndex();
                next = ix < f.choices.size() ? ix : cell->data(Qt::UserRole + 1).toInt();
            } else if (f.initial.isBool())
                next = cell->checkState() == Qt::Checked;
            else if (f.initial.isDouble()) {
                bool ok = false;
                next = cell->text().trimmed().toInt(&ok);
                require(ok, Str("第 %1 行的%2需要整数").arg(row + 1).arg(f.key));
            } else
                next = cell->text();
            if (next != f.initial || out.contains(f.key) || f.initial.isString() || f.key == "层次" ||
                f.key == "宽度" || f.key == "图片索引")
                out[f.key] = next;
        }
        return out;
    };
    for (auto v : source)
        insertRow(table->rowCount(), v.toObject());
    auto problem = new QLabel;
    problem->setStyleSheet("color:#a00000");
    problem->setWordWrap(true);
    main->addWidget(problem);
    auto addButton = [&](Str text, Str id, std::function<void()> action) {
        auto button = new QPushButton(text);
        button->setAutoDefault(false);
        button->setObjectName(id);
        side->addWidget(button);
        connect(button, &QPushButton::clicked, &dialog, [&, action] {
            try {
                problem->clear();
                action();
            } catch (const Error &e) {
                problem->setText(e.message);
            }
        });
    };
    auto add = [&](int row) {
        Json data;
        if (menus) {
            QSet<Str> used = names;
            for (int i = 0; i < table->rowCount(); ++i)
                used.insert(table->item(i, 1)->text().toCaseFolded());
            int id = 1;
            while (used.contains("菜单" + Str::number(id)))
                ++id;
            data["名称"] = "菜单" + Str::number(id);
            if (row > 0)
                data["层次"] = table->item(row - 1, 2)->text().toInt();
        }
        insertRow(row, data);
        table->setCurrentCell(row, 0);
        table->editItem(table->currentItem());
    };
    addButton("添加(&A)", "rowAdd", [&] { add(table->rowCount()); });
    addButton("插入(&I)", "rowInsert", [&] { add(qMax(0, table->currentRow())); });
    addButton("删除(&D)", "rowRemove", [&] { table->removeRow(table->currentRow()); });
    side->addSpacing(8);
    for (int delta : {-1, 1})
        addButton(delta < 0 ? "上移(&U)" : "下移(&B)", delta < 0 ? "rowUp" : "rowDown", [&, delta] {
            int i = table->currentRow();
            if (i < 0 || i + delta < 0 || i + delta >= table->rowCount())
                return;
            auto value = read(i);
            table->removeRow(i);
            insertRow(i + delta, value);
            table->setCurrentCell(i + delta, 0);
        });
    if (menus || key == "项目") {
        side->addSpacing(8);
        for (int delta : {-1, 1})
            addButton(delta < 0 ? "← 左移" : "右移 →", delta < 0 ? "outdent" : "indent", [&, delta] {
                auto cell = table->item(table->currentRow(), menus ? 2 : 1);
                if (!cell)
                    return;
                auto n = cell->text().toInt();
                cell->setText(Str::number(int(qBound<qint64>(menus ? 0 : 1, qint64(n) + delta, 256))));
            });
    }
    side->addStretch();
    auto box = new QDialogButtonBox;
    box->addButton("确定", QDialogButtonBox::AcceptRole)->setDefault(true);
    box->addButton("取消", QDialogButtonBox::RejectRole);
    main->addWidget(box);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    List result;
    connect(box, &QDialogButtonBox::accepted, &dialog, [&] {
        try {
            QSet<Str> used = names;
            int depth = menus ? -1 : 0;
            List next;
            for (int i = 0; i < table->rowCount(); ++i) {
                auto value = read(i);
                if (menus || key == "项目") {
                    int n = value["层次"].toInt();
                    require(n >= (menus ? 0 : 1) && n <= depth + 1 && n <= 256,
                            Str("第 %1 行的层次无效").arg(i + 1));
                    depth = n;
                }
                if (key == "菜单项图片索引") {
                    auto name = value["菜单名"].toString().toCaseFolded();
                    auto target = std::find_if(components.cbegin(), components.cend(), [&](auto component) {
                        auto c = component.toObject();
                        return c["类型"] == "菜单" && c["名称"].toString().toCaseFolded() == name;
                    });
                    if (!name.isEmpty() || !value.contains("编号")) {
                        require(target != components.cend() && !used.contains(name),
                                Str("第 %1 行的菜单名不存在或重复").arg(i + 1));
                        used.insert(name);
                    }
                    require(value["图片索引"].toInt() >= -1, "图片索引不能小于 -1");
                }
                if (key == "项目" && value.contains("检查框状态"))
                    require(value["检查框状态"].toInt() >= 0 && value["检查框状态"].toInt() <= 14,
                            "检查框状态应在 0 到 14 之间");
                if (menus) {
                    auto name = value["名称"].toString().toCaseFolded();
                    require(name.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")) &&
                                !used.contains(name),
                            Str("第 %1 行的菜单名称无效或重复").arg(i + 1));
                    used.insert(name);
                }
                next.append(value);
            }
            result = next;
            dialog.accept();
        } catch (const Error &e) {
            problem->setText(e.message);
        }
    });
    if (!source.isEmpty())
        table->setCurrentCell(0, 0);
    if (!dialog.exec() || result == source)
        return;
    if (!menus) {
        setPropertyValue(key, result);
        return;
    }
    beginEdit();
    List next;
    bool placed = false;
    int firstMenu = -1;
    for (auto item : components) {
        if (item.toObject()["类型"] != "菜单")
            next.append(item);
        else if (!placed) {
            firstMenu = next.size();
            for (auto entry : result)
                next.append(entry);
            placed = true;
        }
    }
    if (!placed) {
        firstMenu = next.size();
        for (auto entry : result)
            next.append(entry);
    }
    form["组件"] = next;
    select(result.isEmpty() ? -1 : firstMenu);
    endEdit();
}
} // namespace e::ide
