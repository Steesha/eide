#include "film.hpp"
#include "../platform/playback.hpp"
#include "../rt.hpp"
#include <cmath>
#include <cstring>

namespace e::rt {
namespace {
constexpr int defaultColor = -16777216;
QRgb rgb(int color) {
    return qRgb(color & 255, (color >> 8) & 255, (color >> 16) & 255);
}
QJsonObject filmSettings(const QJsonObject &input) {
    auto raw = QByteArray::fromBase64(input["原属性"].toString().toLatin1());
    auto field = [&](int offset) {
        return qFromLittleEndian<qint32>(raw.constData() + offset);
    };
    if (raw.size() < 40 || field(0) != 1)
        return input;
    auto bits = qFromLittleEndian<quint64>(raw.constData() + 8);
    double speed;
    std::memcpy(&speed, &bits, sizeof(speed));
    int length = field(36);
    if (length < 0 || length > raw.size() - 40 || !std::isfinite(speed))
        return input;
    auto path = raw.mid(40, length);
    if (path.endsWith('\0'))
        path.chop(1);
    QJsonObject values{{"播放位置", field(4)},  {"播放速度", speed},         {"背景颜色", field(16)},
                       {"透明颜色", field(20)}, {"播放", field(24)},         {"仅播放一次", field(28) != 0},
                       {"当前帧", field(32)},   {"影像文件名", decode(path)}};
    for (auto it = input.constBegin(); it != input.constEnd(); ++it)
        values[it.key()] = it.value();
    return values;
}

class Film final : public QWidget {
    playback::Player player;
    QString filename;
    QImage source, image;
    std::optional<QRgb> first;
    int placement = 0, background = defaultColor, transparent = defaultColor, initialFrame = 1;
    double speed = 1;
    bool once = true, requested = false;
    void prepare() {
        if (source.isNull()) {
            image = {};
            update();
            return;
        }
        image = source.convertToFormat(QImage::Format_ARGB32);
        QRgb key = transparent == defaultColor ? first.value_or(0) : rgb(transparent);
        for (int y = 0; y < image.height(); ++y) {
            auto pixels = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x)
                if ((pixels[x] & 0xffffff) == (key & 0xffffff))
                    pixels[x] = 0;
        }
        if (placement == 2 && size() != image.size())
            resize(image.size());
        update();
    }
    void load(const QString &path) {
        source = {};
        first.reset();
        player.close();
        filename = path;
        if (path.isEmpty() || !player.open(path, true)) {
            prepare();
            return;
        }
        player.repeat(!once);
        player.speed(1. / speed);
        if (initialFrame > 1)
            player.seekFrame(initialFrame - 1);
        if (requested)
            player.play();
    }
    void control(int mode) {
        switch (mode) {
            case 0:
                requested = true;
                player.play();
                break;
            case 1:
                requested = false;
                initialFrame = 1;
                player.stop();
                break;
            case 2:
                requested = false;
                player.pause();
                break;
            case 3:
                requested = true;
                if (player.mode() == 3)
                    player.play();
                break;
            default:
                break;
        }
    }

public:
    Film(const QJsonObject &settings, QWidget *parent) : QWidget(parent) {
        auto fields = filmSettings(settings);
        player.setFrameHandler([this](const QImage &frame) {
            source = frame;
            if (!first && !frame.isNull())
                first = frame.pixel(0, 0);
            prepare();
        });
        for (auto key :
             {"播放位置", "播放速度", "背景颜色", "透明颜色", "仅播放一次", "当前帧", "播放", "影像文件名"})
            if (fields.contains(key))
                write(key, fields.value(key).toVariant().toString());
    }
    std::optional<QString> read(const QString &key) const {
        if (key == "影像文件名")
            return filename;
        if (key == "播放位置")
            return QString::number(placement);
        if (key == "播放速度")
            return QString::number(speed, 'g', 15);
        if (key == "背景颜色")
            return QString::number(background);
        if (key == "透明颜色")
            return QString::number(transparent);
        if (key == "播放")
            return player.mode() == 1 ? "0" : "1";
        if (key == "仅播放一次")
            return once ? "真" : "假";
        if (key == "当前帧")
            return QString::number(player.frames() ? player.currentFrame() + 1 : initialFrame);
        if (key == "全部帧数")
            return QString::number(player.frames());
        return {};
    }
    bool write(const QString &key, const QString &value) {
        int n = value.toInt();
        if (key == "影像文件名") {
            load(value);
            return true;
        }
        if (key == "播放") {
            control(n);
            return true;
        }
        if (key == "当前帧") {
            if (n >= 1 && (!player.frames() || n <= player.frames())) {
                initialFrame = n;
                if (player.frames())
                    player.seekFrame(n - 1);
            }
            return true;
        }
        if (key == "背景颜色") {
            background = n;
            update();
            return true;
        }
        if (key != "播放位置" && key != "播放速度" && key != "透明颜色" && key != "仅播放一次")
            return false;
        if (player.mode() == 1 || player.mode() == 3)
            return true;
        if (key == "播放位置" && n >= 0 && n <= 2) {
            placement = n;
            prepare();
        }
        if (key == "播放速度") {
            double factor = value.toDouble();
            if (factor > 0 && std::isfinite(factor) && player.speed(1. / factor))
                speed = factor;
        }
        if (key == "透明颜色") {
            transparent = n;
            prepare();
        }
        if (key == "仅播放一次") {
            once = n != 0 || value == "真" || value == "true";
            player.repeat(!once);
        }
        return true;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), background == defaultColor ? palette().color(QPalette::Window)
                                                      : QColor(rgb(background)));
        if (image.isNull())
            return;
        if (placement == 1)
            p.drawImage(rect(), image);
        else
            p.drawImage((width() - image.width()) / 2, (height() - image.height()) / 2, image);
    }
};
} // namespace
QWidget *makeFilm(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "高级影像框" ? new Film(settings, parent) : nullptr;
}
bool bindFilm(QObject *, const QString &, EventHandler) {
    return false;
}
std::optional<QString> readFilm(QObject *object, const QString &key) {
    auto film = dynamic_cast<Film *>(object);
    return film ? film->read(key) : std::nullopt;
}
bool writeFilm(QObject *object, const QString &key, const QString &value) {
    auto film = dynamic_cast<Film *>(object);
    return film && film->write(key, value);
}
std::optional<QVariant> filmCommand(QObject *, int, const QVariantList &) {
    return {};
}
} // namespace e::rt
