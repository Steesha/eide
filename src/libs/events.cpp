#include "events.hpp"
#include "variant.hpp"
namespace e::rt {
namespace {
int state(Qt::KeyboardModifiers keys) {
    return (keys.testFlag(Qt::ControlModifier) ? 1 : 0) | (keys.testFlag(Qt::ShiftModifier) ? 2 : 0) |
           (keys.testFlag(Qt::AltModifier) ? 4 : 0);
}
} // namespace
int virtualKey(int code) {
    if (code >= Qt::Key_F1 && code <= Qt::Key_F24)
        return 112 + code - Qt::Key_F1;
    static const QMap<int, int> keys{
        {Qt::Key_Escape, 27},  {Qt::Key_Tab, 9},     {Qt::Key_Backspace, 8}, {Qt::Key_Return, 13},
        {Qt::Key_Enter, 13},   {Qt::Key_Insert, 45}, {Qt::Key_Delete, 46},   {Qt::Key_Home, 36},
        {Qt::Key_End, 35},     {Qt::Key_Left, 37},   {Qt::Key_Up, 38},       {Qt::Key_Right, 39},
        {Qt::Key_Down, 40},    {Qt::Key_PageUp, 33}, {Qt::Key_PageDown, 34}, {Qt::Key_Shift, 16},
        {Qt::Key_Control, 17}, {Qt::Key_Alt, 18},    {Qt::Key_CapsLock, 20}, {Qt::Key_Pause, 19}};
    return keys.value(code, code);
}
Events::Events(QWidget *w) : QObject(w), owner(w) {
    w->installEventFilter(this);
    if (auto area = qobject_cast<QAbstractScrollArea *>(w))
        area->viewport()->installEventFilter(this);
}
void Events::bind(const QString &key, EventHandler handler) {
    handlers[key] = handler;
    if (key == "鼠标位置被移动") {
        owner->setMouseTracking(true);
        if (auto area = qobject_cast<QAbstractScrollArea *>(owner))
            area->viewport()->setMouseTracking(true);
    }
    if (key == "空闲") {
        auto timer = new QTimer(owner);
        connect(timer, &QTimer::timeout, this, [this] {
            if (owner->isVisible())
                invoke("空闲");
        });
        timer->start(20);
    }
}
int Events::invoke(const QString &key, QVariantList values) const {
    auto fn = handlers.value(key);
    return fn ? fn(&values) : -1;
}
bool Events::eventFilter(QObject *obj, QEvent *event) {
    const auto type = event->type();
    if (obj != owner &&
        !(type == QEvent::Paint || type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease ||
          type == QEvent::MouseButtonDblClick || type == QEvent::MouseMove || type == QEvent::Wheel))
        return false;
    switch (type) {
        case QEvent::Show:
            invoke("被显示");
            break;
        case QEvent::Hide:
            invoke("被隐藏");
            break;
        case QEvent::Move:
            invoke("位置被改变");
            break;
        case QEvent::Resize:
            invoke("尺寸被改变");
            break;
        case QEvent::FocusIn:
            invoke("获得焦点");
            break;
        case QEvent::FocusOut:
            invoke("失去焦点");
            break;
        case QEvent::WindowActivate:
            if (first) {
                first = false;
                invoke("首次激活");
            }
            invoke("被激活");
            break;
        case QEvent::WindowDeactivate:
            invoke("被取消激活");
            break;
        case QEvent::Close:
            if (invoke("可否被关闭") == 0 || invoke("窗口可否被关闭") == 0) {
                event->ignore();
                return true;
            }
            invoke("将被销毁");
            break;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove: {
            auto e = static_cast<QMouseEvent *>(event);
            auto left = e->button() == Qt::LeftButton;
            QString name;
            if (type == QEvent::MouseMove)
                name = "鼠标位置被移动";
            else if (type == QEvent::MouseButtonDblClick)
                name = "被双击";
            else if (e->button() != Qt::RightButton && !left)
                break;
            else if (type == QEvent::MouseButtonPress)
                name = left ? "鼠标左键被按下" : "鼠标右键被按下";
            else
                name = left ? "鼠标左键被放开" : "鼠标右键被放开";
            if (invoke(name, {e->x(), e->y(), state(e->modifiers())}) > 0)
                return true;
            if (left && type == QEvent::MouseButtonRelease)
                invoke("被单击");
            break;
        }
        case QEvent::KeyPress:
        case QEvent::KeyRelease: {
            auto e = static_cast<QKeyEvent *>(event);
            if (invoke(type == QEvent::KeyPress ? "按下某键" : "放开某键",
                       {virtualKey(e->key()), state(e->modifiers())}) > 0)
                return true;
            if (type == QEvent::KeyPress && !e->text().isEmpty() && handlers.contains("字符输入")) {
                auto code = e->text()[0].unicode();
                int result = invoke("字符输入", {int(code)});
                if (!result)
                    return true;
                if (result > 0 && result <= 65535 && result != code) {
                    if (qobject_cast<QLineEdit *>(owner) || qobject_cast<QPlainTextEdit *>(owner)) {
                        // A character returned by 字符输入 is still user input.
                        // Honor read-only mode, limits and conversions just like IME.
                        QInputMethodEvent replacement;
                        replacement.setCommitString(QString(QChar(ushort(result))));
                        QCoreApplication::sendEvent(owner, &replacement);
                        return true;
                    }
                }
            }
            break;
        }
        case QEvent::Wheel: {
            auto e = static_cast<QWheelEvent *>(event);
            if (invoke("滚轮被滚动", {e->angleDelta().y(), state(e->modifiers())}) > 0)
                return true;
            break;
        }
        case QEvent::Paint: {
            if (painting || owner->property("_ecc_retained").toBool() || !handlers.contains("绘画"))
                break;
            if (obj == owner && qobject_cast<QAbstractScrollArea *>(owner))
                break;
            QScopedValueRollback<bool> guard(painting, true);
            auto r = static_cast<QPaintEvent *>(event)->rect();
            owner->setProperty("drawing", true);
            invoke("绘画", {r.left(), r.top(), r.right() + 1, r.bottom() + 1});
            owner->setProperty("drawing", false);
            break;
        }
        default:
            break;
    }
    return false;
}
} // namespace e::rt

