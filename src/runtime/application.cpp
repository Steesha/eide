#include "runtime/interface.hpp"
#include "runtime/internal.hpp"
#include "libs/datecontrols.hpp"
#include "libs/extra.hpp"
#include "libs/extensions.hpp"
#include "libs/editbox.hpp"
#include "libs/range.hpp"
#include "libs/lists.hpp"
#include "libs/items.hpp"
#include "libs/filecontrols.hpp"
#include "libs/animation.hpp"
#include "libs/fonts.hpp"
#include "libs/images.hpp"
#include "libs/drawing.hpp"
#include "libs/canvas.hpp"
#include "libs/printer.hpp"
#include "libs/picture.hpp"
#include "libs/media.hpp"
#include "hierarchy.hpp"
#include "platform/arguments.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace e::rt;
using namespace e::rt::desktop;

namespace e::rt::desktop {
Interface ui;
void Interface::registerWindow(const QString &window, const QJsonObject &form) {
    designs[window] = form;
    auto entries = form["组件"].toArray();
    e::Hierarchy tree(entries);
    // The creation order is parent first and back to front. A search
    // instead exposes the design file's order, including nested children.
    for (auto item : entries)
        declared[window] << window + "." + item.toObject()["名称"].toString();
    for (int i : tree.order) {
        auto c = entries.at(i).toObject();
        auto node = tree.nodes[i];
        auto name = window + "." + c["名称"].toString();
        auto parent = node.parent >= 0
                          ? window + "." + entries.at(node.parent).toObject()["名称"].toString()
                          : window;
        controls[name] = {c, parent, node.page, false};
        order[window] << name;
    }
}
void Interface::forget(const QString &name) {
    auto obj = items.take(name);
    if (!obj)
        return;
    events.remove(obj);
    auto temp = controls.value(name).temporary;
    dispatch.forget(name, temp);
    if (temp) {
        controls.remove(name);
        order[name.section('.', 0, 0)].removeAll(name);
        declared[name.section('.', 0, 0)].removeAll(name);
    }
    if (auto timer = qobject_cast<QTimer *>(obj))
        timer->stop();
}
void Interface::finish() {
    mediaControl(196);
    for (auto filter : events)
        delete filter;
    events.clear();
    if (app)
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    qDeleteAll(forms);
    forms.clear();
    items.clear();
    app.reset();
}
QWidget *Interface::activeForm() const {
    if (!app || app->thread() != QThread::currentThread())
        return nullptr;
    auto active = QApplication::activeWindow();
    if (active && forms.contains(items.key(active)))
        return active;
    if (auto window = forms.value(start))
        return window;
    return forms.isEmpty() ? nullptr : forms.first();
}
QObject *Interface::get(const QString &name) {
    auto *object = items.value(name);
    if (!object)
        error("未知组件 " + name);
    return object;
}
void Interface::retire(const QString &name) {
    auto window = forms.take(name);
    if (!window)
        return;
    for (auto child : parentNames.keys(name))
        if (auto w = forms.value(child))
            w->close();
    parentNames.remove(name);
    for (auto it = searches.begin(); it != searches.end();) {
        if (it.value().value(0).section('.', 0, 0) == name)
            it = searches.erase(it);
        else
            ++it;
    }
    for (auto &key : order.value(name))
        forget(key);
    forget(name);
    if (auto loop = loops.take(name))
        loop->quit();
    window->deleteLater();
}
} // namespace e::rt::desktop
extern "C" {
static void ensureGui() {
    if (ui.app)
        return;
    static int count = 1;
    static char label[] = "ecc";
    static char *argv[] = {label, nullptr};
    ui.app = std::make_unique<QApplication>(count, argv);
    std::atexit([] { ui.finish(); });
}
i32 e_testing() {
    return testingRequested() || ui.options.contains("--ecc-test");
}
i32 e_desktop_ui() {
    if (e_testing())
        return 0;
    ensureGui();
    return 1;
}
i32 e_feedback(const char *target, i32 first, i32 second, i32 synchronous) {
    auto name = QString::fromUtf8(target);
    if (!ui.items.contains(name) || !ui.dispatch.has(name, "反馈事件"))
        return 0;
    auto fn = [name, first, second] {
        QVariantList args{first, second};
        return ui.dispatch.invoke(name, "反馈事件", &args);
    };
    if (synchronous)
        return fn();
    QTimer::singleShot(0, ui.get(name), [fn] { fn(); });
    return 0;
}
i32 e_media_command(i32 op) {
    return mediaControl(op);
}
i32 e_play(i32 command, i32 times, i32 delay, const char *feedback, const char *types,
           Object *const *tracks) {
    ensureGui();
    QVector<Track> list;
    for (int i = 0; types[i]; ++i) {
        auto add = [&](Object *value) {
            if (types[i] == 'b' || types[i] == 'B')
                list.append(Track{QString{}, bytes(value)});
            else
                list.append(Track{str(value).replace('\\', '/'), {}});
        };
        if (types[i] == 'B' || types[i] == 'T') {
            if (auto array = dynamic_cast<Array *>(tracks[i]))
                for (const auto &slot : array->data)
                    add(slot.object);
        } else
            add(tracks[i]);
    }
    std::function<void(int)> callback;
    if (feedback) {
        auto name = QByteArray(feedback);
        callback = [name](int percent) {
            e_feedback(name.constData(), percent, 0, 1);
        };
    }
    bool mp3 = command == 431 || command == 643;
    return playTracks(mp3, std::move(list), times, command == 416 ? qBound(0, delay, 1000000) * 100 : 0,
                      command == 643 ? delay : 0, std::move(callback));
}
Object *e_clipboard_text() {
    ensureGui();
    return text(QApplication::clipboard()->text());
}
i32 e_desktop(i32 op, Object *value) {
    ensureGui();
    switch (op) {
        case 178:
            QApplication::clipboard()->setText(str(value));
            return 1;
        case 179: {
            auto types = QApplication::clipboard()->mimeData();
            return types && types->hasText();
        }
        case 180:
            QApplication::clipboard()->clear();
            break;
        case 181:
        case 182:
        case 185: {
            auto screen = QApplication::primaryScreen();
            if (!screen)
                return 0;
            if (op == 185)
                return 1 << qBound(0, screen->depth(), 24);
            return op == 181 ? screen->size().width() : screen->size().height();
        }
        case 183:
            return QCursor::pos().x();
        case 184:
            return QCursor::pos().y();
        case 193:
            QApplication::beep();
            break;
        case 413:
            QApplication::setOverrideCursor(Qt::WaitCursor);
            break;
        case 414:
            QApplication::restoreOverrideCursor();
            break;
        case 453:
            return colorValue(QApplication::palette().color(QPalette::Window));
    }
    return 0;
}
void e_ui_init(i32 argc, char **argv, const char *forms) {
    static int count = argc;
    ui.app = std::make_unique<QApplication>(count, argv);
    std::atexit([] { ui.finish(); });
    ui.options = e::applicationArguments().mid(1);
    for (auto item : QJsonDocument::fromJson(forms).array()) {
        auto f = item.toObject();
        auto window = f["名称"].toString();
        ui.registerWindow(window, f);
        if (ui.start.isEmpty() || window == "_启动窗口")
            ui.start = window;
    }
}
static void constructControl(const QString &name) {
    auto window = name.section('.', 0, 0);
    auto design = ui.controls.value(name);
    auto c = design.attrs;
    auto kind = c["类型"].toString();
    if (kind == "菜单")
        return;
    auto title = c["标题"].toString();
    auto w = ui.forms.value(window)->client();
    QWidget *parent = w;
    QPoint shift;
    if (design.parent != window) {
        auto target = ui.get(design.parent);
        if (auto box = qobject_cast<QWidget *>(target))
            parent = box;
        if (auto tabs = qobject_cast<QTabWidget *>(target)) {
            if (auto page = tabs->widget(design.page)) {
                parent = page;
                shift = ui.controls.value(design.parent).attrs["类型"] == "高级选择夹"
                            ? page->mapTo(tabs, QPoint())
                            : QPoint(2, tabs->tabBar()->sizeHint().height());
            }
        }
    }
    QWidget *control = nullptr;
    if (kind == "按钮") {
        control = new QPushButton(title, w);
    } else if (kind == "选择夹") {
        auto tabs = new QTabWidget(w);
        for (auto label : c["页标题"].toArray())
            tabs->addTab(new QWidget(tabs), label.toString());
        int count = 1;
        for (auto child : c["子组件编号"].toArray())
            if (child.toDouble() == 0)
                ++count;
        while (tabs->count() < count)
            tabs->addTab(new QWidget(tabs), "子夹" + QString::number(tabs->count() + 1));
        tabs->setCurrentIndex(c["现行子夹"].toInt());
        control = tabs;
    } else if (kind == "标签") {
        control = makePicture(kind, c, w, ui.options.contains("--ecc-test"));
    } else if (kind == "选择框")
        control = new QCheckBox(title, w);
    else if (kind == "单选框")
        control = new QRadioButton(title, w);
    else if (kind == "分组框")
        control = new QGroupBox(title, w);
    else if (range::supports(kind))
        control = range::make(kind, c, w);
    else if (kind == "画板")
        control = new Canvas(c, w);
    else if (kind == "打印机")
        control = new Printer(c, w, ui.options);
    else if (kind == "颜色选择器") {
        auto button = new ColorButton(w);
        button->set(c["颜色"].toInt());
        control = button;
    } else if (kind == "图片框" || kind == "图形按钮" || kind == "超级链接框") {
        control = makePicture(kind, c, w, ui.options.contains("--ecc-test"));
    } else if (kind == "时钟") {
        auto timer = new QTimer(w);
        timer->setObjectName(c["名称"].toString());
        if (c["时钟周期"].toInt() > 0)
            timer->start(c["时钟周期"].toInt());
        timer->setProperty("tag", c["标记"].toString());
        ui.items[name] = timer;
        return;
    } else
        control = makeDateControl(kind, c, w);
    if (!control)
        control = makeExtension(kind, c, w);
    if (kind == "状态条")
        c["_ecc_resizable"] = bool(ui.designs.value(window)["边框"].toInt(2) & 1);
    if (!control)
        control = makeExtraControl(kind, c, w);
    if (!control)
        control = makeListControl(kind, c, w);
    if (!control)
        control = makeItems(kind, c, w);
    if (!control)
        control = makeAnimation(kind, c, w, ui.options.contains("--ecc-test"));
    if (!control)
        control = makeFileControl(kind, c, w);
    if (!control)
        error("未知组件类型 " + kind);
    if (parent != w)
        control->setParent(parent);
    control->setObjectName(c["名称"].toString());
    control->setGeometry(c["左边"].toInt() - shift.x(), c["顶边"].toInt() - shift.y(),
                         qBound(1, c["宽度"].toInt(), 16384), qBound(1, c["高度"].toInt(), 16384));
    control->setProperty("tag", c["标记"].toString());
    if (c.contains("数据源"))
        control->setProperty("_ecc_source", c["数据源"].toString());
    if (c.contains("数据列"))
        control->setProperty("_ecc_column", c["数据列"].toVariant().toString());
    if (c.contains("字体数据")) {
        auto font = QByteArray::fromHex(c["字体数据"].toString().toLatin1());
        control->setProperty("_ecc_font", font);
        control->setFont(logFont(font, control->font()));
    }
    if ((kind == "按钮" || kind == "选择框" || kind == "单选框") && c.contains("图片"))
        setPictureData(control, "图片", QByteArray::fromBase64(c["图片"].toString().toLatin1()));
    control->setHidden(design.temporary || kind == "打印机" || kind == "超级菜单" || kind == "脚本组件" ||
                       kind == "客户" || kind == "服务器" || kind == "数据报" || kind == "通用提供者" ||
                       kind == "数据库提供者" || kind == "外部数据提供者" || kind == "通用对话框" ||
                       kind == "动画物体" || !c["可视"].toBool(true));
    control->setDisabled(c["禁止"].toBool(false));
    if (auto b = qobject_cast<QAbstractButton *>(control))
        b->setChecked(c["选中"].toBool(false));
    ui.items[name] = control;
}
static void constructWindow(const QString &window) {
    auto f = ui.designs.value(window);
    auto shell = new Window(f);
    shell->retired = [window] {
        ui.retire(window);
    };
    ui.forms[window] = shell;
    ui.items[window] = shell;
    auto menus = shell->menus(f["组件"].toArray());
    for (auto it = menus.constBegin(); it != menus.constEnd(); ++it)
        ui.items[it.key()] = it.value();
    for (auto &name : ui.order.value(window))
        constructControl(name);
}
i32 e_window_message(const char *name, i32 message, i32 first, i32 second, i32 post) {
    auto widget = qobject_cast<QWidget *>(ui.get(QString::fromUtf8(name)));
    if (!widget)
        return 0;
    auto handle = [=]() -> i32 {
        if (auto result = editMessage(widget, message, first, second))
            return *result;
        switch (message) {
            case 0:
                return 0;
            case 7:
                widget->setFocus();
                return 0;
            case 10:
                widget->setEnabled(first != 0);
                return 0;
            case 14: {
                if (auto label = qobject_cast<QLabel *>(widget))
                    return ansi(label->text()).size();
                if (auto value = readEditBox(widget, "内容"))
                    return ansi(*value).size();
                if (auto edit = qobject_cast<QLineEdit *>(widget))
                    return ansi(edit->text()).size();
                return ansi(widget->windowTitle()).size();
            }
            case 15:
                widget->repaint();
                return 0;
            case 16:
                widget->close();
                return 0;
            case 24:
                widget->setVisible(first != 0);
                return 0;
            case 161:
                if (first == 2) {
                    auto win = widget->window()->windowHandle();
                    return win && win->startSystemMove();
                }
                break;
            case 245:
                if (auto button = qobject_cast<QAbstractButton *>(widget))
                    button->click();
                return 0;
        }
#ifdef Q_OS_WIN
        return i32(SendMessageW(reinterpret_cast<HWND>(widget->winId()), UINT(message), WPARAM(first),
                                LPARAM(second)));
#else
        Q_UNUSED(second);
        return 0;
#endif
    };
    if (!post)
        return handle();
    QTimer::singleShot(0, widget, [handle] { handle(); });
    return 1;
}
i32 e_window_shape(const char *name, Object *data, i32 file, i32 transparent) {
    auto w = qobject_cast<QWidget *>(ui.get(QString::fromUtf8(name)));
    if (!w)
        return 0;
    QByteArray content;
    if (file) {
        QFile f(str(data).replace('\\', '/'));
        if (!f.open(QIODevice::ReadOnly) || f.size() > 128 * 1024 * 1024)
            return 0;
        content = f.readAll();
    } else
        content = bytes(data);
    auto image = decodeImage(content).convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return 0;
    auto key = color(transparent).rgb() & 0xffffff;
    for (int y = 0; y < image.height(); ++y) {
        auto row = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if ((row[x] & 0xffffff) == key)
                row[x] = 0;
    }
    w->window()->setMask(QPixmap::fromImage(image).mask());
    return 1;
}
Object *e_control_font(const char *target, const char *key) {
    return controlFont(qobject_cast<QWidget *>(ui.get(QString::fromUtf8(target))), QString::fromUtf8(key));
}
void e_control_set_font(const char *target, const char *key, Object *value) {
    setControlFont(qobject_cast<QWidget *>(ui.get(QString::fromUtf8(target))), QString::fromUtf8(key),
                   value);
}
void e_visit(const char *target) {
    visitLink(ui.get(QString::fromUtf8(target)));
}
Object *e_get_bytes(const char *target, const char *key) {
    auto obj = ui.get(QString::fromUtf8(target));
    if (auto api = extension(obj); api && api->readBytes)
        if (auto data = api->readBytes(obj, QString::fromUtf8(key)))
            return new Text(*data);
    if (auto data = pictureData(obj, QString::fromUtf8(key)))
        return new Text(*data);
    if (auto data = listBytes(obj, QString::fromUtf8(key)))
        return new Text(*data);
    if (auto data = extraBytes(obj, QString::fromUtf8(key)))
        return new Text(*data);
    if (auto canvas = dynamic_cast<Canvas *>(obj))
        return new Text(canvas->sheet.background);
    if (auto value = animationBytes(obj, QString::fromUtf8(key)))
        return new Text(*value);
    return new Text(readItemBytes(obj, QString::fromUtf8(key)));
}
void e_put_bytes(const char *target, const char *key, Object *value) {
    auto obj = ui.get(QString::fromUtf8(target));
    if (auto api = extension(obj);
        api && api->writeBytes && api->writeBytes(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (setPictureData(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (setListBytes(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (writeExtraBytes(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (auto canvas = dynamic_cast<Canvas *>(obj))
        return canvas->setPicture(bytes(value));
    if (writeAnimation(obj, QString::fromUtf8(key), bytes(value)))
        return;
    writeItemBytes(obj, QString::fromUtf8(key), bytes(value));
}
Object *e_get(const char *name, const char *key) {
    return text(ui.read(QString::fromUtf8(name), QString::fromUtf8(key)));
}
void e_put(const char *name, const char *key, Object *value) {
    ui.write(QString::fromUtf8(name), QString::fromUtf8(key), str(value));
}
void e_bind(const char *target, const char *event, EventFunction handler) {
    ui.dispatch.handlers[QString::fromUtf8(target)][QString::fromUtf8(event)] = handler;
}
static void bindEvent(const QString &name, const QString &evt, EventHandler handler) {
    auto func = [handler] {
        handler(nullptr);
    };
    auto obj = ui.get(name);
    if (auto menu = qobject_cast<QAction *>(obj); menu && evt == "被选择") {
        QObject::connect(menu, &QAction::triggered, menu, func);
        return;
    }
    if (bindFileControl(obj, evt, handler))
        return;
    if (bindDateControl(obj, evt, handler))
        return;
    if (auto api = extension(obj); api && api->bind(obj, evt, handler))
        return;
    if (bindExtraControl(obj, evt, handler))
        return;
    if (bindListControl(obj, evt, handler))
        return;
    if (bindAnimation(obj, evt, handler))
        return;
    if (bindItems(obj, evt, handler))
        return;
    if (auto button = dynamic_cast<ColorButton *>(obj); button && evt == "颜色被改变") {
        button->changed = func;
        return;
    }
    if (evt == "创建完毕" || (evt == "托盘事件" && dynamic_cast<Window *>(obj)) ||
        (evt == "反馈事件" && qobject_cast<QLabel *>(obj)))
        return;
    if (evt == "将被销毁" && !qobject_cast<QWidget *>(obj)) {
        QObject::connect(ui.app.get(), &QCoreApplication::aboutToQuit, obj, func);
        return;
    }
    if (evt == "周期事件") {
        if (auto x = qobject_cast<QTimer *>(obj)) {
            QObject::connect(x, &QTimer::timeout, func);
            return;
        }
    }
    if (auto b = qobject_cast<QAbstractButton *>(obj)) {
        if (evt == "被单击") {
            QObject::connect(b, &QAbstractButton::clicked, func);
            return;
        }
        if (evt == "选中状态被改变") {
            QObject::connect(b, &QAbstractButton::toggled, func);
            return;
        }
    }
    if (evt == "内容被改变") {
        if (auto e = qobject_cast<QLineEdit *>(obj)) {
            QObject::connect(e, &QLineEdit::textChanged, func);
            return;
        }
        if (auto e = qobject_cast<QPlainTextEdit *>(obj)) {
            QObject::connect(e, &QPlainTextEdit::textChanged, func);
            return;
        }
        if (auto e = qobject_cast<QComboBox *>(obj)) {
            QObject::connect(e, &QComboBox::editTextChanged, func);
            return;
        }
    }
    if (evt == "位置被改变") {
        if (auto x = qobject_cast<QAbstractSlider *>(obj)) {
            QObject::connect(x, &QAbstractSlider::valueChanged, func);
            return;
        }
    }
    if (evt == "子夹被改变") {
        if (auto x = qobject_cast<QTabWidget *>(obj)) {
            QObject::connect(x, &QTabWidget::currentChanged, func);
            return;
        }
    }
    static const QStringList events =
        QString(
            "鼠标左键被按下 鼠标左键被放开 被双击 鼠标右键被按下 鼠标右键被放开 鼠标位置被移动 获得焦点 失去焦点 按下某键 放开某键 字符输入 滚轮被滚动 被显示 被隐藏 位置被改变 尺寸被改变 被激活 被取消激活 首次激活 空闲 可否被关闭 窗口可否被关闭 将被销毁 绘画 被单击")
            .split(' ');
    if (auto w = qobject_cast<QWidget *>(obj); w && events.contains(evt)) {
        auto &filter = ui.events[obj];
        if (!filter)
            filter = new Events(w);
        filter->bind(evt, handler);
        return;
    }
    error("无法绑定事件 " + name + "." + evt);
}
const char *e_event_source() {
    return ui.dispatch.current();
}
i32 e_same_native(const NativeObject *a, const NativeObject *b) {
    return a == b || (a && b && a->same(b));
}
i32 e_same_widget(const char *a, const char *b) {
    return a == b || (a && b && std::strcmp(a, b) == 0);
}
i32 e_transfer(const char *source, const char *destination) {
    if (!source)
        return 0;
    const auto key = QString::fromUtf8(source);
    const auto window = key.section('.', 0, 0);
    if (ui.designs.contains(key)) {
        ui.dispatch.reset(key);
        for (auto &name : ui.order.value(window))
            if (ui.items.contains(name))
                ui.dispatch.attach(name, bindEvent);
        return 1;
    }
    auto first = ui.controls.constFind(key);
    if (first == ui.controls.cend())
        return 0;
    const auto target = QString::fromUtf8(destination);
    if (destination) {
        auto second = ui.controls.constFind(target);
        if (second == ui.controls.cend() || window != target.section('.', 0, 0) ||
            first->attrs["类型"] != second->attrs["类型"])
            return 0;
    }
    if (!ui.dispatch.redirect(key, target))
        return 0;
    if (ui.forms.contains(window)) {
        // A previous transfer may point at the newly changed destination.
        // Only connect events missing from the original binding.
        for (auto &name : ui.order.value(window))
            if (ui.items.contains(name))
                ui.dispatch.attach(name, bindEvent);
    }
    return 1;
}
i32 e_copy_widget(const char *source, const char **out, const char *kind) {
    if (!source || !out)
        return 0;
    const auto key = QString::fromUtf8(source);
    auto design = ui.controls.value(key);
    auto type = design.attrs["类型"].toString();
    if (type.isEmpty() || type != QString::fromUtf8(kind) || type == "菜单" || type == "选择夹" ||
        type == "高级选择夹")
        return 0;
    auto window = key.section('.', 0, 0);
    bool loaded = ui.forms.contains(window);
    if (loaded && !ui.items.contains(key))
        return 0;
    if (ui.controls.size() >= 65536)
        return 0;
    QString name = window + ".#" + QString::number(++ui.copies);
    design.temporary = loaded;
    // Copies have distinct identities but report their source component's name.
    ui.declared[window].append(name);
    ui.controls.insert(name, design);
    ui.order[window].append(name);
    ui.dispatch.redirect(name, key);
    if (loaded) {
        constructControl(name);
        if (auto view = qobject_cast<QWidget *>(ui.items.value(name)))
            if (auto origin = qobject_cast<QWidget *>(ui.items.value(key)))
                view->stackUnder(origin);
        ui.dispatch.attach(name, bindEvent);
    }
    *out = ui.dispatch.identity(name);
    return 1;
}
i32 e_control_handle(const char *target) {
    return controlHandle(ui.get(QString::fromUtf8(target)));
}
Object *e_widget_identity(const char *target, i32 kind) {
    auto path = QString::fromUtf8(target);
    if (ui.designs.contains(path))
        return text(kind ? QStringLiteral("窗口") : QString{});
    const auto &attrs = ui.controls.value(path).attrs;
    return text(attrs[kind ? "类型" : "名称"].toString());
}
i32 e_widget_search(const char *target, Object *prefix, Object *kind, i32 low, i32 high) {
    const auto parent = QString::fromUtf8(target);
    if (!ui.items.contains(parent))
        return 0;
    const auto window = parent.section('.', 0, 0), name = str(prefix), type = str(kind);
    QSet<QString> descendants{parent};
    if (parent != window) {
        for (const auto &path : ui.order.value(window))
            if (descendants.contains(ui.controls.value(path).parent))
                descendants.insert(path);
    }
    QStringList result;
    for (const auto &path : ui.declared.value(window)) {
        if (path == parent || (parent != window && !descendants.contains(path)))
            continue;
        auto object = ui.items.value(path);
        if (!object)
            continue;
        auto attrs = ui.controls.value(path).attrs;
        if (!name.isEmpty() && !attrs["名称"].toString().startsWith(name))
            continue;
        if (!type.isEmpty() && attrs["类型"].toString() != type)
            continue;
        auto tag = object->property("tag").toString().toInt();
        if (tag >= low && tag <= high)
            result << path;
    }
    if (result.isEmpty())
        return 0;
    do {
        ui.nextSearch = ui.nextSearch == std::numeric_limits<i32>::max() ? 1 : ui.nextSearch + 1;
    } while (ui.searches.contains(ui.nextSearch));
    ui.searches.insert(ui.nextSearch, result);
    return ui.nextSearch;
}
i32 e_widget_matches(i32 handle) {
    return ui.searches.value(handle).size();
}
const char *e_widget_match(i32 handle, i32 index) {
    const auto path = ui.searches.value(handle).value(index);
    return path.isEmpty() || !ui.items.contains(path) ? nullptr : ui.dispatch.identity(path);
}
void e_widget_clear(i32 handle) {
    ui.searches.remove(handle);
}
const char *e_find_widget(const char *target, i32 tag) {
    auto window = QString::fromUtf8(target).section('.', 0, 0);
    for (auto &name : ui.order.value(window)) {
        auto obj = ui.items.value(name);
        if (!obj)
            continue;
        bool ok = false;
        auto current = obj->property("tag").toString().toInt(&ok);
        if (ok && current == tag)
            return ui.dispatch.identity(name);
    }
    error("取标记组件找不到标记 " + QString::number(tag));
}
Object *e_window_snapshot(i32 handle, i32 width, i32 height) {
    // Render only a live program widget, never a native handle or the desktop.
    auto w = handle ? projectWidget(handle) : ui.activeForm();
    static bool rendering = false;
    if (!w || rendering || !w->isVisible() || w->size().isEmpty() || w->width() > 32768 ||
        w->height() > 32768 || qint64(w->width()) * w->height() > 32000000)
        return new Text({});
    QScopedValueRollback<bool> guard(rendering, true);
    QImage surface(w->size(), QImage::Format_RGB32);
    if (surface.isNull())
        return new Text({});
    surface.fill(Qt::white);
    w->render(&surface);
    return new Text(sizedBitmap(surface, width, height));
}
Object *e_open_files(Object *title, Object *filter, i32 selected, Object *directory, i32 keep, i32 handle) {
    if (!ui.app || ui.app->thread() != QThread::currentThread())
        return stringArray({});
    auto parent = handle ? projectWidget(handle) : ui.activeForm();
    if (handle && !parent)
        return stringArray({});
    return stringArray(
        chooseFiles(parent, str(title), str(filter), selected, str(directory), keep, ui.options));
}
i32 e_dialog(const char *target) {
    return openDialog(ui.get(QString::fromUtf8(target)), ui.options);
}
i32 e_created(const char *name) {
    return name && ui.items.contains(QString::fromUtf8(name));
}
i32 e_load_window(const char *target, const char *owner, i32 modal) {
    if (!target)
        return 0;
    auto name = QString::fromUtf8(target);
    auto parent = QString::fromUtf8(owner ? owner : "");
    if (!ui.designs.contains(name) || ui.forms.contains(name) ||
        (!parent.isEmpty() && !ui.forms.contains(parent)))
        return 0;
    constructWindow(name);
    if (name == ui.start)
        ui.started = true;
    auto window = ui.forms.value(name);
    ui.dispatch.attach(name, bindEvent);
    for (auto &key : ui.order.value(name))
        ui.dispatch.attach(key, bindEvent);
    if (!parent.isEmpty()) {
        auto p = ui.forms.value(parent);
        ui.parentNames[name] = parent;
        window->winId();
        p->winId();
        window->windowHandle()->setTransientParent(p->windowHandle());
    }
    bool show = ui.designs[name]["可视"].toBool(true);
    if (modal && show)
        window->setWindowModality(Qt::ApplicationModal);
    if (show)
        window->show();
    ui.dispatch.invoke(name, "创建完毕", nullptr);
    if (show && modal && ui.forms.value(name) == window && !ui.options.contains("--ecc-test")) {
        QEventLoop loop;
        ui.loops[name] = &loop;
        loop.exec();
        if (ui.loops.value(name) == &loop)
            ui.loops.remove(name);
    }
    return 1;
}
void e_tray_icon(const char *target, Object *icon, i32 file, i32 handle, Object *hint) {
    const auto name = QString::fromUtf8(target);
    auto owner = dynamic_cast<Window *>(ui.get(name));
    if (!owner)
        error("置托盘图标需要窗口");
    auto tray = owner->findChild<QSystemTrayIcon *>("_ecc_tray", Qt::FindDirectChildrenOnly);
    if (!icon && !handle) {
        if (tray) {
            tray->hide();
            delete tray;
        }
        return;
    }
    if (ui.options.contains("--ecc-test") || !QSystemTrayIcon::isSystemTrayAvailable())
        return;
    auto data = QByteArray{};
    if (file) {
        QFile f(str(icon).replace('\\', '/'));
        if (!f.open(QIODevice::ReadOnly) || f.size() > 128 * 1024 * 1024)
            return;
        data = f.readAll();
    } else if (icon)
        data = bytes(icon);
    const auto image = handle ? loadedImage(handle) : controlImage(data);
    if (image.isNull())
        return;
    if (!tray) {
        tray = new QSystemTrayIcon(owner);
        tray->setObjectName("_ecc_tray");
        QObject::connect(tray, &QSystemTrayIcon::activated, owner,
                         [name](QSystemTrayIcon::ActivationReason reason) {
                             int code = reason == QSystemTrayIcon::Trigger       ? 1
                                        : reason == QSystemTrayIcon::DoubleClick ? 2
                                        : reason == QSystemTrayIcon::Context     ? 3
                                                                                 : 0;
                             if (!code)
                                 return;
                             QVariantList args{code};
                             ui.dispatch.invoke(name, "托盘事件", &args);
                         });
    }
    tray->setIcon(QIcon(QPixmap::fromImage(image)));
    tray->setToolTip(str(hint));
    tray->show();
}
void e_popup(const char *target, const char *menuName, i32 x, i32 y) {
    auto name = QString::fromUtf8(target);
    auto value = QString::fromUtf8(menuName);
    auto menu = qobject_cast<QAction *>(ui.get(value));
    if (!menu || !menu->menu() || value.section('.', 0, 0) != name.section('.', 0, 0))
        error("弹出菜单需要同一窗口中有子菜单的菜单项");
    auto point = QCursor::pos();
    if (x != INT_MIN)
        point.setX(x);
    if (y != INT_MIN)
        point.setY(y);
    if (!ui.options.contains("--ecc-test"))
        menu->menu()->exec(point);
}
i32 e_ui_run() {
    struct Cleanup {
        ~Cleanup() { ui.finish(); }
    } cleanup;
    if (ui.start.isEmpty())
        return 0;
    if (!ui.started)
        e_load_window(ui.start.toUtf8().constData(), nullptr, 0);
    if (ui.options.contains("--ecc-test")) {
        for (auto &arg : ui.options) {
            auto target = arg.section('=', 1, 1);
            if (!ui.designs.contains(target.section(',', 0, 0).section('.', 0, 0)))
                target = ui.start + "." + target;
            if (arg.startsWith("--exists=")) {
                std::puts(ui.items.contains(target) ? "真" : "假");
                continue;
            }
            if (arg.startsWith("--menu=")) {
                auto menu = qobject_cast<QAction *>(ui.get(target));
                if (!menu)
                    error("不是菜单项 " + target);
                if (menu->isEnabled())
                    menu->trigger();
            } else if (arg.startsWith("--click=")) {
                auto b = qobject_cast<QAbstractButton *>(ui.get(target));
                if (!b)
                    error("无法单击 " + target);
                b->click();
            } else if (arg.startsWith("--tool=")) {
                auto toolbar = qobject_cast<QToolBar *>(ui.get(target.section(',', 0, 0)));
                auto action =
                    toolbar ? toolbar->actions().value(target.section(',', 1, 1).toInt()) : nullptr;
                if (!action)
                    error("工具条按钮索引超出范围");
                if (action->isEnabled() && action->isVisible())
                    action->trigger();
            } else if (arg.startsWith("--mouse=")) {
                auto w = qobject_cast<QWidget *>(ui.get(target.section(',', 0, 0)));
                if (!w)
                    error("非窗口组件不能接收鼠标事件");
                QPointF pos(target.section(',', 1, 1).toInt(), target.section(',', 2, 2).toInt());
                QMouseEvent down(QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton,
                                 Qt::NoModifier);
                QMouseEvent up(QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton,
                               Qt::NoModifier);
                QCoreApplication::sendEvent(w, &down);
                QCoreApplication::sendEvent(w, &up);
            } else if (arg.startsWith("--pixel=")) {
                auto obj = ui.get(target.section(',', 0, 0));
                auto canvas = dynamic_cast<Canvas *>(obj);
                auto pixels = canvas ? canvas->image() : animationPixels(obj);
                if (pixels.isNull())
                    if (auto widget = qobject_cast<QWidget *>(obj))
                        pixels = widget->grab().toImage();
                QPoint point(target.section(',', 1, 1).toInt(), target.section(',', 2, 2).toInt());
                if (!pixels.rect().contains(point))
                    error("画板坐标无效");
                std::printf("%d\n", colorValue(pixels.pixelColor(point)));
            } else if (arg.startsWith("--mask=")) {
                auto obj = qobject_cast<QWidget *>(ui.get(target.section(',', 0, 0)));
                QPoint p(target.section(',', 1, 1).toInt(), target.section(',', 2, 2).toInt());
                if (!obj)
                    error("需要可视组件");
                auto mask = obj->window()->mask();
                std::puts((mask.isEmpty() ? obj->window()->rect().contains(p) : mask.contains(p)) ? "真"
                                                                                                  : "假");
            } else if (arg.startsWith("--tick=")) {
                advanceAnimation(ui.get(target.section(',', 0, 0)), target.section(',', 1, 1).toInt());
            } else if (arg.startsWith("--item=")) {
                auto object = ui.get(target.section(',', 0, 0));
                auto view = qobject_cast<QAbstractItemView *>(object);
                auto combo = qobject_cast<QComboBox *>(object);
                auto model = combo ? combo->model() : view ? view->model() : nullptr;
                if (!model)
                    error("读取表项需要列表或组合框");
                bool ok = false;
                auto row = target.section(',', 1, 1).toInt(&ok);
                if (!ok)
                    error("请指定表项索引");
                auto col = target.count(',') >= 2 ? target.section(',', 2, 2).toInt(&ok) : 0;
                auto index = model->index(row, col);
                if (!ok || !index.isValid())
                    error("表项或列索引越界");
                std::puts(index.data().toString().toUtf8().constData());
            } else if (arg.startsWith("--read=")) {
                auto s = ui.read(target.section('.', 0, -2), target.section('.', -1));
                std::puts(s.toUtf8().constData());
            } else if (arg.startsWith("--set=")) {
                ui.write(target.section('.', 0, -2), target.section('.', -1), arg.section('=', 2));
            }
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        }
        return 0;
    }
    return ui.forms.isEmpty() ? 0 : ui.app->exec();
}
} // extern "C"
int e::rt::projectControlHandle(QObject *object) {
    return object && !ui.items.key(object).isEmpty() ? controlHandle(object) : 0;
}
QWidget *e::rt::projectWidget(int handle) {
    if (!ui.app || ui.app->thread() != QThread::currentThread() || handle <= 0)
        return nullptr;
    auto w = qobject_cast<QWidget *>(controlFromHandle(handle));
    return w && projectControlHandle(w) == handle ? w : nullptr;
}
int e::rt::controlFeedback(int handle, int first, int second) {
    auto object = controlFromHandle(handle);
    if (!object)
        return 0;
    auto name = ui.items.key(object);
    if (name.isEmpty())
        return 0;
    return e_feedback(name.toUtf8().constData(), first, second, 1);
}
namespace e::rt::desktop {
void Interface::changeMode(const QString &name, QWidget *old, bool multiline) {
    auto w = changeEditMode(old, multiline);
    if (old == w)
        return;
    bool visible = !old->isHidden(), focused = old->hasFocus();
    items[name] = w;
    events.remove(old);
    dispatch.forget(name, false);
    dispatch.attach(name, bindEvent);
    old->blockSignals(true);
    old->hide();
    old->deleteLater();
    w->setVisible(visible);
    if (focused)
        w->setFocus();
}
} // namespace e::rt::desktop
