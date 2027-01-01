#include "recording.hpp"
#include "../rt.hpp"
#include <memory>
#ifdef Q_OS_WIN
#include "localfile_win.hpp"
#endif
#ifdef ECC_HAS_AUDIO
#include "pcm.hpp"
#include "../libs/extensions.hpp"
#include <QAudioInput>
#if defined(Q_OS_MACOS) && defined(__OBJC__)
#import <AVFoundation/AVFoundation.h>
#endif
#endif

using namespace e::rt;
using recording::Session;
namespace {
bool disabled() {
    const auto flag = qgetenv("ECC_DISABLE_RECORDING");
    return !flag.isNull() && flag != "0";
}
bool save(const Session &session, const QString &name, bool overwrite) {
    if (!session.position())
        return false;
#ifdef Q_OS_WIN
    const QString path = winfile::localPath(name, true);
    if (path.isEmpty() || path.endsWith(".lnk", Qt::CaseInsensitive))
        return false;
#else
    if (name.isEmpty() || name.contains(QChar::Null) || name.contains("://") || name.startsWith(':') ||
        name.startsWith("//") || name.contains('\\'))
        return false;
    const auto path = QDir::cleanPath(QDir::current().absoluteFilePath(name));
    const QFileInfo info(path);
    if (info.isSymLink() || (info.exists() && !info.isFile()))
        return false;
#endif
    if (!overwrite) {
        // NewOnly checks absence atomically, including a concurrent creator.
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return false;
        if (session.writeWave(out) && out.flush())
            return true;
        out.remove();
        return false;
    }
    QSaveFile out(path);
    return out.open(QIODevice::WriteOnly) && session.writeWave(out) && out.commit();
}

#ifdef ECC_HAS_AUDIO
bool authorized() {
#ifdef Q_OS_MACOS
#ifdef __OBJC__
    @autoreleasepool {
        id description = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"];
        if (![description isKindOfClass:[NSString class]] ||
            ![[description
                stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]]
                length]) {
            qWarning().noquote() << "此应用的 Info.plist 缺少 NSMicrophoneUsageDescription，不能录音。";
            return false;
        }
        // Query only. A missing grant is never a request to prompt the OS.
        if (@available(macOS 10.14, *)) {
            if ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio] ==
                AVAuthorizationStatusAuthorized)
                return true;
        }
        qWarning().noquote() << "此应用尚未获 macOS 麦克风授权，不能录音。";
        return false;
    }
#else
    qWarning().noquote() << "此版本未包含 macOS 麦克风权限检查，已禁用录音。";
    return false;
#endif
#elif defined(Q_OS_WIN) || (defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID))
    return true;
#else
    qWarning().noquote() << "当前平台不支持前台录音。";
    return false;
#endif
}

bool foreground(QWidget *window) {
    if (disabled() || !window || QCoreApplication::closingDown() ||
        QGuiApplication::applicationState() != Qt::ApplicationActive || !window->isVisible() ||
        window->isMinimized() || !window->windowHandle() || !window->windowHandle()->isExposed() ||
        !projectControlHandle(window))
        return false;
    auto *active = QApplication::activeWindow();
    return active && (active == window || (active->isModal() && window->isAncestorOf(active)));
}
QWidget *projectWindow() {
    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (!app || app->thread() != QThread::currentThread() || QCoreApplication::closingDown())
        return nullptr;
    const auto platform = app->platformName();
    if (platform != "cocoa" && platform != "windows" && platform != "xcb" && platform != "wayland" &&
        platform != "wayland-egl")
        return nullptr;
    auto *window = app->activeWindow();
    return foreground(window) ? window : nullptr;
}

// Programmatic click(), default Enter and closing the box must never approve.
// Only a real release on the focused confirmation button can grant this take.
class Confirmation final : public QObject {
    bool released = false;
    bool eventFilter(QObject *target, QEvent *event) override {
        if (event->spontaneous() && event->type() == QEvent::MouseButtonRelease) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            released = mouse->button() == Qt::LeftButton &&
                       static_cast<QPushButton *>(target)->rect().contains(mouse->pos());
        } else if (event->spontaneous() && event->type() == QEvent::KeyRelease) {
            auto *key = static_cast<QKeyEvent *>(event);
            released = key->key() == Qt::Key_Space && !key->isAutoRepeat() &&
                       static_cast<QPushButton *>(target)->hasFocus();
        }
        return false;
    }

