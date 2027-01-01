#include "media.hpp"
#ifdef ECC_HAS_AUDIO
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QtEndian>
#endif

namespace e::rt {
#ifdef ECC_HAS_AUDIO
namespace {
// Audio belongs to the running application. Only explicitly supplied local
// files or in-memory resources are passed to the platform's media backend.
class Playback final : public QObject {
    QMediaPlayer *player = nullptr;
    QAudioOutput *output = nullptr;
    QBuffer *buffer = nullptr;
    QTimer pause;
    int current = 0;

public:
    QVector<Track> tracks;
    std::function<void(int)> progress;
    int remaining = 1, delay = 0, start = 0, reported = -1;
    explicit Playback(QObject *app) : QObject(app) {
        pause.setSingleShot(true);
        connect(&pause, &QTimer::timeout, this, [this] {
            if (!begin())
                stop();
        });
    }
    void stop() {
        pause.stop();
        if (player) {
            player->disconnect(this);
            player->stop();
            player->deleteLater();
            player = nullptr;
        }
        if (output) {
            output->disconnect(this);
            output->stop();
            output->deleteLater();
            output = nullptr;
        }
        if (buffer) {
            buffer->deleteLater();
            buffer = nullptr;
        }
    }
    void finish() {
        stop();
        if (progress) {
            auto callback = progress;
            progress = {};
            callback(100);
        }
        if (++current >= tracks.size()) {
            current = 0;
            if (remaining > 0 && --remaining == 0) {
                tracks.clear();
                return;
            }
        }
        pause.start(delay);
    }
    bool pcm(const QByteArray &wave) {
        if (wave.size() < 44 || !wave.startsWith("RIFF") || wave.mid(8, 4) != "WAVE")
            return false;
        QAudioFormat format;
        QByteArray payload;
        for (int i = 12; i <= wave.size() - 8;) {
            auto id = wave.mid(i, 4);
            auto size = qFromLittleEndian<quint32>(wave.constData() + i + 4);
            i += 8;
            if (size > quint32(wave.size() - i))
                return false;
            if (id == "fmt " && size >= 16) {
                auto base = wave.constData() + i;
                if (qFromLittleEndian<quint16>(base) != 1)
                    return false;
                format.setSampleRate(qFromLittleEndian<qint32>(base + 4));
                format.setSampleSize(qFromLittleEndian<quint16>(base + 14));
                format.setChannelCount(qFromLittleEndian<quint16>(base + 2));
                format.setByteOrder(QAudioFormat::LittleEndian);
                format.setCodec("audio/pcm");
                format.setSampleType(format.sampleSize() == 8 ? QAudioFormat::UnSignedInt
                                                              : QAudioFormat::SignedInt);
            }
            if (id == "data")
                payload = wave.mid(i, size);
            if (size == quint32(wave.size() - i))
                break;
            i += int(size + (size & 1));
        }
        auto device = QAudioDeviceInfo::defaultOutputDevice();
        if (!format.isValid() || format.sampleRate() > 384000 || format.channelCount() > 8 ||
            payload.isEmpty() || !device.isFormatSupported(format))
            return false;
        buffer = new QBuffer(this);
        buffer->setData(payload);
        buffer->open(QIODevice::ReadOnly);
        output = new QAudioOutput(device, format, this);
        connect(output, &QAudioOutput::stateChanged, this, [this](QAudio::State state) {
            if (state == QAudio::IdleState && output && buffer->atEnd())
                finish();
        });
        output->start(buffer);
        return output && output->error() == QAudio::NoError;
    }
    bool begin() {
        if (current >= tracks.size())
            return false;
        const auto &track = tracks[current];
        if (!track.data.isEmpty() && pcm(track.data))
            return true;
        if (output)
            stop();
        player = new QMediaPlayer(this);
        if (!player->isAvailable())
            return false;
        player->setNotifyInterval(100);
        connect(player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
            if (status == QMediaPlayer::EndOfMedia)
                finish();
            else if (status == QMediaPlayer::InvalidMedia)
                stop();
        });
        connect(player, &QMediaPlayer::durationChanged, this, [this](qint64 duration) {
            if (duration > 0 && start > 0 && player) {
                auto position = duration * start / 100;
                start = 0;
                player->setPosition(position);
            }
        });
        connect(player, &QMediaPlayer::positionChanged, this, [this](qint64 t) {
            if (!progress || !player || player->duration() <= 0)
                return;
            int value = qBound(0, int(t * 100 / player->duration()), 99);
            if (value != reported) {
                reported = value;
                auto callback = progress;
                callback(value);
            }
        });
        if (track.file.isEmpty()) {
            buffer = new QBuffer(this);
            buffer->setData(track.data);
            buffer->open(QIODevice::ReadOnly);
            player->setMedia(QMediaContent(QUrl::fromLocalFile(
                                 track.data.startsWith("MThd") ? "sound.mid" : "sound.wav")),
                             buffer);
        } else
            player->setMedia(QMediaContent(QUrl::fromLocalFile(QFileInfo(track.file).absoluteFilePath())));
        if (!player)
            return false;
        player->play();
        return player && player->error() == QMediaPlayer::NoError;
    }
    int control(int op) {
        if (!player)
            return 0;
        if (op == 644)
            player->pause();
        if (op == 645 && player && player->state() == QMediaPlayer::PausedState)
            player->play();
        if (!player)
            return 0;
        auto status = player->state();
        return status == QMediaPlayer::PlayingState ? 1 : status == QMediaPlayer::PausedState ? -1 : 0;
    }
};
QPointer<Playback> music[2];
void cancel(int group) {
    auto previous = music[group].data();
    music[group] = nullptr;
    if (previous) {
        previous->stop();
        previous->deleteLater();
    }
}
} // namespace
bool playTracks(int group, QVector<Track> tracks, int times, int pause, int percent,
                std::function<void(int)> progress) {
    if (!QCoreApplication::instance() || tracks.isEmpty() || group < 0 || group > 1)
        return false;
    cancel(group);
    if (!times || times < -1)
        return false;
    for (auto &track : tracks) {
        if (!track.file.isEmpty()) {
            if (!QFileInfo(track.file).isFile())
                return false;
        } else if (group == 0 && !track.data.startsWith("MThd") &&
                   (!track.data.startsWith("RIFF") || track.data.mid(8, 4) != "WAVE"))
            return false;
        else if (track.data.isEmpty())
            return false;
    }
    if (QCoreApplication::arguments().contains("--ecc-test"))
        return true;
    auto active = new Playback(QCoreApplication::instance());
    music[group] = active;
    active->tracks = std::move(tracks);
    active->remaining = times;
    active->delay = qMax(0, pause);
    active->start = qBound(0, percent, 100);
    active->progress = std::move(progress);
    if (active->begin())
        return true;
    cancel(group);
    return false;
}
int mediaControl(int op) {
    if (op == 196) {
        cancel(0);
        cancel(1);
        return 0;
    }
    return music[1] ? music[1]->control(op) : 0;
}
#else
bool playTracks(int, QVector<Track>, int, int, int, std::function<void(int)>) {
    return false;
}
int mediaControl(int) {
    return 0;
}
#endif
void playEffect(const QByteArray &wave) {
    if (!wave.isEmpty())
        playTracks(0, {{QString{}, wave}}, 1);
}
} // namespace e::rt
