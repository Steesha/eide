#include "animation_internal.hpp"
#include "../rt.hpp"
#include "media.hpp"
#include <cmath>
#include <algorithm>

namespace e::rt {
using namespace animation;
namespace {
QByteArray fromJson(const QJsonObject &props, const QString &key) {
    return QByteArray::fromBase64(props[key].toString().toLatin1());
}
class Template final : public QWidget {
public:
    QJsonObject props;
    QByteArray picture, birth, death, hit, fontData;
    Template(const QJsonObject &c, QWidget *parent)
        : QWidget(parent), props(c), picture(fromJson(c, "图片")), birth(fromJson(c, "创建声音")),
          death(fromJson(c, "销毁声音")), hit(fromJson(c, "碰撞声音")),
          fontData(QByteArray::fromHex(c["字体数据"].toString().toLatin1())) {
        for (auto key : {"文本颜色", "动画间隔时间", "动画自动销毁", "趋向程度", "亮度", "透明度", "层次",
                         "角度", "翻转", "生存时间", "类型值"})
            if (!props.contains(key))
                props[key] = 0;
        for (auto key : {"自动取透明色", "播放动画", "旋转跟随", "允许碰撞"})
            if (!props.contains(key))
                props[key] = false;
        if (!props.contains("透明色"))
            props["透明色"] = defaultColor;
        if (!props.contains("缩放比"))
            props["缩放比"] = 1000;
        if (!props.contains("趋向色"))
            props["趋向色"] = 0xffffff;
        if (!props.contains("文字"))
            props["文字"] = "";
    }
    QByteArray *asset(const QString &name) {
        if (name == "字体")
            return &fontData;
        if (name == "图片")
            return &picture;
        if (name == "创建声音")
            return &birth;
        if (name == "销毁声音")
            return &death;
        if (name == "碰撞声音")
            return &hit;
        return nullptr;
    }
    Item create(qint64 now) const {
        auto s = Item::create();
        s->fg = props["文本颜色"].toInt();
        s->text = props["文字"].toString();
        s->fontData = fontData;
        s->type = props["类型值"].toInt();
        s->layer = props["层次"].toInt();
        s->flip = props["翻转"].toInt();
        s->light = props["亮度"].toInt();
        s->opacity = qBound(0, props["透明度"].toInt(), 100);
        s->tint = props["趋向色"].toInt();
        s->tintAmount = props["趋向程度"].toInt();
        s->angle = normalized(props["角度"].toInt());
        s->follow = props["旋转跟随"].toBool();
        s->collide = props["允许碰撞"].toBool();
        s->scaleX = s->scaleY = qMax(1, props["缩放比"].toInt());
        s->hitSound = hit;
        s->destroySound = death;
        if (!s->text.isEmpty())
            s->setText(font());
        else {
            s->source = frames(picture, props["自动取透明色"].toBool() ? -2 : props["透明色"].toInt());
            s->transform();
        }
        auto life = props["生存时间"].toInt();
        if (life > 0)
            s->expires = now + life;
        int times = props["动画自动销毁"].toInt();
        s->play(now, props["播放动画"].toBool() ? times : -1, times > 0, 0, props["动画间隔时间"].toInt());
        return s;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), Qt::white);
        p.setPen(QColor("#888888"));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        auto img = create(0)->image();
        if (img.isNull())
            return;
        auto area = img.rect();
        area.moveCenter(rect().center());
        p.drawImage(area, img);
        p.setPen(Qt::red);
        p.drawRect(area.adjusted(-1, -1, 0, 0));
    }
};
constexpr double radian = 0.017453292519444445; // Same truncated multiplier as the original movement code.
struct Arrows {
    int id = 0, step = 10, interval = 10, effect = 0;
    int keys[6]{};
    bool avoid = false;
    qint64 next = 0;
};
struct Watch {
    int every;
    qint64 next;
};
class Stage final : public QWidget, public Scene {
    QMap<QString, EventHandler> handlers;
    QTimer timer;
    QElapsedTimer clock;
    qint64 now = 0, generation = 0;
    bool advancing = false, manual = false;
    int hover = -1, pressed = -1, modifiers = 0;
    QMap<int, Watch> watches;
    QSet<int> keys;
    Arrows arrows;

public:
    Stage(const QJsonObject &c, QWidget *parent, bool controlled) : QWidget(parent), manual(controlled) {
        background.setup(c, this);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        if (!manual) {
            clock.start();
            timer.setTimerType(Qt::PreciseTimer);
            connect(&timer, &QTimer::timeout, this, [this] { advance(clock.elapsed() - now); });
            timer.start(5);
        }
    }
    bool bind(const QString &key, EventHandler handler);
    QVariant call(int op, const QVariantList &args);
    void advance(qint64 ms);
    QImage renderScene(int fill = defaultColor);
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override {
        keys.clear();
        QWidget::focusOutEvent(event);
    }

private:
    bool live(const Item &s) const { return s && byId.value(s->id) == s; }
    int notify(const QString &key, QVariantList args) {
        auto f = handlers.value(key);
        return f ? f(&args) : -1;
    }
    void sortLayers();
    int insert(Item s);
    void remove(int id);
    int locate(QPoint pos) const;
    int find(const Item &s, QPoint pos, bool collidable, const QVariant &tag = {}) const;
    void angle(const Item &s, int value);
    int place(const Item &s, QPointF pos, bool detect);
    void frame(const Item &s);
    void motion(const Item &s, bool turning);
    void handleKeys();
};

