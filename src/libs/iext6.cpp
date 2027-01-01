#include "iext6.hpp"
#include "drawing.hpp"
#include "images.hpp"

namespace e::rt {
namespace {
const QStringList groups{"两端按钮图片组", "后台图片组", "前台图片组", "中台图片组"};
const QStringList layers{"后台", "前台", "中台"};

// The v1 control record puts the four image lists before the numeric fields.
// Unknown versions and truncated forms keep their explicit designer values.
QJsonObject initialValues(QJsonObject fields) {
    auto bytes = QByteArray::fromBase64(fields.take("原属性").toString().toLatin1());
    auto word = [&](int at) {
        return qFromLittleEndian<qint32>(bytes.constData() + at);
    };
    if (bytes.size() < 4 || word(0) != 1)
        return fields;
    int cursor = 4;
    QJsonObject decoded;
    for (int index : {1, 2, 0, 3}) {
        if (bytes.size() - cursor < 4)
            return fields;
        int size = word(cursor);
        cursor += 4;
        if (size < 0 || size > bytes.size() - cursor)
            return fields;
        decoded[groups[index]] = QString::fromLatin1(bytes.mid(cursor, size).toBase64());
        cursor += size;
    }
    if (bytes.size() - cursor < 20)
        return fields;
    decoded["页改变值"] = word(cursor);
    decoded["行改变值"] = word(cursor + 4);
    decoded["最小位置"] = word(cursor + 8);
    decoded["最大位置"] = word(cursor + 12);
    decoded["位置"] = word(cursor + 16);
    if (bytes.size() - cursor == 208)
        decoded["字体数据"] = QString::fromLatin1(bytes.mid(cursor + 140, 60).toHex());
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
        decoded[it.key()] = it.value();
    return decoded;
}

class SuperBar final : public QWidget {
    // All measurements and hit tests use the horizontal coordinate system.
    // Rotating the painter also rotates user-supplied horizontal button art.
    enum Part { None, Left, Right, Before, After, Thumb };
    struct Layout {
        QRect left, right, track, thumb;
        int start = 0, travel = 0, fill = 0;
        Part hit(int x) const {
            if (left.contains(x, left.center().y()))
                return Left;
            if (right.contains(x, right.center().y()))
                return Right;
            if (thumb.contains(x, thumb.center().y()))
                return Thumb;
            return x < fill ? Before : After;
        }
    };
    QMap<QString, int> values{{"类型", 0},
                              {"方向", 0},
                              {"风格", 0},
                              {"页改变值", 10},
                              {"行改变值", 1},
                              {"最小位置", 0},
                              {"最大位置", 100},
                              {"位置", 0},
                              {"文本颜色", defaultColor},
                              {"后台图片显示方式", 2},
                              {"前台图片显示方式", 2},
                              {"中台图片显示方式", 2}};
    QMap<QString, bool> flags{
        {"显示百分比", false},  {"允许用户调节", true},  {"允许拖动跟踪", true},  {"自动背景高度", true},
        {"显示两端按钮", true}, {"显示后台", true},      {"显示后台两端", false}, {"显示后台中间", false},
        {"缩进后台两端", true}, {"显示前台", false},     {"显示前台两端", false}, {"显示前台中间", false},
        {"显示中台", true},     {"显示中台两端", false}, {"显示中台中间", false}, {"自动伸缩中台", true}};
    QMap<QString, QVector<QPixmap>> images;
    QTimer repeat;
    int dragOffset = 0, preview = 0, wheelDelta = 0;
    Part pressed = None, hover = None;
    bool repeated = false;

