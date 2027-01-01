#include "../libs/drawing.hpp"
#include "../libs/extensions.hpp"
#include "../libs/fonts.hpp"
#include "../rt.hpp"

using namespace e::rt;
namespace {
// A dropped path lives only for the synchronous feedback call. The runtime
// assigns it an opaque, process-local ID and retires it on destruction.
struct DeliveredPath final : QObject {
    QString value;
    explicit DeliveredPath(QString value) : value(std::move(value)) {}
};

class FloatingText final : public QWidget {
    QLabel *symbol, *heading, *body;
    bool rounded = false;
    QColor background, foreground;
    QTimer timer;
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, rounded);
        p.setPen(foreground);
        p.setBrush(background);
        auto box = rect().adjusted(0, 0, -1, -1);
        if (rounded)
            p.drawRoundedRect(box, 8, 8);
        else
            p.drawRect(box);
    }

public:
    explicit FloatingText(QWidget *target)
        : QWidget(target, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus) {
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        auto layout = new QGridLayout(this);
        layout->setSpacing(4);
        layout->setSizeConstraint(QLayout::SetNoConstraint);
        symbol = new QLabel(this);
        heading = new QLabel(this);
        body = new QLabel(this);
        heading->setTextFormat(Qt::PlainText);
        body->setTextFormat(Qt::PlainText);
        body->setWordWrap(true);
        layout->addWidget(symbol, 0, 0);
        layout->addWidget(heading, 0, 1);
        layout->addWidget(body, 1, 0, 1, 2);
        timer.setSingleShot(true);
        connect(&timer, &QTimer::timeout, this, &QWidget::hide);
    }
    void display(QPoint position, const QString &message, bool bubble, QFont font, QColor paper, QColor ink,
                 int image, const QString &title, int duration) {
        timer.stop();
        rounded = bubble;
        background = paper;
        foreground = ink;
        layout()->setContentsMargins(rounded ? 10 : 5, rounded ? 7 : 3, rounded ? 10 : 5, rounded ? 7 : 3);
        for (auto label : {body, heading}) {
            auto colors = label->palette();
            colors.setColor(QPalette::WindowText, ink);
            label->setPalette(colors);
        }
        auto screen = QGuiApplication::screenAt(position);
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (!screen)
            return;
        auto bounds = screen->availableGeometry();
        int limit = qMax(1, qMin(560, bounds.width() - 24));
        body->setFont(font);
        body->setMaximumWidth(limit);
        body->setText(message);
        font.setBold(true);
        heading->setFont(font);
        heading->setText(QFontMetrics(font).elidedText(title, Qt::ElideRight, limit));
        heading->setVisible(!title.isEmpty());
        bool showIcon = image >= 1 && image <= 3 && !title.isEmpty();
        symbol->setVisible(showIcon);
        if (showIcon) {
            static constexpr QStyle::StandardPixmap names[]{QStyle::SP_MessageBoxInformation,
                                                            QStyle::SP_MessageBoxWarning,
                                                            QStyle::SP_MessageBoxCritical};
            symbol->setPixmap(style()->standardIcon(names[image - 1]).pixmap(16, 16));
        }
        layout()->invalidate();
        auto hint = layout()->sizeHint();
        int w = qMin(bounds.width(), qMax(1, hint.width()));
        int h = qMin(bounds.height(), qMax(hint.height(), layout()->heightForWidth(w)));
        resize(w, h);
        if (position.y() + h > bounds.bottom())
            position.ry() -= h + 24;
        int x = qBound(bounds.left(), position.x(), bounds.right() - w + 1);
        int y = qBound(bounds.top(), position.y(), bounds.bottom() - h + 1);
        move(x, y);
        show();
        update();
        if (duration >= 0)
            timer.start(duration ? duration : 5000);
    }
};

struct Decoration {
    QString value;
    bool bubble = false, below = false;
};
struct Watch {
    int handle = 0, label = 0;
    QPointer<QWidget> widget;
    std::optional<Decoration> note;
};

class UiContext final : public QObject {
    QMap<QObject *, Watch> watched;
    QPointer<FloatingText> panel;
    int paper = -1, ink = -1, duration = 5000, image = 0;
    QString heading;
    std::optional<QFont> font;
    QPoint pointer;
    std::optional<QPalette> originalPalette;
    QString originalRules;

