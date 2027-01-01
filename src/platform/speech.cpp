#include "speech_backend.hpp"
#include "playback.hpp"
#include "../libs/extensions.hpp"
#include "../rt_array.hpp"
#include <QtEndian>

#if defined(Q_OS_WIN)
#include "speech_win.hpp"
#elif !defined(Q_OS_MACOS)
#include "speech_linux.hpp"
#endif

namespace e::rt::speech {
namespace {
constexpr int maxText = 32768, maxFile = 1024 * 1024;
bool validText(const QString &value) {
    return !value.isEmpty() && value.size() <= maxText && !value.contains(QChar::Null) &&
           !value.trimmed().isEmpty();
}
QString fileName(QString name) {
    return playback::localPath(name.replace('\\', '/'));
}
QString decodeDocument(const QByteArray &raw) {
    auto decode = [&](QTextCodec *codec) {
        QTextCodec::ConverterState state;
        auto value = codec->toUnicode(raw.constData(), raw.size(), &state);
        return state.invalidChars || state.remainingChars ? QString{} : value;
    };
    if (auto codec = QTextCodec::codecForUtfText(raw, nullptr))
        return decode(codec);
    auto value = decode(QTextCodec::codecForName("UTF-8"));
    return value.isNull() ? decode(QTextCodec::codecForName("GB18030")) : value;
}
QString documentText(const QString &name, bool xml) {
    auto path = fileName(name);
    QFileInfo info(path);
    if (path.isEmpty() || !info.isFile() || info.size() < 1 || info.size() > maxFile)
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(maxFile + 1);
    if (bytes.size() > maxFile || file.error() != QFile::NoError)
        return {};
    auto input = decodeDocument(bytes);
    if (!xml)
        return validText(input) ? input : QString{};
    // SAPI XML text is portable, but its playback and file directives are
    // not. Extract text nodes and pass only plain text to every backend.
    QXmlStreamReader reader(input);
    reader.setEntityExpansionLimit(0);
    QString out;
    int level = 0;
    while (!reader.atEnd()) {
        auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference ||
            token == QXmlStreamReader::ProcessingInstruction)
            return {};
        if (reader.isStartElement()) {
            if (++level > 64)
                return {};
            auto tag = reader.name().toString().toLower();
            if (tag == "script" || tag == "audio" || tag == "object" || tag == "lexicon" ||
                tag == "include")
                return {};
            if (tag == "break" || tag == "silence" || tag == "p" || tag == "s")
                out += ' ';
        } else if (reader.isEndElement())
            --level;
        else if (reader.isCharacters())
            out += reader.text();
        if (out.size() > maxText)
            return {};
    }
    return !reader.hasError() && validText(out) ? out.simplified() : QString{};
}

bool writeWave(const QString &path, const Mono &mono) {
    const int n = mono.samples.size();
    if (n < 2 || n % 2 || n > maxSamples || mono.rate < 1000 || mono.rate > 192000)
        return false;
    QByteArray header;
    QDataStream out(&header, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(n + 36);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(mono.rate) << quint32(mono.rate * 2)
        << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << quint32(n);
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(header) == 44 && file.write(mono.samples) == n &&
           file.commit();
}

// Voice operations and timer callbacks live on the application thread. A
// copied SDK object refers to the same engine and the same feedback target.
class Speaker final : public QObject {
    std::unique_ptr<Engine> engine;
    QTimer poll;
    QElapsedTimer started;
    bool active = false, closed = false, attempted = false, failed = false, rendering = false,
         observed = false;
    quint64 generation = 0, feedbackVersion = 0;
    int feedback = 0;

    void post(int event) {
        if (!feedback)
            return;
        // A synchronous request may return just before its final event is
        // dispatched. Preserve that event when the next request reuses the
        // label. Changing labels or releasing the engine revokes old events.
        QTimer::singleShot(0, this, [this, event, serial = feedbackVersion] {
            if (feedbackVersion == serial)
                controlFeedback(feedback, event, 0);
        });
    }
    void finished(bool error = false) {
        poll.stop();
        if (!active)
            return;
        failed = error;
        active = false;
        post(2);
    }
    void check() {
        if (!active || !engine)
            return;
        auto state = engine->state();
        if (state == State::Idle) {
            if (observed || started.elapsed() >= 300)
                finished();
        } else if (state == State::Error)
            finished(true);
        else
            observed = true;
    }

public:
    Speaker() {
        poll.setInterval(25);
        connect(&poll, &QTimer::timeout, this, [this] { check(); });
    }
    bool status(int op) {
        if (rendering || op < 0 || op > 2)
            return false;
        if (op) {
            ++generation;
            ++feedbackVersion;
            poll.stop();
            if (active && engine)
                engine->control(0);
            engine.reset();
            feedback = 0;
            active = false;
            attempted = false;
            closed = op == 1;
            if (closed)
                return true;
        }
        if (closed)
            return false;
        if (!attempted) {
            attempted = true;
            engine = localEngine();
            if (!engine || engine->voices().isEmpty())
                qWarning().noquote() << "未检测到可用的本地语音合成引擎和声音。";
        }
        return engine && !engine->voices().isEmpty();
    }
    bool option(int kind, int value) {
        if ((kind == 0 && value >= 0 && value <= 100) || (kind == 1 && value >= -10 && value <= 10))
            return status(0) && engine->option(kind, value);
        return false;
    }
    bool select(const QString &name) {
        return !name.isEmpty() && !active && status(0) && engine->select(name);
    }
    QStringList voices() { return status(0) ? engine->voices() : QStringList{}; }
    bool say(const QString &value, int timeout, int label) {
        if (!validText(value) || (label && !qobject_cast<QLabel *>(controlFromHandle(label))) || !status(0))
            return false;
        if (active && !control(0))
            return false;
        if (!engine->say(value))
            return false;
        const auto id = ++generation;
        active = true;
        failed = false;
        observed = engine->state() != State::Idle;
        if (feedback != label)
            ++feedbackVersion;
        feedback = label;
        started.start();
        post(1);
        poll.start();
        if (!timeout)
            return true;
        while (active && generation == id && (timeout < 0 || started.elapsed() < timeout)) {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 5);
            if (generation != id)
                return false;
            check();
            if (active)
                QThread::msleep(2);
        }
        return id == generation && !failed;
    }
    bool control(int op) {
        if (!active || rendering || !engine || op < 0 || op > 2)
            return false;
        if (op && (engine->state() != (op == 1 ? State::Speaking : State::Paused)))
            return false;
        if (!engine->control(op))
            return false;
        if (!op)
            finished();
        return true;
    }
    bool save(const QString &value, const QString &name) {
        if (!validText(value) || active || rendering)
            return false;
        auto path = fileName(name);
        if (path.isEmpty() || QFileInfo(path).isDir() || !status(0))
            return false;
        QScopedValueRollback<bool> sync(rendering, true);
        auto mono = engine->render(value);
        if (mono.samples.isEmpty()) {
            qWarning().noquote() << "当前本地声音无法导出 PCM WAV 文件，请检查本机的语音合成后端。";
            return false;
        }
        return writeWave(path, mono);
    }
};
struct Reader final : NativeObject {
    std::shared_ptr<Speaker> state;
    Reader() {
        auto app = QCoreApplication::instance();
        if (app && app->thread() == QThread::currentThread())
            state = std::shared_ptr<Speaker>(new Speaker, [](Speaker *s) {
                if (s->thread() == QThread::currentThread())
                    delete s;
                else
                    s->deleteLater();
            });
    }
    Reader *clone() const override { return new Reader(*this); }
};
std::shared_ptr<Speaker> speaker(Object *value) {
    auto handle = dynamic_cast<Reader *>(value);
    if (!handle || !handle->state || handle->state->thread() != QThread::currentThread())
        return {};
    return handle->state;
}
// Inactive imported recognition controls retain their ordinary form
// properties. The four recognition commands carry compile-time diagnostics.
struct Recognition final : NativeObject {
    QMap<QString, QVariant> properties;
    Recognition *clone() const override { return new Recognition(*this); }
    QVariant property(const QString &name) const override { return properties.value(name); }
    bool setProperty(const QString &name, const QVariant &value) override {
        properties[name] = value;
        return true;
    }
};
} // namespace