    bool vertical() const { return values.value("方向") != 0; }
    int length() const { return vertical() ? height() : width(); }
    int breadth() const { return vertical() ? width() : height(); }
    int coordinate(QPoint point) const { return vertical() ? point.y() : point.x(); }
    int minimum() const { return values.value("最小位置"); }
    int maximum() const { return values.value("最大位置"); }
    int position() const { return values.value("位置"); }
    int displayed() const { return pressed == Thumb ? preview : position(); }
    qint64 span() const { return qint64(maximum()) - minimum(); }
    double progress() const { return double(qint64(displayed()) - minimum()) / span(); }
    int notify(const QString &name) {
        auto fn = events.value(name);
        return fn ? fn(nullptr) : -1;
    }
    void moveTo(qint64 n) {
        int value = int(qBound<qint64>(minimum(), n, maximum()));
        if (pressed == Thumb)
            preview = value;
        if (value == position())
            return;
        values["位置"] = value;
        update();
        notify("位置被改变");
    }
    void step(Part button) {
        QPointer<SuperBar> alive(this);
        if ((button == Left || button == Right) &&
            !notify(button == Left ? "左按钮被单击" : "右按钮被单击"))
            return;
        if (!alive || !flags["允许用户调节"] || !isEnabled())
            return;
        qint64 delta = values[button == Before || button == After ? "页改变值" : "行改变值"];
        moveTo(position() + (button == Left || button == Before ? -delta : delta));
    }
    void resetInput() {
        repeat.stop();
        pressed = hover = None;
        wheelDelta = 0;
        update();
    }
    void preset(int kind) {
        values["类型"] = kind;
        if (!kind)
            return;
        flags["允许用户调节"] = kind == 1 || kind == 3;
        flags["显示百分比"] = kind == 2;
        flags["显示两端按钮"] = kind == 1;
        flags["显示后台"] = true;
        flags["显示前台"] = kind == 2 || kind == 3;
        flags["显示中台"] = kind == 1 || kind == 3;
        flags["自动伸缩中台"] = kind == 1;
        flags["自动背景高度"] = kind != 2 && kind != 4;
    }
    void theme(int style) {
        values["风格"] = style;
        if (!style)
            return;
        for (const auto &name : layers) {
            flags["显示" + name + "两端"] = false;
            flags["显示" + name + "中间"] = false;
            values[name + "图片显示方式"] = 2;
        }
        images.clear();
        data.clear();
    }
    Layout layout() const {
        int w = length(), h = breadth();
        auto button = images.value(groups[0]).value(0);
        auto grip = images.value(groups[3]).value(0);
        int end =
            flags.value("显示两端按钮") ? qMin(w / 2, button.isNull() ? qMin(h, 22) : button.width()) : 0;
        int free = w - 2 * end;
        int thumb = 0;
        if (flags.value("显示中台")) {
            thumb = qMin(free, grip.isNull() ? qMax(8, qMin(20, h)) : grip.width());
            if (flags.value("自动伸缩中台")) {
                qint64 page = values.value("页改变值");
                thumb = qMax(thumb, int(page * free / (page + span())));
            }
        }
        int track = h;
        if (flags.value("自动背景高度")) {
            int fromImages = qMax(end ? button.height() : 0, thumb ? grip.height() : 0);
            if (fromImages)
                track = qMin(h, fromImages);
            else if (values.value("类型") == 3)
                track = qMin(h, 6);
        }
        Layout out;
        out.left = {0, 0, end, h};
        out.right = {w - end, 0, end, h};
        int inset = flags.value("缩进后台两端") ? end : 0;
        out.track = {inset, (h - track) / 2, w - 2 * inset, track};
        out.start = end;
        out.travel = free - thumb;
        int x = end + qRound(out.travel * progress());
        out.thumb = {x, 0, thumb, h};
        out.fill = x + thumb / 2;
        return out;
    }
    void drag(int x) {
        auto box = layout();
        if (!box.travel)
            return;
        qint64 px = qBound(0, x - dragOffset - box.start, box.travel);
        preview = int(minimum() + (px * span() + box.travel / 2) / box.travel);
        update();
        if (flags["允许拖动跟踪"])
            moveTo(preview);
    }
    // Each part in an SDK image list occupies normal, hot, down and disabled
    // slots. Missing states use the normal slot of the same part.
    QPixmap picture(const QString &key, int offset, int state) const {
        auto all = images.value(key);
        auto image = all.value(offset + state);
        return image.isNull() ? all.value(offset) : image;
    }
    int state(Part part) const {
        if (!isEnabled())
            return 3;
        if (pressed == part)
            return 2;
        return part == hover ? 1 : 0;
    }
    void surface(QPainter &p, const QRect &area, int layer, int state) const {
        if (area.isEmpty())
            return;
        QColor base;
        switch (values.value("风格")) {
            case 1:
                base = QColor(101, 160, 227);
                break;
            case 2:
                base = QColor(82, 176, 119);
                break;
            case 3:
                base = QColor(237, 153, 66);
                break;
            default:
                base = palette().color(QPalette::Highlight);
        }
        if (layer == 0)
            base = palette().color(QPalette::Midlight);
        if (layer == 2)
            base = palette().color(QPalette::Button);
        if (state == 1)
            base = base.lighter(115);
        if (state == 2)
            base = base.darker(120);
        if (state == 3)
            base = palette().color(QPalette::Disabled, QPalette::Button);
        QLinearGradient shade(area.topLeft(), area.bottomLeft());
        shade.setColorAt(0, base.lighter(112));
        shade.setColorAt(1, base.darker(113));
        p.fillRect(area, shade);
        p.setPen(base.darker(150));
        p.drawRect(area.adjusted(0, 0, -1, -1));
    }
    void drawLayer(QPainter &p, int layer, const QRect &area, int state) const {
        auto name = layers[layer], key = groups[layer + 1];
        if (area.isEmpty() || !flags.value("显示" + name))
            return;
        p.save();
        p.setClipRect(area, Qt::IntersectClip);
        auto image = picture(key, 0, state);
        if (image.isNull())
            surface(p, area, layer, state);
        else
            switch (values.value(name + "图片显示方式")) {
                case 0:
                    p.drawPixmap(area.topLeft(), image);
                    break;
                case 1:
                    p.drawPixmap(area.center() - image.rect().center(), image);
                    break;
                case 2:
                    p.drawPixmap(area, image);
                    break;
                case 3:
                    p.drawTiledPixmap(area, image);
                    break;
            }
        if (flags.value("显示" + name + "两端")) {
            for (int offset : {4, 8}) {
                auto cap = picture(key, offset, state);
                int x = offset == 4 ? area.left() : area.right() - cap.width() + 1;
                p.drawPixmap(x, area.center().y() - cap.rect().center().y(), cap);
            }
        }
        if (flags.value("显示" + name + "中间")) {
            auto center = picture(key, 12, state);
            p.drawPixmap(area.center() - center.rect().center(), center);
        }
        p.restore();
    }
    void drawEnd(QPainter &p, const QRect &area, Part part) const {
        if (area.isEmpty())
            return;
        int status = state(part);
        auto image = picture(groups[0], part == Left ? 0 : 4, status);
        if (!image.isNull()) {
            p.drawPixmap(area.center() - image.rect().center(), image);
            return;
        }
        surface(p, area, 2, status);
        auto c = area.center();
        int size = qMin(area.height(), area.width()) / 4;
        int dx = (part == Left ? -1 : 1) * size / 2;
        QPolygon arrow;
        arrow << c + QPoint(dx, 0) << c + QPoint(-dx, -size) << c + QPoint(-dx, size);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::ButtonText));
        p.drawPolygon(arrow);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        if (vertical()) {
            p.translate(width(), 0);
            p.rotate(90);
        }
        auto box = layout();
        int status = !isEnabled() ? 3 : pressed != None ? 2 : hover != None ? 1 : 0;
        drawLayer(p, 0, box.track, status);
        auto fill = box.track;
        fill.setRight(box.fill - 1);
        drawLayer(p, 1, fill, status);
        drawLayer(p, 2, box.thumb, state(Thumb));
        drawEnd(p, box.left, Left);
        drawEnd(p, box.right, Right);
        if (flags["显示百分比"]) {
            int color = values["文本颜色"];
            p.setPen(color == defaultColor ? palette().color(QPalette::Text) : rgbOf(color));
            p.drawText(QRect(0, 0, length(), breadth()), Qt::AlignCenter,
                       QString::number(qRound(100 * progress())) + "%");
        }
        if (hasFocus()) {
            p.setPen(QPen(palette().color(QPalette::Text), 1, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRect(2, 2, length() - 5, breadth() - 5));
        }
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (!flags["允许用户调节"])
            return event->ignore();
        qint64 line = values["行改变值"], page = values["页改变值"];
        switch (event->key()) {
            case Qt::Key_Left:
            case Qt::Key_Up:
                return moveTo(position() - line);
            case Qt::Key_Right:
            case Qt::Key_Down:
                return moveTo(position() + line);
            case Qt::Key_PageUp:
                return moveTo(position() - page);
            case Qt::Key_PageDown:
                return moveTo(position() + page);
            case Qt::Key_Home:
                return moveTo(minimum());
            case Qt::Key_End:
                return moveTo(maximum());
            default:
                event->ignore();
        }
    }
    void wheelEvent(QWheelEvent *event) override {
        if (!flags["允许用户调节"])
            return event->ignore();
        qint64 sum = qint64(wheelDelta) + event->angleDelta().y();
        wheelDelta = int(sum % 120);
        moveTo(position() - (sum / 120) * values["行改变值"]);
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton)
            return event->ignore();
        auto box = layout();
        int x = coordinate(event->pos());
        pressed = hover = box.hit(x);
        preview = position();
        repeated = false;
        update();
        if (!flags["允许用户调节"])
            return;
        if (pressed == Thumb)
            dragOffset = x - box.thumb.left();
        else
            repeat.start(400);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        int x = coordinate(event->pos());
        hover = rect().contains(event->pos()) ? layout().hit(x) : None;
        update();
        if (pressed == Thumb && flags["允许用户调节"])
            drag(x);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton)
            return event->ignore();
        repeat.stop();
        auto part = pressed;
        pressed = None;
        hover = rect().contains(event->pos()) ? layout().hit(coordinate(event->pos())) : None;
        update();
        if (part == Thumb && flags["允许用户调节"])
            moveTo(preview);
        else if (part != None && part == hover && !repeated)
            step(part);
    }
    void leaveEvent(QEvent *) override {
        hover = None;
        update();
    }
    void hideEvent(QHideEvent *) override { resetInput(); }
    void changeEvent(QEvent *event) override {
        if (event->type() == QEvent::EnabledChange && !isEnabled())
            resetInput();
        QWidget::changeEvent(event);
    }