    Watch &watch(QWidget *widget, int handle) {
        auto &entry = watched[widget];
        if (entry.widget)
            return entry;
        entry.handle = handle;
        entry.widget = widget;
        widget->installEventFilter(this);
        connect(widget, &QObject::destroyed, this, [this, widget] { watched.remove(widget); });
        return entry;
    }
    void present(const Watch &entry) {
        if (!entry.widget || !entry.note || entry.note->value.isEmpty()) {
            if (panel)
                panel->hide();
            return;
        }
        if (panel && panel->parentWidget() != entry.widget)
            delete panel;
        if (!panel)
            panel = new FloatingText(entry.widget);
        auto anchor =
            entry.note->below
                ? entry.widget->mapToGlobal({entry.widget->width() / 2, entry.widget->height() + 2})
                : pointer + QPoint(12, 18);
        auto colors = QToolTip::palette();
        panel->display(anchor, entry.note->value, entry.note->bubble, font.value_or(QToolTip::font()),
                       paper < 0 ? colors.color(QPalette::ToolTipBase) : rgbOf(paper),
                       ink < 0 ? colors.color(QPalette::ToolTipText) : rgbOf(ink), image, heading,
                       duration);
    }
    void refresh() {
        if (panel && panel->isVisible())
            present(watched.value(panel->parentWidget()));
    }
    static QStringList paths(const QMimeData *mime) {
        QStringList files;
        if (!mime || !mime->hasUrls())
            return files;
        for (const auto &url : mime->urls()) {
            if (!url.isLocalFile() || !url.host().isEmpty())
                continue;
            auto path = QDir::fromNativeSeparators(url.toLocalFile());
            if (!QDir::isAbsolutePath(path) || path.startsWith("//") || path.contains(QChar::Null))
                continue;
            files << QDir::toNativeSeparators(path);
        }
        return files;
    }
    bool eventFilter(QObject *receiver, QEvent *event) override {
        auto it = watched.constFind(receiver);
        if (it == watched.constEnd())
            return false;
        // User callbacks may destroy a widget or install another listener.
        const auto entry = it.value();
        if (!entry.widget)
            return false;
        if (entry.note) {
            switch (event->type()) {
                case QEvent::ToolTip:
                    pointer = static_cast<QHelpEvent *>(event)->globalPos();
                    present(entry);
                    return true;
                case QEvent::MouseMove:
                    if (!entry.note->below && panel && panel->parentWidget() == entry.widget &&
                        panel->isVisible()) {
                        pointer = static_cast<QMouseEvent *>(event)->globalPos();
                        present(entry);
                    }
                    break;
                case QEvent::Hide:
                case QEvent::Leave:
                case QEvent::MouseButtonPress:
                case QEvent::WindowDeactivate:
                    if (panel && panel->parentWidget() == entry.widget)
                        panel->hide();
                    break;
                default:
                    break;
            }
        }
        if (!entry.label || (event->type() != QEvent::DragEnter && event->type() != QEvent::DragMove &&
                             event->type() != QEvent::Drop))
            return false;
        QPointer<QObject> label = controlFromHandle(entry.label);
        auto drop = static_cast<QDropEvent *>(event);
        if (!label || !(drop->possibleActions() & Qt::CopyAction))
            return false;
        auto files = paths(drop->mimeData());
        if (files.isEmpty())
            return false;
        // Receiving a list of names never moves, opens or deletes the files.
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        if (event->type() == QEvent::Drop) {
            controlFeedback(entry.label, entry.handle, files.size());
            for (const auto &name : files) {
                if (!label || !entry.widget)
                    break;
                DeliveredPath file(name);
                controlFeedback(entry.label, entry.handle, controlHandle(&file));
            }
        }
        return true;
    }

public:
    explicit UiContext(QApplication *app) : QObject(app) {}
    void palette(bool restore, QColor window, QColor button, QColor selection, QColor edge, QColor hover) {
        if (restore) {
            if (!originalPalette)
                return;
            qApp->setStyleSheet(originalRules);
            qApp->setPalette(*originalPalette);
            originalPalette.reset();
            originalRules.clear();
            return;
        }
        if (!originalPalette) {
            originalPalette = qApp->palette();
            originalRules = qApp->styleSheet();
        }
        QPalette colors = *originalPalette;
        colors.setColor(QPalette::Window, window);
        colors.setColor(QPalette::Button, button);
        colors.setColor(QPalette::Base, Qt::white);
        colors.setColor(QPalette::AlternateBase, button.lighter(110));
        colors.setColor(QPalette::Highlight, selection);
        colors.setColor(QPalette::HighlightedText, Qt::white);
        colors.setColor(QPalette::Link, selection);
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
            colors.setColor(role, Qt::black);
            colors.setColor(QPalette::Disabled, role, Qt::gray);
        }
        qApp->setPalette(colors);
        auto sheet =
            QString("QPushButton,QToolButton{border:1px solid %1;border-radius:3px;color:black;"
                    "background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 white,stop:0.73 %2,stop:1 %3);}"
                    "QPushButton:hover,QToolButton:hover{border:2px solid %4;}"
                    "QPushButton:focus,QToolButton:focus{border:2px solid %5;}"
                    "QPushButton:pressed,QToolButton:pressed{background:%3;}"
                    "QPushButton:disabled,QToolButton:disabled{color:#888;border-color:#aaa;}"
                    "QLineEdit,QPlainTextEdit,QTextEdit,QComboBox,QAbstractItemView{border:1px solid %1;}"
                    "QLineEdit:focus,QPlainTextEdit:focus,QComboBox:focus{border-color:%5;}"
                    "QTabBar::tab:selected{border-top:2px solid %4;}"
                    "QProgressBar::chunk{background:%5;}")
                .arg(edge.name(), button.name(), button.darker(114).name(), hover.name(), selection.name());
        qApp->setStyleSheet(originalRules + "\n" + sheet);
    }
    bool annotation(QWidget *widget, int handle, int mode, const QString &text, bool bubble, bool dock) {
        if (!widget || mode < 0 || mode > 2)
            return false;
        if (mode != 1 && !watched.value(widget).note)
            return false;
        auto &entry = watch(widget, handle);
        if (mode == 0)
            entry.note.reset();
        else if (mode == 1) {
            entry.note = Decoration{text, bubble, dock};
            if (!dock)
                widget->setMouseTracking(true);
        } else
            entry.note->value = text;
        if (panel && panel->parentWidget() == widget)
            refresh();
        return true;
    }
    void option(int property, int value, const QString &text) {
        switch (property) {
            case 0:
                paper = value;
                break;
            case 1:
                ink = value;
                break;
            case 2:
                duration = qMax(-1, value);
                break;
            case 3:
                image = value;
                heading = text;
                break;
            default:
                return;
        }
        refresh();
    }
    void setFont(const QFont &value) {
        font = value;
        refresh();
    }
    void accept(QWidget *widget, int handle, int label) {
        auto setup = [&](QWidget *recipient) {
            auto &entry = watch(recipient, handle);
            entry.label = label;
            recipient->setAcceptDrops(true);
        };
        setup(widget);
        if (auto area = qobject_cast<QAbstractScrollArea *>(widget))
            setup(area->viewport());
    }
};

