#include "extra.hpp"
#include "editbox.hpp"
#include "images.hpp"
#include "drawing.hpp"
#include "iext_rows.hpp"
#include "picture.hpp"
#include <QtWidgets/qdrawutil.h>
#include "../rt.hpp"

namespace e::rt {
namespace {
class Shape final : public QWidget {
    QJsonObject attrs;
    static QColor color(int value) { return QColor(value & 255, (value >> 8) & 255, (value >> 16) & 255); }

public:
    explicit Shape(QJsonObject settings, QWidget *parent) : QWidget(parent), attrs(std::move(settings)) {}
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        auto bg = attrs["背景颜色"].toInt(-1);
        if (bg >= 0)
            painter.fillRect(rect(), color(bg));
        int w = qBound(1, attrs["线宽"].toInt(1), 256);
        painter.setPen(
            QPen(color(attrs["线条颜色"].toInt()), w, Qt::PenStyle(qBound(1, attrs["线型"].toInt(1), 5))));
        int fill = attrs["填充颜色"].toInt(-1);
        if (fill >= 0)
            painter.setBrush(color(fill));
        auto r = rect().adjusted(w / 2, w / 2, -w / 2, -w / 2);
        switch (attrs["外形"].toInt()) {
            case 2:
            case 3:
                painter.drawEllipse(r);
                break;
            case 4:
            case 5:
                painter.drawRoundedRect(r, 5, 5);
                break;
            case 6:
                painter.drawLine(r.left(), r.center().y(), r.right(), r.center().y());
                break;
            case 7:
                painter.drawLine(r.center().x(), r.top(), r.center().x(), r.bottom());
                break;
            case 8:
                painter.drawLine(r.topLeft(), r.bottomRight());
                break;
            case 9:
                painter.drawLine(r.topRight(), r.bottomLeft());
                break;
            default:
                painter.drawRect(r);
                break;
        }
    }
};
class Status final : public QFrame {
    struct Panel {
        QString text, tip;
        int width = 50, icon = -1, type = 0;
        int pixels(int x, int right) const {
            return width == -1 ? qMax(0, right - x) : qBound(0, width, QWIDGETSIZE_MAX);
        }
    };
    QVector<Panel> fields;
    QByteArray imageData;
    QVector<QPixmap> images;
    int position, bg;
    bool gripEnabled, resizable;
    QSizeGrip *grip = nullptr;

