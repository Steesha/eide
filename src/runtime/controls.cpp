#include "runtime/interface.hpp"
#include "runtime/internal.hpp"
#include "libs/variant.hpp"
#include "libs/datecontrols.hpp"
#include "libs/extra.hpp"
#include "libs/extensions.hpp"
#include "libs/editbox.hpp"
#include "libs/lists.hpp"
#include "libs/items.hpp"
#include "libs/animation.hpp"
#include "libs/fonts.hpp"
#include "libs/canvas.hpp"
#include "libs/printer.hpp"
#include <cstring>

using namespace e::rt;
using namespace e::rt::desktop;

extern "C" {
Object *e_tab_text(const char *target, i32 index) {
    auto tabs = qobject_cast<QTabWidget *>(ui.get(QString::fromUtf8(target)));
    if (!tabs)
        error("取子夹名称需要选择夹");
    return text(tabs->tabText(index));
}
i32 e_widget(const char *target, i32 op, i32 x, i32 y, i32 width, i32 height, Object *title) {
    auto name = QString::fromUtf8(target);
    auto obj = ui.get(name);
    auto w = qobject_cast<QWidget *>(obj);
    if (op == 0) {
        if (auto shell = dynamic_cast<Window *>(w)) {
            if (x == INT_MIN || x == 0)
                QTimer::singleShot(0, shell, [shell] { shell->close(); });
            else
                shell->close();
        } else {
            if (w) {
                // Child widgets owned by a group or tab die with their parent.
                // Remove their addresses before Qt drains deferred deletions.
                for (auto &child : ui.order.value(name.section('.', 0, 0)))
                    if (auto view = qobject_cast<QWidget *>(ui.items.value(child));
                        view && w->isAncestorOf(view))
                        ui.forget(child);
            }
            ui.forget(name);
            if (w)
                w->hide();
            if (auto t = qobject_cast<QTimer *>(obj))
                t->stop();
            obj->deleteLater();
        }
        return 0;
    }
    if (!w)
        error("该命令需要可视组件 " + name);
    auto shell = dynamic_cast<Window *>(w);
    auto body = shell ? shell->client() : w;
    switch (op) {
        case 1:
            w->setFocus();
            break;
        case 2:
            return w->hasFocus();
        case 3:
            return body->contentsRect().width();
        case 4:
            return body->contentsRect().height();
        case 5:
            w->setUpdatesEnabled(false);
            break;
        case 6:
            w->setUpdatesEnabled(true);
            break;
        case 7:
            w->update();
            break;
        case 8:
            w->update(x, y, width, height);
            break;
        case 9:
            QCoreApplication::removePostedEvents(w, QEvent::UpdateRequest);
            break;
        case 10:
            w->repaint();
            break;
        case 11:
            if (x != INT_MIN || y != INT_MIN)
                w->move(x == INT_MIN ? w->x() : x, y == INT_MIN ? w->y() : y);
            if (width != INT_MIN || height != INT_MIN)
                w->resize(width == INT_MIN ? w->width() : qBound(0, width, 16384),
                          height == INT_MIN ? w->height() : qBound(0, height, 16384));
            break;
        case 12:
            if (x == 2)
                w->lower();
            else
                w->raise();
            break;
        case 13:
            w->show();
            w->raise();
            w->activateWindow();
            break;
        case 14:
        case 16: {
            auto tabs = qobject_cast<QTabWidget *>(w);
            if (!tabs)
                error("此命令需要选择夹");
            if (op == 14)
                return tabs->count();
            if (x < 0 || x >= tabs->count())
                return 0;
            tabs->setTabText(x, str(title));
            return 1;
        }
    }
    return 0;
}
i32 e_list(const char *name, i32 op, i32 index, Object *value, i32 number) {
    return listCommand(ui.get(QString::fromUtf8(name)), op, index, str(value), number).toInt();
}
Object *e_list_text(const char *name, i32 index) {
    return text(listCommand(ui.get(QString::fromUtf8(name)), 239, index, {}, 0).toString());
}
static Object *rowIndices(const QVariantList &rows) {
    auto array = new Array(false);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i)
        array->data[i].value = rows.at(i).toInt();
    return array;
}
Object *e_list_selection(const char *name) {
    return rowIndices(listCommand(ui.get(QString::fromUtf8(name)), 254, 0, {}, 0).toList());
}
static QVariant callItem(const char *target, i32 op, const char *tags, const i32 *numbers,
                         Object *const *refs) {
    QVariantList args;
    for (int i = 0; tags[i]; ++i) {
        switch (tags[i]) {
            case '_':
            case 'R':
            case '-':
                args << QVariant{};
                break;
            case 'i':
                args << numbers[i];
                break;
            case 't':
                args << typedValue(refs[i], numbers[i]);
                break;
            case 'o':
                if (!dynamic_cast<NativeObject *>(refs[i]))
                    error("组件方法需要支持库对象");
                Q_FALLTHROUGH();
            case 'r':
                args << QVariant::fromValue(static_cast<void *>(refs[i]));
                break;
            case 'B': {
                auto array = dynamic_cast<Array *>(refs[i]);
                if (!array || array->managed || array->dims.size() != 1)
                    error("组件方法需要一维字节型数组");
                QByteArray data(int(array->data.size()), Qt::Uninitialized);
                for (int n = 0; n < data.size(); ++n)
                    data[n] = char(array->data[size_t(n)].value);
                args << data;
                break;
            }
            case 'v':
                args << (refs[i] ? static_cast<ComponentValue *>(refs[i])->value : QVariant{});
                break;
            case 's':
                args << str(refs[i]);
                break;
            case 'f':
                args << encodeFont(refs[i]);
                break;
            case 'b':
                args << bytes(refs[i]);
                break;
            case 'w':
                args << QVariant::fromValue(
                    ui.get(QString::fromUtf8(reinterpret_cast<const char *>(refs[i]))));
                break;
            case 'W':
            case 'a': {
                auto a = dynamic_cast<Array *>(refs[i]);
                if (!a || a->dims.size() != 1)
                    error("组件方法需要一维数组");
                QVariantList values;
                values.reserve(int(a->data.size()));
                for (auto &item : a->data) {
                    if (tags[i] == 'W') {
                        auto path = loadValue<const char *>(&item);
                        values << QVariant::fromValue(path ? ui.get(QString::fromUtf8(path)) : nullptr);
                    } else if (a->managed)
                        values << str(item.object);
                    else
                        values << i32(item.value);
                }
                if (tags[i] == 'W')
                    args += values;
                else
                    args << QVariant(values);
                break;
            }
        }
    }
    auto obj = ui.get(QString::fromUtf8(target));
    if (auto api = extension(obj))
        if (auto result = api->command(obj, op, args)) {
            if (!std::strpbrk(tags, "R_"))
                return *result;
            // Output slots follow the success flag in declaration order, including
            // omitted optional variables. Failed calls leave all variables intact.
            const auto values = result->toList();
            if (values.isEmpty())
                error("组件方法未返回参考参数");
            if (!values.first().toBool())
                return false;
            int outputs = 0;
            for (int i = 0; tags[i]; ++i)
                if (tags[i] == 'R' || tags[i] == '_')
                    ++outputs;
            if (values.size() != outputs + 1)
                error("组件方法返回的参考参数数量不符");
            for (int i = 0, n = 0; tags[i]; ++i) {
                if (tags[i] == 'R' || tags[i] == '_')
                    ++n;
                if (tags[i] == 'R' && !writeValue(refs[i], numbers[i], values.at(n)))
                    error("组件方法返回的参考参数类型不符");
            }
            return true;
        }
    if (auto printer = dynamic_cast<Printer *>(obj))
        return printer->invoke(op, args);
    if (auto canvas = dynamic_cast<Canvas *>(obj))
        return canvas->invoke(op, args);
    if (auto result = animationCommand(obj, op, args))
        return *result;
    return itemCommand(obj, op, args);
}
i32 e_item_number(const char *target, i32 op, const char *tags, const i32 *numbers, Object *const *refs) {
    return callItem(target, op, tags, numbers, refs).toInt();
}
Object *e_item_object(const char *target, i32 op, const char *tags, const i32 *numbers,
                      Object *const *refs) {
    auto value = callItem(target, op, tags, numbers, refs);
    if (value.type() == QVariant::ByteArray)
        return new Text(value.toByteArray());
    return text(value.toString());
}
Object *e_item_indices(const char *target, i32 op, const char *tags, const i32 *numbers,
                       Object *const *refs) {
    return rowIndices(callItem(target, op, tags, numbers, refs).toList());
}
const char *e_event_menu(const QVariantList *arguments, i32 index) {
    auto path = arguments ? arguments->value(index).toString() : QString{};
    if (!qobject_cast<QAction *>(ui.items.value(path)))
        error("菜单事件缺少有效菜单项");
    return ui.dispatch.identity(path);
}
Object *e_item_menus(const char *target, i32 op, const char *tags, const i32 *numbers,
                     Object *const *refs) {
    const auto rows = callItem(target, op, tags, numbers, refs).toStringList();
    auto array = new Array(false);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i) {
        auto path = rows.at(i);
        if (!qobject_cast<QAction *>(ui.items.value(path)))
            error("无法识别子菜单 " + path);
        storeValue(&array->data[i], ui.dispatch.identity(path));
    }
    return array;
}
Object *e_item_strings(const char *target, i32 op, const char *tags, const i32 *numbers,
                       Object *const *refs) {
    const auto rows = callItem(target, op, tags, numbers, refs).toStringList();
    auto array = new Array(true);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i)
        array->data[i].object = text(rows.at(i));
    return array;
}
double e_item_real(const char *target, i32 op, const char *tags, const i32 *numbers, Object *const *refs) {
    return callItem(target, op, tags, numbers, refs).toDouble();
}
Object *e_item_reals(const char *target, i32 op, const char *tags, const i32 *numbers,
                     Object *const *refs) {
    const auto rows = callItem(target, op, tags, numbers, refs).toList();
    auto array = new Array(false);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i)
        storeValue(&array->data[i], rows.at(i).toDouble());
    return array;
}
Object *e_item_font(const char *target, i32 op, const char *tags, const i32 *numbers, Object *const *refs) {
    return decodeFont(callItem(target, op, tags, numbers, refs).toByteArray());
}
Object *e_item_native(const char *target, i32 op, const char *tags, const i32 *numbers,
                      Object *const *refs) {
    // The statically compiled factory transfers one owned reference.
    auto value = callItem(target, op, tags, numbers, refs);
    if (value.userType() != QMetaType::VoidStar || !value.value<void *>())
        error("组件方法未返回对象");
    return static_cast<Object *>(value.value<void *>());
}
Object *e_item_variant(const char *target, i32 op, const char *tags, const i32 *numbers,
                       Object *const *refs) {
    return new ComponentValue(callItem(target, op, tags, numbers, refs));
}
Object *e_status_cmd(const char *target, i32 op, i32 index, Object *value, i32 width, Object *tip, i32 icon,
                     i32 style) {
    return text(statusCommand(ui.get(QString::fromUtf8(target)), op, index, str(value), width, str(tip),
                              icon, style));
}
i32 e_calendar_cmd(const char *target, i32 command, i32 year, i32 month, i32 day, i32 extra) {
    return changeDate(ui.get(QString::fromUtf8(target)), command, year, month, day, extra);
}
void e_command(const char *target, const char *cmd, Object *arg) {
    auto obj = ui.get(QString::fromUtf8(target));
    auto name = QString::fromUtf8(cmd);
    if (name == "销毁" || name == "关闭") {
        if (auto w = qobject_cast<QWidget *>(obj))
            return void(w->close());
    }
    if (name == "获取焦点")
        if (auto w = qobject_cast<QWidget *>(obj))
            return w->setFocus();
    if (name == "刷新显示")
        if (auto w = qobject_cast<QWidget *>(obj))
            return w->repaint();
    if (name == "调整层次")
        if (auto w = qobject_cast<QWidget *>(obj))
            return str(arg).toInt() == 2 ? w->lower() : w->raise();
    if (name == "加入文本" && appendEditBox(obj, str(arg)))
        return;
    if (auto edit = qobject_cast<QPlainTextEdit *>(obj)) {
        if (name == "滚动写行" || name == "写文本行")
            return edit->appendPlainText(str(arg));
        if (name == "清除")
            return edit->clear();
        if (name == "加入文本" || name == "写出" || name == "滚动写出")
            return edit->insertPlainText(str(arg));
    }
    if (auto edit = qobject_cast<QLineEdit *>(obj)) {
        if (name == "加入文本")
            return edit->setText(edit->text() + str(arg));
        if (name == "清除")
            return edit->clear();
    }
    if (auto x = qobject_cast<QComboBox *>(obj)) {
        if (name == "加入项目")
            return x->addItem(str(arg));
        if (name == "清空")
            return x->clear();
    }
    if (auto x = qobject_cast<QListWidget *>(obj)) {
        if (name == "加入项目")
            return x->addItem(str(arg));
        if (name == "清空")
            return x->clear();
    }
    error("未实现的组件方法 " + name);
}
Object *e_input(Object *hint, Object *title, Object *initial, i32 mode) {
    if (!ui.app)
        return nullptr;
    if (ui.options.contains("--ecc-test")) {
        for (const auto &s : ui.options)
            if (s.startsWith("--input="))
                return text(s.mid(8));
        return nullptr;
    }
    QInputDialog d(ui.forms.value(ui.start));
    d.setWindowTitle(str(title));
    d.setLabelText(str(hint));
    d.setOkButtonText("确认输入");
    d.setCancelButtonText("取消");
    if (mode == 2) {
        d.setIntRange(INT_MIN, INT_MAX);
        d.setIntValue(str(initial).toInt());
    } else if (mode == 3) {
        d.setDoubleRange(-1.e30, 1.e30);
        d.setDoubleDecimals(8);
        d.setDoubleValue(str(initial).toDouble());
    } else {
        d.setTextValue(str(initial));
        if (mode == 4)
            d.setTextEchoMode(QLineEdit::Password);
    }
    if (!d.exec())
        return nullptr;
    if (mode == 2)
        return text(QString::number(d.intValue()));
    if (mode == 3)
        return text(QString::number(d.doubleValue(), 'g', 15));
    return text(d.textValue());
}
i32 e_message(Object *message, i32 buttons, Object *title) {
    if (!ui.app || ui.options.contains("--ecc-test")) {
        e_print(message, 1);
        return 1;
    }
    auto buttonsMask = (buttons & 15) == 1   ? QMessageBox::Ok | QMessageBox::Cancel
                       : (buttons & 15) == 4 ? QMessageBox::Yes | QMessageBox::No
                                             : QMessageBox::Ok;
    auto result = QMessageBox::information(ui.forms.value(ui.start), str(title), str(message), buttonsMask);
    return result == QMessageBox::Ok       ? 1
           : result == QMessageBox::Cancel ? 2
           : result == QMessageBox::Yes    ? 6
                                           : 7;
}
} // extern "C"
