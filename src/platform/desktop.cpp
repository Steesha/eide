#include "../libs/extensions.hpp"
#include "../rt_array.hpp"
#include <QtPrintSupport/QPrinterInfo>
#include <cmath>
#ifdef Q_OS_WIN
#include "localfile_win.hpp"
#endif

using namespace e::rt;
namespace {
QApplication *gui() {
    auto app = qobject_cast<QApplication *>(QCoreApplication::instance());
    return app && app->thread() == QThread::currentThread() ? app : nullptr;
}
QSize imageExtent(QString path) {
#ifdef Q_OS_WIN
    path = winfile::localPath(path);
    if (path.isEmpty() || path.endsWith(".lnk", Qt::CaseInsensitive))
        return {};
#else
    path = QDir::fromNativeSeparators(path);
    if (path.isEmpty() || path.contains(QChar::Null) || path.contains("://") || path.startsWith("//") ||
        path.startsWith(':'))
        return {};
    QFileInfo info(path);
    if (!info.isFile() || info.isSymLink())
        return {};
    path = info.absoluteFilePath();
#endif
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto header = file.peek(12);
    QByteArray format;
    if (header.startsWith("BM"))
        format = "bmp";
    else if (header.startsWith("\xff\xd8\xff"))
        format = "jpeg";
    else if (header.startsWith("GIF87a") || header.startsWith("GIF89a"))
        format = "gif";
    else if (header.startsWith("\x89PNG\r\n\x1a\n"))
        format = "png";
    else if (header.startsWith(QByteArray("\0\0\1\0", 4)))
        format = "ico";
    else
        return {};
    // Query the raster header only. No rendering, URI lookup or shell handler.
    QImageReader reader(&file, format);
    reader.setAutoDetectImageFormat(false);
    if (!reader.canRead())
        return {};
    auto size = reader.size();
    return size.isEmpty() ? QSize{} : size;
}

// Redirect mouse messages inside one application window. No native grab is
// installed, and messages belonging to other windows are left untouched.
class PointerTarget final : public QObject {
    QPointer<QWidget> target;
    bool forwarding = false;
    bool eventFilter(QObject *receiver, QEvent *event) override {
        if (forwarding || !target)
            return false;
        if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide) {
            if (receiver == target->window() || receiver == target)
                change(nullptr);
            return false;
        }
        if (event->type() != QEvent::MouseMove && event->type() != QEvent::MouseButtonPress &&
            event->type() != QEvent::MouseButtonRelease && event->type() != QEvent::MouseButtonDblClick)
            return false;
        auto source = qobject_cast<QWidget *>(receiver);
        if (!source || !target->isVisible() || !target->isEnabled() || source->window() != target->window())
            return false;
        QWidget *recipient = target;
        if (auto view = qobject_cast<QAbstractScrollArea *>(recipient))
            recipient = view->viewport();
        if (source == recipient || source == target || recipient->isAncestorOf(source))
            return false;
        auto mouse = static_cast<QMouseEvent *>(event);
        auto global = mouse->globalPos();
        QMouseEvent copy(mouse->type(), recipient->mapFromGlobal(global),
                         recipient->window()->mapFromGlobal(global), global, mouse->button(),
                         mouse->buttons(), mouse->modifiers(), mouse->source());
        QScopedValueRollback<bool> guard(forwarding, true);
        QCoreApplication::sendEvent(recipient, &copy);
        return true;
    }

public:
    explicit PointerTarget(QApplication *app) : QObject(app) {}
    int change(QWidget *next) {
        auto previous = target ? projectControlHandle(target) : 0;
        target = next;
        if (target)
            qApp->installEventFilter(this);
        else
            qApp->removeEventFilter(this);
        return previous;
    }
};
} // namespace

extern "C" {
Object *e_platform_font_families() {
    if (!gui())
        return stringArray({});
    auto names = QFontDatabase().families();
    names.removeDuplicates();
    return stringArray(names);
}
i32 e_platform_image_extent(Object *filename, i32 vertical) {
    auto size = imageExtent(str(filename));
    if (!size.isValid())
        return 0;
    return vertical ? size.height() : size.width();
}
void e_platform_opacity(i32 handle, double opacity) {
    auto w = projectWidget(handle);
    if (w && w->isWindow() && std::isfinite(opacity))
        w->setWindowOpacity(qBound(0., opacity, 1.));
}
double e_platform_screen_dpi() {
    if (!gui())
        return 96.;
    auto window = QApplication::activeWindow();
    auto handle = window ? window->windowHandle() : nullptr;
    auto screen = handle ? handle->screen() : QGuiApplication::primaryScreen();
    auto dpi = screen ? screen->logicalDotsPerInchX() : 96.;
    return std::isfinite(dpi) && dpi > 0 ? dpi : 96.;
}
i32 e_platform_pointer_target(i32 handle) {
    auto app = gui();
    if (!app)
        return -1;
    auto w = projectWidget(handle);
    if (handle && !w)
        return -1;
    static QPointer<PointerTarget> capture;
    if (!capture)
        capture = new PointerTarget(app);
    return capture->change(w);
}
Object *e_platform_widget_identity(i32 handle, i32 className) {
    auto w = projectWidget(handle);
    if (!w)
        return text("");
    if (className)
        return text(w->metaObject()->className());
    if (auto button = qobject_cast<QAbstractButton *>(w))
        return text(button->text());
    if (auto label = qobject_cast<QLabel *>(w))
        return text(label->text());
    if (auto box = qobject_cast<QGroupBox *>(w))
        return text(box->title());
    return text(w->windowTitle());
}
i32 e_platform_under_pointer() {
    if (!gui())
        return 0;
    auto w = QApplication::widgetAt(QCursor::pos());
    while (w) {
        if (auto id = projectControlHandle(w))
            return id;
        if (w->isWindow())
            break;
        w = w->parentWidget();
    }
    return 0;
}
Object *e_platform_print_queues() {
    return stringArray(gui() ? QPrinterInfo::availablePrinterNames() : QStringList{});
}
Object *e_platform_default_printer() {
    return text(gui() ? QPrinterInfo::defaultPrinterName() : QString{});
}
} // extern "C"