public:
    bool ask(QWidget *parent, bool waveform) {
        auto *dialog =
            new QMessageBox(QMessageBox::Question, "使用麦克风",
                            waveform ? "允许此程序在前台接收麦克风声波？仅保留最近一段声波样本。"
                                     : "允许此程序在前台录音？程序可以将本次录音保存到本地文件。",
                            QMessageBox::NoButton, parent);
        QPointer<QMessageBox> guard(dialog);
        dialog->setInformativeText("单击窗口上的停止按钮可以随时结束。应用退到后台时自动停止。");
        auto *cancel = dialog->addButton("取消", QMessageBox::RejectRole);
        auto *allow =
            dialog->addButton(waveform ? "允许本次采样" : "允许本次录音", QMessageBox::AcceptRole);
        dialog->setDefaultButton(cancel);
        dialog->setEscapeButton(cancel);
        allow->installEventFilter(this);
        QTimer::singleShot(30000, dialog, &QDialog::reject);
        dialog->exec();
        if (!guard)
            return false;
        const bool ok = released && dialog->clickedButton() == allow;
        delete dialog;
        return ok;
    }
};

QAudioFormat selectFormat(const QAudioDeviceInfo &device, recording::Format requested) {
    QAudioFormat format;
    format.setCodec("audio/pcm");
    format.setSampleType(QAudioFormat::SignedInt);
    format.setSampleSize(16);
    format.setByteOrder(QAudioFormat::LittleEndian);
    for (int channels : {requested.channels, 3 - requested.channels}) {
        format.setChannelCount(channels);
        for (int rate : {requested.rate, 48000, 44100}) {
            if (rate < requested.rate)
                continue;
            format.setSampleRate(rate);
            if (device.isFormatSupported(format))
                return format;
        }
    }
    return {};
}
#endif

class Capture final : public QObject {
#ifdef ECC_HAS_AUDIO
    std::unique_ptr<QAudioInput> input;
    QPointer<QIODevice> reader;
    QPointer<QWidget> owner;
    QPointer<QPushButton> indicator;
    QTimer timer;
    QByteArray partial;
    int channels = 0;
    bool indicated() const {
        if (!foreground(owner) || !indicator || !indicator->isVisible() ||
            !owner->rect().contains(indicator->geometry()) || indicator->visibleRegion().isEmpty())
            return false;
        return QGuiApplication::screenAt(indicator->mapToGlobal(indicator->rect().center())) != nullptr;
    }
    bool showIndicator(QWidget *parent) {
        owner = parent;
        indicator = new QPushButton(session.waveform() ? "麦克风采样中 · 停止" : "正在录音 · 停止", parent);
        indicator->setProperty("_ecc_recording", true);
        indicator->setStyleSheet(
            "QPushButton { background:#a51422; color:white; font-weight:bold; padding:6px; }");
        indicator->adjustSize();
        int top = 0;
        for (auto *other : parent->findChildren<QPushButton *>(QString(), Qt::FindDirectChildrenOnly))
            if (other != indicator && other->isVisible() && other->property("_ecc_recording").toBool())
                top = qMax(top, other->geometry().bottom() + 1);
        indicator->move(parent->width() - indicator->width(), top);
        connect(indicator, &QPushButton::clicked, this, [this] { stop(); });
        parent->installEventFilter(this);
        indicator->show();
        indicator->raise();
        return indicated();
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == owner && (event->type() == QEvent::Hide || event->type() == QEvent::Destroy ||
                                (event->type() == QEvent::WindowStateChange && owner->isMinimized())))
            stop();
        return false;
    }
    bool readFrames() {
        if (!input || !reader || input->state() == QAudio::StoppedState ||
            input->error() != QAudio::NoError || !indicated())
            return false;
        if (input->bytesReady() <= 0)
            return true;
        QByteArray chunk = reader->read(65536);
        if (chunk.isEmpty())
            return true;
        if (!partial.isEmpty())
            chunk.prepend(partial);
        pcm::AudioClip block;
        block.bits = 16;
        block.channels = channels;
        block.frames = chunk.size() / (2 * channels);
        partial = chunk.mid(block.frames * 2 * channels);
        block.pcm = std::move(chunk);
        for (int i = 0; i < block.frames; ++i)
            if (!session.push(qint16(block.sample(i, 0)), qint16(block.sample(i, 1))))
                return false;
        return true;
    }
    void disconnectInput() {
        timer.stop();
        if (owner)
            owner->removeEventFilter(this);
        owner.clear();
        if (indicator) {
            indicator->hide();
            indicator->deleteLater();
            indicator.clear();
        }
        reader.clear();
        if (input) {
            input->stop();
            input.reset();
        }
        partial.clear();
    }
    bool connectInput(bool resume) {
        auto window = QPointer<QWidget>(projectWindow());
        if (!window) {
            qWarning().noquote() << "录音只允许在本程序的可见前台窗口中由用户确认。";
            return false;
        }
        static thread_local bool confirming = false;
        if (confirming)
            return false;
        QScopedValueRollback<bool> guard(confirming, true);
        if (!Confirmation().ask(window, session.waveform()) || !foreground(window) || !authorized() ||
            !foreground(window) || !showIndicator(window))
            return false;
        // Even defaultInputDevice() can initialize an audio plugin. Nothing
        // above this line enumerates or opens audio devices.
        auto device = QAudioDeviceInfo::defaultInputDevice();
        if (device.isNull() || !indicated())
            return false;
        auto format = selectFormat(device, session.format());
        if (!format.isValid() || !indicated())
            return false;
        auto candidate = std::make_unique<QAudioInput>(device, format);
        if (!indicated())
            return false;
        auto *stream = candidate->start();
        if (!stream || candidate->error() != QAudio::NoError ||
            candidate->state() == QAudio::StoppedState || !indicated() ||
            !session.begin(format.sampleRate(), resume)) {
            candidate->stop();
            return false;
        }
        channels = format.channelCount();
        input = std::move(candidate);
        reader = stream;
        timer.start(10);
        return true;
    }