public:
    QMap<QString, QByteArray> data;
    QMap<QString, EventHandler> events;
    explicit SuperBar(const QJsonObject &input, QWidget *parent) : QWidget(parent) {
        const auto settings = initialValues(input);
        setMouseTracking(true);
        preset(qBound(0, settings["类型值"].toInt(1), 4));
        theme(qBound(0, settings["风格"].toInt(), 3));
        if (settings.contains("字体数据")) {
            auto data = QByteArray::fromHex(settings["字体数据"].toString().toLatin1());
            setProperty("_ecc_font", data);
            setFont(logFont(data, font()));
        }
        int low = settings["最小位置"].toInt(), high = settings["最大位置"].toInt(100);
        if (low < high) {
            values["最小位置"] = low;
            values["最大位置"] = high;
        }
        for (auto it = settings.begin(); it != settings.end(); ++it) {
            auto key = it.key();
            if (key == "类型" || key == "风格" || key == "最小位置" || key == "最大位置")
                continue;
            if (groups.contains(key))
                putImage(key, QByteArray::fromBase64(it.value().toString().toLatin1()), false);
            else if (flags.contains(key))
                flags[key] = it.value().toVariant().toBool();
            else if (values.contains(key))
                write(key, QString::number(it.value().toInt()), false);
        }
        moveTo(position());
        setFocusPolicy(flags["允许用户调节"] ? Qt::StrongFocus : Qt::NoFocus);
        connect(&repeat, &QTimer::timeout, this, [this] {
            if (pressed == None || pressed == Thumb)
                return repeat.stop();
            repeat.setInterval(65);
            if (pressed == hover) {
                repeated = true;
                step(pressed);
            }
        });
    }
    std::optional<QString> read(const QString &key) const {
        if (flags.contains(key))
            return flags.value(key) ? "真" : "假";
        if (values.contains(key))
            return QString::number(values.value(key));
        if (key.endsWith('_'))
            return QString{};
        return std::nullopt;
    }
    bool write(const QString &key, const QString &text, bool user = true) {
        int value = text.toInt();
        if (key == "位置") {
            moveTo(value);
            return true;
        }
        if (key == "类型" || key == "方向" || key == "允许用户调节")
            resetInput();
        if (key == "类型")
            preset(qBound(0, value, 4));
        else if (key == "风格")
            theme(qBound(0, value, 3));
        else if (flags.contains(key)) {
            bool flag = text == "真" || value != 0;
            if (user && flags[key] != flag) {
                if (key.endsWith("中间") || key.endsWith("两端"))
                    values["风格"] = 0;
                else if (key != "允许拖动跟踪")
                    values["类型"] = 0;
            }
            flags[key] = flag;
        } else if (values.contains(key)) {
            if (key == "最小位置" && value >= maximum())
                return true;
            if (key == "最大位置" && value <= minimum())
                return true;
            if (key == "方向")
                value = qBound(0, value, 1);
            if (key == "页改变值" || key == "行改变值")
                value = qMax(0, value);
            if (key.endsWith("图片显示方式")) {
                value = qBound(0, value, 3);
                if (user && values[key] != value)
                    values["风格"] = 0;
            }
            values[key] = value;
        } else
            return key.endsWith('_');
        setFocusPolicy(flags["允许用户调节"] ? Qt::StrongFocus : Qt::NoFocus);
        update();
        if (key == "最小位置" || key == "最大位置")
            moveTo(position());
        return true;
    }
    bool putImage(const QString &key, const QByteArray &input, bool user = true) {
        if (!groups.contains(key))
            return false;
        if (user && data.value(key) != input)
            values["风格"] = 0;
        data[key] = input;
        images[key] = imageList(input);
        update();
        return true;
    }
};
} // namespace

