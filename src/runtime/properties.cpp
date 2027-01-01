#include "runtime/interface.hpp"
#include "libs/datecontrols.hpp"
#include "libs/extra.hpp"
#include "libs/extensions.hpp"
#include "libs/editbox.hpp"
#include "libs/range.hpp"
#include "libs/lists.hpp"
#include "libs/items.hpp"
#include "libs/filecontrols.hpp"
#include "libs/animation.hpp"
#include "libs/canvas.hpp"
#include "libs/printer.hpp"
#include "libs/picture.hpp"

using namespace e::rt;

namespace e::rt::desktop {
QString Interface::read(const QString &name, const QString &key) {
    auto obj = get(name);
    if (auto menu = qobject_cast<QAction *>(obj)) {
        if (key == "标题")
            return menu->text();
        if (key == "选中")
            return menu->isChecked() ? "真" : "假";
        if (key == "禁止")
            return menu->isEnabled() ? "假" : "真";
        if (key == "可视")
            return menu->isVisible() ? "真" : "假";
        error("菜单属性不可读 " + key);
    }
    if (auto animation = readAnimation(obj, key))
        return *animation;
    if (auto file = readFileControl(obj, key))
        return *file;
    if (auto date = readDateControl(obj, key))
        return *date;
    if (auto api = extension(obj))
        if (auto value = api->read(obj, key))
            return *value;
    if (auto extra = readExtraControl(obj, key))
        return *extra;
    if (auto items = readItems(obj, key))
        return *items;
    if (auto value = pictureProperty(obj, key))
        return *value;
    if (auto list = readList(obj, key))
        return *list;
    if (auto c = dynamic_cast<ColorButton *>(obj); c && key == "颜色")
        return QString::number(c->value);
    if (auto c = dynamic_cast<Printer *>(obj))
        if (auto value = c->read(key))
            return *value;
    if (auto c = dynamic_cast<Canvas *>(obj))
        if (auto value = c->read(key))
            return *value;
    if (auto tabs = qobject_cast<QTabWidget *>(obj); tabs && key == "现行子夹")
        return QString::number(tabs->currentIndex());
    if (auto t = qobject_cast<QTimer *>(obj)) {
        if (key == "标记")
            return t->property("tag").toString();
        if (key == "时钟周期")
            return QString::number(t->isActive() ? t->interval() : 0);
        error("时钟不支持属性 " + key);
    }
    auto w = qobject_cast<QWidget *>(obj);
    if (key == "左边")
        return QString::number(w->x());
    if (key == "顶边")
        return QString::number(w->y());
    if (key == "宽度")
        return QString::number(w->width());
    if (key == "高度")
        return QString::number(w->height());
    if (key == "可视")
        return w->isHidden() ? "假" : "真";
    if (key == "禁止")
        return w->isEnabled() ? "假" : "真";
    if (key == "标记")
        return w->property("tag").toString();
    if (key == "选中" && qobject_cast<QAbstractButton *>(w))
        return qobject_cast<QAbstractButton *>(w)->isChecked() ? "真" : "假";
    if (auto x = dynamic_cast<range::Properties *>(w))
        if (auto value = x->read(key))
            return *value;
    if (key == "标题" || key == "内容") {
        if (w->isWindow())
            return w->windowTitle();
        if (auto x = qobject_cast<QLabel *>(w))
            return x->text();
        if (auto x = qobject_cast<QAbstractButton *>(w))
            return x->text();
        if (auto x = qobject_cast<QPlainTextEdit *>(w))
            return x->toPlainText();
        if (auto x = qobject_cast<QLineEdit *>(w))
            return x->text();
        if (auto x = qobject_cast<QComboBox *>(w))
            return x->currentText();
        if (auto x = qobject_cast<QGroupBox *>(w))
            return x->title();
    }
    error("组件属性不可读 " + name + "." + key);
}
void Interface::write(const QString &name, const QString &key, const QString &s) {
    auto obj = get(name);
    if (auto menu = qobject_cast<QAction *>(obj)) {
        bool yes = s == "真" || s.toInt() != 0;
        if (key == "标题")
            menu->setText(s);
        else if (key == "选中")
            checkMenu(menu, yes);
        else if (key == "禁止")
            menu->setDisabled(yes);
        else if (key == "可视")
            menu->setVisible(yes);
        else
            error("菜单属性不可写 " + key);
        if (auto owner = dynamic_cast<Window *>(menu->parent()))
            owner->layoutBody();
        return;
    }
    if (writeAnimation(obj, key, s))
        return;
    if (writeFileControl(obj, key, s))
        return;
    if (writeDateControl(obj, key, s))
        return;
    if (key == "是否允许多行" && controls.value(name).attrs["类型"] == "编辑框")
        return changeMode(name, qobject_cast<QWidget *>(obj), s == "真" || s.toInt() != 0);
    if (auto api = extension(obj); api && api->write(obj, key, s))
        return;
    if (writeExtraControl(obj, key, s))
        return;
    if (writeItems(obj, key, s))
        return;
    if (setPictureProperty(obj, key, s))
        return;
    if (writeList(obj, key, s))
        return;
    if (auto c = dynamic_cast<ColorButton *>(obj); c && key == "颜色")
        return c->set(s.toInt());
    if (auto c = dynamic_cast<Printer *>(obj); c && c->write(key, s))
        return;
    if (auto c = dynamic_cast<Canvas *>(obj); c && c->write(key, s))
        return;
    if (auto tabs = qobject_cast<QTabWidget *>(obj); tabs && key == "现行子夹")
        return tabs->setCurrentIndex(s.toInt());
    if (auto t = qobject_cast<QTimer *>(obj)) {
        if (key == "标记") {
            t->setProperty("tag", s);
            return;
        }
        if (key == "时钟周期") {
            if (s.toInt() > 0)
                t->start(s.toInt());
            else
                t->stop();
            return;
        }
        error("时钟不支持属性 " + key);
    }
    auto w = qobject_cast<QWidget *>(obj);
    bool yes = s == "真" || s.toInt() != 0;
    if (key == "左边")
        return w->move(s.toInt(), w->y());
    if (key == "顶边")
        return w->move(w->x(), s.toInt());
    if (key == "宽度")
        return w->resize(s.toInt(), w->height());
    if (key == "高度")
        return w->resize(w->width(), s.toInt());
    if (key == "可视")
        return w->setVisible(yes);
    if (key == "禁止")
        return w->setDisabled(yes);
    if (key == "标记") {
        w->setProperty("tag", s);
        return;
    }
    if (key == "选中")
        if (auto x = qobject_cast<QAbstractButton *>(w))
            return x->setChecked(yes);
    if (auto x = dynamic_cast<range::Properties *>(w); x && x->write(key, s))
        return;
    if (key == "标题" || key == "内容") {
        if (w->isWindow())
            return w->setWindowTitle(s);
        if (auto x = qobject_cast<QLabel *>(w))
            return x->setText(s);
        if (auto x = qobject_cast<QAbstractButton *>(w))
            return x->setText(s);
        if (auto x = qobject_cast<QPlainTextEdit *>(w))
            return x->setPlainText(s);
        if (auto x = qobject_cast<QLineEdit *>(w))
            return x->setText(s);
        if (auto x = qobject_cast<QComboBox *>(w))
            return x->setEditText(s);
        if (auto x = qobject_cast<QGroupBox *>(w))
            return x->setTitle(s);
    }
    error("组件属性不可写 " + name + "." + key);
}
} // namespace e::rt::desktop
