#include "iext2extras.hpp"
#include "drawing.hpp"
#include "images.hpp"
#include "../platform/pcm.hpp"
#include <array>

namespace e::rt {
namespace {
const QStringList states{"通常", "点燃", "禁止"};
const QStringList sounds{"经过提示音", "单击提示音"};
const QStringList flags{"选择框方式", "选中", "绘制边框", "绘制焦点", "使用默认色", "标准音提示"};
bool yes(const QString &v) {
    return v == "真" || v.toInt() != 0 || v == "true";
}

class SuperButton final : public QPushButton {
    QMap<QString, int> props{{"按钮风格", 0},
                             {"对齐方式", 0},
                             {"压入方式", 0},
                             {"绘制边框", 1},
                             {"绘制焦点", 0},
                             {"使用默认色", 1},
                             {"通常前景色", 0},
                             {"通常背景色", 0xf0f0f0},
                             {"点燃前景色", 0},
                             {"点燃背景色", 0xffffff},
                             {"焦点前景色", 0},
                             {"焦点背景色", 0xf0f0f0},
                             {"标准音提示", 0},
                             {"默认类型", 0},
                             {"通常图片透明色", defaultColor},
                             {"点燃图片透明色", defaultColor},
                             {"禁止图片透明色", defaultColor}};
    QMap<QString, QByteArray> data;
    QPointer<QWidget> owner;
    std::array<QImage, 3> images;
    QImage gray;
    QString hint;
    bool hover = false;
#ifdef ECC_HAS_AUDIO
    std::unique_ptr<pcm::Stream> audio;
    QTimer poll;
#endif

