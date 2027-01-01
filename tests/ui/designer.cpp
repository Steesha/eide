#include "suite.hpp"
#include "libs/advancedtabs.hpp"
#include "libs/extensions.hpp"
#include <QtEndian>

namespace e::ide {
void UiTest::extensionPreview() {
    Designer page({{"名称", "窗口"}, {"宽度", 530}, {"高度", 380}});
    auto image =
        Bytes::fromHex("424d460000000000000036000000280000000200000002000000010018000000"
                       "00001000000000000000000000000000000000000000ff0000ff00000000ffffff00ff000000");
    page.resource = [&](const Str &name) {
        return name == "图" ? image : Bytes("preview-only.avi");
    };
    page.resize(600, 440);
    page.add("高级选择夹", {40, 40, 260, 192});
    page.setPropertyValue("表头方向", 2);
    page.setPropertyValue("页标题", List{"甲", "乙"});
    // A vertical header leaves the upper part of the page usable.
    page.add("超级按钮", {90, 48, 108, 34});
    check(page.selected()["父组件"] == "高级选择夹1" && page.selected()["顶边"] == 8,
          "左侧页签的顶部可放组件");
    page.setPropertyValue("选择框方式", true);
    page.setPropertyValue("通常图片", "图");
    page.add("IP编辑框", {320, 32, 164, 28});
    page.setPropertyValue("地址", "192.168.001.23");
    page.add("分隔条", {306, 32, 6, 172});
    page.add("超级编辑框", {320, 76, 150, 52});
    page.add("卷帘式菜单", {320, 148, 150, 72});
    page.add("高级影像框", {320, 236, 150, 68});
    Bytes raw(36, 0);
    qToLittleEndian<quint32>(1, raw.data());
    qToLittleEndian<quint32>(255, raw.data() + 16);
    page.setPropertyValue("原格式",
                          Json{{"属性", List{Str::fromLatin1(raw.toHex()), Json{{"资源", "路径"}}}}});
    page.show();
    flush();
    auto original = page.data();
    bool valid = false;
    QPoint target;
    QTimer::singleShot(0, &page, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto widget = [&](const Str &name) {
            return dialog->findChild<QWidget *>(name + "1");
        };
        auto tabs = widget("高级选择夹");
        auto button = qobject_cast<QPushButton *>(widget("超级按钮"));
        auto ip = widget("IP编辑框"), film = widget("高级影像框");
        QRect content;
        QVector<QRect> headers;
        if (tabs && button && rt::extension(button) && rt::extension(ip) && rt::extension(film) &&
            rt::extension(widget("超级编辑框")) && rt::extension(widget("卷帘式菜单")) &&
            rt::extension(widget("分隔条")) && rt::advancedTabsGeometry(tabs, content, headers) &&
            headers.size() == 2 && !headers[1].isEmpty()) {
            target = headers[1].center() + QPoint(55, 78);
            button->click();
            valid = content.left() > 10 && button->mapTo(tabs, QPoint()) == QPoint(50, 8) &&
                    button->isChecked() && rt::extension(button)->readBytes(button, "通常图片") == image &&
                    rt::extension(ip)->read(ip, "地址") == "192.168.1.23" &&
                    rt::extension(film)->read(film, "背景颜色") == "255" &&
                    rt::extension(film)->read(film, "影像文件名") == "";
        }
        dialog->reject();
    });
    page.preview();
    check(valid && page.data() == original, "扩展控件预览共用运行时布局，加载项目资源，不打开外部媒体");
    QTest::mouseClick(page.viewport(), Qt::LeftButton, Qt::NoModifier, target);
    flush();
    check(page.selected()["现行子夹"] == 1, "设计画布的侧边页签和运行时命中位置一致");
}

