#include "libs/extensions.hpp"
#include "libs/editbox.hpp"
#include "libs/extra.hpp"
#include "libs/items.hpp"
#include "libs/picture.hpp"
#include "libs/window.hpp"
#include "libs/menu_design.hpp"
#include "rt.hpp"
#include "platform/gamepad.hpp"
#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPlainTextEdit>
#include <memory>
#include <stdexcept>

using namespace e::rt;
extern "C" Object *e_surface_new_input();
extern "C" i32 e_surface_input_update(Object *);
extern "C" i32 e_surface_input_enable(Object *, i32, i32, i32);
extern "C" i32 e_surface_input_get(Object *, i32, i32, i32 *, i32 *);
extern "C" i32 e_surface_input_key(Object *, i32);
extern "C" i32 e_surface_input_exclusive(Object *, i32);
extern "C" i32 e_surface_input_rumble(Object *, i32, i32);
extern "C" float e_surface_input_factor(Object *, i32);
extern "C" i32 e_surface_input_panel(Object *, i32, i32);
extern "C" i32 e_load_image(Object *, i32);
extern "C" void e_free_image(i32);
extern "C" Object *e_image_group_create(i32, i32);
extern "C" i32 e_image_group_add(Object **, Object *, i32);
extern "C" NativeObject *e_os_drop_new();
extern "C" i32 e_os_drop_register(NativeObject *receiver, i32 id, i32 enable);

