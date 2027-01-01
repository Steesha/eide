#include "playback.hpp"
#include "../rt.hpp"
#include "pcm.hpp"
#include "../libs/extensions.hpp"
#ifdef ECC_HAS_AUDIO
#include <QAbstractVideoSurface>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QVideoSurfaceFormat>
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

using namespace e::rt;
namespace e::rt::playback {
QString localPath(QString name) {
    name = QDir::fromNativeSeparators(name);
    if (name.isEmpty() || name.contains(QChar::Null) || name.contains("://") || name.contains('\\') ||
        name.startsWith("//") || name.startsWith(':'))
        return {};
    QFileInfo info(name);
#ifdef Q_OS_WIN
    auto path = QDir::fromNativeSeparators(info.absoluteFilePath());
    if (path.size() < 3 || path.mid(1, 2) != ":/" || path.mid(2).contains(':'))
        return {};
#endif
    return info.isSymLink() ? QString{} : info.absoluteFilePath();
}
} // namespace e::rt::playback

namespace {
using playback::localPath;
using playback::Player;
constexpr int maxMediaBytes = 256 * 1024 * 1024, maxFrames = 4096, maxFramePixels = 8 * 1024 * 1024;
bool validFrame(QSize size) {
    return size.width() > 0 && size.height() > 0 && size.width() <= 16384 && size.height() <= 16384 &&
           i64(size.width()) * size.height() <= maxFramePixels;
}
QByteArray localData(const QString &name) {
    if (name.isEmpty())
        return {};
    QFileInfo info(name);
    if (!info.isFile() || info.size() < 1 || info.size() > maxMediaBytes)
        return {};
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    auto data = file.read(maxMediaBytes + 1);
    return data.size() <= maxMediaBytes ? data : QByteArray{};
}
int milliseconds(qint64 n) {
    return int(qBound<qint64>(0, n, INT_MAX));
}
bool unavailable() {
    qWarning().noquote()
        << "当前平台缺少可用的 Qt Multimedia 输出后端，不能播放此媒体。仍可读取 PCM 信息和转换本地波形文件。";
    return false;
}
struct Timeline {
    QVector<QImage> images;
    QVector<int> times;
    int duration = 0;
    i64 pixels = 0;
    bool append(QImage image, int delay) {
        if (!validFrame(image.size()) || images.size() >= maxFrames)
            return false;
        pixels += i64(image.width()) * image.height();
        if (pixels > 32 * 1024 * 1024 || delay <= 0 || duration > INT_MAX - delay)
            return false;
        images.append(image.convertToFormat(QImage::Format_ARGB32));
        times.append(duration);
        duration += delay;
        return !images.last().isNull();
    }
    bool raster(const QByteArray &data, const QByteArray &format) {
        QBuffer buffer;
        buffer.setData(data);
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer, format);
        reader.setAutoDetectImageFormat(false);
        while (reader.canRead()) {
            if (!validFrame(reader.size()))
                return false;
            auto image = reader.read();
            int delay = reader.nextImageDelay();
            if (!append(std::move(image), delay > 0 ? delay : 100))
                return false;
            if (!reader.supportsAnimation())
                break;
        }
        return !images.isEmpty();
    }
    int frameAt(int time) const {
        return qMax(0, int(std::upper_bound(times.cbegin(), times.cend(), time) - times.cbegin()) - 1);
    }
};
// Decode self-contained, uncompressed DIB or MJPEG animation frames directly
// from a bounded RIFF stream. Other codecs are delegated to Qt Multimedia.
struct Avi {
    const QByteArray &data;
    Timeline &out;
    bool videoOnly;
    int stream = -1, streams = 0, width = 0, height = 0, bits = 0, delay = 0, chunks = 0;
    bool topDown = false, jpeg = false, audio = false;
    QVector<QRgb> palette;
    int word(int p) const { return qFromLittleEndian<quint16>(data.constData() + p); }
    quint32 number(int p) const { return qFromLittleEndian<quint32>(data.constData() + p); }
    QByteArray tag(int p) const { return data.mid(p, 4); }
    bool frame(int p, int size) {
        if (!validFrame({width, height}) || !delay)
            return false;
        if (jpeg) {
            QBuffer buffer;
            buffer.setData(data.mid(p, size));
            buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer, "jpeg");
            reader.setAutoDetectImageFormat(false);
            return reader.size() == QSize(width, height) && out.append(reader.read(), delay);
        }
        int pitch = ((width * bits + 31) / 32) * 4;
        if (i64(pitch) * height > size)
            return false;
        QImage image(width, height, QImage::Format_RGB32);
        if (image.isNull())
            return false;
        for (int y = 0; y < height; ++y) {
            auto src = reinterpret_cast<const uchar *>(data.constData() + p + y * pitch);
            auto dst = reinterpret_cast<QRgb *>(image.scanLine(topDown ? y : height - 1 - y));
            for (int x = 0; x < width; ++x, src += bits / 8) {
                if (bits == 8)
                    dst[x] = palette.value(src[0], qRgb(0, 0, 0));
                else if (bits == 16) {
                    int n = qFromLittleEndian<quint16>(src);
                    dst[x] =
                        qRgb(((n >> 10) & 31) * 255 / 31, ((n >> 5) & 31) * 255 / 31, (n & 31) * 255 / 31);
                } else
                    dst[x] = qRgb(src[2], src[1], src[0]);
            }
        }
        return out.append(std::move(image), delay);
    }
    bool parse(int start, int end, int level = 0, int track = -1, bool samples = false) {
        if (level > 10)
            return false;
        for (int p = start; p < end;) {
            if (++chunks > 100000 || end - p < 8 || number(p + 4) > unsigned(end - p - 8))
                return false;
            auto id = tag(p);
            int size = int(number(p + 4));
            p += 8;
            if (id == "LIST") {
                if (size < 4)
                    return false;
                auto sub = tag(p);
                int next = sub == "strl" ? streams++ : track;
                if (sub == "hdrl" || sub == "strl" || sub == "movi" || sub == "rec ")
                    if (!parse(p + 4, p + size, level + 1, next, samples || sub == "movi"))
                        return false;
            } else if (id == "avih" && size >= 40) {
                delay = qMax(1, qRound(number(p) / 1000.));
            } else if (id == "strh" && size >= 28 && track >= 0) {
                if (tag(p) == "auds")
                    audio = true;
                if (tag(p) == "vids" && stream < 0) {
                    stream = track;
                    auto scale = number(p + 20), rate = number(p + 24);
                    if (scale && rate)
                        delay = qMax(1, milliseconds(qRound64(1000. * scale / rate)));
                }
            } else if (id == "strf" && track >= 0 && track == stream) {
                if (size < 40 || number(p) < 40 || number(p) > unsigned(size))
                    return false;
                width = i32(number(p + 4));
                int h = i32(number(p + 8));
                if (h == INT_MIN)
                    return false;
                topDown = h < 0;
                height = std::abs(h);
                bits = word(p + 14);
                jpeg = tag(p + 16) == "MJPG" || tag(p + 16) == "JPEG";
                if (!validFrame({width, height}) ||
                    (!jpeg &&
                     (number(p + 16) != 0 || (bits != 8 && bits != 16 && bits != 24 && bits != 32))))
                    return false;
                if (bits == 8)
                    for (int at = int(number(p)); at + 4 <= size && palette.size() < 256; at += 4) {
                        auto b = reinterpret_cast<const uchar *>(data.constData() + p + at);
                        palette << qRgb(b[2], b[1], b[0]);
                    }
            } else if (samples && stream >= 0 && (id.endsWith("db") || id.endsWith("dc")) && size > 0) {
                bool ok = false;
                if (id.left(2).toInt(&ok) == stream && ok && !frame(p, size))
                    return false;
            }
            p += size + (size & 1);
        }
        return true;
    }
    bool load() {
        if (data.size() < 12 || !data.startsWith("RIFF") || tag(8) != "AVI " ||
            number(4) > unsigned(data.size() - 8))
            return false;
        return parse(12, 8 + int(number(4))) && !out.images.isEmpty() && (videoOnly || !audio);
    }
};
#ifdef ECC_HAS_AUDIO
class VideoSink final : public QAbstractVideoSurface {
public:
    std::function<void(const QImage &)> receiver;
    QList<QVideoFrame::PixelFormat>
    supportedPixelFormats(QAbstractVideoBuffer::HandleType type) const override {
        if (type != QAbstractVideoBuffer::NoHandle)
            return {};
        return {QVideoFrame::Format_ARGB32,  QVideoFrame::Format_ARGB32_Premultiplied,
                QVideoFrame::Format_RGB32,   QVideoFrame::Format_RGB24,
                QVideoFrame::Format_BGR24,   QVideoFrame::Format_RGB565,
                QVideoFrame::Format_YUV420P, QVideoFrame::Format_YV12,
                QVideoFrame::Format_NV12,    QVideoFrame::Format_NV21,
                QVideoFrame::Format_YUYV,    QVideoFrame::Format_UYVY};
    }
    bool present(const QVideoFrame &frame) override {
        if (!frame.isValid() || !validFrame(frame.size()))
            return false;
        QImage image = frame.image();
        if (image.isNull())
            return false;
        if (surfaceFormat().scanLineDirection() == QVideoSurfaceFormat::BottomToTop)
            image = image.mirrored(false, true);
        QMetaObject::invokeMethod(
            this,
            [this, image] {
                if (receiver)
                    receiver(image);
            },
            Qt::AutoConnection);
        return true;
    }
};
#endif
} // namespace