    void setImages(const QByteArray &data) {
        imageData = data;
        images = imageList(data);
        update();
    }
    void setPanels(const QJsonArray &items) {
        if (items.size() > 4096)
            error("状态条栏目过多");
        fields.clear();
        for (auto v : items) {
            auto item = v.toObject();
            fields.append(Panel{item["文本"].toString(), item["提示"].toString(), item["宽度"].toInt(50),
                                item["图片"].toInt(-1), item["类型"].toInt()});
        }
        update();
    }
    void placeGrip() {
        auto shell = window();
        bool show = gripEnabled && position == 0 && resizable && !shell->isMaximized() &&
                    !shell->isFullScreen() && shell->minimumSize() != shell->maximumSize() &&
                    !shell->windowFlags().testFlag(Qt::FramelessWindowHint);
        if (show && !grip)
            grip = new QSizeGrip(this);
        if (!grip)
            return;
        if (show) {
            auto side = qMin(qMin(width(), height()), grip->sizeHint().width());
            grip->setGeometry(width() - side, height() - side, side, side);
        }
        grip->setVisible(show);
    }
    void dock() {
        if (auto host = parentWidget(); host && position != 2) {
            int h = qMax(22, fontMetrics().height() + 4);
            QRect target(0, position == 1 ? 0 : qMax(0, host->height() - h), host->width(), h);
            if (geometry() != target)
                setGeometry(target);
        }
        placeGrip();
    }
    // The declared width can be -1. Only the display rectangle is stretched.
    QRect panelRect(int index) const {
        int x = 0;
        for (int i = 0; i < index; ++i)
            x = qMin(QWIDGETSIZE_MAX, x + fields[i].pixels(x, width()) + 2);
        return {x, 2, fields[index].pixels(x, width()), qMax(0, height() - 2)};
    }
    QRect textRect(QRect box, const QPixmap &icon) const {
        if (grip && !grip->isHidden())
            box.setRight(qMin(box.right(), grip->x() - 1));
        return box.adjusted(icon.isNull() ? 3 : icon.width() + 5, 0, -2, 0);
    }

protected:
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (obj == parentWidget() && event->type() == QEvent::Resize)
            dock();
        return QFrame::eventFilter(obj, event);
    }
    bool event(QEvent *e) override {
        if (e->type() == QEvent::ParentAboutToChange && parentWidget())
            parentWidget()->removeEventFilter(this);
        if (e->type() == QEvent::ParentChange && parentWidget())
            parentWidget()->installEventFilter(this);
        if (e->type() == QEvent::Show || e->type() == QEvent::FontChange)
            dock();
        if (e->type() == QEvent::ToolTip) {
            auto help = static_cast<QHelpEvent *>(e);
            int x = 0;
            for (const auto &field : fields) {
                QRect box(x, 2, field.pixels(x, width()), qMax(0, height() - 2));
                if (box.contains(help->pos())) {
                    auto image = images.value(field.icon);
                    bool clipped =
                        fontMetrics().horizontalAdvance(field.text) > textRect(box, image).width();
                    if (!field.tip.isEmpty() && (clipped || (field.text.isEmpty() && !image.isNull()))) {
                        QToolTip::showText(help->globalPos(), Qt::convertFromPlainText(field.tip), this,
                                           box);
                        return true;
                    }
                    break;
                }
                x += box.width() + 2;
                if (x >= width())
                    break;
            }
        }
        return QFrame::event(e);
    }
    void resizeEvent(QResizeEvent *e) override {
        QFrame::resizeEvent(e);
        placeGrip();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        auto colors = palette();
        p.fillRect(rect(), bg < 0 ? colors.color(QPalette::Button) : rgbOf(bg));
        int x = 0;
        for (const auto &field : fields) {
            QRect box(x, 2, field.pixels(x, width()), qMax(0, height() - 2));
            x += box.width() + 2;
            if (box.isEmpty())
                continue;
            p.save();
            p.setClipRect(box);
            if (field.type != 1)
                qDrawShadePanel(&p, box, colors, field.type == 0, 1);
            auto icon = images.value(field.icon);
            if (!icon.isNull())
                p.drawPixmap(box.x() + 2, box.y() + (box.height() - icon.height()) / 2, icon);
            auto area = textRect(box, icon);
            if (!area.isEmpty()) {
                p.setPen(colors.color(QPalette::ButtonText));
                p.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine, field.text);
            }
            p.restore();
            if (x >= width())
                break;
        }
    }

