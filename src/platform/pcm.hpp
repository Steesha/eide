#pragma once
#include <QtCore>
#include <atomic>
#include <cmath>
#include <memory>
#ifdef ECC_HAS_AUDIO
#include <QAudioOutput>
#endif

namespace e::rt::pcm {
struct AudioClip {
    QByteArray pcm;
    int rate = 0, channels = 0, bits = 0, frames = 0;
    int duration() const { return rate > 0 ? int((qint64(frames) * 1000 + rate - 1) / rate) : 0; }
    bool parse(const QByteArray &bytes) {
        *this = {};
        if (bytes.size() < 44 || !bytes.startsWith("RIFF") || bytes.mid(8, 4) != "WAVE")
            return false;
        auto word = [&](int offset) {
            return qFromLittleEndian<quint16>(bytes.constData() + offset);
        };
        auto number = [&](int offset) {
            return qFromLittleEndian<quint32>(bytes.constData() + offset);
        };
        if (number(4) > unsigned(bytes.size() - 8))
            return false;
        int limit = int(number(4)) + 8, start = 0, length = 0, align = 0;
        for (int p = 12; p <= limit - 8;) {
            auto size = number(p + 4);
            if (size > unsigned(limit - p - 8))
                return false;
            auto id = bytes.mid(p, 4);
            p += 8;
            if (id == "fmt ") {
                if (size < 16 || word(p) != 1 || number(p + 4) > 192000)
                    return false;
                channels = word(p + 2);
                rate = int(number(p + 4));
                align = word(p + 12);
                bits = word(p + 14);
                if ((channels != 1 && channels != 2) ||
                    (bits != 8 && bits != 16 && bits != 24 && bits != 32) || rate < 1000 ||
                    align != channels * (bits / 8))
                    return false;
            } else if (id == "data") {
                start = p;
                length = int(size);
            }
            p += int(size) + (size & 1);
        }
        if (!start || !length || !align || length % align)
            return false;
        frames = length / align;
        pcm = bytes.mid(start, length);
        return true;
    }
    float sample(int frame, int channel) const {
        int width = bits / 8;
        auto src = reinterpret_cast<const uchar *>(pcm.constData()) +
                   width * (frame * channels + channel % channels);
        switch (bits) {
            case 8:
                return (int(*src) - 128) * 256.f;
            case 16:
                return qFromLittleEndian<qint16>(src);
            case 24:
                return qint32((quint32(src[2]) << 24) | (quint32(src[1]) << 16) | (quint32(src[0]) << 8)) /
                       65536.f;
            default:
                return qFromLittleEndian<qint32>(src) / 65536.f;
        }
    }
};
struct Mix {
    double left = 1, right = 1, rate = 1;
};
#ifdef ECC_HAS_AUDIO
// The output stream consumes only a user-selected local PCM buffer. All
// volume, balance and spatial calculations apply to this application's data.
class Stream : public QIODevice {
    std::shared_ptr<const AudioClip> clip;
    double position = 0;
    Mix mix;
    QMutex mutex;
    int outputRate = 0, origin = 0;
    bool loop = false;
    std::atomic<bool> ended{false};
    std::unique_ptr<QAudioOutput> device;

public:
    explicit Stream(std::shared_ptr<const AudioClip> data) : clip(std::move(data)) {}
    ~Stream() override {
        if (device)
            device->stop();
    }
    bool start(bool repeat, int milliseconds = 0) {
        if (!clip || milliseconds < 0 || milliseconds > clip->duration())
            return false;
        position = milliseconds * double(clip->rate) / 1000;
        origin = milliseconds;
        auto dest = QAudioDeviceInfo::defaultOutputDevice();
        if (dest.isNull())
            return false;
        QAudioFormat fmt;
        fmt.setCodec("audio/pcm");
        fmt.setChannelCount(2);
        fmt.setSampleSize(16);
        fmt.setSampleType(QAudioFormat::SignedInt);
        fmt.setByteOrder(QAudioFormat::LittleEndian);
        for (int rate : {48000, 44100, clip->rate}) {
            fmt.setSampleRate(rate);
            if (dest.isFormatSupported(fmt)) {
                outputRate = rate;
                break;
            }
        }
        if (!outputRate || !open(QIODevice::ReadOnly))
            return false;
        loop = repeat;
        device = std::make_unique<QAudioOutput>(dest, fmt);
        device->start(this);
        return device->error() == QAudio::NoError;
    }
    int milliseconds() const {
        if (!device)
            return origin;
        return int(qMin<qint64>(clip->duration(), origin + device->processedUSecs() / 1000));
    }
    bool finished() const { return ended.load() && device && device->state() == QAudio::IdleState; }
    bool playing() const {
        return device &&
               (device->state() == QAudio::ActiveState || device->state() == QAudio::SuspendedState);
    }
    void setMix(Mix m, bool active) {
        {
            QMutexLocker hold(&mutex);
            mix = m;
        }
        if (!device)
            return;
        if (!active && device->state() == QAudio::ActiveState)
            device->suspend();
        else if (active && device->state() == QAudio::SuspendedState)
            device->resume();
    }
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override {
        return QIODevice::bytesAvailable() + (ended.load() ? 0 : 16384);
    }
    qint64 writeData(const char *, qint64) override { return -1; }
    qint64 readData(char *p, qint64 maximum) override {
        QMutexLocker hold(&mutex);
        if (!outputRate)
            return 0;
        qint64 written = 0;
        double step = mix.rate / outputRate;
        while (written + 4 <= maximum) {
            if (position >= clip->frames) {
                if (!loop)
                    break;
                position = std::fmod(position, double(clip->frames));
            }
            int a = int(position), b = a + 1;
            if (b == clip->frames)
                b = loop ? 0 : a;
            float part = position - a;
            for (int k = 0; k < 2; ++k) {
                float value = (1 - part) * clip->sample(a, k) + part * clip->sample(b, k);
                double sample = value * (k ? mix.right : mix.left);
                int output = std::isfinite(sample) ? int(qBound(-32768., sample, 32767.)) : 0;
                qToLittleEndian<qint16>(qint16(output), p + written);
                written += 2;
            }
            position += step;
        }
        if (!loop && position >= clip->frames)
            ended.store(true);
        return written;
    }
};
#endif
} // namespace e::rt::pcm