extern "C" {
Object *e_speech_new() {
    return new Reader;
}
Object *e_speech_component() {
    return new Recognition;
}
i32 e_speech_status(Object *handle, i32 op) {
    auto s = speaker(handle);
    return s && s->status(op);
}
i32 e_speech_say(Object *handle, Object *value, i32 timeout, i32 label) {
    auto s = speaker(handle);
    return s && s->say(str(value), timeout, label);
}
i32 e_speech_file(Object *handle, Object *value, Object *path) {
    auto s = speaker(handle);
    return s && s->save(str(value), str(path));
}
i32 e_speech_control(Object *handle, i32 op) {
    auto s = speaker(handle);
    return s && s->control(op);
}
i32 e_speech_option(Object *handle, i32 kind, i32 value) {
    auto s = speaker(handle);
    return s && s->option(kind, value);
}
Object *e_speech_list(Object *handle) {
    auto s = speaker(handle);
    auto names = s ? s->voices() : QStringList{};
    auto result = new Array(true);
    result->dims = {names.size()};
    result->data.resize(names.size());
    for (int i = 0; i < names.size(); ++i)
        result->data[i].object = text(names[i]);
    return result;
}
i32 e_speech_voice(Object *handle, Object *name) {
    auto s = speaker(handle);
    return s && s->select(str(name));
}
Object *e_speech_text(Object *path, i32 xml) {
    return text(documentText(str(path), xml));
}
}
} // namespace e::rt::speech