bool Stage::bind(const QString &key, EventHandler handler) {
    static const auto events =
        QString(
            "物体左键被按下 物体右键被按下 物体左键被放开 物体右键被放开 双击物体 进入物体 "
            "离开物体 动画框鼠标位置改变 物体位置将改变 物体位置已改变 物体将销毁 碰撞到物体 碰撞到边界 越出边界 "
            "自动前进停止 自动旋转停止 动画播放完毕 监视键被按下")
            .split(' ');
    if (!events.contains(key))
        return false;
    handlers.insert(key, handler);
    return true;
}
QImage Stage::renderScene(int fill) {
    background.prepare(size());
    if (background.pixels.isNull())
        return {};
    auto result = background.pixels;
    if (fill != defaultColor)
        result.fill(rgbOf(fill));
    QPainter p(&result);
    for (auto &s : std::as_const(order)) {
        if (!s->visible || s->opacity >= 100)
            continue;
        auto img = s->image();
        if (!img.isNull()) {
            p.setOpacity((100 - s->opacity) / 100.);
            p.drawImage(s->at(), img);
        }
    }
    p.end();
    return result;
}
void Stage::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.drawImage(0, 0, renderScene());
    int border = background.border;
    if (!border)
        return;
    p.setPen(Qt::black);
    if (border == 5) {
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        return;
    }
    QStyleOptionFrame option;
    option.initFrom(this);
    option.lineWidth = border == 3 ? 1 : 2;
    option.state |= border == 2 ? QStyle::State_Raised : QStyle::State_Sunken;
    style()->drawPrimitive(QStyle::PE_Frame, &option, &p, this);
}
void Stage::sortLayers() {
    std::stable_sort(order.begin(), order.end(),
                     [](const Item &a, const Item &b) { return a->layer < b->layer; });
}
int Stage::insert(Item s) {
    if (!s || order.size() >= 100000)
        return -1;
    if (nextId < 1)
        nextId = 1;
    auto next = [](int n) {
        return n == INT_MAX ? 1 : n + 1;
    };
    while (byId.contains(nextId))
        nextId = next(nextId);
    s->id = nextId;
    nextId = next(nextId);
    s->removing = false;
    byId.insert(s->id, s);
    auto after = std::upper_bound(order.begin(), order.end(), s->layer,
                                  [](int z, const Item &item) { return z < item->layer; });
    order.insert(after, s);
    update();
    return s->id;
}
void Stage::remove(int id) {
    auto s = byId.value(id);
    if (!s || s->removing)
        return;
    s->removing = true;
    notify("物体将销毁", {id});
    if (!manual && live(s))
        playEffect(s->destroySound);
    if (!live(s))
        return;
    if (pressed == id)
        pressed = -1;
    if (hover == id)
        hover = -1;
    if (arrows.id == id)
        arrows = {};
    byId.remove(id);
    order.removeOne(s);
    update();
}
int Stage::locate(QPoint pos) const {
    for (auto it = order.crbegin(); it != order.crend(); ++it)
        if ((*it)->visible && (*it)->contains(pos))
            return (*it)->id;
    return -1;
}
int Stage::find(const Item &s, QPoint pos, bool collidable, const QVariant &tag) const {
    if (!s)
        return -1;
    for (auto it = order.crbegin(); it != order.crend(); ++it) {
        auto other = *it;
        if (other == s)
            continue;
        if (collidable && (!other->collide || s->layer != other->layer || s->type == other->type))
            continue;
        if (tag.isValid() && other->tag != tag.toString())
            continue;
        if (s->overlaps(pos, *other))
            return other->id;
    }
    return -1;
}
void Stage::angle(const Item &s, int value) {
    value = normalized(value);
    if (value == s->angle)
        return;
    s->angle = value;
    if (s->follow) {
        s->transform();
        update();
    }
}

