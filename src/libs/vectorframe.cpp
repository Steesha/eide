#include "vectorframe.hpp"
#include "vectorframe_swf.hpp"
#include "drawing.hpp"
#include "media.hpp"

namespace e::rt::vec {
namespace {
// A fill may have several disconnected contours or holes. Follow matching
// endpoints, reversing one side of each shared edge, without losing curves.
QPainterPath contours(const QVector<Edge> &edges, bool fill) {
    auto point = [](QPoint p) {
        return (quint64(quint32(p.x())) << 32) | quint32(p.y());
    };
    QHash<quint64, QVector<int>> starts;
    for (int i = edges.size() - 1; i >= 0; --i)
        starts[point(edges[i].from)].append(i);
    QBitArray seen(edges.size());
    QPainterPath path;
    for (int i = 0; i < edges.size(); ++i) {
        if (seen.testBit(i))
            continue;
        int at = i;
        path.moveTo(edges[i].from);
        for (;;) {
            seen.setBit(at);
            const auto &edge = edges[at];
            if (edge.quadratic)
                path.quadTo(edge.control, edge.to);
            else
                path.lineTo(edge.to);
            if (edge.to == edges[i].from)
                break;
            auto &matches = starts[point(edge.to)];
            while (!matches.isEmpty() && seen.testBit(matches.last()))
                matches.removeLast();
            if (matches.isEmpty())
                break;
            at = matches.takeLast();
        }
        if (fill)
            path.closeSubpath();
    }
    return path;
}
void buildPaths(Element &e) {
    QMap<int, QVector<Edge>> lines, fills;
    for (auto edge : std::as_const(e.edges)) {
        if (edge.line >= 0)
            lines[edge.line].append(edge);
        if (edge.left == edge.right)
            continue;
        if (edge.right >= 0)
            fills[edge.right].append(edge);
        if (edge.left >= 0) {
            std::swap(edge.from, edge.to);
            fills[edge.left].append(edge);
        }
    }
    for (auto i = fills.cbegin(); i != fills.cend(); ++i)
        e.fills[i.key()] = contours(i.value(), true);
    for (auto i = lines.cbegin(); i != lines.cend(); ++i)
        e.lines[i.key()] = contours(i.value(), false);
    e.edges.clear();
}
struct PaintItem {
    int key = 0, owner = 0;
    QTransform world;
    Xform color;
    QPainterPath clip;
    bool clipped = false;
    QRectF bounds;
};
Xform compose(const Xform &outer, const Xform &inner, int alpha) {
    Xform combined;
    for (int i = 0; i < 4; ++i) {
        auto limit = [](qint64 n) {
            return int(qBound<qint64>(-65536, n, 65536));
        };
        combined.multiply[i] = limit(qint64(inner.multiply[i]) * outer.multiply[i] / 256);
        combined.add[i] = limit(qint64(inner.add[i]) * outer.multiply[i] / 256 + outer.add[i]);
    }
    combined.multiply[3] = combined.multiply[3] * alpha / 100;
    return combined;
}
QBrush brush(const Movie &movie, const Fill &fill, const Xform &color) {
    if (!fill.type)
        return color.apply(fill.color);
    if (fill.type >= 64) {
        QBrush tile(movie.images.value(fill.bitmap));
        tile.setTransform(fill.texture);
        return tile;
    }
    auto gradient = [&](QGradient g) {
        for (const auto &stop : fill.stops)
            g.setColorAt(qBound(0, stop.first, 255) / 255., color.apply(stop.second));
        QBrush result(g);
        result.setTransform(fill.matrix);
        return result;
    };
    if (fill.type == 16)
        return gradient(QLinearGradient(-16384, 0, 16384, 0));
    return gradient(QRadialGradient(0, 0, 16384));
}
int modifiers(Qt::KeyboardModifiers keys) {
    return (keys & Qt::ControlModifier ? 1 : 0) | (keys & Qt::ShiftModifier ? 2 : 0) |
           (keys & Qt::AltModifier ? 4 : 0);
}
int safePixel(qreal v) {
    return qRound(qBound(-1.e7, v, 1.e7));
}
QRect pixelRect(QRectF r) {
    return {safePixel(r.x()), safePixel(r.y()), safePixel(r.width()), safePixel(r.height())};
}
QTransform positioned(const Element &e, const QTransform &world) {
    QTransform adjust;
    adjust.rotate(e.angle);
    adjust.scale(e.scaleX / 100. * e.stretch.x(), e.scaleY / 100. * e.stretch.y());
    return adjust * world * QTransform::fromTranslate(e.offset.x(), e.offset.y());
}
} // namespace

class VectorFrame;
struct Handle final : NativeObject {
    QPointer<VectorFrame> widget;
    std::weak_ptr<Movie> movie;
    int key = 0, frame = -1, layer = -1;
    QByteArray pcm;
    int rate = 0, bits = 0, channels = 0;
    Handle() = default;
    Handle(VectorFrame *w, int key);
    NativeObject *clone() const override { return new Handle(*this); }
    Element *get() const;
    Frame *getFrame() const;
    Layer *getLayer() const;
    Field *edit() const;
    void refresh(bool repaint = true) const;
    bool changeSize(int dimension, int number, bool repaint);
    bool scale(bool horizontal, int number, bool repaint);
    QRect bounds() const;
    Item *button(int state, int index, Kind kind);
    Handle *part(int state, int index, Kind kind);
    bool setPart(int state, int index, Kind kind, Handle *other);
};
class VectorFrame final : public QWidget {
    QTimer timer;
    QElapsedTimer clock;
    int hover = 0, pressed = 0;
    bool dirty = true, syncing = false;
    QSize canvasSize;
    QHash<int, QRectF> geometryByKey;
    QVector<PaintItem> items;
    QMap<int, QWidget *> fields;
    int budget = 0;
    QSet<int> ancestry;
    QTransform stageTransform() const;
    QRectF collect(int key, const PaintItem &parent, const Item &source, bool visible);
    void syncEditors();
    QWidget *editor(int key, Field &v);
    void syncText(QWidget *field, int key);
    void recalc();
    void tick();
    int hit(QPoint pos);
    bool notify(const QString &event, QVariantList args);
    bool mouse(const QString &event, QPoint pos, Qt::KeyboardModifiers mods, int key);
    bool focus(const QString &event, int key);
    bool key(QKeyEvent *ev, int target);
    void track(QPoint pos, Qt::KeyboardModifiers mods);
    int lookup(const QVariant &id, Kind kind = Invalid);
    int copy(Handle *h, int sprite, int frame, int layer);
    bool remove(int key, int sprite, int frame, int layer);
    bool reorder(int key, int sprite, int frame, int order);
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override { refresh(); }
    void mousePressEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

public:
    std::shared_ptr<Movie> movie;
    QMap<QString, EventHandler> events;
    int cycle = -1;
    QString fileName;
    VectorFrame(const QJsonObject &settings, QWidget *parent);
    ~VectorFrame() override;
    bool load(const QByteArray &bytes);
    bool open(const QString &name);
    void setCycle(int ms);
    void reschedule();
    bool jump(int key, int frame);
    void refresh(bool paint = true) {
        dirty = true;
        if (paint)
            update();
    }
    QRect extent(int key) {
        recalc();
        return pixelRect(geometryByKey.value(key));
    }
    void focusEdit(int key) {
        recalc();
        if (auto w = fields.value(key))
            w->setFocus();
    }
    std::optional<QVariant> command(int op, const QVariantList &args);
};

VectorFrame::VectorFrame(const QJsonObject &settings, QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, [this] { tick(); });
    const auto raw = QByteArray::fromBase64(settings.value("原属性").toString().toLatin1());
    if (raw.size() == 16 && qFromLittleEndian<qint32>(raw.constData()) == 2)
        setCycle(qFromLittleEndian<qint32>(raw.constData() + 12));
    if (settings.contains("时钟周期"))
        setCycle(settings.value("时钟周期").toVariant().toInt());
    auto path = settings.value("动画文件名").toString();
    if (!path.isEmpty())
        open(path);
}
VectorFrame::~VectorFrame() {
    events.clear();
    syncing = true;
    for (auto *field : std::as_const(fields)) {
        field->removeEventFilter(this);
        field->disconnect(this);
    }
}
bool VectorFrame::load(const QByteArray &bytes) {
    try {
        auto next =
            std::make_shared<Movie>(bytes.startsWith("EVA ") ? readEva(bytes) : SwfReader{}.read(bytes));
        for (auto &e : next->elements)
            if (e.kind() == Shape)
                buildPaths(e);
        movie = std::move(next);
    } catch (const BadData &) {
        return false;
    }
    syncing = true;
    for (auto *w : std::as_const(fields)) {
        w->removeEventFilter(this);
        if (auto multi = qobject_cast<QPlainTextEdit *>(w))
            multi->viewport()->removeEventFilter(this);
        w->disconnect(this);
        w->hide();
        w->deleteLater();
    }
    fields.clear();
    syncing = false;
    hover = pressed = 0;
    fileName.clear();
    refresh();
    reschedule();
    return true;
}
bool VectorFrame::open(const QString &name) {
    QFile file(name);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) || file.size() > maxBytes)
        return false;
    if (!load(file.read(maxBytes + 1)))
        return false;
    fileName = name;
    return true;
}
void VectorFrame::setCycle(int ms) {
    cycle = qMax(-1, ms);
    reschedule();
}
void VectorFrame::reschedule() {
    timer.stop();
    if (!movie || cycle == 0)
        return;
    int interval = 0;
    for (const auto &e : std::as_const(movie->elements)) {
        if (!e.active || e.kind() != Sprite || !e.playing || e.frames.isEmpty() || e.fps <= 0)
            continue;
        if (e.frames.size() == 1 && e.repeat < 0 && !events.contains("一帧被加载后"))
            continue;
        int ms = qMax(1, 1000 / e.fps);
        if (!interval || ms < interval)
            interval = ms;
    }
    if (interval) {
        clock.start();
        timer.start(cycle > 0 ? cycle : interval);
    }
}
void VectorFrame::tick() {
    if (!movie)
        return;
    auto doc = movie;
    qint64 elapsed = qMax<qint64>(1, clock.restart());
    auto keys = doc->groups[Sprite];
    bool stop = false;
    for (int key : keys) {
        auto *e = doc->find(key);
        if (!e || !e->playing || e->frames.isEmpty() || e->fps <= 0)
            continue;
        auto period = qMax(1, 1000 / e->fps);
        e->elapsed += elapsed;
        if (cycle < 0 && e->elapsed < period)
            continue;
        e->elapsed %= period;
        if (++e->current >= e->frames.size()) {
            if (e->repeat >= 0 && e->played >= e->repeat) {
                e->current = e->frames.size() - 1;
                e->playing = false;
                stop = true;
                continue;
            }
            if (e->repeat >= 0)
                ++e->played;
            e->current = 0;
        }
        refresh();
        notify("一帧被加载后", {e->id, e->current});
        if (movie != doc)
            return;
    }
    if (stop)
        reschedule();
}
bool VectorFrame::jump(int key, int frame) {
    auto *e = movie ? movie->find(key) : nullptr;
    if (!e || frame < 0 || frame >= e->frames.size())
        return false;
    const bool changed = e->current != frame;
    e->current = frame;
    e->elapsed = 0;
    refresh();
    if (changed)
        notify("一帧被加载后", {e->id, frame});
    return true;
}
QTransform VectorFrame::stageTransform() const {
    const auto &stage = movie->stage;
    qreal scale = qMin(width() / stage.width(), height() / stage.height());
    qreal x = (width() - qRound(stage.width() * scale)) / 2;
    qreal y = (height() - qRound(stage.height() * scale)) / 2;
    return QTransform(scale, 0, 0, scale, x - stage.left() * scale, y - stage.top() * scale);
}
QRectF VectorFrame::collect(int key, const PaintItem &parent, const Item &source, bool visible) {
    if (budget <= 0 || ancestry.size() >= 32 || ancestry.contains(key))
        return {};
    auto *e = movie->find(key);
    if (!e)
        return {};
    --budget;
    ancestry.insert(key);
    PaintItem node = parent;
    node.key = key;
    node.world = positioned(*e, source.transform.matrix * parent.world);
    node.color = compose(parent.color, source.transform, e->alpha);
    visible = visible && source.visible && e->visible;
    QRectF bounds;
    if (e->kind() == Shape || e->kind() == Edit) {
        bounds = node.world.mapRect(e->bounds);
        if (std::isfinite(bounds.width()) && bounds.width() < 1.e8 && bounds.height() < 1.e8 &&
            qAbs(bounds.x()) < 1.e8 && qAbs(bounds.y()) < 1.e8) {
            node.bounds = bounds;
            if (visible)
                items.append(node);
        } else
            bounds = {};
    } else if (e->kind() == Button) {
        node.owner = key;
        const int state = pressed == key ? 2 : (hover == key ? 1 : 0);
        const auto &display = e->states[state].isEmpty() ? e->states[0] : e->states[state];
        for (const auto &part : display) {
            if (budget <= 0)
                break;
            bounds |= collect(part.key, node, part, visible);
        }
    } else if (e->current >= 0 && e->current < e->frames.size()) {
        const auto &frame = e->frames.at(e->current);
        QVector<const Layer *> layers;
        for (const auto &layer : frame)
            layers.append(&layer);
        std::stable_sort(layers.begin(), layers.end(), [](auto a, auto b) { return a->depth < b->depth; });
        int lastMask = -1;
        PaintItem clipped = node;
        for (auto layer : std::as_const(layers)) {
            if (budget <= 0)
                break;
            if (layer->depth > lastMask)
                clipped = node;
            bool mask = layer->clip > layer->depth;
            QPainterPath region;
            for (const auto &part : layer->items) {
                if (budget <= 0)
                    break;
                if (mask) {
                    if (auto shape = movie->find(part.key)) {
                        auto t = positioned(*shape, part.transform.matrix * node.world);
                        for (const auto &path : std::as_const(shape->fills))
                            region.addPath(t.map(path));
                    }
                }
                auto rect = collect(part.key, clipped, part, visible && !mask);
                if (!mask)
                    bounds |= rect;
            }
            if (mask) {
                clipped.clip = node.clipped ? node.clip.intersected(region) : region;
                clipped.clipped = true;
                lastMask = layer->clip;
            }
        }
    }
    ancestry.remove(key);
    if (!geometryByKey.contains(key))
        geometryByKey[key] = bounds;
    return bounds;
}
void VectorFrame::recalc() {
    if (!movie || syncing || (!dirty && canvasSize == size()))
        return;
    dirty = false;
    canvasSize = size();
    geometryByKey.clear();
    items.clear();
    PaintItem top;
    top.world = stageTransform();
    budget = 50000;
    collect(root, top, {}, true);
    syncEditors();
}
void VectorFrame::paintEvent(QPaintEvent *) {
    recalc();
    QPainter p(this);
    p.fillRect(rect(), movie ? movie->elements[root].background : palette().base().color());
    if (!movie)
        return;
    p.setRenderHint(QPainter::Antialiasing);
    for (const auto &node : std::as_const(items)) {
        auto *e = movie->find(node.key);
        if (!e || e->kind() != Shape)
            continue;
        p.save();
        if (node.clipped)
            p.setClipPath(node.clip);
        p.setWorldTransform(node.world);
        for (auto it = e->fills.cbegin(); it != e->fills.cend(); ++it)
            p.fillPath(it.value(), brush(*movie, movie->fills.at(it.key()), node.color));
        for (auto it = e->lines.cbegin(); it != e->lines.cend(); ++it) {
            const auto &line = movie->lines.at(it.key());
            QPen pen(node.color.apply(line.color), qBound(0, line.width, 104856) * .625, Qt::SolidLine,
                     Qt::RoundCap, Qt::RoundJoin);
            p.strokePath(it.value(), pen);
        }
        p.restore();
    }
}