QWidget *makeIext6(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "多功能条" ? new SuperBar(settings, parent) : nullptr;
}
bool bindIext6(QObject *object, const QString &event, EventHandler handler) {
    auto bar = dynamic_cast<SuperBar *>(object);
    if (!bar || (event != "位置被改变" && event != "左按钮被单击" && event != "右按钮被单击"))
        return false;
    bar->events[event] = std::move(handler);
    return true;
}
std::optional<QString> readIext6(QObject *object, const QString &key) {
    auto bar = dynamic_cast<SuperBar *>(object);
    return bar ? bar->read(key) : std::nullopt;
}
bool writeIext6(QObject *object, const QString &key, const QString &value) {
    auto bar = dynamic_cast<SuperBar *>(object);
    return bar && bar->write(key, value);
}
std::optional<QByteArray> readIext6Bytes(QObject *object, const QString &key) {
    auto bar = dynamic_cast<SuperBar *>(object);
    if (!bar || !groups.contains(key))
        return std::nullopt;
    return bar->data.value(key);
}
bool writeIext6Bytes(QObject *object, const QString &key, const QByteArray &value) {
    auto bar = dynamic_cast<SuperBar *>(object);
    return bar && bar->putImage(key, value);
}
// The SDK exposes only properties and events for 多功能条.
std::optional<QVariant> iext6Command(QObject *, int, const QVariantList &) {
    return std::nullopt;
}
} // namespace e::rt
