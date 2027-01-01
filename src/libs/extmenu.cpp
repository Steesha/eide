#include "extmenu.hpp"
#include "drawing.hpp"
#include "images.hpp"
#include "window.hpp"
#include <QtEndian>
#include "menu_design.hpp"

namespace e::rt {
namespace {
using menu::colors;
using menu::integer;
struct Band final : QWidget {
    QImage image;
    bool stretch = false;
    explicit Band(QMenu *menu) : QWidget(menu) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        menu->installEventFilter(this);
    }
    bool eventFilter(QObject *o, QEvent *e) override {
        if (o == parent() && (e->type() == QEvent::Resize || e->type() == QEvent::Show))
            position();
        return false;
    }
    void position() {
        setGeometry(1, 1, qMin(image.width(), 512), qMax(1, parentWidget()->height() - 2));
        setVisible(!image.isNull());
        raise();
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        if (stretch)
            p.drawImage(rect(), image);
        else
            p.drawImage(QPoint(0, height() - image.height()), image);
    }
};
struct MenuStyle final : QWidget, menu::Design {
    QPointer<QMenuBar> bar;
    QList<QPointer<QAction>> entries;
    QHash<QMenu *, Band *> bands;
    QMap<QString, EventHandler> callbacks;
    QPixmap backdrop;
    bool eventFilter(QObject *target, QEvent *event) override {
        if (target == bar && event->type() == QEvent::Paint && !backdrop.isNull()) {
            QPainter painter(bar);
            painter.drawTiledPixmap(bar->rect(), backdrop);
        }
        return false;
    }
    void fire(const QString &event, QVariantList args = {}) {
        auto callback = callbacks.value(event);
        if (callback && isEnabled())
            callback(&args);
    }
    void observe(const QList<QAction *> &actions) {
        for (auto a : actions) {
            if (!a->property("_ecc_path").isValid())
                continue;
            entries.append(a);
            connect(a, &QAction::hovered, this, [this, a] {
                if (!a->isSeparator())
                    fire("被点燃", {a->property("_ecc_path")});
            });
            if (auto menu = a->menu()) {
                connect(menu, &QMenu::aboutToHide, this, [this] { fire("被关闭"); });
                observe(menu->actions());
            }
        }
    }
    MenuStyle(QWidget *parent, const QJsonObject &settings) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        restore(QByteArray::fromBase64(settings["原属性"].toString().toLatin1()));
        if (settings.contains("配色方案"))
            select(settings["配色方案"].toInt());
        for (int i = 0; i < colors.size(); ++i)
            if (settings.contains(colors[i]))
                value[i] = settings[colors[i]].toInt();
        if (settings.contains("菜单项图片组"))
            images = QByteArray::fromBase64(settings["菜单项图片组"].toString().toLatin1());
        if (settings.contains("菜单项图片索引")) {
            auto value = settings["菜单项图片索引"];
            setIndex(value.isArray() ? packed(value.toArray())
                                     : QByteArray::fromBase64(value.toString().toLatin1()));
        }
        if (settings.contains("字体数据"))
            fontData = QByteArray::fromHex(settings["字体数据"].toString().toLatin1());
        if (settings.contains("菜单条底图"))
            background = settings["菜单条底图"].toInt();
        if (!parent)
            return;
        bar = parent->window()->findChild<QMenuBar *>(QString(), Qt::FindDirectChildrenOnly);
        if (!bar)
            return;
        bar->installEventFilter(this);
        observe(bar->actions());
        refresh();
        icons();
    }
    void icons() {
        QHash<int, int> slotsById;
        for (int pos = 2; pos <= indices.size() - 8; pos += 8)
            slotsById.insert(integer(indices, pos), integer(indices, pos + 4));
        const auto pixmaps = imageList(images);
        for (const auto &a : entries)
            if (a) {
                auto index = slotsById.value(a->property("_ecc_id").toInt(), -1);
                a->setIcon(index < 0 || index >= pixmaps.size() ? QIcon() : QIcon(pixmaps.at(index)));
                a->setIconVisibleInMenu(true);
            }
    }
    void setIcon(QAction *action, int icon) {
        int id = action->property("_ecc_id").toInt(), offset = 2;
        for (; offset < indices.size(); offset += 8)
            if (integer(indices, offset) == id)
                break;
        if (offset == indices.size()) {
            int count = (offset - 2) / 8;
            if (count >= 65535)
                return;
            indices.resize(offset + 8);
            qToLittleEndian<quint16>(quint16(count + 1), indices.data());
            qToLittleEndian<qint32>(id, indices.data() + offset);
        }
        qToLittleEndian<qint32>(icon, indices.data() + offset + 4);
        icons();
    }
    void refresh() {
        if (!bar)
            return;
        auto ink = [&](int n) {
            auto color = value[n] == defaultColor ? QApplication::palette().color(QPalette::Window)
                                                  : rgbOf(value[n]);
            return color.name();
        };
        auto grad = [](const QString &a, const QString &b) {
            return QString("qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2)").arg(a, b);
        };
        auto menuFont = logFont(fontData, QApplication::font("QMenu"));
        backdrop = QPixmap::fromImage(loadedImage(background));
        bar->setFont(menuFont);
        bar->setStyleSheet(
            QString(
                "QMenuBar{background:%1;color:%2}QMenuBar::item{padding:3px 7px;border:1px solid transparent}"
                "QMenuBar::item:selected{background:%3;border-color:%4}QMenuBar::item:disabled{color:%5}")
                .arg(backdrop.isNull() ? ink(10) : QString("transparent"), ink(1), grad(ink(6), ink(7)),
                     ink(8), ink(2)));
        for (const auto &a : entries)
            if (a && a->menu()) {
                auto menu = a->menu();
                auto band = bands.value(menu);
                int width = band ? qMin(512, band->image.width()) : 0;
                menu->setFont(menuFont);
                // The gutter uses a fixed-width gradient, independent of captions.
                menu->setStyleSheet(
                    QString(
                        "QMenu{background:%1;color:%2;padding:1px 1px 1px %3px;border:1px solid %4}"
                        "QMenu::item{padding:3px 24px 3px 29px;border:1px solid transparent}"
                        "QMenu::icon{background:%5}QMenu::item:selected{background:%6;border-color:%4}"
                        "QMenu::item:disabled{color:%7}QMenu::separator{height:1px;background:%8;margin:2px 3px 2px 30px}")
                        .arg(ink(0), ink(1), QString::number(width + 1), ink(8), grad(ink(4), ink(5)),
                             ink(3), ink(2), ink(9)));
            }
        if (auto shell = dynamic_cast<Window *>(bar->parentWidget()))
            shell->layoutBody();
    }
};
} // namespace
QWidget *makeExtMenu(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "超级菜单" ? new MenuStyle(parent, settings) : nullptr;
}
std::optional<QString> readExtMenu(QObject *object, const QString &key) {
    auto style = dynamic_cast<MenuStyle *>(object);
    if (!style)
        return {};
    if (key == "配色方案")
        return QString::number(style->scheme);
    if (key == "菜单条底图")
        return QString::number(style->background);
    int index = colors.indexOf(key);
    if (index < 0)
        return {};
    return QString::number(style->value[index]);
}
bool writeExtMenu(QObject *object, const QString &key, const QString &value) {
    auto style = dynamic_cast<MenuStyle *>(object);
    if (!style)
        return false;
    if (key == "配色方案")
        style->select(value.toInt());
    else if (key == "菜单条底图")
        style->background = value.toInt();
    else {
        int index = colors.indexOf(key);
        if (index < 0)
            return false;
        style->value[index] = value.toInt();
        style->scheme = 0;
    }
    style->refresh();
    return true;
}
std::optional<QByteArray> readExtMenuBytes(QObject *object, const QString &key) {
    if (auto style = dynamic_cast<MenuStyle *>(object)) {
        if (key == "菜单项图片组")
            return style->images;
        if (key == "菜单项图片索引")
            return style->indices;
        if (key == "菜单项字体")
            return style->fontData;
    }
    return {};
}
bool writeExtMenuBytes(QObject *object, const QString &key, const QByteArray &bytes) {
    auto style = dynamic_cast<MenuStyle *>(object);
    if (!style)
        return false;
    if (key == "菜单项图片组")
        style->images = bytes;
    else if (key == "菜单项图片索引")
        style->setIndex(bytes);
    else if (key == "菜单项字体") {
        style->fontData = bytes;
        style->refresh();
        return true;
    } else
        return false;
    style->icons();
    return true;
}
bool bindExtMenu(QObject *object, const QString &event, EventHandler handler) {
    auto style = dynamic_cast<MenuStyle *>(object);
    if (!style || (event != "被点燃" && event != "被关闭"))
        return false;
    style->callbacks[event] = std::move(handler);
    return true;
}
std::optional<QVariant> extmenuCommand(QObject *object, int op, const QVariantList &args) {
    auto style = dynamic_cast<MenuStyle *>(object);
    if (!style)
        return {};
    auto parent = qobject_cast<QAction *>(args.value(0).value<QObject *>());
    if (parent && !style->entries.contains(parent))
        return {};
    if (op == 2) {
        auto actions = parent ? (parent->menu() ? parent->menu()->actions() : QList<QAction *>{})
                              : (style->bar ? style->bar->actions() : QList<QAction *>{});
        QStringList result;
        for (auto a : actions)
            if (a->property("_ecc_path").isValid())
                result << a->property("_ecc_path").toString();
        return QVariant(result);
    }
    if (!parent)
        return {};
    if (op == 0)
        style->setIcon(parent, args.value(1).toInt());
    else if (op == 1) {
        if (auto menu = parent->menu()) {
            auto &band = style->bands[menu];
            if (!band)
                band = new Band(menu);
            band->image = controlImage(args.value(1).toByteArray());
            band->stretch = args.value(2).toBool();
            band->position();
            style->refresh();
        }
    } else
        return {};
    return QVariant();
}
} // namespace e::rt