    void rebuild(int i) {
        auto image = controlImage(data.value(states[i] + "图片"));
        int key = props.value(states[i] + "图片透明色");
        if (!image.isNull()) {
            auto transparent = key == defaultColor ? image.pixel(0, 0) : rgbOf(key).rgb();
            if (qAlpha(transparent))
                for (int y = 0; y < image.height(); ++y) {
                    auto row = reinterpret_cast<QRgb *>(image.scanLine(y));
                    for (int x = 0; x < image.width(); ++x)
                        if (((row[x] ^ transparent) & 0xffffffu) == 0)
                            row[x] = 0;
                }
        }
        images[i] = image;
        if (i == 0) {
            gray = image;
            for (int y = 0; y < gray.height(); ++y) {
                auto row = reinterpret_cast<QRgb *>(gray.scanLine(y));
                for (int x = 0; x < gray.width(); ++x) {
                    int n = (qGray(row[x]) + 210) / 2;
                    row[x] = qRgba(n, n, n, qAlpha(row[x]));
                }
            }
        }
        update();
    }
    void play(int i) {
        if (!isVisible() || !isEnabled() || property("_ecc_preview").toBool() ||
            QCoreApplication::arguments().contains("--ecc-test"))
            return;
        const auto clip = data.value(sounds[i]);
        if (!clip.isEmpty()) {
            auto wave = std::make_shared<pcm::AudioClip>();
            if (!wave->parse(clip))
                return;
#ifdef ECC_HAS_AUDIO
            audio = std::make_unique<pcm::Stream>(std::move(wave));
            if (audio->start(false)) {
                poll.start(200);
                return;
            }
            audio.reset();
#endif
            qWarning().noquote() << "超级按钮提示音需要可用的 Qt Multimedia 音频输出设备";
        } else if (props.value("标准音提示"))
            QApplication::beep();
    }
    QColor color(const QString &key, QColor fallback) const {
        int n = props.value(key, defaultColor);
        return n == defaultColor || props.value("使用默认色") ? fallback : rgbOf(n);
    }
    void syncDefault() {
        auto next = props.value("默认类型") && !property("_ecc_preview").toBool() ? window() : nullptr;
        if (owner == next)
            return;
        if (owner)
            owner->removeEventFilter(this);
        owner = next;
        if (owner && owner != this)
            owner->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *target, QEvent *event) override {
        if (target == owner && event->type() == QEvent::KeyPress && isEnabled() && isVisible() &&
            !owner->property("enter").toBool()) {
            auto key = static_cast<QKeyEvent *>(event);
            if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
                !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
                click();
                return true;
            }
        }
        return QPushButton::eventFilter(target, event);
    }
    void showEvent(QShowEvent *event) override {
        QPushButton::showEvent(event);
        syncDefault();
    }
    void enterEvent(QEvent *event) override {
        hover = true;
        if (props.value("按钮风格") != 1)
            play(0);
        update();
        QPushButton::enterEvent(event);
    }
    void leaveEvent(QEvent *event) override {
        hover = false;
        update();
        QPushButton::leaveEvent(event);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        const bool down = isDown() || isChecked(), hot = hover && isEnabled();
        const int style = props.value("按钮风格");
        const QString phase = hot ? "点燃" : hasFocus() ? "焦点" : "通常";
        auto paper = color(phase + "背景色", palette().color(hot ? QPalette::Light : QPalette::Button));
        auto ink = color(phase + "前景色", palette().color(QPalette::ButtonText));
        auto box = rect().adjusted(0, 0, -1, -1);
        auto dark = palette().color(QPalette::Dark);
        auto light = palette().color(QPalette::Light);
        if (down)
            paper = paper.darker(110);
        if (style == 2) {
            QLinearGradient brush(0, 0, 0, height());
            brush.setColorAt(0, paper.lighter(110));
            brush.setColorAt(1, paper.darker(107));
            p.setBrush(brush);
            p.setPen(props.value("绘制边框") ? QColor(41, 70, 108) : paper);
            p.drawRoundedRect(box, 3, 3);
            if (hot || hasFocus()) {
                p.setPen(QPen(hot ? QColor(245, 181, 75) : QColor(118, 166, 222), 2));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(box.adjusted(2, 2, -2, -2), 2, 2);
            }
        } else {
            p.fillRect(rect(), paper);
            if (style == 1 || props.value("绘制边框")) {
                p.setPen(down ? dark : light);
                p.drawLine(box.topLeft(), box.topRight());
                p.drawLine(box.topLeft(), box.bottomLeft());
                p.setPen(down ? light : dark);
                p.drawLine(box.topRight(), box.bottomRight());
                p.drawLine(box.bottomLeft(), box.bottomRight());
            }
        }
        int mode = props.value("对齐方式");
        auto image = !isEnabled()                 ? (images[2].isNull() ? gray : images[2])
                     : hot && !images[1].isNull() ? images[1]
                                                  : images[0];
        auto caption = text();
        int x = (width() - image.width()) / 2, y = (height() - image.height()) / 2;
        auto textBox = rect().adjusted(3, 1, -3, -1);
        int align = Qt::AlignCenter | Qt::TextShowMnemonic;
        if (!image.isNull() && !caption.isEmpty() && mode != 3) {
            if (mode == 1) {
                y = qMax(1, (height() - image.height() - fontMetrics().height() - 3) / 2);
                textBox.setTop(y + image.height() + 3);
                align = Qt::AlignHCenter | Qt::AlignTop | Qt::TextShowMnemonic;
            } else {
                auto label = caption;
                int amount = fontMetrics().horizontalAdvance(label.remove('&'));
                x = qMax(2, (width() - image.width() - amount - 5) / 2);
                if (mode == 0) {
                    textBox.setLeft(x + image.width() + 5);
                    align = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic;
                } else {
                    x = width() - x - image.width();
                    textBox.setRight(x - 5);
                    align = Qt::AlignVCenter | Qt::AlignRight | Qt::TextShowMnemonic;
                }
            }
        }
        p.save();
        if (down)
            p.translate(props.value("压入方式") ? QPoint(0, 1) : QPoint(1, 0));
        if (!image.isNull())
            p.drawImage(x, y, image);
        p.setPen(ink);
        if (!textBox.isEmpty())
            p.drawText(textBox, align, caption);
        p.restore();
        if (hasFocus() && (style == 1 || props.value("绘制焦点"))) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(ink, 1, Qt::DotLine));
            p.drawRect(box.adjusted(3, 3, -3, -3));
        }
    }