// GUI services are tied to the Qt application and its thread. The keyboard
// implementation uses window shortcuts, with no process-wide input filter.
UiContext *context() {
    auto app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (!app || app->thread() != QThread::currentThread())
        return nullptr;
    static QPointer<UiContext> state;
    if (!state)
        state = new UiContext(app);
    return state;
}
QWidget *widget(int id) {
    return qobject_cast<QWidget *>(controlFromHandle(id));
}
QLabel *label(int id) {
    return qobject_cast<QLabel *>(controlFromHandle(id));
}
int keyCode(int number) {
    if ((number >= 'A' && number <= 'Z') || (number >= '0' && number <= '9'))
        return number;
    if (number >= 112 && number <= 135)
        return Qt::Key_F1 + number - 112;
    if (number >= 96 && number <= 105)
        return (Qt::Key_0 + number - 96) | Qt::KeypadModifier;
    static const QMap<int, int> translated{{8, Qt::Key_Backspace},
                                           {9, Qt::Key_Tab},
                                           {13, Qt::Key_Return},
                                           {19, Qt::Key_Pause},
                                           {20, Qt::Key_CapsLock},
                                           {27, Qt::Key_Escape},
                                           {32, Qt::Key_Space},
                                           {33, Qt::Key_PageUp},
                                           {34, Qt::Key_PageDown},
                                           {35, Qt::Key_End},
                                           {36, Qt::Key_Home},
                                           {37, Qt::Key_Left},
                                           {38, Qt::Key_Up},
                                           {39, Qt::Key_Right},
                                           {40, Qt::Key_Down},
                                           {44, Qt::Key_Print},
                                           {45, Qt::Key_Insert},
                                           {46, Qt::Key_Delete},
                                           {106, Qt::Key_Asterisk | Qt::KeypadModifier},
                                           {107, Qt::Key_Plus | Qt::KeypadModifier},
                                           {109, Qt::Key_Minus | Qt::KeypadModifier},
                                           {110, Qt::Key_Period | Qt::KeypadModifier},
                                           {111, Qt::Key_Slash | Qt::KeypadModifier},
                                           {144, Qt::Key_NumLock},
                                           {145, Qt::Key_ScrollLock},
                                           {186, Qt::Key_Semicolon},
                                           {187, Qt::Key_Equal},
                                           {188, Qt::Key_Comma},
                                           {189, Qt::Key_Minus},
                                           {190, Qt::Key_Period},
                                           {191, Qt::Key_Slash},
                                           {192, Qt::Key_QuoteLeft},
                                           {219, Qt::Key_BracketLeft},
                                           {220, Qt::Key_Backslash},
                                           {221, Qt::Key_BracketRight},
                                           {222, Qt::Key_Apostrophe}};
    return translated.value(number);
}
constexpr auto shortcutKey = "_ecc_window_shortcut";
} // namespace