#endif
public:
    Session session;
    bool opening = false;
    explicit Capture(Session::Kind kind) : session(kind) {
#ifdef ECC_HAS_AUDIO
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!readFrames())
                stop();
        });
        if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance()))
            connect(app, &QGuiApplication::applicationStateChanged, this,
                    [this](Qt::ApplicationState state) {
                        if (input && state != Qt::ApplicationActive)
                            stop();
                    });
#endif
    }
    ~Capture() override { stop(); }
    bool begin(bool resume = false) {
        if (disabled() || opening || session.active() || session.paused() != resume)
            return false;
#ifdef ECC_HAS_AUDIO
        QScopedValueRollback<bool> guard(opening, true);
        if (connectInput(resume))
            return true;
        disconnectInput();
#else
        qWarning().noquote() << "此版本缺少 Qt Multimedia 输入后端，不能录音。";
#endif
        return false;
    }
    bool pause() {
#ifdef ECC_HAS_AUDIO
        if (!session.active())
            return false;
        const bool ok = readFrames();
        disconnectInput();
        if (!ok) {
            session.stop();
            return false;
        }
#endif
        return session.pause();
    }
    bool stop() {
#ifdef ECC_HAS_AUDIO
        if (input && session.active())
            readFrames();
        disconnectInput();
#endif
        return session.stop();
    }
};

struct RecordingComponent final : NativeObject {
    std::shared_ptr<Capture> capture;
    explicit RecordingComponent(Session::Kind kind)
        : capture(new Capture(kind), [](Capture *value) {
              if (value->thread() == QThread::currentThread())
                  delete value;
              else
                  value->deleteLater();
          }) {}
    RecordingComponent *clone() const override { return new RecordingComponent(*this); }
};
std::shared_ptr<Capture> capture(Object *o, bool waveform = false) {
    auto *item = dynamic_cast<RecordingComponent *>(o);
    if (!item || item->capture->thread() != QThread::currentThread() ||
        item->capture->session.waveform() != waveform)
        return {};
    return item->capture;
}
} // namespace

extern "C" {
Object *e_record_new() {
    return new RecordingComponent(Session::Kind::Recorder);
}
Object *e_waveform_new() {
    return new RecordingComponent(Session::Kind::Waveform);
}
i32 e_record_start(Object *o) {
    auto c = capture(o);
    return c && c->begin();
}
i32 e_record_active(Object *o) {
    auto c = capture(o);
    return c && c->session.active();
}
i32 e_record_pause(Object *o) {
    auto c = capture(o);
    return c && c->pause();
}
i32 e_record_resume(Object *o) {
    auto c = capture(o);
    return c && c->begin(true);
}
i32 e_record_stop(Object *o) {
    auto c = capture(o);
    return c && c->stop();
}
i32 e_record_format(Object *o, i32 channels, i32 rate, i32 bits) {
    auto c = capture(o);
    return c && !c->opening && c->session.configure({channels, rate, bits});
}
i32 e_record_info(Object *o, i32 field) {
    auto c = capture(o);
    if (!c)
        return -1;
    auto format = c->session.format();
    switch (field) {
        case 0:
            return format.channels;
        case 1:
            return format.rate;
        case 2:
            return format.bits;
        case 3:
            return c->session.position();
        default:
            return -1;
    }
}
i32 e_record_save(Object *o, Object *file, i32 overwrite) {
    auto c = capture(o);
    return c && save(c->session, str(file), overwrite);
}
i32 e_waveform_open(Object *o) {
    auto c = capture(o, true);
    return c && c->begin();
}
i32 e_waveform_active(Object *o) {
    auto c = capture(o, true);
    return c && c->session.active();
}
i32 e_waveform_close(Object *o) {
    auto c = capture(o, true);
    return c && c->stop();
}
i32 e_waveform_interval(Object *o, i32 ms) {
    auto c = capture(o, true);
    return c && !c->opening && c->session.setInterval(ms);
}
i32 e_waveform_get_interval(Object *o) {
    auto c = capture(o, true);
    return c ? c->session.interval() : 0;
}
i32 e_waveform_bound(Object *o) {
    auto c = capture(o, true);
    return c ? c->session.bound() : 0;
}
i32 e_waveform_sample(Object *o, i32 index) {
    auto c = capture(o, true);
    return c ? c->session.sample(index) : Session::missing;
}
}