namespace {
int offset(const QString &s, int bytes) {
    if (bytes <= 0)
        return 0;
    const auto raw = ansi(s);
    if (bytes >= raw.size())
        return s.size();
    int i = 0, pos = 0;
    while (i < bytes) {
        const auto lead = uchar(raw[i]);
        if (lead < 0x80) {
            ++pos;
            ++i;
            continue;
        }
        const bool wide = i + 1 < raw.size() && uchar(raw[i + 1]) >= 0x30 && uchar(raw[i + 1]) <= 0x39;
        const int span = wide ? 4 : 2;
        if (bytes - i < span)
            break;
        pos += span / 2;
        i += span;
    }
    return qMin(s.size(), pos);
}
QString limited(const Field &v, QString s) {
    if (!(v.flags & 0x2000)) {
        s.remove('\r');
        s.remove('\n');
    }
    if (v.limit > 0 && s.size() > v.limit)
        s.truncate(v.limit);
    return s;
}
} // namespace
QWidget *VectorFrame::editor(int id, Field &v) {
    auto field = fields.value(id);
    const bool multi = (v.flags & 0x2000) && !(v.flags & 0x1000);
    if (field && bool(qobject_cast<QPlainTextEdit *>(field)) == multi)
        return field;
    if (field) {
        field->removeEventFilter(this);
        if (auto edit = qobject_cast<QPlainTextEdit *>(field))
            edit->viewport()->removeEventFilter(this);
        field->disconnect(this);
        field->hide();
        field->deleteLater();
    }
    if (multi) {
        auto edit = new QPlainTextEdit(this);
        field = edit;
        edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        edit->document()->setDocumentMargin(0);
        edit->viewport()->setProperty("vectorKey", id);
        edit->viewport()->installEventFilter(this);
        edit->viewport()->setMouseTracking(true);
        auto sync = [this, id, field] {
            syncText(field, id);
        };
        connect(edit, &QPlainTextEdit::textChanged, this, sync);
        connect(edit, &QPlainTextEdit::cursorPositionChanged, this, sync);
        connect(edit, &QPlainTextEdit::selectionChanged, this, sync);
    } else {
        auto edit = new QLineEdit(this);
        field = edit;
        auto sync = [this, id, field] {
            syncText(field, id);
        };
        connect(edit, &QLineEdit::textChanged, this, sync);
        connect(edit, &QLineEdit::cursorPositionChanged, this, sync);
        connect(edit, &QLineEdit::selectionChanged, this, sync);
    }
    fields[id] = field;
    field->setProperty("vectorKey", id);
    field->installEventFilter(this);
    field->setMouseTracking(true);
    return field;
}
void VectorFrame::syncText(QWidget *field, int id) {
    if (syncing || !movie)
        return;
    auto *e = movie->find(id);
    if (!e)
        return;
    auto &v = e->field;
    QString value;
    if (auto line = qobject_cast<QLineEdit *>(field)) {
        value = line->text();
        v.position = line->cursorPosition();
        v.anchor = v.position;
        if (line->hasSelectedText()) {
            int start = line->selectionStart();
            v.anchor = start == v.position ? start + line->selectedText().size() : start;
        }
    } else if (auto edit = qobject_cast<QPlainTextEdit *>(field)) {
        value = edit->toPlainText();
        auto cursor = edit->textCursor();
        v.position = cursor.position();
        v.anchor = cursor.anchor();
    }
    v.value = limited(v, value);
    v.position = qMin(v.position, v.value.size());
    v.anchor = qMin(v.anchor, v.value.size());
    bool reset = v.value != value || ((v.flags & 16) && v.anchor != v.position);
    if (v.flags & 16)
        v.anchor = v.position;
    if (reset) {
        refresh();
        recalc();
    }
}
void VectorFrame::syncEditors() {
    QScopedValueRollback<bool> guard(syncing, true);
    QSet<int> visible;
    for (const auto &node : std::as_const(items)) {
        auto *e = movie->find(node.key);
        if (!e || e->kind() != Edit || visible.contains(node.key))
            continue;
        QRect r = pixelRect(node.bounds);
        if (r.isEmpty() || !r.intersects(rect()) || r.width() > 65536 || r.height() > 65536)
            continue;
        visible.insert(node.key);
        auto &v = e->field;
        QWidget *w = editor(node.key, v);
        w->setGeometry(r);
        w->setProperty("vectorOwner", node.owner);
        if (node.clipped)
            w->setMask(QRegion(node.clip.toFillPolygon().toPolygon()).translated(-r.topLeft()));
        else
            w->clearMask();
        QPalette palette = w->palette();
        palette.setColor(QPalette::Base, v.paper);
        palette.setColor(QPalette::Text, node.color.apply(v.ink));
        w->setPalette(palette);
        QFont font(v.family);
        qreal scale = std::hypot(node.world.m21(), node.world.m22());
        font.setPixelSize(qBound(1, safePixel(v.height * scale), 4096));
        font.setBold(v.attributes & 1);
        font.setItalic(v.attributes & 2);
        font.setUnderline(v.attributes & 4);
        font.setStrikeOut(v.attributes & 8);
        w->setFont(font);
        Qt::Alignment alignment =
            v.align == 1 ? Qt::AlignRight : (v.align == 2 ? Qt::AlignHCenter : Qt::AlignLeft);
        v.position = qBound(0, v.position, v.value.size());
        v.anchor = qBound(0, v.anchor, v.value.size());
        if (auto line = qobject_cast<QLineEdit *>(w)) {
            line->setFrame(v.flags & 8);
            line->setReadOnly(v.flags & 0x800);
            line->setEchoMode(v.flags & 0x1000 ? QLineEdit::Password : QLineEdit::Normal);
            line->setAlignment(alignment | Qt::AlignVCenter);
            line->setMaxLength(v.limit > 0 ? v.limit : 1024 * 1024);
            line->setTextMargins(qBound(0, safePixel(v.left * scale), 32768), 0,
                                 qBound(0, safePixel(v.right * scale), 32768), 0);
            if (line->text() != v.value)
                line->setText(v.value);
            if (v.anchor != v.position)
                line->setSelection(v.anchor, v.position - v.anchor);
            else {
                line->deselect();
                line->setCursorPosition(v.position);
            }
        } else if (auto edit = qobject_cast<QPlainTextEdit *>(w)) {
            edit->setFrameShape(v.flags & 8 ? QFrame::Box : QFrame::NoFrame);
            edit->setReadOnly(v.flags & 0x800);
            edit->setLineWrapMode(v.flags & 0x4000 ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
            auto option = edit->document()->defaultTextOption();
            option.setAlignment(alignment);
            edit->document()->setDefaultTextOption(option);
            if (edit->toPlainText() != v.value)
                edit->setPlainText(v.value);
            QTextCursor cursor(edit->document());
            int last = edit->document()->characterCount() - 1;
            cursor.setPosition(qMin(last, v.anchor));
            cursor.setPosition(qMin(last, v.position), QTextCursor::KeepAnchor);
            edit->setTextCursor(cursor);
        }
        w->setAttribute(Qt::WA_TransparentForMouseEvents, node.owner != 0);
        w->show();
        w->raise();
    }
    for (auto it = fields.cbegin(); it != fields.cend(); ++it)
        if (!visible.contains(it.key()))
            it.value()->hide();
}
int VectorFrame::hit(QPoint pos) {
    recalc();
    if (!movie)
        return 0;
    for (auto it = items.crbegin(); it != items.crend(); ++it) {
        if (!it->bounds.contains(pos) || (it->clipped && !it->clip.contains(pos)))
            continue;
        if (it->owner)
            return it->owner;
        auto *e = movie->find(it->key);
        if (!e)
            continue;
        if (e->kind() != Shape || e->fills.isEmpty())
            return it->key;
        bool ok = false;
        QPointF local = it->world.inverted(&ok).map(QPointF(pos));
        if (ok)
            for (const auto &path : std::as_const(e->fills))
                if (path.contains(local))
                    return it->key;
    }
    return 0;
}
bool VectorFrame::notify(const QString &event, QVariantList args) {
    if (syncing)
        return false;
    auto callback = events.value(event);
    // The control's SDK returns true to continue normal event processing.
    // A Qt event filter returns true when it consumes the event.
    return callback && callback(&args) == 0;
}
bool VectorFrame::focus(const QString &event, int id) {
    auto *e = movie ? movie->find(id) : nullptr;
    return e && e->kind() == Edit && notify(event, {int(e->kind()), e->id, e->name});
}
bool VectorFrame::mouse(const QString &event, QPoint pos, Qt::KeyboardModifiers mods, int id) {
    auto *e = movie ? movie->find(id) : nullptr;
    if (!e)
        return false;
    if ((event == "组件鼠标进入" || event == "组件鼠标离开") && e->kind() != Button)
        return false;
    QVariantList values{modifiers(mods), int(e->kind()), e->id, e->name};
    if (event != "组件鼠标进入" && event != "组件鼠标离开")
        values = QVariantList{pos.x(), pos.y()} + values;
    return notify(event, values);
}
bool VectorFrame::key(QKeyEvent *ev, int target) {
    auto doc = movie;
    auto *e = doc ? doc->find(target) : nullptr;
    if (!e || e->kind() != Edit)
        return false;
    const bool down = ev->type() == QEvent::KeyPress;
    bool handled = notify(down ? "组件按下某键" : "组件放开某键",
                          {virtualKey(ev->key()), modifiers(ev->modifiers()), e->id, e->name});
    if (down && !handled && movie == doc)
        for (auto ch : ev->text()) {
            if (movie != doc)
                break;
            handled |= notify("组件字符输入", {int(ch.unicode()), e->id, e->name});
        }
    return handled;
}
void VectorFrame::track(QPoint pos, Qt::KeyboardModifiers mods) {
    auto previous = hover;
    int id = hit(pos);
    if (previous == id)
        return;
    hover = id;
    refresh();
    auto doc = movie;
    mouse("组件鼠标离开", pos, mods, previous);
    if (movie == doc)
        mouse("组件鼠标进入", pos, mods, id);
}
void VectorFrame::mousePressEvent(QMouseEvent *event) {
    auto id = hit(event->pos());
    auto doc = movie;
    if (mouse(event->button() == Qt::RightButton ? "组件鼠标右键被按下" : "组件鼠标左键被按下",
              event->pos(), event->modifiers(), id) ||
        movie != doc)
        return;
    if (event->button() != Qt::LeftButton)
        return;
    pressed = id;
    refresh();
}
void VectorFrame::mouseReleaseEvent(QMouseEvent *event) {
    int id = pressed ? pressed : hit(event->pos());
    pressed = 0;
    refresh();
    mouse(event->button() == Qt::RightButton ? "组件鼠标右键被放开" : "组件鼠标左键被放开", event->pos(),
          event->modifiers(), id);
}
void VectorFrame::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton)
        mouse("组件鼠标左键被双击", event->pos(), event->modifiers(), hit(event->pos()));
}
void VectorFrame::mouseMoveEvent(QMouseEvent *event) {
    track(event->pos(), event->modifiers());
    mouse("组件鼠标被移动", event->pos(), event->modifiers(), hover);
}
void VectorFrame::leaveEvent(QEvent *) {
    track({-1, -1}, QApplication::keyboardModifiers());
}
bool VectorFrame::eventFilter(QObject *object, QEvent *event) {
    if (syncing || !movie)
        return false;
    int id = object->property("vectorKey").toInt();
    switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
            return key(static_cast<QKeyEvent *>(event), id);
        case QEvent::FocusIn:
            return focus("组件获得焦点", id);
        case QEvent::FocusOut:
            return focus("组件失去焦点", id);
        case QEvent::Wheel: {
            auto *ev = static_cast<QWheelEvent *>(event);
            return notify("组件鼠标滚轮被滚动", {ev->angleDelta().y(), modifiers(ev->modifiers())});
        }
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick: {
            auto *ev = static_cast<QMouseEvent *>(event);
            auto *w = static_cast<QWidget *>(object);
            if (qobject_cast<QPlainTextEdit *>(w))
                return false;
            bool right = ev->button() == Qt::RightButton;
            auto pos = w->mapTo(this, ev->pos());
            auto mods = ev->modifiers();
            if (event->type() == QEvent::MouseMove) {
                track(pos, mods);
                return mouse("组件鼠标被移动", pos, mods, id);
            }
            if (event->type() == QEvent::MouseButtonPress)
                return mouse(right ? "组件鼠标右键被按下" : "组件鼠标左键被按下", pos, mods, id);
            if (event->type() == QEvent::MouseButtonRelease)
                return mouse(right ? "组件鼠标右键被放开" : "组件鼠标左键被放开", pos, mods, id);
            return !right && mouse("组件鼠标左键被双击", pos, mods, id);
        }
        default:
            return false;
    }
}