void UiTest::rangeProperties() {
    Workbench w;
    auto app = Project::create("位置控件");
    auto file = app.paths("窗口").first();
    w.setProject(app, {});
    w.activate(file);
    w.show();
    flush();
    auto page = w.designer();
    check(page, "位置控件设计器");
    auto row = [&](const Str &key) {
        for (int i = 0; i < w.props->rowCount(); ++i)
            if (w.props->item(i, 0)->text() == key)
                return i;
        check(false, "缺少位置属性 " + key);
        return -1;
    };
    auto pick = [&](const Str &key, int i, const Str &label) {
        auto choices = qobject_cast<QComboBox *>(w.props->cellWidget(row(key), 1));
        check(choices && choices->itemText(i) == label, "原版选项 " + key);
        choices->setCurrentIndex(i);
        choices->activated(i);
        flush();
    };
    auto edit = [&](const Str &key, int value) {
        auto item = w.props->item(row(key), 1);
        check(item && item->flags().testFlag(Qt::ItemIsEditable), "可输入位置属性 " + key);
        item->setText(Str::number(value));
        flush();
        check(page->selected().value(key).toInt() == value, "整数位置属性 " + key);
    };
    page->add("横向滚动条", {8, 8, 210, 20});
    pick("允许拖动跟踪", 0, "假");
    edit("行改变值", 2);
    edit("页改变值", 12);
    edit("位置", 5);
    page->add("纵向滚动条", {312, 8, 18, 150});
    check(page->selected().value("最大位置").toInt() == 100, "滚动条默认范围");
    page->add("滑块条", {8, 40, 210, 56});
    pick("刻度类型", 3, "3. 双向");
    pick("允许选择", 1, "真");
    edit("单位刻度值", 2);
    edit("首选择位置", 3);
    edit("选择长度", 4);
    page->add("进度条", {8, 108, 210, 22});
    pick("边框", 5, "5. 单线边框式");
    pick("显示方式", 1, "1. 连续");
    pick("方向", 1, "1. 纵向");
    edit("位置", 52);
    auto before = page->data();
    bool seen = false;
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto horizontal = dialog->findChild<QScrollBar *>("横向滚动条1");
        auto vertical = dialog->findChild<QScrollBar *>("纵向滚动条1");
        auto slider = dialog->findChild<QSlider *>("滑块条1");
        auto progress = dialog->findChild<QProgressBar *>("进度条1");
        if (horizontal && vertical && slider && progress) {
            QTest::keyClick(horizontal, Qt::Key_Right);
            QTest::keyClick(horizontal, Qt::Key_PageDown);
            seen = horizontal->value() == 19 && !horizontal->hasTracking() &&
                   vertical->orientation() == Qt::Vertical &&
                   slider->tickPosition() == QSlider::TicksBothSides && slider->tickInterval() == 2 &&
                   progress->orientation() == Qt::Vertical && progress->value() == 52;
        }
        dialog->accept();
    });
    page->preview();
    flush();
    check(seen && page->data() == before, "控件预览响应按键且不改动设计值");
    auto encoded = encodeLegacy(w.project, {});
    auto restored = decodeLegacy(encoded, {});
    auto items = json(restored.files.value(restored.paths("窗口").first()))["组件"].toArray();
    check(items.at(0).toObject()["位置"] == 5 && items.at(2).toObject()["选择长度"] == 4 &&
              items.at(3).toObject()["显示方式"] == 1 && encodeLegacy(restored, {}) == encoded,
          "位置控件 .e 设计参数往返");
    w.hide();
}