extern "C" {
i32 e_platform_palette(i32 restore, i32 window, i32 button, i32 selection, i32 edge, i32 hover) {
    auto ui = context();
    if (!ui)
        return 0;
    ui->palette(restore, rgbOf(window), rgbOf(button), rgbOf(selection), rgbOf(edge), rgbOf(hover));
    return 1;
}
i32 e_platform_annotation(i32 target, i32 mode, Object *value, i32 bubble, i32 below) {
    auto ui = context();
    return ui && ui->annotation(widget(target), target, mode, str(value), bubble, below);
}
void e_platform_annotation_option(i32 key, i32 value, Object *title) {
    if (auto ui = context())
        ui->option(key, value, str(title));
}
i32 e_platform_annotation_font(i32 owner, Object *value) {
    auto ui = context();
    if (!ui || !widget(owner) || !value)
        return 0;
    ui->setFont(logFont(encodeFont(value), QToolTip::font()));
    return 1;
}
i32 e_platform_drop_target(i32 target, i32 receiver, i32 check) {
    auto ui = context();
    if (!ui || !widget(target) || !label(receiver))
        return 0;
    if (!check)
        ui->accept(widget(target), target, receiver);
    return 1;
}
Object *e_platform_drop_path(i32 id) {
    auto path = context() ? dynamic_cast<DeliveredPath *>(controlFromHandle(id)) : nullptr;
    return text(path ? path->value : QString{});
}
i32 e_platform_shortcut(i32 owner, i32 receiver, i32 modifiers, i32 code) {
    if (!context() || modifiers < 0 || modifiers > 7)
        return 0;
    auto target = widget(owner);
    auto sink = label(receiver);
    int key = keyCode(code);
    if (!target || !target->isWindow() || !sink || !key)
        return 0;
    if (modifiers & 1)
        key |= Qt::ControlModifier;
    if (modifiers & 2)
        key |= Qt::ShiftModifier;
    if (modifiers & 4)
        key |= Qt::AltModifier;
    QKeySequence sequence(key);
    for (auto shortcut : target->findChildren<QShortcut *>())
        if (shortcut->isEnabled() && shortcut->key() == sequence)
            return 0;
    auto shortcut = new QShortcut(sequence, target);
    shortcut->setContext(Qt::WindowShortcut);
    shortcut->setAutoRepeat(false);
    shortcut->setProperty(shortcutKey, true);
    int id = controlHandle(shortcut);
    QObject::connect(shortcut, &QShortcut::activated, shortcut, [receiver, id] {
        if (label(receiver))
            controlFeedback(receiver, id, 0);
    });
    QObject::connect(sink, &QObject::destroyed, shortcut, [shortcut] {
        shortcut->setEnabled(false);
        shortcut->deleteLater();
    });
    return id;
}
i32 e_platform_unbind_shortcut(i32 owner, i32 id) {
    if (!context())
        return 0;
    auto shortcut = qobject_cast<QShortcut *>(controlFromHandle(id));
    if (!shortcut || !shortcut->property(shortcutKey).toBool() || !shortcut->isEnabled() ||
        shortcut->parentWidget() != widget(owner))
        return 0;
    shortcut->setEnabled(false);
    shortcut->deleteLater();
    return 1;
}
} // extern "C"