public:
    explicit SuperButton(const QJsonObject &fields, QWidget *parent)
        : QPushButton(fields["标题"].toString(), parent) {
#ifdef ECC_HAS_AUDIO
        connect(&poll, &QTimer::timeout, this, [this] {
            if (!audio || audio->finished() || !audio->playing()) {
                poll.stop();
                audio.reset();
            }
        });
#endif
        setAutoDefault(false);
        setCheckable(fields["选择框方式"].toBool());
        setChecked(fields["选中"].toBool());
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
            auto key = it.key();
            if (props.contains(key) || key == "提示文本")
                write(key, it.value().toVariant().toString());
        }
        for (auto key : states + sounds) {
            if (!sounds.contains(key))
                key += "图片";
            if (fields.contains(key))
                writeBytes(key, QByteArray::fromBase64(fields[key].toString().toLatin1()));
        }
        connect(this, &QAbstractButton::clicked, this, [this] { play(1); });
    }
    std::optional<QString> read(const QString &key) const {
        if (key == "标题")
            return text();
        if (key == "选择框方式")
            return isCheckable() ? "真" : "假";
        if (key == "选中")
            return isChecked() ? "真" : "假";
        if (key == "提示文本")
            return hint;
        if (flags.contains(key))
            return props.value(key) ? "真" : "假";
        if (props.contains(key))
            return QString::number(props.value(key));
        return std::nullopt;
    }
    bool write(const QString &key, const QString &value) {
        if (key == "标题")
            setText(value);
        else if (key == "选择框方式")
            setCheckable(yes(value));
        else if (key == "选中")
            setChecked(yes(value));
        else if (key == "提示文本") {
            hint = value;
            setToolTip(value.isEmpty() ? value : Qt::convertFromPlainText(value));
        } else if (props.contains(key)) {
            int n = flags.contains(key) ? int(yes(value)) : value.toInt();
            if (key == "按钮风格")
                n = qBound(0, n, 2);
            if (key == "对齐方式")
                n = qBound(0, n, 3);
            if (key == "压入方式" || key == "默认类型")
                n = qBound(0, n, 1);
            props[key] = n;
            if (key == "默认类型") {
                setDefault(n);
                if (isVisible())
                    syncDefault();
            }
            if (key.endsWith("图片透明色"))
                rebuild(states.indexOf(key.left(2)));
        } else
            return false;
        update();
        return true;
    }
    std::optional<QByteArray> readBytes(const QString &key) const {
        if (sounds.contains(key) || (key.endsWith("图片") && states.contains(key.left(2))))
            return data.value(key);
        return std::nullopt;
    }
    bool writeBytes(const QString &key, const QByteArray &raw) {
        if (!readBytes(key))
            return false;
        data[key] = raw;
        if (key.endsWith("图片"))
            rebuild(states.indexOf(key.left(2)));
        return true;
    }
};

