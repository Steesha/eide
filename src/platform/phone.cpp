#include "pcm.hpp"
#include "playback.hpp"
#include "../rt.hpp"
#include <array>

namespace e::rt::phone {
namespace {
constexpr int rate = 8000, bytesPerSecond = rate * 2;
constexpr int maxAudio = 16 * 1024 * 1024, maxClip = 60 * bytesPerSecond;
const QString alphabet = QStringLiteral("零一二三四五六七八九十百千万亿元角分点负");
using Clip = std::shared_ptr<const pcm::AudioClip>;
struct Failure {
    QString reason;
};
[[noreturn]] void fail(const QString &reason) {
    throw Failure{reason};
}

Clip parse(const QByteArray &raw) {
    constexpr auto invalid = "需要 8 kHz、16 位、单声道的 PCM WAV 语音文件";
    if (raw.size() < 46 || raw.size() > maxAudio)
        fail(invalid);
    auto number = [&](int p) {
        return qFromLittleEndian<quint32>(raw.constData() + p);
    };
    if (number(4) != quint32(raw.size() - 8))
        fail("WAV 文件长度不正确");
    int at = 12, parts = 0, format = 0, data = 0;
    while (at < raw.size()) {
        if (++parts > 4096 || at > raw.size() - 8)
            fail("WAV 数据块无效或过多");
        auto n = number(at + 4);
        if (n > unsigned(raw.size() - at - 8))
            fail("WAV 数据块内容不完整");
        auto tag = raw.mid(at, 4);
        if (tag == "fmt ") {
            if (++format != 1 || n < 16 || number(at + 16) != bytesPerSecond)
                fail(invalid);
        } else if (tag == "data" && ++data != 1)
            fail("WAV 需要单个 PCM 数据块");
        at += 8 + int(n) + (n & 1);
    }
    auto clip = std::make_shared<pcm::AudioClip>();
    if (at != raw.size() || !clip->parse(raw) || clip->channels != 1 || clip->rate != rate ||
        clip->bits != 16)
        fail(invalid);
    return clip;
}
Clip load(Object *name, bool segment) {
    auto path = bytes(name);
    if (path.isEmpty() || path.size() > 4096 || path.contains('\0'))
        fail("请指定本地 WAV 文件名");
    auto value = QString::fromUtf8(path).replace('\\', '/');
    if (!value.endsWith(".wav", Qt::CaseInsensitive) || value.startsWith("//") || value.contains("://") ||
        value.section('/', -1).contains(':'))
        fail("仅接受本地 WAV 文件");
    auto fileName = playback::localPath(value);
    if (fileName.isEmpty())
        fail("不接受链接或外部路径");
    QFileInfo info(fileName);
    auto limit = segment ? maxClip + 65536 : maxAudio;
    if (!info.isFile() || info.isJunction() || info.size() < 46 || info.size() > limit ||
        info.canonicalFilePath().startsWith("//"))
        fail("语音文件不存在、过小或超过大小限制");
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly) || file.isSequential())
        fail("无法打开本地 WAV 文件");
    auto raw = file.read(limit + 1);
    if (file.error() != QFile::NoError || raw.size() != info.size())
        fail("未能完整读取 WAV 文件");
    auto clip = parse(raw);
    if (segment && clip->pcm.size() > maxClip)
        fail("单个数字音片不能超过 60 秒");
    return clip;
}
QByteArray wave(const QByteArray &samples) {
    QByteArray output;
    output.reserve(samples.size() + 44);
    QDataStream out(&output, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(samples.size() + 36);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(rate) << quint32(bytesPerSecond) << quint16(2)
        << quint16(16);
    out.writeRawData("data", 4);
    out << quint32(samples.size());
    output.append(samples);
    return output;
}

#ifdef ECC_HAS_AUDIO
// The player owns no phone object. A cancelled or replaced player drops
// the timer and its pending event, including when a handler starts a new job.
struct Player {
    std::unique_ptr<pcm::Stream> stream;
    QTimer timer;
    QElapsedTimer clock;
    QString failure;
    void check(int duration, NativeObject::Handler callback, const QString &file) {
        if (!stream)
            return;
        bool finished = stream->finished();
        if (!finished && stream->playing() && clock.elapsed() <= duration + 10000)
            return;
        if (!finished && clock.elapsed() < 2000)
            return;
        timer.stop();
        stream.reset();
        if (!finished) {
            failure = "语音设备未能完成播放";
            return;
        }
        if (callback) {
            const QVariantList args{file};
            callback(&args);
        }
    }
};
#endif

struct Voice final : NativeObject {
    std::array<Clip, 20> sounds;
    QMap<QString, QVariant> settings;
    QString error;
    bool initialized = false;
#ifdef ECC_HAS_AUDIO
    std::shared_ptr<Player> player;
#endif

    Voice *clone() const override {
        auto copy = new Voice;
        copy->sounds = sounds;
        copy->settings = settings;
        copy->initialized = initialized;
        return copy;
    }
    QVariant property(const QString &name) const override {
        if (name == "错误信息") {
#ifdef ECC_HAS_AUDIO
            if (error.isEmpty() && player)
                return player->failure;
#endif
            return error;
        }
        if (name == "线路总数")
            return 0;
        if (name == "线路名称")
            return QString{};
        return settings.value(name);
    }
    bool setProperty(const QString &name, const QVariant &value) override {
        // Line selection survives editing without consulting a phone device.
        settings[name] = value;
        if (name == "禁止" && value.toBool())
            stop();
        return true;
    }
    void stop() {
#ifdef ECC_HAS_AUDIO
        player.reset();
#endif
    }
    void ready() const {
        if (!initialized)
            fail("请先初始化本地语音组件");
        if (settings.value("禁止").toBool())
            fail("本地语音组件已禁止");
    }
    void state(int mode) {
        switch (mode) {
            case 0:
                initialized = true;
                return;
            case 1:
                stop();
                sounds = {};
                initialized = false;
                return;
            case 2:
                stop();
                return;
            default:
                fail("未知的语音组件操作");
        }
    }
    void setClip(int id, Object *path) {
        ready();
        if (id < 0 || id >= int(sounds.size()))
            fail("声音类型应为声音文件枚举中的一个值");
        sounds[size_t(id)] = load(path, true);
    }
    QByteArray render(const QString &sequence, int gap) const {
        ready();
        if (sequence.isEmpty() || sequence.size() > 64)
            fail("请提供绝对值小于一万亿的有效数字和数字或金额播放类型");
        if (gap < 0 || gap > 60)
            fail("音片间隔应为 0 到 60 秒");
        int silence = gap * bytesPerSecond;
        qint64 length = qint64(sequence.size() - 1) * silence;
        QVector<int> order;
        for (auto ch : sequence) {
            int index = ch >= '0' && ch <= '9' ? ch.unicode() - '0' : alphabet.indexOf(ch);
            if (index < 0)
                fail("超出支持的数字读法范围");
            const auto &sound = sounds.at(size_t(index));
            if (!sound)
                fail("缺少“" + QString(alphabet.at(index)) + "”的自定义音片");
            length += sound->pcm.size();
            if (length > maxAudio - 44)
                fail("合成结果超过 16 MiB");
            order.append(index);
        }
        QByteArray result;
        result.reserve(int(length));
        const auto pause = QByteArray(order.size() > 1 ? silence : 0, 0);
        for (auto index : order) {
            if (!result.isEmpty())
                result.append(pause);
            result.append(sounds.at(size_t(index))->pcm);
        }
        return wave(result);
    }
    void play(const Clip &clip, const QString &file) {
#ifdef ECC_HAS_AUDIO
        auto app = QCoreApplication::instance();
        if (!app || app->thread() != QThread::currentThread())
            fail("播放需要应用程序主线程及事件循环");
        auto next = std::shared_ptr<Player>(new Player, [](Player *p) {
            if (p->timer.thread() == QThread::currentThread())
                delete p;
            else
                QTimer::singleShot(0, &p->timer, [p] { delete p; });
        });
        next->stream = std::make_unique<pcm::Stream>(clip);
        auto handler = handlers.value("播放完毕");
        auto time = clip->duration();
        std::weak_ptr<Player> weak = next;
        QObject::connect(&next->timer, &QTimer::timeout, &next->timer, [weak, time, handler, file] {
            if (auto pending = weak.lock())
                pending->check(time, handler, file);
        });
        stop();
        if (!next->stream->start(false))
            fail("没有可用的本地音频输出设备，仍可合成数字语音");
        next->clock.start();
        next->timer.start(25);
        player = std::move(next);
#else
        Q_UNUSED(clip);
        Q_UNUSED(file);
        fail("当前运行库未启用 Qt Multimedia，仍可离线合成数字语音");
#endif
    }
};
template <class F> i32 run(Voice *voice, F operation) {
    if (!voice)
        return 0;
    voice->error.clear();
#ifdef ECC_HAS_AUDIO
    if (voice->player && !voice->player->stream)
        voice->player.reset();
#endif
    try {
        operation();
        return 1;
    } catch (const Failure &f) {
        voice->error = f.reason;
        return 0;
    }
}
} // namespace

extern "C" {
Object *e_phone_owner() {
    return new Voice;
}
i32 e_phone_state(Voice *voice, i32 mode) {
    return run(voice, [&] { voice->state(mode); });
}
i32 e_phone_clip(Voice *voice, i32 id, Object *path) {
    return run(voice, [&] { voice->setClip(id, path); });
}
i32 e_phone_play(Voice *voice, Object *path) {
    return run(voice, [&] {
        voice->ready();
        voice->play(load(path, false), str(path));
    });
}
Object *e_phone_render(Voice *voice, Object *sequence, i32 gap) {
    QByteArray result;
    run(voice, [&] {
        auto raw = bytes(sequence);
        if (raw.size() > 256 || raw.contains('\0'))
            fail("音片序列无效");
        result = voice->render(str(sequence), gap);
    });
    return new Text(std::move(result));
}
i32 e_phone_play_wave(Voice *voice, Object *data) {
    return run(voice, [&] {
        voice->ready();
        voice->play(parse(bytes(data)), {});
    });
}
i32 e_phone_message(Voice *voice, Object *message) {
    if (voice)
        voice->error = str(message);
    return 0;
}
}
} // namespace e::rt::phone