int Stage::place(const Item &s, QPointF pos, bool detect) {
    const int id = s->id;
    auto old = s->at();
    pos = {qBound(-10000000., pos.x(), 10000000.), qBound(-10000000., pos.y(), 10000000.)};
    QPoint dest(int(pos.x()), int(pos.y()));
    if (old == dest) {
        s->position = pos;
        return 0;
    }
    if (notify("物体位置将改变", {id, dest.x(), dest.y()}) == 0 || !live(s))
        return 0;
    s->position = pos;
    update();
    notify("物体位置已改变", {id, dest.x(), dest.y()});
    if (!detect || !live(s) || old == s->at())
        return 0;
    auto edge = s->boundary(s->at(), rect());
    int result = edge < 0 ? 1 : edge ? 2 : 0;
    if (edge < 0)
        notify("越出边界", {id});
    else if (edge)
        notify("碰撞到边界", {id, old.x(), old.y(), edge});
    if (!live(s))
        return result;
    int hit = s->collide ? find(s, dest, true) : -1;
    if (hit > 0) {
        result |= 4;
        if (s->lastHit != hit) {
            s->lastHit = hit;
            if (!manual)
                playEffect(s->hitSound);
            notify("碰撞到物体", {id, old.x(), old.y(), hit});
        }
    } else
        s->lastHit = 0;
    return result;
}
void Stage::frame(const Item &s) {
    if (s->rendered.size() < 2) {
        s->next = 0;
        return;
    }
    if (++s->frame >= s->rendered.size()) {
        if (s->cycles > 0 && --s->cycles == 0) {
            s->next = 0;
            --s->frame;
            bool destroy = s->autoDestroy;
            notify("动画播放完毕", {s->id});
            if (live(s) && destroy && !s->next)
                remove(s->id);
            return;
        }
        s->frame = 0;
    }
    s->next = now + qMax<qint64>(1, qint64(s->rendered[s->frame].delay) + s->extra);
    if (s->frame == s->rendered.size() - 1)
        s->next += s->interval;
    update();
}
QPointF displacement(int degrees, double step) {
    return {std::sin(degrees * radian) * step, -std::cos(degrees * radian) * step};
}
void Stage::motion(const Item &s, bool turning) {
    auto &m = turning ? s->turn : s->move;
    if (!m.next)
        return;
    bool stop = m.end && now >= m.end;
    if (m.next <= now && (!m.end || m.next <= m.end)) {
        auto serial = m.serial;
        m.next = now + m.interval;
        double distance = std::abs(double(m.step));
        if (m.limit > 0)
            distance = qMin(distance, m.limit - m.travelled);
        m.travelled += distance;
        stop |= m.limit > 0 && m.travelled >= m.limit;
        double step = m.step < 0 ? -distance : distance;
        if (turning)
            angle(s, normalized(qint64(s->angle) + qint64(step)));
        else {
            QPointF pos;
            if (m.length > 0) {
                double length = std::fmod(m.travelled, m.length);
                if (m.repeat > 0 && m.travelled >= m.length * m.repeat) {
                    stop = true;
                    length = m.length;
                }
                if (length == 0 && m.travelled > 0)
                    length = m.length;
                auto t = m.path.percentAtLength(length);
                pos = m.origin + m.path.pointAtPercent(t);
                angle(s, qRound(90 - m.path.angleAtPercent(t)));
            } else
                pos = s->position + displacement(s->angle, step);
            int events = place(s, pos, true);
            // A position or collision callback can replace the motion, restore
            // a scene or destroy the object, including the one being advanced.
            if (!live(s) || serial != m.serial)
                return;
            if (events & 1)
                stop |= m.boundary == 2 || (!m.end && !m.limit && !m.length);
            if (events & 2)
                stop |= m.boundary == 1;
            if (events & 4)
                stop |= m.onHit;
        }
    }
    if (stop) {
        bool destroy = m.destroy;
        m = {};
        notify(turning ? "自动旋转停止" : "自动前进停止", {s->id});
        if (live(s) && destroy && !m.next)
            remove(s->id);
    }
}
void Stage::handleKeys() {
    if (keys.isEmpty())
        return;
    for (int code : watches.keys()) {
        auto it = watches.find(code);
        if (it != watches.end() && keys.contains(code) && it->next <= now) {
            it->next = now + it->every;
            notify("监视键被按下", {code, modifiers});
        }
    }
    auto s = byId.value(arrows.id);
    if (!s || arrows.next > now)
        return;
    auto held = [&](int i) {
        return keys.contains(arrows.keys[i]) ? 1 : 0;
    };
    int turn = held(5) - held(4);
    QPointF delta(held(3) - held(2), held(1) - held(0));
    if (!turn && delta.isNull())
        return;
    arrows.next = now + arrows.interval;
    if (turn)
        angle(s, normalized(s->angle + qint64(turn) * arrows.step));
    if (delta.isNull())
        return;
    auto pos = s->position + delta * arrows.step;
    auto img = s->image();
    pos.rx() = qBound(0., pos.x(), double(qMax(0, width() - img.width())));
    pos.ry() = qBound(0., pos.y(), double(qMax(0, height() - img.height())));
    if (arrows.avoid && find(s, pos.toPoint(), true) > 0)
        return;
    if (s->rendered.size() > 1) {
        if (arrows.effect == 1 && !s->next) {
            s->frame = 0;
            s->play(now, 1, false, s->extra, s->interval);
        }
        if (arrows.effect == 2)
            s->frame = (s->frame + 1) % s->rendered.size();
    }
    place(s, pos, true);
}
void Stage::advance(qint64 ms) {
    if (advancing || ms < 0)
        return;
    QScopedValueRollback<bool> guard(advancing, true);
    qint64 target = now + qMin<qint64>(ms, manual ? 3600000 : 60000);
    if (!manual && target - now > 100)
        now = target - 100;
    for (int steps = 0; steps < 100000; ++steps) {
        qint64 due = target + 1;
        auto consider = [&](qint64 t) {
            if (t > 0)
                due = qMin(due, t);
        };
        for (auto &s : std::as_const(order)) {
            consider(s->expires);
            consider(s->next);
            consider(s->turn.next);
            consider(s->turn.end);
            consider(s->move.next);
            consider(s->move.end);
        }
        if (!keys.isEmpty()) {
            for (auto key : std::as_const(keys))
                if (watches.contains(key))
                    consider(watches.value(key).next);
            if (arrows.id)
                consider(arrows.next);
        }
        if (due > target)
            break;
        now = qMax(now, due);
        if (!keys.isEmpty() && arrows.next <= now)
            arrows.next = 0;
        handleKeys();
        const auto current = order;
        for (auto &s : current) {
            if (!live(s))
                continue;
            if (s->expires && s->expires <= now) {
                remove(s->id);
                continue;
            }
            if (s->next && s->next <= now)
                frame(s);
            if (live(s))
                motion(s, true);
            if (live(s))
                motion(s, false);
        }
    }
    now = target;
}