class IpEdit final : public QFrame {
    std::array<QLineEdit *, 4> parts;
    void focusPart(int index, bool end = false) {
        if (index < 0 || index >= 4)
            return;
        auto part = parts[index];
        part->setFocus(Qt::OtherFocusReason);
        if (end)
            part->setCursorPosition(part->text().size());
        else
            part->selectAll();
    }
    void changed() {
        auto callback = handler;
        if (callback) {
            QVariantList args;
            callback(&args);
        }
    }

protected:
    bool eventFilter(QObject *target, QEvent *event) override {
        if (event->type() == QEvent::KeyPress)
            for (int i = 0; i < 4; ++i) {
                auto part = parts[i];
                if (target != part)
                    continue;
                auto key = static_cast<QKeyEvent *>(event);
                if (key->matches(QKeySequence::Paste)) {
                    auto data = QApplication::clipboard()->text();
                    if (data.contains('.')) {
                        setAddress(data.trimmed());
                        return true;
                    }
                }
                if ((key->key() == Qt::Key_Period || key->text() == "。") && !part->text().isEmpty()) {
                    if (i < 3)
                        focusPart(i + 1);
                    return true;
                }
                if (!part->hasSelectedText()) {
                    if (key->key() == Qt::Key_Right && i < 3 &&
                        part->cursorPosition() == part->text().size()) {
                        focusPart(i + 1);
                        return true;
                    }
                    if ((key->key() == Qt::Key_Left || key->key() == Qt::Key_Backspace) && i > 0 &&
                        part->cursorPosition() == 0) {
                        focusPart(i - 1, true);
                        return true;
                    }
                }
            }
        return QFrame::eventFilter(target, event);
    }

public:
    EventHandler handler;
    explicit IpEdit(const QJsonObject &settings, QWidget *parent) : QFrame(parent) {
        setFrameStyle(int(QFrame::StyledPanel) | int(QFrame::Sunken));
        setBackgroundRole(QPalette::Base);
        setAutoFillBackground(true);
        auto layout = new QHBoxLayout(this);
        layout->setContentsMargins(2, 1, 2, 1);
        layout->setSizeConstraint(QLayout::SetNoConstraint);
        layout->setSpacing(0);
        auto validator = new QRegularExpressionValidator(
            QRegularExpression("(?:25[0-5]|2[0-4][0-9]|[01]?[0-9]?[0-9])?"), this);
        for (int i = 0; i < 4; ++i) {
            if (i)
                layout->addWidget(new QLabel(".", this));
            auto part = parts[i] = new QLineEdit(this);
            part->setFrame(false);
            part->setMaxLength(3);
            part->setValidator(validator);
            part->setAlignment(Qt::AlignCenter);
            part->setMinimumWidth(0);
            part->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
            part->installEventFilter(this);
            layout->addWidget(part, 1);
            connect(part, &QLineEdit::textEdited, this, [this, i](const QString &value) {
                if (value.size() == 3 && i < 3)
                    focusPart(i + 1);
                changed();
            });
        }
        setFocusProxy(parts[0]);
        setFocusPolicy(Qt::StrongFocus);
        setAddress(settings["地址"].toString());
    }
    QString address() const {
        bool empty = true;
        QStringList fields;
        for (auto part : parts) {
            if (!part->text().isEmpty())
                empty = false;
            fields << QString::number(part->text().toInt());
        }
        return empty ? QString{} : fields.join('.');
    }
    void setAddress(const QString &value) {
        auto fields = value.split('.');
        bool valid = fields.size() == 4;
        for (const auto &field : fields) {
            if (field.isEmpty() || field.size() > 3 || field.toInt() > 255)
                valid = false;
            for (auto c : field)
                if (c < '0' || c > '9')
                    valid = false;
        }
        for (int i = 0; i < 4; ++i)
            parts[i]->setText(valid ? QString::number(fields[i].toInt()) : QString{});
        changed();
    }
};

class Divider final : public QFrame {
    int axis = 0, background = defaultColor;
    int anchor = 0, origin = 0;
    bool dragging = false;
    int posFor(QPoint p) const { return axis ? p.x() : p.y(); }

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton)
            return QFrame::mousePressEvent(event);
        origin = posFor(pos());
        anchor = posFor(event->globalPos());
        dragging = true;
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (!dragging || !(event->buttons() & Qt::LeftButton) || !parentWidget())
            return QFrame::mouseMoveEvent(event);
        auto limit = axis ? parentWidget()->width() - width() : parentWidget()->height() - height();
        auto position = qBound(0, origin + posFor(event->globalPos()) - anchor, qMax(limit, 0));
        if (axis)
            move(position, y());
        else
            move(x(), position);
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (!dragging || event->button() != Qt::LeftButton)
            return QFrame::mouseReleaseEvent(event);
        event->accept();
        dragging = false;
        auto callback = handler;
        int destination = posFor(pos());
        if (callback && origin != destination) {
            QVariantList args{origin, destination};
            callback(&args);
        }
    }