void UiTest::dataSourceProperties() {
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

void UiTest::nestedControls() {
    Designer pages({{"名称", "窗口"}, {"宽度", 460}, {"高度", 340}});
    pages.resize(600, 420);
    pages.show();
    flush();
    pages.add("选择夹", {40, 40, 260, 204});
    pages.add("按钮", {60, 72, 80, 30});
    check(pages.selected()["父组件"] == "选择夹1" && pages.selected()["左边"] == 20 &&
              pages.selected()["顶边"] == 32 && pages.selected()["所属子夹"] == 0,
          "按相对坐标创建子组件");
    pages.select(0);
    pages.setPropertyValue("现行子夹", 1);
    pages.add("编辑框", {60, 72, 80, 30});
    check(pages.selected()["所属子夹"] == 1, "添加组件到第二页");
    auto clickPage = [&](QPoint pos) {
        QTest::mouseClick(pages.viewport(), Qt::LeftButton, Qt::NoModifier, pos);
        flush();
    };
    clickPage({95, 121});
    check(pages.selected()["类型"] == "编辑框", "第二页命中编辑框");
    clickPage({70, 89});
    check(pages.selected()["现行子夹"] == 0, "单击选择夹切页");
    clickPage({95, 121});
    check(pages.selected()["类型"] == "按钮", "切页后命中重叠的按钮");
    pages.select(0);
    pages.setPropertyValue("名称", "容器");
    check(pages.data()["组件"].toArray().at(2).toObject()["父组件"] == "容器", "更改父组件名称");
    pages.removeSelected();
    check(pages.data()["组件"].toArray().isEmpty(), "删除容器同时移除子组件");
    pages.undo();
    check(pages.data()["组件"].toArray().size() == 3, "还原组件层级");
    auto sample = Project::create("嵌套", true);
    auto layout = pages.data();
    layout["程序集"] = "窗口程序集1";
    layout["名称"] = "_启动窗口";
    auto formPath = sample.paths("窗口").first();
    sample.files[formPath] = dump(layout);
    sample.files[sample.paths("源码").first()] = ".版本 2\n.程序集 窗口程序集1\n";
    auto nested = encodeLegacy(sample, libraryPath());
    auto decoded = decodeLegacy(nested, libraryPath());
    auto children = json(decoded.files[decoded.paths("窗口").first()])["组件"].toArray();
    Hierarchy tree(children);
    check(tree.valid && tree.nodes.size() == 3 && tree.nodes[1].parent == 0 && tree.nodes[2].parent == 0 &&
              tree.nodes[2].page == 1 && tree.nodes[1].active && !tree.nodes[2].active &&
              encodeLegacy(decoded, libraryPath()) == nested,
          "页号、父子关系和旧格式往返");
    pages.close();
}

void UiTest::editForm(Workbench &w, const Str &path) {
    auto *editor = w.editor();
    w.formView();
    flush();
    auto d = w.designer();
    check(d && w.palettePane->isVisible() && w.left->currentIndex() == 2, "窗口与组件箱");
    auto count = d->data()["组件"].toArray().size();
    auto tool = w.findChild<QToolButton *>("tool_按钮");
    check(tool, "按钮工具");
    QTest::mouseClick(tool, Qt::LeftButton);
    QTest::mousePress(d->viewport(), Qt::LeftButton, Qt::NoModifier, {35, 180});
    QTest::mouseMove(d->viewport(), {123, 216});
    QTest::mouseRelease(d->viewport(), Qt::LeftButton, Qt::NoModifier, {123, 216});
    flush();
    check(d->data()["组件"].toArray().size() == count + 1 && d->selected()["名称"] == "按钮2", "画出按钮");
    auto title = w.props->findItems("标题", Qt::MatchExactly);
    check(!title.isEmpty(), "标题属性");
    w.props->item(title.first()->row(), 1)->setText("按这里");
    flush();
    check(d->selected()["标题"] == "按这里", "修改属性");
    d->undo();
    check(d->data()["组件"].toArray().last().toObject()["标题"] == "按钮", "撤销属性");
    d->redo();
    d->select(count);
    check(d->selected()["标题"] == "按这里", "重做属性");
    w.project.add(
        "资源", "资源/测试图片.bmp",
        Bytes::fromHex(
            "424d46000000000000003600000028000000020000000200000001001800000000001000000000000000000000000000000000000000ff0000ffffff00000000ff00ff000000"));
    auto choose = [&](bool confirm) {
        bool selected = false;
        auto button = w.props->findChild<QPushButton *>("edit_图片");
        check(button, "图片属性编辑入口");
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto list = dialog->findChild<QListWidget *>("assetList");
            auto preview = dialog->findChild<QLabel *>("assetPreview");
            if (list && preview)
                for (int i = 0; i < list->count(); ++i) {
                    if (list->item(i)->text() != "测试图片.bmp")
                        continue;
                    list->setCurrentRow(i);
                    selected = preview->pixmap(Qt::ReturnByValue).size() == QSize(2, 2);
                }
            if (confirm)
                dialog->accept();
            else
                dialog->reject();
        });
        button->click();
        flush();
        check(selected, "资源选择器预览");
    };
    choose(false);
    check(d->selected()["图片"].toString().isEmpty(), "取消资源选择");
    choose(true);
    check(d->selected()["图片"] == "资源/测试图片.bmp", "绑定图片资源");
    d->undo();
    check(d->selected()["图片"].toString().isEmpty(), "撤销图片变更");
    d->redo();
    d->select(count);
    auto oldLeft = d->selected()["左边"].toInt();
    QTest::keyClick(d, Qt::Key_Right);
    check(d->selected()["左边"].toInt() == oldLeft + 1, "键盘移动");
    QTest::mouseDClick(d->viewport(), Qt::LeftButton, Qt::NoModifier, {65, 190});
    flush();
    check(w.editor() == editor && editor->source().contains(".子程序 _按钮2_被单击"), "创建事件子程序");
    editor->appendText("标签1.标题 ＝ “点到了”\n");
    check(w.save(false), "保存工程");
    auto saved = Project::read(path);
    auto src = saved.files[saved.paths("源码").first()];
    check(src.count(".子程序 _按钮2_被单击") == 1 && src.contains("点到了"), "保存的事件与源码");
    auto obj = json(saved.files[saved.paths("窗口").first()])["组件"].toArray().last().toObject();
    check(obj["标题"] == "按这里" && obj["左边"].toInt() == oldLeft + 1, "保存的组件");
    auto bytes = encodeLegacy(saved, libraryPath());
    auto restored = decodeLegacy(bytes, libraryPath());
    check(restored.files[restored.paths("源码").first()].contains("点到了"), "回写旧格式");
    auto pic = json(restored.files[restored.paths("窗口").first()])["组件"]
                   .toArray()
                   .last()
                   .toObject()["图片"]
                   .toString();
    check(!pic.isEmpty() && restored.files.value(pic) == saved.files["资源/测试图片.bmp"],
          "保存按钮图片到旧格式");
    w.runArguments = QStringList{"--ecc-test", "--click=按钮2", "--read=标签1.标题"};
    w.runAction->trigger();
    QElapsedTimer timer;
    timer.start();
    while (w.stopAction->isEnabled() && timer.elapsed() < 30000)
        QTest::qWait(15);
    auto log = w.log->toPlainText();
    check(log.contains("点到了") && log.contains("退出码 0"), "IDE 编译运行\n" + log);
    check(!w.modified, "启动程序不应改动源码");
    w.removePage(w.docs->currentIndex());
    check(w.designer(), "切换回设计页");
    w.designer()->add("选择列表框", {15, 40, 125, 70});
    flush();
    auto listButton = w.props->findChild<QPushButton *>("edit_列表项目");
    check(listButton, "列表项目编辑按钮");
    bool edited = false;
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (auto items = dialog->findChild<QPlainTextEdit *>("listEditor")) {
            items->setPlainText("苹果\n梨子\n西瓜");
            edited = true;
        }
        dialog->findChild<QDialogButtonBox *>()->buttons().first()->click();
    });
    listButton->click();
    flush();
    check(edited && w.designer()->selected()["列表项目"].toArray().size() == 3, "属性表编辑列表项目");
    auto valuesButton = w.props->findChild<QPushButton *>("edit_项目数值");
    check(valuesButton, "列表项目数值按钮");
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (auto items = dialog->findChild<QPlainTextEdit *>("listEditor"))
            items->setPlainText("-1\n\n234");
        dialog->findChild<QDialogButtonBox *>()->buttons().first()->click();
    });
    valuesButton->click();
    flush();
    check(w.designer()->selected()["项目数值"].toArray() == List{-1, 0, 234}, "列表数值按整数保存");
    w.designer()->undo();
    w.designer()->undo();
    w.designer()->undo();
    w.designer()->select(count);
    w.goToEvent("鼠标左键被按下");
    flush();
    check(
        w.editor()->source().contains(
            "_按钮2_鼠标左键被按下, 逻辑型\n.参数 横向位置, 整数型\n.参数 纵向位置, 整数型\n.参数 功能键状态, 整数型"),
        "生成事件参数与返回值");
    check(w.save(false), "保存事件声明");
    completionScopes(saved);
}

