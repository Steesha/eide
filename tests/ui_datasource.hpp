// Included inside UiTest, next to the other designer interaction tests.
static void dataSourceProperties() {
    Workbench w;
    auto project = Project::create("数据绑定");
    auto file = project.paths("窗口").first();
    w.setProject(project, {});
    w.activate(file);
    w.show();
    flush();
    auto page = w.designer();
    check(page && w.findChild<QToolButton *>("tool_外部数据提供者"), "数据源组件箱");
    auto row = [&](const Str &key) {
        for (int i = 0; i < w.props->rowCount(); ++i)
            if (w.props->item(i, 0)->text() == key)
                return i;
        check(false, "缺少属性 " + key);
        return -1;
    };
    auto combo = [&](const Str &key) {
        auto box = qobject_cast<QComboBox *>(w.props->cellWidget(row(key), 1));
        check(box, "缺少可选属性 " + key);
        return box;
    };
    auto choose = [&](const Str &key, const Str &name) {
        auto box = combo(key);
        int index = box->findText(name);
        check(index >= 0, "可选属性中缺少 " + name);
        box->setCurrentIndex(index);
        box->activated(index);
        flush();
    };
    auto item = [&](int index) {
        return page->data()["组件"].toArray().at(index).toObject();
    };
    page->add("通用提供者", {2, 2, 36, 36});
    w.props->item(row("初始行数"), 1)->setText("4");
    flush();
    w.props->item(row("初始列数"), 1)->setText("3");
    flush();
    check(item(0)["初始行数"].toInt() == 4 && item(0)["初始列数"].toInt() == 3, "初始尺寸保存为整数");
    page->add("数据源", {48, 2, 36, 36});
    choose("数据提供者", "通用提供者1");
    choose("只读", "真");
    check(item(1)["只读"].toBool(), "数据源逻辑型");
    page->add("表格", {4, 50, 265, 124});
    choose("数据源", "数据源1");
    choose("显示标尺", "假");
    page->add("编辑框", {4, 180, 126, 27});
    choose("数据源", "数据源1");
    choose("数据列", "2");
    auto column = combo("数据列");
    check(column->isEditable() && column->count() == 3 && item(3)["数据列"] == "2", "数据列引用初始列数");
    column->setEditText("字段甲");
    column->lineEdit()->editingFinished();
    flush();
    check(item(3)["数据列"] == "字段甲", "数据列可以输入字段名");
    auto mode = combo("输入方式");
    mode->setCurrentIndex(2);
    mode->activated(2);
    flush();
    check(item(3)["输入方式"].toInt() == 2, "编辑框输入方式按编号保存");
    page->select(0);
    page->setPropertyValue("名称", "内存表");
    page->select(1);
    page->setPropertyValue("名称", "列表数据");
    check(item(1)["数据提供者"] == "内存表" && item(2)["数据源"] == "列表数据" &&
              item(3)["数据源"] == "列表数据",
          "改名同步更新同窗数据绑定");
    page->removeSelected();
    check(item(1)["数据源"] == "" && item(2)["数据源"] == "", "移除数据源解除绑定");
    page->undo();
    flush();
    check(item(3)["数据源"] == "列表数据" && item(3)["数据列"] == "字段甲", "撤销整组绑定变更");
    page->add("外部数据提供者", {92, 2, 36, 36});
    auto connection = qobject_cast<QLineEdit *>(w.props->cellWidget(row("连接文本"), 1));
    check(connection, "连接文本编辑器");
    connection->setText(":memory:");
    connection->editingFinished();
    flush();
    auto query = qobject_cast<QPushButton *>(w.props->cellWidget(row("查询SQL"), 1));
    check(query, "外部提供者 SQL 编辑入口");
    QTimer::singleShot(0, &w, [] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (auto edit = dialog->findChild<QPlainTextEdit *>("dataSourceQuery"))
            edit->setPlainText("SELECT 7 AS 字段甲");
        dialog->accept();
    });
    query->click();
    flush();
    check(item(4)["查询SQL"] == "SELECT 7 AS 字段甲" && item(4)["连接文本"] == ":memory:",
          "仅保存 SQL 与连接文本");
    bool inert = false;
    const auto before = page->data();
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto table = dialog->findChild<QTableView *>("表格1");
        inert = table && table->model() && table->model()->rowCount() == 4 &&
                table->model()->columnCount() == 3 && !dialog->findChild<QWidget *>("外部数据提供者1");
        dialog->accept();
    });
    page->preview();
    flush();
    check(inert && page->data() == before, "设计预览只绘制通用提供者尺寸");
    auto encoded = encodeLegacy(w.project, {});
    auto back = decodeLegacy(encoded, {});
    auto controls = json(back.files.value(back.paths("窗口").first()))["组件"].toArray();
    check(controls.at(1).toObject()["数据提供者"] == "内存表" &&
              controls.at(2).toObject()["数据源"] == "列表数据" &&
              controls.at(3).toObject()["数据列"] == "字段甲" &&
              controls.at(4).toObject()["查询SQL"] == "SELECT 7 AS 字段甲" &&
              encodeLegacy(back, {}) == encoded,
          "属性表数据绑定经过 .e 原格式往返");
    w.hide();
}