using namespace e::rt;
extern "C" {
void e_native_configure(NativeObject *object, const char *settings) {
    if (!object || !settings)
        return;
    auto values = QJsonDocument::fromJson(settings).object();
    for (auto it = values.constBegin(); it != values.constEnd(); ++it)
        if (!object->setProperty(it.key(), it.value().toVariant()))
            error("无法初始化支持库属性 " + it.key());
}
void e_native_get(NativeObject *object, const char *name, void *slot, i32 type) {
    auto key = QString::fromUtf8(name);
    if (!object || !writeValue(slot, type, object->property(key)))
        error("无法读取支持库属性 " + key);
}
void e_native_put(NativeObject *object, const char *name, const void *slot, i32 type) {
    auto key = QString::fromUtf8(name);
    if (!object || !object->setProperty(key, readValue(slot, type)))
        error("无法设置支持库属性 " + key);
}
void e_native_bind(NativeObject *object, const char *event, NativeObject::Handler callback) {
    if (object && callback)
        object->handlers.insert(QString::fromUtf8(event).toCaseFolded(), callback);
}
void e_event_set(QVariantList *args, i32 index, const void *slot, i32 type) {
    if (args && index >= 0 && index < args->size())
        (*args)[index] = readValue(slot, type);
}
void e_event_result(QVariantList *args, Object *value) {
    if (args)
        args->append(str(value));
    release(value);
}
i32 e_event_count(const QVariantList *args) {
    return args ? args->size() : 0;
}
double e_event_number(const QVariantList *args, i32 i) {
    return args ? args->value(i).toDouble() : 0;
}
Object *e_event_bytes(const QVariantList *args, i32 i) {
    return new Text(args ? args->value(i).toByteArray() : QByteArray{});
}
Object *e_event_text(const QVariantList *args, i32 i) {
    return text(args ? args->value(i).toString() : QString{});
}
}