void UiTest::editCollections(Workbench &w, const QTemporaryDir &temp) {
    auto book = Project::read("examples/通讯录/通讯录.eproj");
    auto bookPath = temp.filePath("设计器/通讯录.eproj");
    book.write(bookPath);
    w.open(bookPath);
    w.formView();
    flush();
    auto design = w.designer();
    check(design, "打开多窗口通讯录");
    auto editGrid = [&](const Str &key, int row, int col, const Str &text) {
        bool updated = false;
        QTimer::singleShot(0, &w, [&] {
            auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dlg)
                return;
            auto table = dlg->findChild<QTableWidget *>("collectionTable");
            if (!table || !table->item(row, col)) {
                dlg->reject();
                return;
            }
            table->item(row, col)->setText(text);
            updated = true;
            auto box = dlg->findChild<QDialogButtonBox *>();
            for (auto b : box->buttons())
                if (box->buttonRole(b) == QDialogButtonBox::AcceptRole) {
                    b->click();
                    return;
                }
            dlg->reject();
        });
        auto button = w.props->findChild<QPushButton *>("edit_" + key);
        check(button, "缺少项目编辑入口 " + key);
        button->click();
        flush();
        check(updated, "编辑组件选项 " + key);
    };
    design->select(-1);
    editGrid("菜单", 1, 0, "显示名片");
    check(design->data()["组件"].toArray().at(1).toObject()["标题"] == "显示名片", "编辑菜单标题");
    design->select(6);
    editGrid("项目", 2, 0, "产品组");
    check(design->selected()["项目"].toArray().at(2).toObject()["文本"] == "产品组", "编辑树型框层次项目");
    design->undo();
    design->select(6);
    check(design->selected()["项目"].toArray().at(2).toObject()["文本"] == "设计组", "撤销项目编辑");
    design->redo();
    design->select(7);
    editGrid("报表列", 1, 1, "124");
    editGrid("报表列", 1, 0, "部门");
    check(w.save(false), "保存扩展控件");
    auto updated = decodeLegacy(encodeLegacy(Project::read(bookPath), {}), {});
    auto controls = json(updated.files[updated.paths("窗口").first()])["组件"].toArray();
    check(controls.at(1).toObject()["标题"] == "显示名片" &&
              controls.at(6).toObject()["项目"].toArray().at(2).toObject()["文本"] == "产品组" &&
              controls.at(7).toObject()["报表列"].toArray().at(1).toObject()["标题"] == "部门",
          "菜单和扩展组件保存后回写 .e");
}
} // namespace e::ide