public:
    EventHandler handler;
    explicit Divider(const QJsonObject &settings, QWidget *parent) : QFrame(parent) {
        setFrameStyle(int(QFrame::Panel) | int(QFrame::Raised));
        setAutoFillBackground(true);
        write("方向", QString::number(settings["方向"].toInt()));
        write("背景颜色", QString::number(settings["背景颜色"].toInt(defaultColor)));
    }
    bool write(const QString &key, const QString &value) {
        if (key == "方向") {
            axis = value.toInt() == 1;
            setCursor(axis ? Qt::SplitHCursor : Qt::SplitVCursor);
        } else if (key == "背景颜色") {
            background = value.toInt();
            auto p = QPalette();
            if (background != defaultColor)
                p.setColor(QPalette::Window, rgbOf(background));
            setPalette(p);
        } else
            return false;
        return true;
    }
    std::optional<QString> read(const QString &key) const {
        if (key == "方向")
            return QString::number(axis);
        if (key == "背景颜色")
            return QString::number(background);
        return std::nullopt;
    }
};
} // namespace

QWidget *makeIext2Extras(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "超级按钮")
        return new SuperButton(settings, parent);
    if (kind == "IP编辑框")
        return new IpEdit(settings, parent);
    if (kind == "分隔条")
        return new Divider(settings, parent);
    return nullptr;
}
bool bindIext2Extras(QObject *obj, const QString &key, EventHandler handler) {
    if (auto b = dynamic_cast<SuperButton *>(obj); b && key == "被单击") {
        QObject::connect(b, &QAbstractButton::clicked, b, [handler] {
            QVariantList args;
            handler(&args);
        });
        return true;
    }
    if (auto ip = dynamic_cast<IpEdit *>(obj); ip && key == "地址被改变") {
        ip->handler = std::move(handler);
        return true;
    }
    if (auto line = dynamic_cast<Divider *>(obj); line && key == "被拖动") {
        line->handler = std::move(handler);
        return true;
    }
    return false;
}
std::optional<QString> readIext2Extras(QObject *obj, const QString &key) {
    if (auto b = dynamic_cast<SuperButton *>(obj))
        return b->read(key);
    if (auto ip = dynamic_cast<IpEdit *>(obj); ip && key == "地址")
        return ip->address();
    if (auto line = dynamic_cast<Divider *>(obj))
        return line->read(key);
    return std::nullopt;
}
bool writeIext2Extras(QObject *obj, const QString &key, const QString &value) {
    if (auto b = dynamic_cast<SuperButton *>(obj))
        return b->write(key, value);
    if (auto ip = dynamic_cast<IpEdit *>(obj); ip && key == "地址") {
        ip->setAddress(value);
        return true;
    }
    if (auto line = dynamic_cast<Divider *>(obj))
        return line->write(key, value);
    return false;
}
std::optional<QByteArray> readIext2ExtrasBytes(QObject *obj, const QString &key) {
    if (auto b = dynamic_cast<SuperButton *>(obj))
        return b->readBytes(key);
    return std::nullopt;
}
bool writeIext2ExtrasBytes(QObject *obj, const QString &key, const QByteArray &value) {
    if (auto b = dynamic_cast<SuperButton *>(obj))
        return b->writeBytes(key, value);
    return false;
}
std::optional<QVariant> iext2ExtrasCommand(QObject *, int, const QVariantList &) {
    return std::nullopt;
}
} // namespace e::rt