namespace e::rt::playback {
struct Player::State final : QObject {
    std::shared_ptr<pcm::AudioClip> wave;
    Timeline timeline;
    int status = 0, offset = 0, index = -1;
    int channels[2] = {100, 100};
    bool loop = false, videoOnly = false;
    double factor = 1;
    QElapsedTimer elapsed;
    QTimer timer;
    std::function<void(const QImage &)> receiver;
#ifdef ECC_HAS_AUDIO
    std::unique_ptr<pcm::Stream> output;
    std::unique_ptr<QBuffer> buffer;
    std::unique_ptr<VideoSink> sink;
    std::unique_ptr<QMediaPlayer> backend;
#endif
    State() {
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);
        connect(&timer, &QTimer::timeout, this, [this] { tick(); });
    }
    ~State() override {
        timer.stop();
#ifdef ECC_HAS_AUDIO
        if (backend) {
            backend->disconnect(this);
            backend->stop();
            backend->setVideoOutput(static_cast<QAbstractVideoSurface *>(nullptr));
        }
#endif
    }
    int duration() const {
        if (wave)
            return wave->duration();
#ifdef ECC_HAS_AUDIO
        if (backend)
            return milliseconds(backend->duration());
#endif
        return timeline.duration;
    }
    int mode() const {
#ifdef ECC_HAS_AUDIO
        if (output && output->finished())
            return 2;
#endif
        return status;
    }
    int position() const {
#ifdef ECC_HAS_AUDIO
        if (backend)
            return milliseconds(backend->position());
        if (output)
            return output->finished() ? duration() : output->milliseconds();
#endif
        if (status != 1 || !elapsed.isValid())
            return offset;
        return qMin(duration(), milliseconds(qint64(offset) + qRound64(elapsed.elapsed() * factor)));
    }
    bool video() const {
#ifdef ECC_HAS_AUDIO
        if (backend)
            return backend->isVideoAvailable();
#endif
        return !timeline.images.isEmpty();
    }
    int fps() const {
#ifdef ECC_HAS_AUDIO
        if (backend) {
            double rate = backend->metaData(QMediaMetaData::VideoFrameRate).toDouble();
            return rate > 0 && rate <= 1000 ? qRound(rate) : 0;
        }
#endif
        return timeline.duration ? qRound(timeline.images.size() * 1000. / timeline.duration) : 0;
    }
    void show(int frame) {
        if (frame < 0 || frame >= timeline.images.size())
            return;
        index = frame;
        if (receiver)
            receiver(timeline.images[frame]);
    }
    void tick() {
        if (status != 1 || timeline.images.isEmpty())
            return;
        int t = position();
        if (t >= duration()) {
            if (!loop) {
                offset = duration();
                status = 2;
                show(timeline.images.size() - 1);
                return;
            }
            offset = 0;
            elapsed.restart();
            t = 0;
        }
        int frame = timeline.frameAt(t);
        int next = frame + 1 < timeline.times.size() ? timeline.times[frame + 1] : duration();
        timer.start(int(qBound<qint64>(1, qRound64((next - t) / factor), INT_MAX)));
        if (frame != index)
            show(frame);
    }
    bool load(const QString &file, bool silent, bool framesOnly) {
        auto path = localPath(file);
        auto bytes = localData(path);
        if (bytes.isEmpty())
            return false;
        videoOnly = silent;
        if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WAVE") {
            auto input = std::make_shared<pcm::AudioClip>();
            if (silent || !input->parse(bytes))
                return false;
            wave = std::move(input);
            status = 2;
            return true;
        }
        bool avi = bytes.startsWith("RIFF") && bytes.mid(8, 4) == "AVI ";
        if (avi) {
            Avi reader{bytes, timeline, silent, -1, 0, 0, 0, 0, 0, 0, false, false, false, {}};
            if (reader.load()) {
                status = 2;
                return true;
            }
            timeline = {};
        }
        QByteArray format;
        if (bytes.startsWith("GIF87a") || bytes.startsWith("GIF89a"))
            format = "gif";
        else if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
            format = "png";
        else if (bytes.startsWith("BM"))
            format = "bmp";
        else if (bytes.startsWith("\xff\xd8\xff"))
            format = "jpeg";
        if (!format.isEmpty()) {
            if (!timeline.raster(bytes, format))
                return false;
            status = 2;
            return true;
        }
        if (framesOnly)
            return false;
        // Supply an in-memory stream to the backend. Playlists, remote URLs
        // and unrecognized data do not reach a platform media handler.
        bool media = avi || bytes.mid(4, 4) == "ftyp" || bytes.startsWith("OggS") ||
                     bytes.startsWith("fLaC") || bytes.startsWith("ID3") ||
                     bytes.startsWith("\x1a\x45\xdf\xa3") ||
                     (bytes.size() >= 4 && uchar(bytes[0]) == 0xff && (uchar(bytes[1]) & 0xe0) == 0xe0);
        if (!media || bytes.size() < 32)
            return false;
#ifdef ECC_HAS_AUDIO
        if (!QCoreApplication::instance())
            return unavailable();
        buffer = std::make_unique<QBuffer>();
        buffer->setData(bytes);
        if (!buffer->open(QIODevice::ReadOnly))
            return false;
        sink = std::make_unique<VideoSink>();
        sink->receiver = [this](const QImage &image) {
            if (receiver)
                receiver(image);
        };
        backend = std::make_unique<QMediaPlayer>(nullptr, QMediaPlayer::StreamPlayback);
        if (!backend->isAvailable())
            return unavailable();
        backend->setVideoOutput(sink.get());
        backend->setMuted(silent);
        connect(backend.get(), &QMediaPlayer::mediaStatusChanged, this,
                [this](QMediaPlayer::MediaStatus st) {
                    if (st == QMediaPlayer::EndOfMedia) {
                        if (loop && status == 1) {
                            backend->setPosition(0);
                            backend->play();
                        } else
                            status = 2;
                    } else if (st == QMediaPlayer::InvalidMedia)
                        status = 0;
                });
        status = 2;
        backend->setMedia(QMediaContent(), buffer.get());
        return status && backend->error() == QMediaPlayer::NoError &&
               backend->mediaStatus() != QMediaPlayer::InvalidMedia;
#else
        return unavailable();
#endif
    }
    pcm::Mix mix() const {
        return {channels[0] / 100., channels[1] / 100., wave ? wave->rate * factor : 1.};
    }
    bool volume(int left, int right) {
        if (!status || left < -1 || right < -1 || left > 100 || right > 100)
            return false;
        if (left < 0)
            left = channels[0];
        if (right < 0)
            right = channels[1];
#ifdef ECC_HAS_AUDIO
        if (backend && left != right)
            return false;
        if (backend)
            backend->setVolume(left);
#endif
        channels[0] = left;
        channels[1] = right;
#ifdef ECC_HAS_AUDIO
        if (output)
            output->setMix(mix(), status == 1);
#endif
        return true;
    }
    bool play(int start) {
        if (!status || start < -1 || (duration() && start > duration()))
            return false;
        int from = start < 0 ? position() : start;
        if (start < 0 && from >= duration())
            from = 0;
        if (wave) {
#ifdef ECC_HAS_AUDIO
            if (output && status == 3 && start < 0) {
                output->setMix(mix(), true);
            } else {
                output.reset();
                auto stream = std::make_unique<pcm::Stream>(wave);
                stream->setMix(mix(), true);
                if (!stream->start(loop, from)) {
                    status = 2;
                    return unavailable();
                }
                output = std::move(stream);
            }
#else
            return unavailable();
#endif
        }
#ifdef ECC_HAS_AUDIO
        else if (backend) {
            if (start >= 0 || from == 0)
                backend->setPosition(from);
            backend->play();
            if (backend->error() != QMediaPlayer::NoError)
                return false;
        }
#endif
        offset = from;
        status = 1;
        elapsed.restart();
        tick();
        return true;
    }
    bool interrupt(bool pause) {
        if (!status || (pause && mode() != 1))
            return false;
        offset = pause ? position() : 0;
        status = pause ? 3 : 2;
        timer.stop();
#ifdef ECC_HAS_AUDIO
        if (backend) {
            if (pause)
                backend->pause();
            else
                backend->stop();
        }
        if (output && pause)
            output->setMix(mix(), false);
        else
            output.reset();
#endif
        if (!pause)
            show(0);
        return true;
    }
};
Player::Player() : state(std::make_unique<State>()) {
}
Player::~Player() = default;
bool Player::open(const QString &path, bool videoOnly) {
    return loadFile(path, videoOnly, false);
}
bool Player::openFrames(const QString &path) {
    return loadFile(path, true, true);
}
bool Player::loadFile(const QString &path, bool videoOnly, bool framesOnly) {
    auto next = std::make_unique<State>();
    if (!next->load(path, videoOnly, framesOnly))
        return false;
    next->receiver = state->receiver;
    next->factor = state->factor;
    next->loop = state->loop;
    state = std::move(next);
    state->show(0);
    return true;
}
bool Player::close() {
    bool loaded = state->status != 0;
    auto next = std::make_unique<State>();
    next->receiver = state->receiver;
    next->loop = state->loop;
    next->factor = state->factor;
    state = std::move(next);
    return loaded;
}
bool Player::video() const {
    return state->video();
}
int Player::mode() const {
    return state->mode();
}
int Player::length() const {
    return state->duration();
}
int Player::position() const {
    return state->position();
}
int Player::rate() const {
    return state->fps();
}
int Player::frames() const {
    if (!state->timeline.images.isEmpty())
        return state->timeline.images.size();
    return milliseconds(qRound64(double(rate()) * length() / 1000.));
}
int Player::currentFrame() const {
    if (!state->timeline.images.isEmpty())
        return state->index;
    return milliseconds(i64(position()) * rate() / 1000);
}
bool Player::seekFrame(int index) {
    if (index < 0 || index >= frames())
        return false;
#ifdef ECC_HAS_AUDIO
    if (state->backend) {
        if (!state->backend->isSeekable() || !rate())
            return false;
        state->backend->setPosition(i64(index) * 1000 / rate());
        return true;
    }
#endif
    int t = state->timeline.times[index];
    if (state->status == 1)
        return state->play(t);
    state->offset = t;
    state->show(index);
    return true;
}
bool Player::play(int start) {
    return state->play(start);
}
bool Player::pause() {
    return state->interrupt(true);
}
bool Player::stop() {
    return state->interrupt(false);
}
void Player::repeat(bool loop) {
    state->loop = loop;
}
bool Player::speed(double factor) {
    if (!(factor > 0 && factor <= 1000))
        return false;
    if (state->status == 1) {
        state->offset = state->position();
        state->elapsed.restart();
    }
    state->factor = factor;
#ifdef ECC_HAS_AUDIO
    if (state->backend)
        state->backend->setPlaybackRate(factor);
    if (state->output)
        state->output->setMix(state->mix(), state->status == 1);
#endif
    state->tick();
    return true;
}
bool Player::setVolume(int left, int right) {
    return state->volume(left, right);
}
int Player::volume(bool right) const {
    return state->channels[right];
}
void Player::setFrameHandler(std::function<void(const QImage &)> receiver) {
    state->receiver = std::move(receiver);
    state->show(state->index);
}
} // namespace e::rt::playback

