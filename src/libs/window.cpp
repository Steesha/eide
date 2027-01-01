#include "window.hpp"
#include "../rt.hpp"

namespace e::rt {
namespace {
QKeySequence shortcut(int n) {
    if (n >= 1 && n <= 26)
        return QKeySequence(Qt::CTRL + Qt::Key_A + n - 1);
    if (n >= 27 && n <= 74) {
        static const int modifiers[] = {0, Qt::CTRL, Qt::SHIFT, Qt::CTRL | Qt::SHIFT};
        return QKeySequence(modifiers[(n - 27) / 12] + Qt::Key_F1 + (n - 27) % 12);
    }
    return {};
}
} // namespace
void checkMenu(QAction *action, bool value) {
    action->setProperty("marked", value);
    action->setCheckable(value);
    action->setChecked(value);
}
Window::Window(const QJsonObject &f) : body(new QWidget(this)) {
    setObjectName(f["名称"].toString());
    setWindowTitle(f["标题"].toString());
    setProperty("tag", f["标记"].toString());
    setProperty("escape", f["Esc键关闭"].toBool());
    setProperty("enter", f["回车下移焦点"].toBool());
    if (f["总在最前"].toBool())
        setWindowFlag(Qt::WindowStaysOnTopHint);
    if (f["边框"].toInt(2) == 0)
        setWindowFlag(Qt::FramelessWindowHint);
    if (!f["控制按钮"].toBool(true))
        setWindowFlag(Qt::CustomizeWindowHint);
    if (!f["最大化按钮"].toBool(true))
        setWindowFlag(Qt::WindowMaximizeButtonHint, false);
    if (!f["最小化按钮"].toBool(true))
        setWindowFlag(Qt::WindowMinimizeButtonHint, false);
    if (f["底色"].toInt(-1) >= 0) {
        int c = f["底色"].toInt();
        auto pal = palette();
        pal.setColor(QPalette::Window, QColor(c & 255, (c >> 8) & 255, (c >> 16) & 255));
        setPalette(pal);
    }
    resize(qBound(1, f["宽度"].toInt(640), 16384), qBound(1, f["高度"].toInt(480) - 26, 16384));
    if (f.contains("左边") && f.contains("顶边") && f["位置"].toInt(1) == 0)
        move(f["左边"].toInt(), f["顶边"].toInt());
    setEnabled(!f["禁止"].toBool());
    layoutBody();
}
void Window::layoutBody() {
    int h = 0;
    if (bar) {
        for (auto action : bar->actions())
            if (action->isVisible()) {
                h = bar->sizeHint().height();
                break;
            }
        bar->setGeometry(0, 0, width(), h);
        bar->setVisible(h > 0);
    }
    body->setGeometry(0, h, width(), qMax(0, height() - h));
}
void Window::resizeEvent(QResizeEvent *) {
    layoutBody();
}
void Window::closeEvent(QCloseEvent *event) {
    event->accept();
    if (closing)
        return;
    closing = true;
    if (retired)
        retired();
}
void Window::keyPressEvent(QKeyEvent *e) {
    if (e->key() == Qt::Key_Escape && property("escape").toBool()) {
        close();
        return;
    }
    if ((e->key() == Qt::Key_Enter || e->key() == Qt::Key_Return) && property("enter").toBool()) {
        focusNextChild();
        return;
    }
    QWidget::keyPressEvent(e);
}
QMap<QString, QObject *> Window::menus(const QJsonArray &controls) {
    QMap<QString, QObject *> result;
    QVector<QJsonObject> list;
    for (auto value : controls)
        if (value.toObject()["类型"] == "菜单")
            list.append(value.toObject());
    if (list.isEmpty())
        return result;
    bar = new QMenuBar(this);
    bar->setNativeMenuBar(false);
    QVector<QMenu *> parents;
    for (int i = 0; i < list.size(); ++i) {
        auto c = list.at(i);
        int depth = c["层次"].toInt();
        if (depth < 0 || depth > parents.size() || depth > 256)
            error("菜单层次无效 " + c["名称"].toString());
        parents.resize(depth);
        auto caption = c["标题"].toString();
        auto action = new QAction(caption, this);
        action->setObjectName(c["名称"].toString());
        action->setProperty("_ecc_path", objectName() + "." + action->objectName());
        action->setProperty("_ecc_id", c["编号"].toInt(i + 1));
        if (caption == "-")
            action->setSeparator(true);
        if (i + 1 < list.size() && list.at(i + 1)["层次"].toInt() > depth) {
            auto submenu = new QMenu(caption, this);
            action->setMenu(submenu);
            parents.append(submenu);
        }
        if (depth == 0)
            bar->addAction(action);
        else
            parents.at(depth - 1)->addAction(action);
        action->setShortcut(shortcut(c["快捷键"].toInt()));
        action->setVisible(c["可视"].toBool(true));
        action->setEnabled(!c["禁止"].toBool());
        checkMenu(action, c["选中"].toBool());
        connect(action, &QAction::triggered, this,
                [action] { checkMenu(action, action->property("marked").toBool()); });
        result[objectName() + "." + action->objectName()] = action;
    }
    layoutBody();
    return result;
}
} // namespace e::rt