namespace {
QVector<QPair<QString, QString>> events;
template <int kind> i32 received(const QVariantList *values) {
    events.append(qMakePair(QString::number(kind), values->value(0).toString()));
    return 0;
}
void check(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}
void editEvents() {
    QWidget host;
    host.resize(360, 220);
    auto label = qobject_cast<QLabel *>(makePicture("标签",
                                                    QJsonObject{{"标题", "内容(&T)"},
                                                                {"边框", 6},
                                                                {"渐变边框宽度", 9},
                                                                {"渐变边框颜色1", 255},
                                                                {"渐变边框颜色2", 65280},
                                                                {"渐变边框颜色3", 16711680}},
                                                    &host, true));
    auto single = makeEditBox({}, &host);
    auto multi = makeEditBox({{"是否允许多行", true}}, &host);
    label->setGeometry(8, 8, 260, 56);
    single->setGeometry(8, 72, 300, 30);
    multi->setGeometry(8, 108, 300, 94);
    host.show();
    QApplication::setActiveWindow(&host);
    QApplication::processEvents();
    check(label->buddy() == single, "标签访问键指向下一个可停留焦点组件");
    QImage image(label->size(), QImage::Format_RGB32);
    image.fill(Qt::white);
    label->render(&image);
    check(image.pixelColor(30, 0).red() > 200 && image.pixelColor(30, 0).green() < 100 &&
              image.pixelColor(30, 4).green() > 200 && image.pixelColor(30, 8).blue() > 200,
          "渐变镜框从外到内使用三种指定颜色");
    auto ime = [](QWidget *w, const QString &preedit, const QString &commit) {
        QInputMethodEvent event(preedit, {});
        if (!commit.isEmpty())
            event.setCommitString(commit);
        QCoreApplication::sendEvent(w, &event);
    };
    auto type = [](QWidget *w, const QString &letters) {
        for (auto letter : letters) {
            QKeyEvent event(QEvent::KeyPress, letter.toUpper().unicode(), Qt::NoModifier, QString(letter));
            QCoreApplication::sendEvent(w, &event);
        }
    };
    int changes = 0;
    for (auto w : {single, multi}) {
        w->setFocus();
        bindEditBox(w, "内容被改变", [&](QVariantList *) {
            ++changes;
            return 0;
        });
        writeEditBox(w, "最大允许长度", "3");
        changes = 0;
        ime(w, "han", {});
        check(readEditBox(w, "内容") == "" && !changes, "输入法预编辑不改变内容");
        ime(w, {}, "汉");
        ime(w, {}, "字");
        ime(w, {}, "输入");
        check(readEditBox(w, "内容") == "汉字输" && changes == 3, "中文提交和最大输入长度");
        writeEditBox(w, "内容", "");
        changes = 0;
        type(w, "abcde");
        check(readEditBox(w, "内容") == "abc" && changes == 3, "超限按键不能撤销此前输入或触发多余事件");
        writeEditBox(w, "内容", "abcde");
        writeEditBox(w, "起始选择位置", "-1");
        QKeyEvent backspace(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
        QCoreApplication::sendEvent(w, &backspace);
        check(readEditBox(w, "内容") == "abcd", "程序写入超长内容后仍能退格");
        writeEditBox(w, "内容", "abc");
        changes = 0;
        writeEditBox(w, "起始选择位置", "1");
        writeEditBox(w, "被选择字符数", "1");
        auto other = w == single ? multi : single;
        other->setFocus();
        check(readEditBox(w, "被选择文本") == "b", "失焦隐藏高亮仍保留选区");
        w->setFocus();
        check(readEditBox(w, "被选择文本") == "b", "恢复焦点后选区不变");
        ime(w, {}, "乙");
        check(readEditBox(w, "内容") == "a乙c" && changes == 1, "输入法提交文本替换已选区");
        writeEditBox(w, "输入方式", "1");
        type(w, "x");
        ime(w, {}, "甲");
        check(readEditBox(w, "内容") == "a乙c" && changes == 1, "只读方式阻止键盘和输入法提交");
        writeEditBox(w, "内容", "");
        writeEditBox(w, "输入方式", "5");
        type(w, "259a");
        check(readEditBox(w, "内容") == "25", "字节输入范围与连续键入");
        Events filter(w);
        filter.bind("字符输入", [](QVariantList *) { return int('9'); });
        type(w, "0");
        check(readEditBox(w, "内容") == "25", "事件替换字符仍需检查输入范围");
    }
    auto replacement = changeEditMode(single, true);
    check(label->buddy() == replacement && readEditBox(replacement, "内容") == "25",
          "切换多行方式保留标签访问键和内容");
    auto spin = makeEditBox({{"调节器方式", 1}, {"调节器上限值", 2}, {"内容", "1"}}, &host);
    QVector<int> buttons;
    bindEditBox(spin, "调节钮被按下", [&](QVariantList *args) {
        buttons.append(args->value(0).toInt());
        return 0;
    });
    auto press = [&](int key) {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
        QCoreApplication::sendEvent(spin, &event);
    };
    press(Qt::Key_Up);
    press(Qt::Key_Up);
    check(readEditBox(spin, "内容") == "2" && buttons.isEmpty(),
          "自动调节器按范围改变数值且不触发手动事件");
    writeEditBox(spin, "调节器方式", "2");
    press(Qt::Key_Up);
    press(Qt::Key_Down);
    check(readEditBox(spin, "内容") == "2" && buttons == QVector<int>{1, -1}, "手动调节器事件保留方向值");
}
bool deliver(QWidget &widget, const QMimeData &mime, Qt::DropAction operation = Qt::CopyAction) {
    QDragEnterEvent enter(QPoint(10, 10), operation, &mime, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &enter);
    if (!enter.isAccepted())
        return false;
    QDropEvent drop(QPointF(10, 10), operation, &mime, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &drop);
    return drop.isAccepted();
}
QByteArray blockIcon(QColor color) {
    QImage tile(8, 8, QImage::Format_RGB32);
    tile.fill(color);
    QBuffer output;
    output.open(QIODevice::WriteOnly);
    check(tile.save(&output, "PNG"), "测试图片写入内存");
    Text image(output.data());
    auto group = e_image_group_create(8, 8);
    auto index = e_image_group_add(&group, &image, -1);
    auto result = bytes(group);
    release(group);
    check(index == 0, "生成控件图片组");
    return result;
}
void statusLayout() {
    QWidget host;
    host.resize(360, 220);
    QPalette colors;
    colors.setColor(QPalette::Window, QColor("#dbeaff"));
    host.setPalette(colors);
    auto bar = makeExtraControl("状态条", {{"尺寸调节器", true}, {"背景颜色", 255}}, &host);
    auto label = qobject_cast<QLabel *>(makeExtraControl(
        "透明标签",
        {{"标题", "图层"}, {"效果", 3}, {"文本颜色", 255}, {"横向对齐方式", 2}, {"纵向对齐方式", 2}},
        &host));
    label->setGeometry(20, 40, 160, 45);
    statusCommand(bar, 20, 0, "甲", 50, "", -1, 0);
    statusCommand(bar, 20, 0, "乙", -1, "", -1, 1);
    host.show();
    QApplication::processEvents();
    auto lastWidth = [&] {
        return statusCommand(bar, 30, 1, {}, 0, {}, -1, 0).toInt();
    };
    check(bar->geometry().bottom() == host.rect().bottom() && lastWidth() == 308,
          "底部状态条和自动宽度栏目");
    auto grip = bar->findChild<QSizeGrip *>();
    check(grip && !grip->isHidden(), "允许调节大小的底栏显示尺寸调节器");
    host.resize(405, 230);
    check(bar->width() == 405 && lastWidth() == 353, "状态条随客户区宽度改变");
    writeExtraControl(bar, "位置", "1");
    check(grip->isHidden() && bar->y() == 0, "顶栏无尺寸调节器");
    writeExtraControl(bar, "位置", "2");
    bar->setGeometry(4, 110, 180, 28);
    host.resize(380, 250);
    check(bar->geometry() == QRect(4, 110, 180, 28) && lastWidth() == 128, "自由位置状态条保留手动布局");
    auto snapshot = host.grab().toImage();
    auto pixel = [&](int x, int y) {
        return snapshot.pixelColor(qRound(x * snapshot.devicePixelRatio()),
                                   qRound(y * snapshot.devicePixelRatio()));
    };
    check(pixel(170, 122) == QColor(Qt::red), "状态条背景使用易语言颜色");
    check(pixel(21, 41) == QColor("#dbeaff") && label->alignment().testFlag(Qt::AlignRight) &&
              label->alignment().testFlag(Qt::AlignBottom),
          "透明标签透出底色且尊重对齐方式");
    setPictureProperty(label, "是否自动折行", "真");
    check(label->wordWrap(), "透明标签动态折行");
    auto data = extraBytes(bar, "项目").value();
    statusCommand(bar, 19, 0, {}, 0, {}, -1, 0);
    check(extraBytes(bar, "项目")->isEmpty() && writeExtraBytes(bar, "项目", data) && lastWidth() == 128 &&
              extraBytes(bar, "项目") == data,
          "栏目字节集往返保留自动宽度");
    const QColor green(18, 110, 90);
    auto images = blockIcon(green);
    statusCommand(bar, 36, 0, "0", 0, {}, -1, 0);
    check(writeExtraBytes(bar, "图片组", images) && extraBytes(bar, "图片组") == images,
          "状态条图片组读写");
    snapshot = host.grab().toImage();
    check(pixel(10, 124) == green, "状态条已有栏目随图片组刷新");
}
void toolbarLayout() {
    QWidget host;
    host.resize(620, 210);
    auto bar = qobject_cast<QToolBar *>(makeItems(
        "工具条",
        {{"起始空白", 11},
         {"工具条按钮", QJsonArray{QJsonObject{{"标题", "打开"}, {"类型", 3}, {"图片", 0}},
                                   QJsonObject{{"标题", "甲"}, {"类型", 2}, {"状态", 1}},
                                   QJsonObject{{"标题", "乙"}, {"类型", 2}}, QJsonObject{{"类型", 4}},
                                   QJsonObject{{"标题", "丙"}, {"类型", 2}, {"状态", 1}}}}},
        &host));
    host.show();
    QApplication::processEvents();
    auto split = bar->widgetForAction(bar->actions().first());
    check(split && split->x() == 11 && bar->actionAt(split->geometry().center()) == bar->actions().first(),
          "起始空白和工具条命中位置");
    auto button = qobject_cast<QToolButton *>(split);
    check(button, "下拉按钮");
    int clicked = -1;
    QVariantList dropdown;
    bindItems(bar, "被单击", [&](QVariantList *args) {
        clicked = args->first().toInt();
        return 0;
    });
    bindItems(bar, "被下拉", [&](QVariantList *args) {
        dropdown = *args;
        return 0;
    });
    auto click = [&](QPoint position) {
        QMouseEvent press(QEvent::MouseButtonPress, position, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, position, Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        QApplication::sendEvent(button, &press);
        QApplication::sendEvent(button, &release);
    };
    click(button->rect().center());
    check(clicked == 0 && dropdown.isEmpty(), "单击下拉按钮主体");
    clicked = -1;
    click(QPoint(button->width() - 3, button->height() / 2));
    auto point = split->mapToGlobal(QPoint(0, split->height()));
    check(clicked == -1 && dropdown == QVariantList{0, point.x(), point.y()}, "下拉箭头给出屏幕坐标");
    bar->actions().at(2)->trigger();
    auto state = [&](int i) {
        return itemCommand(bar, 43, {i}).toInt();
    };
    check(clicked == 2 && state(1) == 0 && state(2) == 1 && state(4) == 1, "单选按钮之间由分隔条分组");
    itemCommand(bar, 46, {1, 1});
    check(state(1) == 1 && state(2) == 0 && state(4) == 1, "修改状态遵守单选分组");
    itemCommand(bar, 46, {0, 4});
    clicked = -1;
    button->click();
    check(clicked == -1 && !button->isEnabled(), "禁止整个下拉按钮");
    itemCommand(bar, 47, {0, 4});
    writeItems(bar, "位置", "1");
    host.resize(64, 210);
    auto second = bar->widgetForAction(bar->actions().at(1));
    check(bar->geometry().bottom() == host.rect().bottom() && second->y() > split->y(),
          "工具条底边停靠并换行");
    writeItems(bar, "允许多行", "假");
    check(second->y() == split->y(), "单行工具条");
    writeItems(bar, "位置", "2");
    bar->setGeometry(12, 24, 440, 50);
    host.resize(580, 210);
    check(bar->geometry() == QRect(12, 24, 440, 50), "自由位置工具条保留手动尺寸");
    writeItemBytes(bar, "图片组", blockIcon(Qt::blue));
    writeItemBytes(bar, "热点图片组", blockIcon(Qt::red));
    writeItemBytes(bar, "禁止图片组", blockIcon(Qt::green));
    auto icon = [&](QIcon::Mode state) {
        return button->icon().pixmap(8, 8, state).toImage().pixelColor(3, 3);
    };
    check(icon(QIcon::Normal) == QColor(Qt::blue) && icon(QIcon::Disabled) == QColor(Qt::green) &&
              icon(QIcon::Active) == QColor(Qt::red),
          "工具条普通、禁用和热点状态使用相应图片组");
    writeItems(bar, "平面", "假");
    check(icon(QIcon::Active) != QColor(Qt::red) && !button->autoRaise(), "非平面工具条忽略热点图片组");
    itemCommand(bar, 46, {0, 8});
    check(!button->isVisible() && second->x() == 11, "隐藏工具条按钮后重新排列");
    auto saved = readItemBytes(bar, "工具条按钮");
    writeItemBytes(bar, "工具条按钮", {});
    check(bar->actions().isEmpty(), "清空按钮同时释放动作");
    writeItemBytes(bar, "工具条按钮", saved);
    check(bar->actions().size() == 5 && readItemBytes(bar, "工具条按钮") == saved, "恢复按钮与分组状态");
}
void menuEvents() {
    Window window({{"名称", "测试窗口"}});
    auto actions = window.menus(
        {QJsonObject{{"类型", "菜单"}, {"名称", "文件"}, {"标题", "文件"}, {"编号", 84}},
         QJsonObject{{"类型", "菜单"}, {"名称", "打开"}, {"标题", "打开"}, {"编号", 93}, {"层次", 1}}});
    auto *root = qobject_cast<QAction *>(actions.value("测试窗口.文件"));
    auto *item = qobject_cast<QAction *>(actions.value("测试窗口.打开"));
    auto *bar = window.findChild<QMenuBar *>();
    auto *style = makeExtension("超级菜单", {}, window.client());
    check(style && bar && item && root && root->menu(), "超级菜单创建");
    auto api = extension(style);
    QString path;
    int hidden = 0;
    check(api &&
              api->bind(style, "被点燃",
                        [&](QVariantList *values) {
                            path = values->value(0).toString();
                            return 0;
                        }) &&
              api->bind(style, "被关闭",
                        [&](QVariantList *) {
                            ++hidden;
                            return 0;
                        }),
          "绑定菜单事件");
    item->hover();
    root->menu()->aboutToHide();
    check(path == "测试窗口.打开" && hidden == 1, "菜单信号包含实际组件");
    style->setEnabled(false);
    root->menu()->aboutToHide();
    check(hidden == 1, "禁用后不通知");
    style->setEnabled(true);
    QImage tile(8, 8, QImage::Format_RGB32);
    const QColor ink(20, 108, 86);
    tile.fill(ink);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    check(tile.save(&buffer, "PNG"), "菜单底图测试");
    Text bytes(buffer.data());
    int handle = e_load_image(&bytes, 0);
    check(handle > 0 && api->write(style, "菜单条底图", QString::number(handle)), "设置底图");
    window.show();
    QApplication::processEvents();
    auto picture = bar->grab().toImage();
    check(!picture.isNull() && picture.pixelColor(picture.width() - 12, picture.height() / 2) == ink,
          "菜单条底图应显示在未选中的菜单区");
    check(api->write(style, "菜单条底图", "0"), "清除菜单条底图");
    e_free_image(handle);
    auto variant = QVariant::fromValue(static_cast<QObject *>(item));
    api->command(style, 0, {variant, 3});
    const auto index = api->readBytes(style, "菜单项图片索引");
    check(index && index->size() == 10 && e::menu::integer(*index, 2) == 93 &&
              e::menu::integer(*index, 6) == 3,
          "菜单图片绑定使用项目原编号");
    e::menu::Design input, output;
    input.select(4);
    input.indices = *index;
    input.suffix += QByteArray("private");
    input.images = buffer.data();
    const auto raw = input.encode();
    check(output.restore(raw) && output.encode() == raw && !output.restore(raw.left(49)),
          "私有字段保留且截断的数据不会读取");
}
void gamepadFeedback() {
    // Drive a simulated device through the same input object as the platform backends.
    struct Pad final : Gamepad {
        QVector<QPoint> &calls;
        explicit Pad(QVector<QPoint> &calls) : calls(calls) {}
        bool present = true, hasMotors = true;
        bool poll(PadState &state) override {
            state.stick = {-.5, .05};
            state.dpad = {1, -1};
            state.buttons[0] = state.buttons[12] = true;
            return present;
        }
        bool rumble(quint16 low, quint16 high) override {
            calls.append({low, high});
            return present && hasMotors;
        }
        void close() override {}
    };
    auto owner = std::make_unique<QWidget>();
    owner->show();
    QApplication::setActiveWindow(owner.get());
    QApplication::processEvents();
    QVector<QPoint> calls, other;
    auto pad = new Pad(calls);
    std::unique_ptr<Object> device(makeWindowInput(owner.get(), std::unique_ptr<Gamepad>(pad)));
    std::unique_ptr<Object> second(makeWindowInput(owner.get(), std::make_unique<Pad>(other)));
    auto a = device.get(), b = second.get();
    check(e_surface_input_enable(a, 0, 0, 1) && e_surface_input_enable(b, 0, 0, 1) &&
              !e_surface_input_rumble(a, 100, 0) && calls.isEmpty() && e_surface_input_exclusive(a, 1) &&
              !e_surface_input_rumble(b, 10000, 0) && other.isEmpty(),
          "手柄只允许独占实例控制振动");
    int x = 0, y = 0;
    check(e_surface_input_update(a) && e_surface_input_update(b) && e_surface_input_get(a, 1, 2, &x, &y) &&
              x == -4 && y == -1 && e_surface_input_key(a, 260) == 2 && e_surface_input_key(a, 272) == 2 &&
              e_surface_input_key(b, 260) == 0,
          "手柄摇杆死区、方向键、首尾键和输入独占");
    check(!e_surface_input_rumble(a, -1, 0) && !e_surface_input_rumble(a, 0, 10001) && calls.isEmpty() &&
              e_surface_input_rumble(a, 10000, 0) && calls.last() == QPoint(65535, 0) &&
              e_surface_input_rumble(a, 0, 5000) && calls.last() == QPoint(0, 32768) &&
              e_surface_input_rumble(a, 0, 0) && calls.last().isNull(),
          "手柄强度范围、双马达与显式停振");
    check(e_surface_input_rumble(a, 1234, 0), "启动低频马达");
    QApplication::setActiveWindow(nullptr);
    check(calls.last().isNull() && !e_surface_input_rumble(a, 10000, 0), "窗口失焦即停振");
    QApplication::setActiveWindow(owner.get());
    check(e_surface_input_rumble(a, 10000, 0) && e_surface_input_exclusive(a, 0) && calls.last().isNull() &&
              e_surface_input_exclusive(b, 1) && e_surface_input_rumble(b, 0, 10000),
          "释放独占即停振并允许其他实例接管");
    second.reset();
    check(other.last().isNull() && e_surface_input_exclusive(a, 1) && e_surface_input_rumble(a, 10000, 0),
          "销毁输入设备时停振并释放控制器");
    pad->present = false;
    check(e_surface_input_update(a) && calls.last().isNull() && !e_surface_input_rumble(a, 0, 10000),
          "断开后不再续振");
    pad->present = true;
    pad->hasMotors = false;
    check(!e_surface_input_rumble(a, 0, 10000), "不支持振动的控制器返回假");
    pad->hasMotors = true;
    check(e_surface_input_rumble(a, 1, 0) && e_surface_input_enable(a, 0, 0, 0) && calls.last().isNull() &&
              e_surface_input_enable(a, 0, 0, 1) && e_surface_input_exclusive(a, 1) &&
              e_surface_input_rumble(a, 0, 10000),
          "禁用输入时停振");
    owner.reset();
    check(calls.last().isNull() && !e_surface_input_rumble(a, 1000, 0), "销毁所属窗口时停振");
}
void inputPanels() {
    qputenv("ECC_DISABLE_GAMEPAD", "1");
    std::unique_ptr<Object> first(e_surface_new_input()), second(e_surface_new_input());
    auto open = [&](bool controller, bool accept, double expected, int zone, double next, int newZone,
                    bool defaults = false) {
        bool inspected = false;
        QTimer::singleShot(0, qApp, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto factor = dialog->findChild<QDoubleSpinBox *>("sensitivity");
            auto dead = dialog->findChild<QSpinBox *>("deadZone");
            auto status = dialog->findChild<QLabel *>("controllerStatus");
            auto actions = dialog->findChild<QDialogButtonBox *>();
            inspected = factor && actions && factor->value() == expected &&
                        (controller ? (dead && dead->value() == zone && status && !status->text().isEmpty())
                                    : (!dead && !status)) &&
                        !e_surface_input_panel(first.get(), 0, controller);
            if (inspected) {
                factor->setValue(next);
                if (dead)
                    dead->setValue(newZone);
                if (defaults) {
                    for (auto button : actions->buttons())
                        if (actions->buttonRole(button) == QDialogButtonBox::ResetRole)
                            button->click();
                    inspected = factor->value() == 1 && (!dead || dead->value() == 12);
                }
            }
            if (accept)
                dialog->accept();
            else
                dialog->reject();
        });
        auto result = e_surface_input_panel(first.get(), 0, controller);
        check(inspected && bool(result) == accept, "鼠标与控制器面板的设置、重入和返回值");
    };
    open(true, true, 1, 12, 2.5, 26);
    open(true, false, 2.5, 26, 3.5, 66);
    open(false, true, 1, 0, 1.75, 0);
    check(e_surface_input_factor(first.get(), 1) == 2.5 && e_surface_input_factor(first.get(), 0) == 1.75 &&
              e_surface_input_factor(second.get(), 1) == 1,
          "取消不覆盖，设备之间和两个轴组之间独立");
    open(true, true, 2.5, 26, 5, 50, true);
    open(true, false, 1, 12, 0.75, 9);
    check(e_surface_input_factor(first.get(), 1) == 1 && e_surface_input_factor(first.get(), 0) == 1.75,
          "恢复默认值仅重置打开的面板");
}
void dropEvents() {
    std::unique_ptr<NativeObject> a(e_os_drop_new()), b(e_os_drop_new());
    a->handlers.insert("得到文本", received<1>);
    a->handlers.insert("得到超文本", received<2>);
    a->handlers.insert("得到url", received<3>);
    a->handlers.insert("得到文件", received<4>);
    QWidget target;
    target.show();
    auto id = controlHandle(&target);
    check(!target.acceptDrops() && e_os_drop_register(a.get(), id, 1) && target.acceptDrops() &&
              !e_os_drop_register(b.get(), id, 1),
          "拖放独占登记");
    QMimeData text;
    text.setText("第一行\n第二行");
    check(!deliver(target, text) && events.isEmpty(), "默认关闭");
    a->setProperty("接收文本", true);
    check(!deliver(target, text, Qt::MoveAction) && events.isEmpty(), "只允许复制");
    check(deliver(target, text) && events.size() == 1 &&
              events.last() == qMakePair(QString("1"), text.text()),
          "文本事件");
    text.setHtml("<p>文本</p>");
    a->setProperty("接收超文本", true);
    check(deliver(target, text) && events.size() == 2 &&
              events.last() == qMakePair(QString("2"), text.html()),
          "超文本事件");
    QMimeData url;
    url.setUrls({QUrl("https://example.invalid/test")});
    a->setProperty("接收URL", true);
    check(deliver(target, url) && events.size() == 3 &&
              events.last() == qMakePair(QString("3"), url.urls()[0].toString()),
          "URL 事件");
    QMimeData files;
    auto first = QDir::temp().absoluteFilePath("甲 1.ecc"),
         second = QDir::temp().absoluteFilePath("乙.eproj");
    files.setUrls({QUrl::fromLocalFile(first), QUrl::fromLocalFile(second)});
    a->setProperty("接收文件", true);
    auto paths = QDir::toNativeSeparators(first) + "\r\n" + QDir::toNativeSeparators(second);
    check(deliver(target, files) && events.size() == 4 && events.last() == qMakePair(QString("4"), paths),
          "文件列表事件");
    a->setProperty("禁止", true);
    check(!deliver(target, text) && events.size() == 4, "禁止接收");
    check(!e_os_drop_register(b.get(), id, 0) && e_os_drop_register(a.get(), id, 0) &&
              !target.acceptDrops() && !deliver(target, text),
          "撤消只影响已登记的组件");
    QPlainTextEdit edit;
    edit.setAcceptDrops(true);
    edit.show();
    a->setProperty("禁止", false);
    check(e_os_drop_register(a.get(), controlHandle(&edit), 1) && deliver(*edit.viewport(), text) &&
              events.size() == 5 && edit.toPlainText().isEmpty(),
          "编辑框视口接收事件且不重复插入");
    auto removed = new QWidget;
    auto oldId = controlHandle(removed);
    check(e_os_drop_register(a.get(), oldId, 1), "登记临时窗口");
    delete removed;
    check(!e_os_drop_register(a.get(), oldId, 1), "已销毁组件句柄失效");
    a.reset();
    check(edit.acceptDrops() && e_os_drop_register(b.get(), controlHandle(&edit), 1),
          "析构释放登记并保留初始状态");
}
} // namespace
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    try {
        inputPanels();
        gamepadFeedback();
        dropEvents();
        menuEvents();
        editEvents();
        statusLayout();
        toolbarLayout();
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