namespace {
class Picture final : public QWidget {
    QImage image;

public:
    explicit Picture(QWidget *owner) : QWidget(owner) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::NoFocus);
        owner->installEventFilter(this);
        setGeometry(owner->rect());
        lower();
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == parentWidget() && event->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());
        return false;
    }
    void showImage(const QImage &value) {
        image = value;
        show();
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), Qt::black);
        if (image.isNull())
            return;
        QRect area(QPoint(), image.size().scaled(size(), Qt::KeepAspectRatio));
        area.moveCenter(rect().center());
        p.drawImage(area, image);
    }
};
std::atomic<quint64> nextAlias{0};
struct Playback {
    Player player;
    QPointer<QWidget> target;
    QPointer<Picture> display;
    QString alias;
    void bind(QWidget *window) {
        if (target == window)
            return;
        delete display.data();
        target = window;
        if (!window)
            return player.setFrameHandler({});
        // Republish the current decoded image. Seeking to its frame index
        // would rewind the clock when changing targets while paused.
        player.setFrameHandler([this](const QImage &image) {
            if (!target || image.isNull())
                return;
            if (!display)
                display = new Picture(target);
            display->showImage(image);
        });
    }
    ~Playback() { delete display.data(); }
};
struct Controller final : NativeObject {
    std::shared_ptr<Playback> media = std::make_shared<Playback>();
    Controller *clone() const override { return new Controller(*this); }
};
struct Encoder final : NativeObject {
    bool ready = false;
    Encoder *clone() const override { return new Encoder(*this); }
};
Playback *playbackOf(Object *o) {
    auto holder = dynamic_cast<Controller *>(o);
    return holder ? holder->media.get() : nullptr;
}

