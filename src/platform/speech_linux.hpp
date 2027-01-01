#pragma once
#include "speech_backend.hpp"
#ifdef ECC_HAS_TTS
#include <QTextToSpeech>
#endif
#ifdef ECC_HAS_ESPEAK
#include <espeak-ng/speak_lib.h>
#include "pcm.hpp"
#endif

namespace e::rt::speech {
namespace {
#ifdef ECC_HAS_ESPEAK
// The eSpeak C interface has a single process-wide synthesizer. All callers
// run on the application's thread. Select the voice anew for each request.
struct OfflineSynth {
    int frequency = 0;
    QString preferred;
    QMap<QString, QByteArray> voices;
    struct Job {
        QByteArray bytes;
        bool overflow = false;
    };
    static int collect(short *samples, int count, espeak_EVENT *events) {
        if (!samples || count <= 0)
            return 0;
        auto target = events ? static_cast<Job *>(events->user_data) : nullptr;
        if (!target)
            return 1;
        if (count > (maxSamples - target->bytes.size()) / 2) {
            target->overflow = true;
            return 1;
        }
        int offset = target->bytes.size();
        target->bytes.resize(offset + count * 2);
        qToLittleEndian<qint16>(samples, count, target->bytes.data() + offset);
        return 0;
    }
    OfflineSynth() {
        frequency = espeak_Initialize(AUDIO_OUTPUT_SYNCHRONOUS, 50, nullptr, espeakINITIALIZE_DONT_EXIT);
        if (frequency <= 0)
            return;
        espeak_SetSynthCallback(collect);
        auto list = espeak_ListVoices(nullptr);
        for (int i = 0; list && list[i]; ++i) {
            auto item = list[i];
            auto name = QString::fromUtf8(item->name);
            if (name.isEmpty())
                continue;
            voices[name] = item->name;
            QByteArray code = item->languages && item->languages[0] ? item->languages + 1 : "";
            if (preferred.isEmpty() || code == "cmn" || code == "zh")
                preferred = name;
        }
    }
    ~OfflineSynth() {
        if (frequency > 0)
            espeak_Terminate();
    }
    Mono render(const QString &name, const QString &text, int rate, int volume) {
        auto voice = voices.value(name);
        int speed = espeakRATE_NORMAL + rate *
                                            (rate < 0 ? espeakRATE_NORMAL - espeakRATE_MINIMUM
                                                      : espeakRATE_MAXIMUM - espeakRATE_NORMAL) /
                                            10;
        if (voice.isEmpty() || espeak_SetVoiceByName(voice.constData()) != EE_OK ||
            espeak_SetParameter(espeakRATE, speed, 0) != EE_OK ||
            espeak_SetParameter(espeakVOLUME, volume, 0) != EE_OK)
            return {};
        auto data = text.toUtf8();
        Job job;
        auto result = espeak_Synth(data.constData(), size_t(data.size()) + 1, 0, POS_CHARACTER, 0,
                                   espeakCHARS_UTF8 | espeakENDPAUSE, nullptr, &job);
        if (result != EE_OK || job.overflow)
            return {};
        return {frequency, job.bytes};
    }
};
class EspeakEngine final : public Engine {
    OfflineSynth &synth;
    QString selected;
#ifdef ECC_HAS_AUDIO
    std::unique_ptr<pcm::Stream> stream;
    bool paused = false;
#endif
public:
    explicit EspeakEngine(OfflineSynth &source) : synth(source), selected(source.preferred) {}
    QStringList voices() const override { return synth.voices.keys(); }
    bool select(const QString &name) override {
        if (!synth.voices.contains(name))
            return false;
        selected = name;
        return true;
    }
    Mono render(const QString &text) override { return synth.render(selected, text, rate, volume); }
    bool say(const QString &text) override {
#ifdef ECC_HAS_AUDIO
        auto output = render(text);
        if (output.samples.isEmpty())
            return false;
        auto wave = std::make_shared<pcm::AudioClip>();
        wave->pcm = output.samples;
        wave->rate = output.rate;
        wave->bits = 16;
        wave->channels = 1;
        wave->frames = wave->pcm.size() / 2;
        paused = false;
        stream = std::make_unique<pcm::Stream>(std::move(wave));
        if (stream->start(false))
            return true;
        stream.reset();
#else
        Q_UNUSED(text);
#endif
        qWarning().noquote() << "本机没有可用的 Qt Multimedia 语音输出，仍可写入波形文件。";
        return false;
    }
    State state() const override {
#ifdef ECC_HAS_AUDIO
        if (stream && !stream->finished() && stream->playing())
            return paused ? State::Paused : State::Speaking;
#endif
        return State::Idle;
    }
    bool control(int op) override {
#ifdef ECC_HAS_AUDIO
        if (!stream)
            return false;
        if (!op) {
            stream.reset();
            return true;
        }
        paused = op == 1;
        stream->setMix({}, !paused);
        return true;
#else
        Q_UNUSED(op);
        return false;
#endif
    }
};
#endif

#ifdef ECC_HAS_TTS
class QtSpeech final : public Engine {
    QTextToSpeech tts{"speechd"};
    struct Voice {
        QLocale locale;
        QVoice voice;
    };
    QMap<QString, Voice> available;

public:
    QtSpeech() {
        if (tts.state() == QTextToSpeech::BackendError)
            return;
        auto original = tts.locale();
        QString chinese;
        auto locales = tts.availableLocales();
        if (locales.isEmpty())
            locales << original;
        for (const auto &locale : locales) {
            tts.setLocale(locale);
            for (auto voice : tts.availableVoices()) {
                auto name = voice.name();
                if (name.isEmpty())
                    continue;
                if (available.contains(name))
                    name += " (" + locale.name() + ")";
                available.insert(name, {locale, voice});
                if (chinese.isEmpty() && locale.language() == QLocale::Chinese)
                    chinese = name;
            }
        }
        if (chinese.isEmpty())
            tts.setLocale(original);
        else
            select(chinese);
    }
    QStringList voices() const override { return available.keys(); }
    bool select(const QString &name) override {
        auto it = available.constFind(name);
        if (it == available.cend())
            return false;
        tts.setLocale(it->locale);
        tts.setVoice(it->voice);
        return tts.state() != QTextToSpeech::BackendError;
    }
    bool option(int kind, int value) override {
        if (kind)
            tts.setRate(value / 10.);
        else
            tts.setVolume(value / 100.);
        return tts.state() != QTextToSpeech::BackendError && Engine::option(kind, value);
    }
    bool say(const QString &text) override {
        tts.say(text);
        return tts.state() != QTextToSpeech::BackendError;
    }
    State state() const override {
        switch (tts.state()) {
            case QTextToSpeech::Speaking:
                return State::Speaking;
            case QTextToSpeech::Paused:
                return State::Paused;
            case QTextToSpeech::Ready:
                return State::Idle;
            default:
                return State::Error;
        }
    }
    bool control(int op) override {
        if (!op)
            tts.stop();
        else if (op == 1)
            tts.pause();
        else
            tts.resume();
        return tts.state() != QTextToSpeech::BackendError;
    }
    Mono render(const QString &) override {
        qWarning().noquote()
            << "Qt 5 朗读后端没有 PCM 导出接口，Linux 写 WAV 需安装 eSpeak NG 并启用相应构建选项。";
        return {};
    }
};
#endif
} // namespace
std::unique_ptr<Engine> localEngine() {
#ifdef ECC_HAS_ESPEAK
    static OfflineSynth native;
    if (!native.voices.isEmpty())
        return std::make_unique<EspeakEngine>(native);
#endif
#ifdef ECC_HAS_TTS
    if (QTextToSpeech::availableEngines().contains("speechd"))
        return std::make_unique<QtSpeech>();
#endif
    return {};
}
} // namespace e::rt::speech