void Stage::mousePressEvent(QMouseEvent *e) {
    auto id = locate(e->pos());
    if (e->button() == Qt::LeftButton) {
        pressed = id;
        if (id > 0)
            notify("物体左键被按下", {id});
    } else if (e->button() == Qt::RightButton && id > 0)
        notify("物体右键被按下", {id});
}
void Stage::mouseReleaseEvent(QMouseEvent *e) {
    auto id = locate(e->pos());
    if (e->button() == Qt::LeftButton) {
        auto down = pressed;
        pressed = -1;
        if (id > 0 || down > 0)
            notify("物体左键被放开", {id, down});
    } else if (e->button() == Qt::RightButton && id > 0)
        notify("物体右键被放开", {id});
}
void Stage::mouseDoubleClickEvent(QMouseEvent *e) {
    auto id = locate(e->pos());
    if (e->button() == Qt::LeftButton && id > 0)
        notify("双击物体", {id});
}
void Stage::mouseMoveEvent(QMouseEvent *e) {
    auto id = locate(e->pos());
    if (hover != id) {
        if (hover > 0)
            notify("离开物体", {hover, pressed});
        hover = id;
        if (hover > 0)
            notify("进入物体", {hover, pressed});
    }
    notify("动画框鼠标位置改变", {e->x(), e->y(), pressed});
}
void Stage::leaveEvent(QEvent *) {
    auto previous = hover;
    hover = -1;
    if (previous > 0)
        notify("离开物体", {previous, pressed});
}
static int flags(QKeyEvent *e) {
    return (e->modifiers().testFlag(Qt::ControlModifier) ? 1 : 0) |
           (e->modifiers().testFlag(Qt::ShiftModifier) ? 2 : 0) |
           (e->modifiers().testFlag(Qt::AltModifier) ? 4 : 0);
}
void Stage::keyPressEvent(QKeyEvent *e) {
    if (e->isAutoRepeat())
        return;
    auto code = virtualKey(e->key());
    keys.insert(code);
    modifiers = flags(e);
    if (watches.contains(code))
        watches[code].next = now;
    handleKeys();
}
void Stage::keyReleaseEvent(QKeyEvent *e) {
    if (!e->isAutoRepeat())
        keys.remove(virtualKey(e->key()));
    modifiers = flags(e);
}
void route(Motion &m, const QVariantList &values) {
    if (values.size() > 100000)
        return;
    int i = 0;
    auto num = [&] {
        return qBound(-1000000, values[i++].toInt(), 1000000);
    };
    auto point = [&] {
        int x = num();
        return QPointF(x, num());
    };
    while (i < values.size()) {
        int type = num();
        if (type == 0 && i + 2 <= values.size())
            m.path.lineTo(point());
        else if (type == 1 && i + 4 <= values.size()) {
            auto control = point();
            m.path.quadTo(control, point());
        } else
            break;
    }
    m.length = m.path.length();
}