int VectorFrame::lookup(const QVariant &identifier, Kind kind) {
    if (!movie || !identifier.isValid())
        return 0;
    auto accepts = [&](const Element &e) {
        return e.active && (kind == Invalid || e.kind() == kind);
    };
    if (identifier.type() == QVariant::String) {
        QString name = identifier.toString();
        if (name.isEmpty())
            return 0;
        for (auto it = movie->elements.cbegin(); it != movie->elements.cend(); ++it)
            if (accepts(it.value()) && it->name.compare(name, Qt::CaseInsensitive) == 0)
                return it.key();
        return 0;
    }
    int key = identifier.toInt();
    auto *e = movie->find(key);
    return e && accepts(*e) ? key : 0;
}
int VectorFrame::copy(Handle *h, int sprite, int frame, int layer) {
    if (!movie || !h || h->widget != this || h->key == root || h->frame >= 0)
        return -1;
    auto *source = h->get(), *target = movie->find(sprite);
    if (!source || !target || frame < 0 || frame >= target->frames.size() || layer < 0 ||
        layer >= target->frames.at(frame).size() || movie->units >= maxUnits)
        return -1;
    while (movie->nextId <= 65535 && movie->elements.contains(movie->nextId))
        ++movie->nextId;
    if (movie->nextId > 65535)
        return -1;
    int id = movie->nextId++;
    auto &dst = movie->elements[id];
    dst = *source;
    dst.name.clear();
    dst.id = id;
    auto &group = movie->groups[dst.kind()];
    dst.slot = group.size();
    group.append(id);
    Item newItem;
    auto &dest = target->frames[frame][layer];
    auto find = [&] {
        for (const auto &e : std::as_const(movie->elements)) {
            if (e.kind() != Sprite || e.current < 0 || e.current >= e.frames.size())
                continue;
            for (const auto &l : e.frames[e.current])
                for (const auto &item : l.items)
                    if (item.key == h->key) {
                        newItem = item;
                        return;
                    }
        }
    };
    find();
    newItem.key = id;
    dest.items.append(newItem);
    ++movie->units;
    refresh();
    reschedule();
    return id;
}
bool VectorFrame::remove(int id, int sprite, int frame, int layer) {
    if (!movie || !id || id == root || frame < -1 || layer < -1)
        return false;
    bool removed = false, remaining = false;
    for (auto &e : movie->elements) {
        if (!e.active)
            continue;
        for (int f = 0; f < e.frames.size(); ++f) {
            auto &layers = e.frames[f];
            for (int k = 0; k < layers.size(); ++k) {
                auto &values = layers[k].items;
                if ((sprite && sprite != e.id) || (frame >= 0 && frame != f) ||
                    (layer >= 0 && layer != k)) {
                    for (const auto &item : std::as_const(values))
                        remaining |= item.key == id;
                    continue;
                }
                int old = values.size();
                values.erase(std::remove_if(values.begin(), values.end(),
                                            [id](const auto &item) { return item.key == id; }),
                             values.end());
                removed |= values.size() != old;
            }
        }
        for (const auto &state : e.states)
            for (const auto &item : state)
                remaining |= item.key == id;
    }
    if (removed) {
        if (!remaining)
            movie->elements[id].active = false;
        refresh();
        reschedule();
    }
    return removed;
}
bool VectorFrame::reorder(int id, int sprite, int frame, int order) {
    auto *e = movie ? movie->find(sprite) : nullptr;
    if (!id || !e || frame < 0 || frame >= e->frames.size() || order < 1 || order > 4)
        return false;
    auto &layers = e->frames[frame];
    QVector<Item *> placed;
    QVector<Layer *> sorted;
    for (auto &l : layers)
        sorted.append(&l);
    std::stable_sort(sorted.begin(), sorted.end(), [](auto a, auto b) { return a->depth < b->depth; });
    int at = -1;
    for (auto *l : std::as_const(sorted))
        for (auto &item : l->items) {
            if (item.key == id)
                at = placed.size();
            placed.append(&item);
        }
    if (at < 0)
        return false;
    const int end = placed.size() - 1;
    int dest = order == 1 ? end : order == 2 ? qMin(end, at + 1) : order == 3 ? qMax(0, at - 1) : 0;
    while (at != dest) {
        int next = at + (at < dest ? 1 : -1);
        std::swap(*placed[at], *placed[next]);
        at = next;
    }
    refresh();
    return true;
}
std::optional<QVariant> VectorFrame::command(int op, const QVariantList &args) {
    auto arg = [&](int i, int fallback) {
        return args.value(i).isValid() ? args[i].toInt() : fallback;
    };
    if (op >= 34 && op <= 39) {
        static constexpr Kind types[]{Sprite, Sprite, Shape, Edit, Button, Invalid};
        int key = op == 34 ? root : op == 39 ? 0 : lookup(args.value(0), types[op - 34]);
        auto *handle = new Handle(this, key);
        return QVariant::fromValue<void *>(static_cast<Object *>(handle));
    }
    if (op == 40)
        return QVariant(load(args.value(0).toByteArray()));
    if (op == 41) {
        auto *object = static_cast<Object *>(args.value(0).value<void *>());
        return QVariant(copy(dynamic_cast<Handle *>(object), arg(1, root), arg(2, 0), arg(3, 0)));
    }
    if (op == 42)
        return QVariant(remove(lookup(args.value(0)), arg(1, 0), arg(2, -1), arg(3, -1)));
    if (op == 43)
        return QVariant(reorder(lookup(args.value(0)), arg(1, root), arg(2, 1), arg(3, 1)));
    return std::nullopt;
}
Handle::Handle(VectorFrame *w, int key) : widget(w), movie(w ? w->movie : nullptr), key(key) {
}
Element *Handle::get() const {
    if (!widget || !widget->movie || widget->movie != movie.lock())
        return nullptr;
    return widget->movie->find(key);
}
Frame *Handle::getFrame() const {
    auto *e = get();
    return e && frame >= 0 && frame < e->frames.size() ? &e->frames[frame] : nullptr;
}
Layer *Handle::getLayer() const {
    auto *f = getFrame();
    return f && layer >= 0 && layer < f->size() ? &(*f)[layer] : nullptr;
}
Field *Handle::edit() const {
    auto *e = get();
    return e && e->kind() == Edit ? &e->field : nullptr;
}
void Handle::refresh(bool repaint) const {
    if (get())
        widget->refresh(repaint);
}
QRect Handle::bounds() const {
    return get() ? widget->extent(key) : QRect(-1, -1, -1, -1);
}
bool Handle::changeSize(int dimension, int number, bool repaint) {
    auto *e = get();
    if (!e || (dimension >= 2 && number <= 0))
        return false;
    auto current = bounds();
    if (dimension == 0)
        e->offset.rx() += double(number) - current.x();
    if (dimension == 1)
        e->offset.ry() += double(number) - current.y();
    if (dimension >= 2) {
        if (current.isEmpty())
            return false;
        auto &stretch = dimension == 2 ? e->stretch.rx() : e->stretch.ry();
        auto factor = stretch * number / (dimension == 2 ? current.width() : current.height());
        if (factor > 65536)
            return false;
        stretch = factor;
    }
    refresh(repaint);
    return true;
}
bool Handle::scale(bool horizontal, int number, bool repaint) {
    auto *e = get();
    if (!e || number < -100000 || number > 100000)
        return false;
    (horizontal ? e->scaleX : e->scaleY) = number;
    refresh(repaint);
    return true;
}
Item *Handle::button(int state, int index, Kind kind) {
    auto *e = get();
    if (!e || e->kind() != Button || state < 0 || state >= 4 || index < 0 ||
        index >= e->states[state].size())
        return nullptr;
    auto &item = e->states[state][index];
    auto *child = widget->movie->find(item.key);
    return child && child->kind() == kind ? &item : nullptr;
}
Handle *Handle::part(int state, int index, Kind kind) {
    auto *item = button(state, index, kind);
    return new Handle(widget, item ? item->key : 0);
}
bool Handle::setPart(int state, int index, Kind kind, Handle *other) {
    auto *item = button(state, index, kind);
    if (!item || !other || widget != other->widget || !other->get() || other->get()->kind() != kind)
        return false;
    item->key = other->key;
    refresh();
    return true;
}
} // namespace e::rt::vec

