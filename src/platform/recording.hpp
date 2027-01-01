#pragma once
#include <QtCore>

namespace e::rt::recording {
struct Format {
    int channels = 1, rate = 8000, bits = 16;
    int stride() const { return channels * (bits / 8); }
    bool valid() const {
        return (channels == 1 || channels == 2) && (bits == 8 || bits == 16) &&
               (rate == 8000 || rate == 11025 || rate == 22050 || rate == 44100);
    }
};

// Pure PCM state. The platform supplies complete, signed 16-bit input frames.
// This class neither enumerates devices nor owns a file or a system stream.
class Session {
public:
    enum class Kind { Recorder, Waveform };
    enum class State { Stopped, Active, Paused };
    static constexpr int missing = 32768;
    explicit Session(Kind k, int limit = 256 * 1024 * 1024) : kind(k), maximum(qMax(0, limit)) {}

    bool waveform() const { return kind == Kind::Waveform; }
    bool active() const { return status == State::Active; }
    bool paused() const { return status == State::Paused; }
    Format format() const { return requested; }
    int position() const { return pcm.size(); }
    int interval() const { return span; }
    int bound() const { return requested.rate * span / 1000; }
    int sample(int index) const {
        return active() && index >= 0 && index < samples.size() ? samples[index] : missing;
    }
    bool configure(Format value) {
        if (waveform() || status != State::Stopped || !value.valid())
            return false;
        requested = value;
        return true;
    }
    bool setInterval(int ms) {
        if (!waveform() || ms < 1 || ms > 1000)
            return false;
        if (ms != span) {
            span = ms;
            pending.clear();
            samples.clear();
        }
        return true;
    }
    bool begin(int inputRate, bool resume = false) {
        if (status != (resume ? State::Paused : State::Stopped) || inputRate < requested.rate ||
            inputRate > 192000)
            return false;
        if (!resume) {
            pcm.clear();
            recorded = requested;
            pending.clear();
            samples.clear();
        }
        sourceRate = inputRate;
        accumulated = 0;
        left = right = 0;
        status = State::Active;
        return true;
    }
    bool pause() {
        if (!active() || waveform())
            return false;
        status = State::Paused;
        return true;
    }
    bool stop() {
        if (status == State::Stopped)
            return false;
        status = State::Stopped;
        samples.clear();
        pending.clear();
        return true;
    }

    // Integrate each output frame over its exact input interval. Carry the
    // fractional remainder across reads, including 48 kHz -> 11.025 kHz.
    bool push(qint16 l, qint16 r) {
        if (!active())
            return false;
        int remaining = requested.rate;
        while (remaining) {
            const int part = qMin(remaining, sourceRate - accumulated);
            left += qint64(l) * part;
            right += qint64(r) * part;
            accumulated += part;
            remaining -= part;
            if (accumulated != sourceRate)
                continue;
            const qint16 first =
                qint16(requested.channels == 1 ? (left + right) / (2 * sourceRate) : left / sourceRate);
            const qint16 second = qint16(right / sourceRate);
            left = right = 0;
            accumulated = 0;
            if (waveform()) {
                pending.append(first);
                if (pending.size() == bound()) {
                    samples.swap(pending);
                    pending.clear();
                }
            } else {
                if (pcm.size() > maximum - recorded.stride()) {
                    stop();
                    return false;
                }
                append(first);
                if (recorded.channels == 2)
                    append(second);
            }
        }
        return true;
    }
    bool writeWave(QIODevice &output) const {
        if (pcm.isEmpty() || !output.isWritable())
            return false;
        // A subsequent 置格式 applies only to the next take. Always describe
        // this take using the format selected when recording actually began.
        QByteArray header;
        QDataStream stream(&header, QIODevice::WriteOnly);
        stream.setByteOrder(QDataStream::LittleEndian);
        const int pad = pcm.size() & 1;
        stream.writeRawData("RIFF", 4);
        stream << quint32(36 + pcm.size() + pad);
        stream.writeRawData("WAVEfmt ", 8);
        stream << quint32(16) << quint16(1) << quint16(recorded.channels) << quint32(recorded.rate)
               << quint32(recorded.rate * recorded.stride()) << quint16(recorded.stride())
               << quint16(recorded.bits);
        stream.writeRawData("data", 4);
        stream << quint32(pcm.size());
        return stream.status() == QDataStream::Ok && output.write(header) == header.size() &&
               output.write(pcm) == pcm.size() && (!pad || output.putChar('\0'));
    }

private:
    void append(qint16 sample) {
        if (recorded.bits == 8)
            pcm.append(char((int(sample) + 32768) / 256));
        else {
            char bytes[2];
            qToLittleEndian<qint16>(sample, bytes);
            pcm.append(bytes, 2);
        }
    }
    Kind kind;
    int maximum;
    State status = State::Stopped;
    Format requested, recorded;
    QByteArray pcm;
    int sourceRate = 0, accumulated = 0, span = 20;
    qint64 left = 0, right = 0;
    QVector<qint16> pending, samples;
};
} // namespace e::rt::recording