// For downsampling, average each source interval with fractional end weights.
// For upsampling, interpolate adjacent samples. Both paths work in signed
// sample units and interleave channels only at the output boundary.
double resample(const pcm::AudioClip &clip, int channel, i64 i, int rate) {
    double begin = double(i) * clip.rate / rate;
    int a = qMin(clip.frames - 1, int(begin));
    if (clip.rate == rate)
        return clip.sample(a, channel);
    if (rate > clip.rate) {
        double t = begin - a;
        return (1 - t) * clip.sample(a, channel) + t * clip.sample(qMin(a + 1, clip.frames - 1), channel);
    }
    double end = qMin(double(clip.frames), double(i + 1) * clip.rate / rate);
    double sum = 0;
    for (int n = a; n < end; ++n) {
        double span = qMin(end, double(n + 1)) - qMax(begin, double(n));
        sum += span * clip.sample(n, channel);
    }
    return end > begin ? sum / (end - begin) : clip.sample(a, channel);
}
bool convertWave(const QString &file, const QString &dest, int rate, int channels, int bits) {
    if (file.isEmpty() || dest.isEmpty() || rate < 1000 || rate > 192000 ||
        (channels != 1 && channels != 2) || bits != 16)
        return false;
    pcm::AudioClip clip;
    if (!clip.parse(localData(file)))
        return false;
    i64 frames = qMax<i64>(1, (i64(clip.frames) * rate + clip.rate / 2) / clip.rate);
    i64 bytes = frames * channels * 2;
    if (bytes > maxMediaBytes)
        return false;
    QSaveFile output(dest);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    QByteArray header(44, 0);
    auto put16 = [&](int i, int n) {
        qToLittleEndian<quint16>(quint16(n), header.data() + i);
    };
    auto put32 = [&](int i, int n) {
        qToLittleEndian<quint32>(quint32(n), header.data() + i);
    };
    std::memcpy(header.data(), "RIFF", 4);
    std::memcpy(header.data() + 8, "WAVEfmt ", 8);
    std::memcpy(header.data() + 36, "data", 4);
    put32(4, int(bytes) + 36);
    put32(16, 16);
    put16(20, 1);
    put16(22, channels);
    put32(24, rate);
    put32(28, rate * channels * 2);
    put16(32, channels * 2);
    put16(34, bits);
    put32(40, int(bytes));
    if (output.write(header) != header.size())
        return false;
    QByteArray chunk(65536, 0);
    int at = 0;
    for (i64 i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) {
            double value = resample(clip, c, i, rate);
            if (channels == 1 && clip.channels == 2)
                value = (value + resample(clip, 1, i, rate)) * .5;
            qToLittleEndian<qint16>(qint16(qBound(-32768, qRound(value), 32767)), chunk.data() + at);
            at += 2;
            if (at == chunk.size()) {
                if (output.write(chunk) != chunk.size())
                    return false;
                at = 0;
            }
        }
    return (!at || output.write(chunk.constData(), at) == at) && output.commit();
}
} // namespace
extern "C" {
Object *e_media_new() {
    return new Controller;
}
Object *e_media_encoder_new() {
    return new Encoder;
}
i32 e_media_open(Object *o, Object *file) {
    auto m = playbackOf(o);
    if (!m || !m->player.open(str(file)))
        return 0;
    if (m->display && !m->player.video())
        m->display->hide();
    m->alias = "media" + QString::number(++nextAlias);
    return 1;
}
i32 e_media_close(Object *o) {
    auto m = playbackOf(o);
    if (!m)
        return 0;
    m->alias.clear();
    delete m->display.data();
    return m->player.close();
}
i32 e_media_info(Object *o, i32 field) {
    auto m = playbackOf(o);
    if (!m)
        return 0;
    switch (field) {
        case 0:
            return m->player.video();
        case 1:
            return m->target ? projectControlHandle(m->target) : 0;
        case 2:
            return m->player.mode();
        case 3:
            return m->player.length();
        case 4:
            return m->player.position();
        case 5:
            return m->player.rate();
        default:
            return 0;
    }
}
i32 e_media_display(Object *o, i32 handle) {
    auto m = playbackOf(o);
    auto app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (!m || !app || app->thread() != QThread::currentThread() || handle < 0)
        return 0;
    if (!handle) {
        m->bind(nullptr);
        return 1;
    }
    auto w = qobject_cast<QWidget *>(controlFromHandle(handle));
    if (!w || projectControlHandle(w) != handle)
        return 0;
    m->bind(w);
    return 1;
}
i32 e_media_play(Object *o, i32 location) {
    auto m = playbackOf(o);
    return m && m->player.play(location);
}
i32 e_media_interrupt(Object *o, i32 pause) {
    auto m = playbackOf(o);
    return m && (pause ? m->player.pause() : m->player.stop());
}
Object *e_media_alias(Object *o) {
    auto m = playbackOf(o);
    return text(m ? m->alias : QString{});
}
i32 e_media_set_volume(Object *o, i32 left, i32 right) {
    auto m = playbackOf(o);
    return m && m->player.setVolume(left, right);
}
i32 e_media_volume(Object *o, i32 right) {
    auto m = playbackOf(o);
    return m ? m->player.volume(right) : 0;
}
i32 e_media_encoder(Object *o, i32 init) {
    auto encoder = dynamic_cast<Encoder *>(o);
    if (!encoder)
        return 0;
    if (init)
        encoder->ready = true;
    return encoder->ready;
}
i32 e_media_convert(Object *o, Object *source, Object *destination, i32 rate, i32 channels, i32 bits) {
    auto encoder = dynamic_cast<Encoder *>(o);
    return encoder && encoder->ready &&
           convertWave(localPath(str(source)), localPath(str(destination)), rate, channels, bits);
}
} // extern "C"