namespace e::rt {
QWidget *makeVectorFrame(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "矢量动画框" ? new vec::VectorFrame(settings, parent) : nullptr;
}
bool bindVectorFrame(QObject *object, const QString &event, EventHandler handler) {
    static const QSet<QString> known{"组件鼠标左键被按下", "组件鼠标左键被放开", "组件鼠标左键被双击",
                                     "组件鼠标右键被按下", "组件鼠标右键被放开", "组件鼠标滚轮被滚动",
                                     "组件鼠标被移动",     "组件鼠标进入",       "组件鼠标离开",
                                     "组件获得焦点",       "组件失去焦点",       "组件按下某键",
                                     "组件放开某键",       "组件字符输入",       "一帧被加载后"};
    auto *w = dynamic_cast<vec::VectorFrame *>(object);
    if (!w || !known.contains(event))
        return false;
    w->events[event] = std::move(handler);
    if (event == "一帧被加载后")
        w->reschedule();
    return true;
}
std::optional<QString> readVectorFrame(QObject *object, const QString &key) {
    auto *w = dynamic_cast<vec::VectorFrame *>(object);
    if (w && key == "动画文件名")
        return w->fileName;
    if (w && key == "时钟周期")
        return QString::number(w->cycle);
    return std::nullopt;
}
bool writeVectorFrame(QObject *object, const QString &key, const QString &value) {
    auto *w = dynamic_cast<vec::VectorFrame *>(object);
    if (!w)
        return false;
    if (key == "动画文件名") {
        w->open(value);
        return true;
    }
    if (key == "时钟周期") {
        w->setCycle(value.toInt());
        return true;
    }
    return false;
}
std::optional<QVariant> vectorframeCommand(QObject *object, int op, const QVariantList &args) {
    auto *w = dynamic_cast<vec::VectorFrame *>(object);
    return w ? w->command(op, args) : std::nullopt;
}
} // namespace e::rt