public:
    explicit Status(const QJsonObject &settings, QWidget *parent)
        : QFrame(parent), position(settings["位置"].toInt()), bg(settings["背景颜色"].toInt(defaultColor)),
          gripEnabled(settings["尺寸调节器"].toBool()), resizable(settings["_ecc_resizable"].toBool(true)) {
        if (parent)
            parent->installEventFilter(this);
        setImages(QByteArray::fromBase64(settings["图片组"].toString().toLatin1()));
        setPanels(settings["栏目"].toArray());
    }
    std::optional<QString> read(const QString &key) {
        if (key == "背景颜色")
            return QString::number(bg);
        if (key == "位置")
            return QString::number(position);
        if (key == "尺寸调节器")
            return gripEnabled ? "真" : "假";
        if (key == "左边" || key == "顶边" || key == "宽度" || key == "高度")
            dock();
        if (key.startsWith("栏目"))
            return fields.value(key.mid(2).toInt()).text;
        return {};
    }
    bool write(const QString &key, const QString &value) {
        if (key == "位置")
            position = qBound(0, value.toInt(), 2);
        else if (key == "尺寸调节器")
            gripEnabled = value == "真" || value.toInt();
        else if (key == "背景颜色")
            bg = value.toInt();
        else
            return false;
        dock();
        update();
        return true;
    }
    std::optional<QByteArray> bytes(const QString &key) const {
        if (key == "图片组")
            return imageData;
        if (key != "项目")
            return {};
        if (fields.isEmpty())
            return QByteArray();
        QJsonArray list;
        for (const auto &field : fields)
            list.append(QJsonObject{{"文本", field.text},
                                    {"宽度", field.width},
                                    {"类型", field.type},
                                    {"提示", field.tip},
                                    {"图片", field.icon}});
        return wire::packRows("栏目", list);
    }
    bool setBytes(const QString &key, const QByteArray &data) {
        if (key == "图片组")
            setImages(data);
        else if (key == "项目")
            setPanels(wire::unpackRows("栏目", data));
        else
            return false;
        return true;
    }
    QString command(int op, int index, const QString &value, int width, const QString &tip, int icon,
                    int type) {
        if (op == 19) {
            fields.clear();
            update();
            return {};
        }
        if (op == 20) {
            if (fields.size() >= 4096)
                error("状态条栏目过多");
            fields.append(Panel{value, tip, width, icon, type});
            update();
            return QString::number(fields.size() - 1);
        }
        if (op == 22)
            return QString::number(fields.size());
        if (index < 0 || index >= fields.size())
            return {};
        auto &field = fields[index];
        switch (op) {
            case 21:
                fields.remove(index);
                break;
            case 23:
                return field.text;
            case 24:
                return field.tip;
            case 25:
                return QString::number(field.width);
            case 26:
                return QString::number(field.type);
            case 27:
                return QString::number(field.icon);
            case 28:
            case 29:
            case 30:
            case 31: {
                dock();
                auto box = panelRect(index);
                return QString::number(op == 28   ? box.x()
                                       : op == 29 ? box.y()
                                       : op == 30 ? box.width()
                                                  : box.height());
            }
            case 32:
                field.text = value;
                break;
            case 33:
                field.tip = value;
                break;
            case 34:
                field.width = value.toInt();
                break;
            case 35:
                field.type = value.toInt();
                break;
            case 36:
                field.icon = value.toInt();
                break;
        }
        update();
        return {};
    }
};
} // namespace
QWidget *makeExtraControl(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "外形框")
        return new Shape(settings, parent);
    if (kind == "状态条")
        return new Status(settings, parent);
    if (kind == "透明标签") {
        auto options = settings;
        options["标题"] = settings["标题"].toString("透明标签");
        options["横向对齐方式"] = settings["横向对齐方式"].toInt();
        return makePicture("标签", options, parent, false);
    }
    if (kind == "编辑框")
        return makeEditBox(settings, parent);
    return nullptr;
}
std::optional<QString> readExtraControl(QObject *obj, const QString &key) {
    if (auto status = dynamic_cast<Status *>(obj))
        return status->read(key);
    return readEditBox(obj, key);
}
bool writeExtraControl(QObject *obj, const QString &key, const QString &value) {
    if (auto status = dynamic_cast<Status *>(obj))
        return status->write(key, value);
    return writeEditBox(obj, key, value);
}
std::optional<QByteArray> extraBytes(QObject *obj, const QString &key) {
    try {
        if (auto status = dynamic_cast<Status *>(obj))
            return status->bytes(key);
    } catch (const Error &e) {
        error(e.message);
    }
    return {};
}
bool writeExtraBytes(QObject *obj, const QString &key, const QByteArray &value) {
    try {
        if (auto status = dynamic_cast<Status *>(obj))
            return status->setBytes(key, value);
    } catch (const Error &e) {
        error(e.message);
    }
    return false;
}
bool bindExtraControl(QObject *obj, const QString &key, EventHandler handler) {
    return bindEditBox(obj, key, handler);
}
QString statusCommand(QObject *obj, int op, int index, const QString &value, int width, const QString &tip,
                      int icon, int style) {
    auto status = dynamic_cast<Status *>(obj);
    if (!status)
        error("此命令需要状态条");
    return status->command(op, index, value, width, tip, icon, style);
}
} // namespace e::rt
