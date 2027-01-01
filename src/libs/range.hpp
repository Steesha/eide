#pragma once
#include <QtWidgets>
#include <QtWidgets/qdrawutil.h>
#include <optional>

namespace e::rt::range {
inline bool supports(const QString &type) {
    return type == "滑块条" || type == "进度条" || type == "横向滚动条" || type == "纵向滚动条";
}
inline QJsonObject designDefaults(const QString &type) {
    if (type == "滑块条")
        return {{"边框", 0},         {"方向", 0},       {"刻度类型", 2},  {"单位刻度值", 1},
                {"允许选择", false}, {"首选择位置", 0}, {"选择长度", 0},  {"页改变值", 5},
                {"行改变值", 1},     {"最小位置", 1},   {"最大位置", 10}, {"位置", 1}};
    if (type == "进度条")
        return {{"边框", 3}, {"方向", 0}, {"显示方式", 0}, {"最小位置", 0}, {"最大位置", 100}, {"位置", 0}};
    if (type == "横向滚动条" || type == "纵向滚动条")
        return {{"最小位置", 1}, {"最大位置", 100}, {"页改变值", 10},
                {"行改变值", 1}, {"位置", 1},       {"允许拖动跟踪", true}};
    return {};
}
// E preserves the last assigned position, even outside the current range.
// Qt clamps the handle. Only a user action writes its displayed value back
// and raises 位置被改变. The original control also accepts inverted ranges.
class Properties {
    QAbstractSlider *bar;
    QSlider *track;
    QProgressBar *progress;
    int page = 10, line = 1, interval = 1, ticks = 2;
    bool tracking = true;
    static constexpr int safeExtent = 0x3fffffff;
    qint64 extent() const { return qMax<qint64>(0, qint64(high) - low); }
    int visualExtent() const { return int(qMin<qint64>(safeExtent, extent())); }
    int visibleStep(int step) const {
        return qMax(
            1, int(qMin<qint64>(safeExtent, qint64(step) * visualExtent() / qMax<qint64>(1, extent()))));
    }
    int visibleOrigin() const { return low >= -safeExtent && high <= safeExtent && low <= high ? low : 0; }
    int logical(int value) const {
        const auto size = visualExtent();
        if (!size)
            return low;
        return int(low + ((qint64(value) - visibleOrigin()) * extent() + size / 2) / size);
    }
    void constrainSelection() {
        const int limit = qMax(low, high);
        first = qBound(low, first, limit);
        if (selection)
            length = int(qBound<qint64>(0, length, qint64(limit) - first));
    }
    void sync() {
        QWidget *widget = bar ? static_cast<QWidget *>(bar) : static_cast<QWidget *>(progress);
        QSignalBlocker guard(widget);
        auto origin = visibleOrigin();
        if (bar) {
            bar->setRange(origin, origin + visualExtent());
            bar->setPageStep(visibleStep(page));
            bar->setSingleStep(visibleStep(line));
            bar->setTracking(tracking);
            if (track) {
                track->setOrientation(vertical ? Qt::Vertical : Qt::Horizontal);
                track->setInvertedAppearance(vertical);
                track->setTickPosition(QSlider::TickPosition(ticks));
                // Limit drawing work for a full 32-bit range with tiny ticks.
                track->setTickInterval(qMax(visibleStep(interval), visualExtent() / 4096 + 1));
            }
            bar->setValue(visual(position));
        } else {
            progress->setOrientation(vertical ? Qt::Vertical : Qt::Horizontal);
            progress->setRange(origin, origin + qMax(1, visualExtent()));
            progress->setValue(visual(position));
        }
        widget->update();
    }

protected:
    int low = 1, high = 100, position = 1, edge = 0, first = 1, length = -1;
    bool vertical = false, continuous = false, selection = false;
    bool step(QKeyEvent *key) {
        if (key->modifiers() & (Qt::AltModifier | Qt::ControlModifier | Qt::MetaModifier))
            return false;
        using Action = QAbstractSlider;
        Action::SliderAction action;
        switch (key->key()) {
            case Qt::Key_Left:
            case Qt::Key_Up:
                action = Action::SliderSingleStepSub;
                break;
            case Qt::Key_Right:
            case Qt::Key_Down:
                action = Action::SliderSingleStepAdd;
                break;
            case Qt::Key_PageUp:
                action = Action::SliderPageStepSub;
                break;
            case Qt::Key_PageDown:
                action = Action::SliderPageStepAdd;
                break;
            case Qt::Key_Home:
                action = Action::SliderToMinimum;
                break;
            case Qt::Key_End:
                action = Action::SliderToMaximum;
                break;
            default:
                return false;
        }
        key->accept();
        bar->triggerAction(action);
        return true;
    }
    int visual(int value) const {
        auto size = extent();
        if (!size)
            return visibleOrigin();
        auto relative = qBound<qint64>(0, qint64(value) - low, size);
        return visibleOrigin() + int((relative * visualExtent() + size / 2) / size);
    }
    void border(QPainter &paint, const QRect &rect, const QPalette &colors) const {
        if (!edge || rect.width() < 3 || rect.height() < 3)
            return;
        paint.save();
        if (edge == 5) {
            paint.setPen(colors.color(QPalette::WindowText));
            paint.drawRect(rect.adjusted(0, 0, -1, -1));
        } else if (edge == 4)
            qDrawShadeRect(&paint, rect, colors, false, 1, 1);
        else
            qDrawShadePanel(&paint, rect, colors, edge != 2, edge == 3 ? 1 : 2);
        paint.restore();
    }
    Properties(const QJsonObject &c, QAbstractSlider *slider, QSlider *handle, QProgressBar *indicator)
        : bar(slider), track(handle), progress(indicator) {
        low = c.value("最小位置").toInt(progress ? 0 : 1);
        high = c.value("最大位置").toInt(track ? 10 : 100);
        position = c.value("位置").toInt(progress ? 0 : 1);
        page = qMax(1, c.value("页改变值").toInt(track ? 5 : 10));
        line = qMax(1, c.value("行改变值").toInt(1));
        tracking = c.value("允许拖动跟踪").toBool(true);
        vertical = c.value("方向").toInt() == 1;
        edge = qBound(0, c.value("边框").toInt(progress ? 3 : 0), 5);
        continuous = c.value("显示方式").toInt() == 1;
        ticks = qBound(0, c.value("刻度类型").toInt(2), 3);
        interval = c.value("单位刻度值").toInt(1);
        selection = c.value("允许选择").toBool();
        first = c.value("首选择位置").toInt(low);
        length = selection ? c.value("选择长度").toInt() : -1;
        constrainSelection();
        sync();
        if (!bar)
            return;
        QObject::connect(bar, &QAbstractSlider::valueChanged, bar,
                         [this](int value) { position = logical(value); });
        if (track)
            QObject::connect(bar, &QAbstractSlider::actionTriggered, bar, [this](int action) {
                if (action != QAbstractSlider::SliderMove || line <= 1)
                    return;
                int candidate = logical(track->sliderPosition());
                if (candidate <= low || candidate >= high)
                    return;
                qint64 count = (qint64(candidate) - low + line / 2) / line;
                track->setSliderPosition(visual(int(qMin<qint64>(high, low + count * line))));
            });
    }

public:
    virtual ~Properties() = default;
    std::optional<QString> read(const QString &key) const {
        if (key == "位置")
            return QString::number(position);
        if (key == "最小位置")
            return QString::number(low);
        if (key == "最大位置")
            return QString::number(high);
        if (bar && key == "页改变值")
            return QString::number(page);
        if (bar && key == "行改变值")
            return QString::number(line);
        if (track || progress) {
            if (key == "方向")
                return QString::number(vertical);
            if (key == "边框")
                return QString::number(edge);
        } else if (key == "允许拖动跟踪")
            return QString(tracking ? "真" : "假");
        if (progress && key == "显示方式")
            return QString::number(continuous);
        if (track) {
            if (key == "允许选择")
                return QString(selection ? "真" : "假");
            if (key == "首选择位置")
                return QString::number(first);
            if (key == "选择长度")
                return QString::number(length);
            if (key == "刻度类型")
                return QString::number(ticks);
            if (key == "单位刻度值")
                return QString::number(interval);
        }
        return {};
    }
    bool write(const QString &key, const QString &text) {
        int n = text.toInt();
        bool enabled = n != 0 || text == "真";
        if (key == "位置")
            position = n;
        else if (key == "最小位置")
            low = progress ? qMin(high, n) : n;
        else if (key == "最大位置")
            high = progress ? qMax(low, n) : n;
        else if (bar && key == "页改变值")
            page = qMax(1, n);
        else if (bar && key == "行改变值")
            line = qMax(1, n);
        else if ((progress || track) && key == "方向")
            vertical = n == 1;
        else if ((progress || track) && key == "边框")
            edge = qBound(0, n, 5);
        else if (!progress && !track && key == "允许拖动跟踪")
            tracking = enabled;
        else if (progress && key == "显示方式")
            continuous = n == 1;
        else if (track && key == "允许选择") {
            selection = enabled;
            if (!selection)
                length = -1;
        } else if (track && key == "首选择位置")
            first = n;
        else if (track && key == "选择长度")
            length = n;
        else if (track && key == "刻度类型")
            ticks = qBound(0, n, 3);
        else if (track && key == "单位刻度值")
            interval = n;
        else
            return false;
        constrainSelection();
        sync();
        return true;
    }
};

class Scroll final : public QScrollBar, public Properties {
    void keyPressEvent(QKeyEvent *key) override {
        if (!step(key))
            QScrollBar::keyPressEvent(key);
    }

public:
    Scroll(const QJsonObject &c, Qt::Orientation orientation, QWidget *parent)
        : QScrollBar(orientation, parent), Properties(c, this, nullptr, nullptr) {}
};

class Slider final : public QSlider, public Properties {
    void keyPressEvent(QKeyEvent *key) override {
        if (!step(key))
            QSlider::keyPressEvent(key);
    }
    void paintEvent(QPaintEvent *) override {
        QStyleOptionSlider option;
        initStyleOption(&option);
        QPainter painter(this);
        border(painter, rect(), palette());
        int margin = edge ? 2 : 0;
        option.rect.adjust(margin, margin, -margin, -margin);
        option.subControls = QStyle::SC_SliderGroove | QStyle::SC_SliderTickmarks;
        style()->drawComplexControl(QStyle::CC_Slider, &option, &painter, this);
        if (selection && length > 0) {
            auto center = [&](int value) {
                auto copy = option;
                copy.sliderValue = copy.sliderPosition = visual(value);
                return style()
                    ->subControlRect(QStyle::CC_Slider, &copy, QStyle::SC_SliderHandle, this)
                    .center();
            };
            auto a = center(first), b = center(first + length);
            painter.setPen(QPen(palette().highlight(), 3, Qt::SolidLine, Qt::SquareCap));
            painter.drawLine(a, b);
        }
        option.subControls = QStyle::SC_SliderHandle;
        style()->drawComplexControl(QStyle::CC_Slider, &option, &painter, this);
    }

public:
    Slider(const QJsonObject &c, QWidget *parent)
        : QSlider(Qt::Horizontal, parent), Properties(c, this, this, nullptr) {}
};

class Progress final : public QProgressBar, public Properties {
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().brush(QPalette::Window));
        border(painter, rect(), palette());
        int margin = edge ? 3 : 1;
        auto box = rect().adjusted(margin, margin, -margin, -margin);
        if (box.isEmpty() || high <= low || position <= low)
            return;
        auto amount = qMin(qint64(high), qint64(position)) - low;
        int extent = vertical ? box.height() : box.width();
        int filled = int(amount * extent / (qint64(high) - low));
        int block = continuous ? extent : qMax(2, (vertical ? box.width() : box.height()) * 2 / 3);
        for (int at = 0; at < filled; at += block + 2) {
            int size = qMin(block, filled - at);
            auto chunk = vertical ? QRect(box.left(), box.bottom() + 1 - at - size, box.width(), size)
                                  : QRect(box.left() + at, box.top(), size, box.height());
            painter.fillRect(chunk, palette().highlight());
        }
    }

public:
    Progress(const QJsonObject &c, QWidget *parent)
        : QProgressBar(parent), Properties(c, nullptr, nullptr, this) {
        setTextVisible(false);
    }
};
inline QWidget *make(const QString &type, const QJsonObject &settings, QWidget *parent) {
    if (type == "滑块条")
        return new Slider(settings, parent);
    if (type == "进度条")
        return new Progress(settings, parent);
    return new Scroll(settings, type == "横向滚动条" ? Qt::Horizontal : Qt::Vertical, parent);
}
} // namespace e::rt::range