using namespace e::rt;
using namespace e::rt::vec;
namespace {
void editFlag(Handle *h, int mask, bool value) {
    if (auto *field = h->edit()) {
        if (value)
            field->flags |= mask;
        else
            field->flags &= ~mask;
        if (mask == 16 && value)
            field->anchor = field->position;
        if (mask == 0x2000)
            field->value = limited(*field, field->value);
        h->refresh();
    }
}
} // namespace
extern "C" {
Object *e_vec_sprite() {
    return new Handle;
}
Object *e_vec_frame() {
    return new Handle;
}
Object *e_vec_layer() {
    return new Handle;
}
Object *e_vec_shape() {
    return new Handle;
}
Object *e_vec_edit() {
    return new Handle;
}
Object *e_vec_button() {
    return new Handle;
}
Object *e_vec_sound() {
    return new Handle;
}
Object *e_vec_convert(Object *source, Object **dest) {
    if (!dest)
        return text("缺少目的数据");
    try {
        auto result = new Text(writeEva(SwfReader{}.read(bytes(source))));
        release(*dest);
        *dest = result;
        return text("");
    } catch (const BadData &error) {
        return text(error.message);
    }
}
i32 e_vec_is_valid(Handle *h) {
    return h->get() != nullptr;
}
i32 e_vec_get_id(Handle *h) {
    auto *e = h->get();
    return e ? e->id : -1;
}
Object *e_vec_get_name(Handle *h) {
    auto *e = h->get();
    return text(e ? e->name : QString{});
}
i32 e_vec_set_name(Handle *h, Object *name) {
    auto *e = h->get();
    if (!e)
        return false;
    auto value = str(name);
    if (ansi(value).size() > 29)
        return false;
    e->name = value;
    return true;
}
i32 e_vec_get_x(Handle *h) {
    return h->bounds().x();
}
i32 e_vec_get_y(Handle *h) {
    return h->bounds().y();
}
i32 e_vec_get_width(Handle *h) {
    return h->bounds().width();
}
i32 e_vec_get_height(Handle *h) {
    return h->bounds().height();
}
i32 e_vec_set_x(Handle *h, i32 n, i32 paint) {
    return h->changeSize(0, n, paint != 0);
}
i32 e_vec_set_y(Handle *h, i32 n, i32 paint) {
    return h->changeSize(1, n, paint != 0);
}
i32 e_vec_set_width(Handle *h, i32 n, i32 paint) {
    return h->changeSize(2, n, paint != 0);
}
i32 e_vec_set_height(Handle *h, i32 n, i32 paint) {
    return h->changeSize(3, n, paint != 0);
}
i32 e_vec_get_visible(Handle *h) {
    auto *e = h->get();
    return e && e->visible;
}
i32 e_vec_set_visible(Handle *h, i32 n, i32 paint) {
    auto *e = h->get();
    if (!e)
        return false;
    e->visible = n != 0;
    h->refresh(paint != 0);
    return true;
}
i32 e_vec_get_x_scale(Handle *h) {
    auto *e = h->get();
    return e ? e->scaleX : -1;
}
i32 e_vec_get_y_scale(Handle *h) {
    auto *e = h->get();
    return e ? e->scaleY : -1;
}
i32 e_vec_set_x_scale(Handle *h, i32 n, i32 paint) {
    return h->scale(true, n, paint != 0);
}
i32 e_vec_set_y_scale(Handle *h, i32 n, i32 paint) {
    return h->scale(false, n, paint != 0);
}
float e_vec_get_rotate(Handle *h) {
    auto *e = h->get();
    return e ? e->angle : 0;
}
i32 e_vec_set_rotate(Handle *h, float n, i32 paint) {
    auto *e = h->get();
    if (!e || e->kind() != Shape || !std::isfinite(n))
        return false;
    e->angle = n;
    h->refresh(paint != 0);
    return true;
}
i32 e_vec_get_alpha(Handle *h) {
    auto *e = h->get();
    return e ? e->alpha : -1;
}
i32 e_vec_set_alpha(Handle *h, i32 n, i32 paint) {
    auto *e = h->get();
    if (!e || e->kind() == Edit || n < 0 || n > 100)
        return false;
    e->alpha = n;
    h->refresh(paint != 0);
    return true;
}
i32 e_vec_get_frame_count(Handle *h) {
    auto *e = h->get();
    return e ? e->frames.size() : 0;
}
i32 e_vec_is_root_sprite(Handle *h) {
    return h->get() && h->key == root;
}
void e_vec_play(Handle *h) {
    if (auto *e = h->get()) {
        if (!e->playing)
            e->played = 0;
        e->playing = true;
        h->widget->reschedule();
    }
}
void e_vec_stop(Handle *h) {
    if (auto *e = h->get()) {
        e->playing = false;
        h->widget->reschedule();
    }
}
i32 e_vec_goto_one_frame(Handle *h, i32 n) {
    return h->get() && h->widget->jump(h->key, n);
}
i32 e_vec_get_current_frame(Handle *h) {
    auto *e = h->get();
    return e ? e->current : -1;
}
Object *e_vec_get_frame(Handle *h, i32 n) {
    auto *result = new Handle(*h);
    result->frame = n;
    return result;
}
i32 e_vec_get_repeat_count(Handle *h) {
    auto *e = h->get();
    return e ? e->repeat : -1;
}
void e_vec_set_repeat_count(Handle *h, i32 n) {
    if (auto *e = h->get()) {
        e->repeat = qMax(-1, n);
        e->played = 0;
        h->widget->reschedule();
    }
}
i32 e_vec_get_play_rate(Handle *h) {
    auto *e = h->get();
    return e ? e->fps : 0;
}
void e_vec_set_play_rate(Handle *h, i32 n) {
    if (auto *e = h->get()) {
        e->fps = qBound(0, n, 1000);
        h->widget->reschedule();
    }
}
i32 e_vec_is_playing(Handle *h) {
    auto *e = h->get();
    return e && e->playing;
}
i32 e_vec_get_layer_count(Handle *h) {
    auto *f = h->getFrame();
    return f ? f->size() : 0;
}
Object *e_vec_get_layer(Handle *h, i32 n) {
    auto *result = new Handle(*h);
    result->layer = n;
    return result;
}
i32 e_vec_get_vector_element_count(Handle *h) {
    auto *l = h->getLayer();
    return l ? l->items.size() : 0;
}
i32 e_vec_get_depth(Handle *h) {
    auto *l = h->getLayer();
    return l ? l->depth : -1;
}
void e_vec_set_depth(Handle *h, i32 n) {
    if (auto *l = h->getLayer()) {
        l->depth = n;
        h->refresh();
    }
}
Object *e_vec_get_text(Handle *h) {
    auto *v = h->edit();
    return text(v ? v->value : QString{});
}
void e_vec_set_text(Handle *h, Object *value) {
    if (auto *v = h->edit()) {
        v->value = limited(*v, str(value));
        v->position = v->anchor = 0;
        h->refresh();
    }
}
i32 e_vec_get_text_color(Handle *h) {
    auto *v = h->edit();
    return v ? colorOf(v->ink) : -1;
}
void e_vec_set_text_color(Handle *h, i32 n) {
    if (auto *v = h->edit()) {
        v->ink = rgbOf(n);
        h->refresh();
    }
}
i32 e_vec_get_back_color(Handle *h) {
    auto *v = h->edit();
    return v ? colorOf(v->paper) : -1;
}
void e_vec_set_back_color(Handle *h, i32 n) {
    if (auto *v = h->edit()) {
        v->paper = rgbOf(n);
        h->refresh();
    }
}
void e_vec_set_font(Handle *h, Object *family, i32 size, i32 flags) {
    auto *v = h->edit();
    if (!v || size < 1 || size > 65535)
        return;
    v->family = str(family);
    v->height = size * 20;
    v->attributes = flags & 15;
    h->refresh();
}
Object *e_vec_get_font_name(Handle *h) {
    auto *v = h->edit();
    return text(v ? v->family : QString{});
}
i32 e_vec_get_font_size(Handle *h) {
    auto *v = h->edit();
    return v ? v->height / 20 : -1;
}
i32 e_vec_get_font_attr(Handle *h) {
    auto *v = h->edit();
    return v ? v->attributes : -1;
}
i32 e_vec_get_read_only(Handle *h) {
    auto *v = h->edit();
    return v && (v->flags & 0x800);
}
void e_vec_set_read_only(Handle *h, i32 n) {
    editFlag(h, 0x800, n != 0);
}
i32 e_vec_get_can_select(Handle *h) {
    auto *v = h->edit();
    return v && !(v->flags & 16);
}
void e_vec_set_can_select(Handle *h, i32 n) {
    editFlag(h, 16, n == 0);
}
i32 e_vec_get_word_wrap(Handle *h) {
    auto *v = h->edit();
    return v && (v->flags & 0x4000);
}
void e_vec_set_word_wrap(Handle *h, i32 n) {
    editFlag(h, 0x4000, n != 0);
}
i32 e_vec_get_multiline(Handle *h) {
    auto *v = h->edit();
    return v && (v->flags & 0x2000);
}
void e_vec_set_multiline(Handle *h, i32 n) {
    editFlag(h, 0x2000, n != 0);
}
i32 e_vec_get_text_align(Handle *h) {
    auto *v = h->edit();
    return v ? v->align : -1;
}
void e_vec_set_text_align(Handle *h, i32 n) {
    auto *v = h->edit();
    if (v && n >= 0 && n <= 2) {
        v->align = n;
        h->refresh();
    }
}
i32 e_vec_get_cur_pos(Handle *h) {
    auto *v = h->edit();
    return v ? ansi(v->value.left(v->position)).size() : -1;
}
void e_vec_set_cur_pos(Handle *h, i32 n) {
    if (auto *v = h->edit()) {
        v->position = v->anchor = offset(v->value, n);
        h->refresh();
    }
}
i32 e_vec_get_start_select_pos(Handle *h) {
    auto *v = h->edit();
    return v ? ansi(v->value.left(v->anchor)).size() : -1;
}
void e_vec_set_start_select_pos(Handle *h, i32 n) {
    if (auto *v = h->edit()) {
        if (!(v->flags & 16))
            v->anchor = offset(v->value, n);
        h->refresh();
    }
}
Object *e_vec_get_sel_text(Handle *h) {
    auto *v = h->edit();
    return v ? text(v->value.mid(qMin(v->anchor, v->position), qAbs(v->anchor - v->position))) : text("");
}
void e_vec_set_focus(Handle *h) {
    if (h->edit())
        h->widget->focusEdit(h->key);
}
Object *e_vec_get_shape(Handle *h, i32 state, i32 index) {
    return h->part(state, index, Shape);
}
i32 e_vec_set_shape(Handle *h, i32 state, i32 index, Handle *other) {
    return h->setPart(state, index, Shape, other);
}
Object *e_vec_get_edit_text(Handle *h, i32 state, i32 index) {
    return h->part(state, index, Edit);
}
i32 e_vec_set_edit_text(Handle *h, i32 state, i32 index, Handle *other) {
    return h->setPart(state, index, Edit, other);
}
Object *e_vec_get_sound(Handle *h) {
    return new Text(h->pcm);
}
void e_vec_set_sound(Handle *h, Object *data, i32 rate, i32 bits, i32 stereo) {
    auto pcm = bytes(data);
    if (rate < 0 || rate > 3 || (bits != 8 && bits != 16) || (stereo != 0 && stereo != 1) ||
        pcm.size() > maxBytes || pcm.size() % ((stereo + 1) * bits / 8))
        return;
    h->pcm = pcm;
    h->rate = 5500 << rate;
    h->bits = bits;
    h->channels = stereo + 1;
}
void e_vec_play_sound(Handle *h, i32 n) {
    if (h->pcm.isEmpty() || n <= 0)
        return;
    Writer wave;
    int stride = h->channels * h->bits / 8;
    wave.data = "RIFF";
    wave.number(36 + h->pcm.size() + (h->pcm.size() & 1));
    wave.data += "WAVEfmt ";
    wave.number(16);
    wave.word(1);
    wave.word(h->channels);
    wave.number(h->rate);
    wave.number(stride * h->rate);
    wave.word(stride);
    wave.word(h->bits);
    wave.data += "data";
    wave.number(h->pcm.size());
    wave.data += h->pcm;
    if (h->pcm.size() & 1)
        wave.byte(0);
    playTracks(0, {{QString{}, wave.data}}, n);
}
} // extern "C"