QVariant Stage::call(int op, const QVariantList &args) {
    auto n = [&](int i, int d = 0) {
        return args.value(i).isValid() ? args[i].toInt() : d;
    };
    auto number = [&](int i, int d = 0) {
        return qBound(-10000000, n(i, d), 10000000);
    };
    auto pos = [&](int i, QPoint d = QPoint()) {
        return QPoint(number(i, d.x()), number(i + 1, d.y()));
    };
    auto id = n(0);
    auto s = byId.value(id);
    if (op >= 97 && op <= 115) {
        background.prepare(size());
        auto result = background.draw(op, args);
        update();
        return result;
    }
    switch (op) {
        case 35: {
            auto t = dynamic_cast<Template *>(args.value(0).value<QObject *>());
            auto item = t ? t->create(now) : Item::create();
            item->position = pos(1);
            item->visible = n(3, 1) != 0;
            item->tag = args.value(4).toString();
            if (t && !manual)
                playEffect(t->birth);
            return insert(item);
        }
        case 36:
            for (auto &v : args)
                remove(v.toInt());
            return {};
        case 37: {
            const auto old = order;
            for (auto &v : old)
                if (live(v))
                    remove(v->id);
            return {};
        }
        case 38:
            return order.size();
        case 39:
            return id >= 0 && id < order.size() ? order.at(id)->id : -1;
        case 40:
            return bool(s);
        case 76:
            arrows = {};
            if (s) {
                arrows.id = id;
                arrows.step = n(1, 10);
                arrows.interval = qMax(1, n(2, 10));
                arrows.avoid = n(3);
                arrows.effect = n(4);
                for (int i = 0; i < 6; ++i)
                    arrows.keys[i] = n(5 + i);
                if (arrows.keys[4] || arrows.keys[5]) {
                    s->follow = true;
                    s->transform();
                }
            }
            return {};
        case 78:
            return locate(pos(0));
        case 83: {
            auto r = QRect(pos(0), QSize(number(2), number(3))).intersected(rect());
            if (r.isEmpty())
                return QByteArray{};
            return bitmap(renderScene(n(4, defaultColor)).copy(r));
        }
        case 87:
            for (auto &item : std::as_const(order))
                if (item->tag == args.value(0).toString())
                    return item->id;
            return -1;
        case 88:
            return save();
        case 89:
            if (restore(args.value(0).toByteArray(), font())) {
                for (auto &item : std::as_const(order))
                    if (item->next)
                        item->play(now, 0, false, item->extra, item->interval);
                arrows = {};
                hover = pressed = -1;
                sortLayers();
                update();
            }
            return {};
        case 92:
            for (int i = 1; i < args.size(); ++i)
                watches.insert(n(i), Watch{qMax(1, n(0, 10)), now + 1});
            return {};
        case 93:
            watches.clear();
            return {};
        case 116:
            return keys.contains(n(0));
    }
    if (!s) {
        if (op == 80 || op == 81 || op == 85)
            return -1;
        if (op == 42 || op == 55)
            return QString{};
        return 0;
    }
    switch (op) {
        case 41:
            s->text = args.value(1).toString();
            if (args.value(2).isValid())
                s->fontData = args[2].toByteArray();
            s->fg = n(3, s->fg);
            s->frame = 0;
            s->next = 0;
            s->setText(font());
            break;
        case 42:
            return s->text;
        case 43:
            return s->fg;
        case 44:
            s->frame = 0;
            s->next = 0;
            s->source = frames(args.value(1).toByteArray(), n(2, -1));
            s->transform();
            break;
        case 45:
            s->light = n(1);
            s->transform();
            break;
        case 46:
            return s->light;
        case 47:
            s->tint = n(1, s->tint);
            s->tintAmount = qBound(0, n(2), 100);
            s->transform();
            break;
        case 48:
            s->opacity = qBound(0, n(1), 100);
            break;
        case 49:
            return s->opacity;
        case 50:
            s->layer = n(1);
            sortLayers();
            break;
        case 51:
            return s->layer;
        case 52:
            s->visible = n(1, 1);
            break;
        case 53:
            return s->visible;
        case 54:
            s->tag = args.value(1).toString();
            break;
        case 55:
            return s->tag;
        case 56:
            place(s, pos(1), n(3));
            break;
        case 57:
            return s->at().x();
        case 58:
            return s->at().y();
        case 59:
            return s->image().width();
        case 60:
            return s->image().height();
        case 61:
            s->collide = n(1);
            if (args.value(2).isValid())
                s->hitSound = args[2].toByteArray();
            break;
        case 62:
            s->destroySound = args.value(1).toByteArray();
            break;
        case 63:
            angle(s, n(1));
            break;
        case 64:
            return s->angle;
        case 65:
            angle(s, normalized(qint64(s->angle) + n(1)));
            break;
        case 66:
            s->follow = n(1);
            s->transform();
            break;
        case 67:
            return s->follow;
        case 68:
            place(s, s->position + displacement(s->angle, n(1)), true);
            break;
        case 69:
            if (n(1) > 0 && n(2, n(1)) > 0) {
                s->scaleX = n(1);
                s->scaleY = n(2, n(1));
                s->transform();
            }
            break;
        case 70:
            return s->scaleX;
        case 71:
            return s->scaleY;
        case 72:
        case 74: {
            auto &m = op == 72 ? s->move : s->turn;
            m = {};
            m.serial = ++generation;
            m.step = n(1);
            m.interval = qMax(1, n(2));
            m.next = now + m.interval;
            m.limit = std::abs(double(n(3)));
            if (n(4) > 0)
                m.end = now + n(4);
            if (op == 72) {
                m.onHit = n(5);
                m.boundary = n(6);
                m.destroy = n(7);
                m.repeat = qMax(0, n(9, 1));
                m.origin = s->position;
                route(m, args.value(8).toList());
            } else {
                s->follow = true;
                s->transform();
            }
            break;
        }
        case 73:
        case 75: {
            auto &m = op == 73 ? s->move : s->turn;
            if (m.next) {
                bool destroy = m.destroy;
                m = {};
                notify(op == 73 ? "自动前进停止" : "自动旋转停止", {id});
                if (live(s) && destroy && !m.next)
                    remove(id);
            }
            break;
        }
        case 77:
            s->play(now, n(1), n(2), n(3), n(4));
            break;
        case 79: {
            auto other = byId.value(n(1));
            return other && s->overlaps(s->at(), *other);
        }
        case 80:
            return find(s, pos(1, s->at()), n(4), args.value(3));
        case 81:
            return s->boundary(pos(1, s->at()), rect());
        case 82:
            return s->touches(pos(1, s->at()), QRect(pos(3), QSize(number(5, 1), number(6, 1))));
        case 84: {
            auto other = byId.value(n(1));
            if (!other || other->rendered.isEmpty())
                break;
            auto img = other->rendered.first().image;
            auto offset = pos(2);
            auto area = s->source.value(0).image.rect().united(img.rect().translated(offset));
            if (area.isEmpty() ||
                qint64(area.width()) * area.height() * qMax(1, s->source.size()) > 32000000)
                break;
            if (s->source.isEmpty())
                s->source.append(Frame{});
            for (auto &frame : s->source) {
                auto merged = checkedImage(area.size(), QImage::Format_ARGB32);
                if (merged.isNull())
                    break;
                merged.fill(Qt::transparent);
                QPainter p(&merged);
                p.drawImage(-area.topLeft(), frame.image);
                p.drawImage(offset - area.topLeft(), img);
                p.end();
                frame.image = merged;
            }
            s->transform();
            break;
        }
        case 85: {
            auto item = Item::create(*s);
            item->position = pos(1, s->at());
            item->visible = n(3, s->visible);
            item->lastHit = 0;
            if (args.value(4).isValid())
                item->tag = args[4].toString();
            return insert(item);
        }
        case 86:
            s->expires = n(1) > 0 ? now + n(1) : 0;
            break;
        case 90:
            s->type = n(1);
            break;
        case 91:
            return s->type;
        case 94:
            if (!s->rendered.isEmpty())
                s->frame = (s->frame + 1) % s->rendered.size();
            break;
        case 95:
            s->flip = qBound(0, n(1), 3);
            s->transform();
            break;
        case 96:
            return s->flip;
        case 117: {
            auto extra = frames(args.value(1).toByteArray(), n(2, -1));
            if (extra.isEmpty())
                break;
            auto img = extra.first();
            img.delay = qMax(1, n(3, 10));
            if (!s->source.isEmpty()) {
                auto size = s->source.first().image.size();
                if (qint64(size.width()) * size.height() * (s->source.size() + 1) > 32000000 ||
                    s->source.size() >= 4096)
                    break;
                if (size != img.image.size())
                    img.image = img.image.scaled(size);
            }
            s->source << img;
            s->transform();
            break;
        }
        default:
            error("未知动画命令 " + QString::number(op));
    }
    update();
    return {};
}

} // namespace
QWidget *makeAnimation(const QString &kind, const QJsonObject &settings, QWidget *parent, bool manual) {
    if (kind == "动画框")
        return new Stage(settings, parent, manual);
    if (kind == "动画物体")
        return new Template(settings, parent);
    return nullptr;
}
bool bindAnimation(QObject *obj, const QString &event, EventHandler handler) {
    if (auto stage = dynamic_cast<Stage *>(obj))
        return stage->bind(event, handler);
    return false;
}
std::optional<QString> readAnimation(QObject *obj, const QString &key) {
    if (auto stage = dynamic_cast<Stage *>(obj)) {
        if (auto v = stage->background.attribute(key))
            return QString::number(*v);
    } else if (auto t = dynamic_cast<Template *>(obj)) {
        if (key == "文字")
            return t->props[key].toString();
        static const auto fields =
            QString("文本颜色 自动取透明色 透明色 播放动画 动画间隔时间 动画自动销毁 趋向色 趋向程度 亮度 "
                    "透明度 缩放比 层次 角度 旋转跟随 翻转 生存时间 允许碰撞 类型值")
                .split(' ');
        if (fields.contains(key)) {
            auto v = t->props.value(key);
            return v.isBool() ? QString(v.toBool() ? "真" : "假") : QString::number(v.toInt());
        }
    }
    return std::nullopt;
}
std::optional<QByteArray> animationBytes(QObject *obj, const QString &key) {
    if (auto stage = dynamic_cast<Stage *>(obj)) {
        if (key == "背景图片")
            return stage->background.background;
        if (key == "字体")
            return stage->background.fontData;
    }
    if (auto t = dynamic_cast<Template *>(obj))
        if (auto value = t->asset(key))
            return *value;
    return std::nullopt;
}
bool writeAnimation(QObject *obj, const QString &key, const QVariant &value) {
    if (auto t = dynamic_cast<Template *>(obj)) {
        if (auto p = t->asset(key)) {
            *p = value.toByteArray();
            return true;
        }
        if (!readAnimation(obj, key))
            return false;
        if (key == "文字")
            t->props[key] = value.toString();
        else if (t->props.value(key).isBool())
            t->props[key] = value == "真" || value.toInt() != 0;
        else
            t->props[key] = value.toInt();
        return true;
    }
    if (auto stage = dynamic_cast<Stage *>(obj)) {
        auto &b = stage->background;
        if (key == "字体") {
            b.fontData = value.toByteArray();
            b.font = logFont(b.fontData, stage->font());
        } else if (key == "背景图片") {
            b.background = value.toByteArray();
            b.picture = decodeImage(b.background);
        } else if (auto field = b.attribute(key))
            *field = value.toInt();
        else
            return false;
        if (key == "背景图片" || key == "背景颜色" || key == "显示方式")
            b.pixels = {};
        stage->update();
        return true;
    }
    return false;
}
std::optional<QVariant> animationCommand(QObject *obj, int op, const QVariantList &args) {
    if (auto stage = dynamic_cast<Stage *>(obj))
        return stage->call(op, args);
    if (auto t = dynamic_cast<Template *>(obj)) {
        auto item = t->create(0);
        auto img = item->source.value(0).image;
        return QVariant(op == 33 ? img.width() : img.height());
    }
    return std::nullopt;
}
QImage animationPixels(QObject *obj) {
    if (auto stage = dynamic_cast<Stage *>(obj))
        return stage->renderScene();
    return {};
}
void advanceAnimation(QObject *obj, int ms) {
    if (auto stage = dynamic_cast<Stage *>(obj))
        return stage->advance(ms);
    error("不是动画框");
}
} // namespace e::rt
