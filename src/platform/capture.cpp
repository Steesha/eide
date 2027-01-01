#include "capture.hpp"
#include "playback.hpp"
#include "../libs/drawing.hpp"
#include "../libs/images.hpp"
#include <QtEndian>
#include <array>
#include <cmath>
#include <memory>

namespace e::rt {
namespace {
constexpr int maxPixels = 8 * 1024 * 1024, maxFile = 128 * 1024 * 1024;
bool fitsFrame(QSize size) {
    return !size.isEmpty() && size.width() <= 16384 && size.height() <= 16384 &&
           qint64(size.width()) * size.height() <= maxPixels;
}
bool interactive() {
    return !QCoreApplication::arguments().contains("--ecc-test");
}
QString local(QString file) {
    return playback::localPath(file.replace('\\', '/'));
}
bool saveImage(const QString &name, const QByteArray &image) {
    auto path = local(name);
    if (path.isEmpty() || image.isEmpty())
        return false;
    QSaveFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(image) == image.size() && out.commit();
}
QByteArray encode(const QImage &image, const QByteArray &format) {
    if (!fitsFrame(image.size()))
        return {};
    QByteArray data;
    QBuffer out(&data);
    if (!out.open(QIODevice::WriteOnly) ||
        !image.save(&out, format.constData(), format == "JPEG" ? 93 : -1))
        return {};
    return data;
}
QImage readFrame(const QByteArray &data, bool compressed) {
    if (data.isEmpty() || data.size() > maxFile)
        return {};
    if (compressed && !(data.startsWith("\x89PNG\r\n\x1a\n") || data.startsWith("\xff\xd8\xff")))
        return {};
    auto image = controlImage(data);
    return fitsFrame(image.size()) ? image : QImage{};
}

class Device : public QWidget {
protected:
    QString error;
    QImage frame;
    int display = 0;
    bool inEvent = false;
    bool fail(const QString &message) {
        error = message;
        return false;
    }
    void send(QVariantList args) {
        auto notify = handler;
        if (!notify || inEvent)
            return;
        QPointer<Device> guard(this);
        inEvent = true;
        notify(&args);
        if (guard)
            inEvent = false;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::black);
        if (frame.isNull())
            return;
        QRect area(rect());
        if (display != 2) {
            area.setSize(display == 1 ? frame.size() : frame.size().scaled(size(), Qt::KeepAspectRatio));
            area.moveCenter(rect().center());
        }
        painter.drawImage(area, frame);
    }
    virtual bool video() const = 0;

public:
    EventHandler handler;
    explicit Device(QWidget *parent) : QWidget(parent) {}
    virtual std::optional<QString> read(const QString &key) const {
        if (key == "来源总数" || key == "当前来源")
            return "1";
        if (key == "来源名称")
            return video() ? "本地视频文件" : "本地图像文件";
        if (key == "错误信息")
            return error;
        return std::nullopt;
    }
    virtual bool write(const QString &key, const QString &value) {
        if (key == "当前来源") {
            // Some programs use the zero-based combobox index for the first
            // source. The SDK property itself always returns a one-based index.
            if (value.toInt() == 0 || value.toInt() == 1)
                error.clear();
            else
                fail("当前仅有一个本地文件来源");
            return true;
        }
        if (key == "来源总数" || key == "来源名称" || key == "错误信息") {
            fail("此设备属性为只读");
            return true;
        }
        return false;
    }
    virtual std::optional<QVariant> command(int op, const QVariantList &args) = 0;
};

class Scanner final : public Device {
    const QStringList edges{"图像左边", "图像顶边", "图像右边", "图像底边"};
    std::array<double, 4> inches{};
    int pixels = 2, dpiX = 0, dpiY = 0;
    QImage source;
    QByteArray transfer;
    bool video() const override { return false; }
    static int dpi(int dotsPerMeter) {
        return dotsPerMeter > 0 ? qBound(1, qRound(dotsPerMeter * 0.0254), 9600) : 96;
    }
    bool openFile(const QString &name) {
        auto path = local(name);
        QFileInfo info(path);
        QFile file(path);
        if (path.isEmpty() || !info.isFile() || info.size() <= 0 || info.size() > maxFile ||
            !file.open(QIODevice::ReadOnly))
            return fail("无法读取所选本地图像文件");
        auto image = readFrame(file.read(maxFile + 1), false);
        if (image.isNull() || file.error() != QFile::NoError)
            return fail("图像格式或尺寸不受支持");
        source = image;
        return true;
    }
    int choose() {
        if (!interactive()) {
            fail("当前环境不显示选取图像对话框");
            return -1;
        }
        QPointer<Scanner> guard(this);
        auto path = QFileDialog::getOpenFileName(
            this, "选择本地图像文件", {}, "图片 (*.bmp *.png *.gif *.jpg *.jpeg *.webp *.ico)", nullptr,
            QFileDialog::DontUseNativeDialog | QFileDialog::DontResolveSymlinks);
        if (!guard || path.isEmpty())
            return 2;
        return openFile(path) ? 1 : -1;
    }
    bool acquire() {
        if (source.isNull())
            return fail("请先选定本地图像文件");
        if (inEvent)
            return fail("正在传送图片");
        int dx = dpi(source.dotsPerMeterX()), dy = dpi(source.dotsPerMeterY());
        int xdpi = dpiX ? dpiX : dx, ydpi = dpiY ? dpiY : dy;
        int left = qRound(inches[0] * dx), top = qRound(inches[1] * dy);
        int right = inches[2] > 0 ? qRound(inches[2] * dx) : source.width();
        int bottom = inches[3] > 0 ? qRound(inches[3] * dy) : source.height();
        if (left >= right || top >= bottom || right > source.width() || bottom > source.height())
            return fail("按英寸指定的图像区域超出本地图片");
        QSize output(qRound(double(right - left) * xdpi / dx), qRound(double(bottom - top) * ydpi / dy));
        if (!fitsFrame(output))
            return fail("指定分辨率对应的图像尺寸无效或过大");
        auto image = source.copy(left, top, right - left, bottom - top)
                         .scaled(output, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        switch (pixels) {
            case 0:
                image = image.convertToFormat(QImage::Format_Mono, Qt::ThresholdDither);
                break;
            case 1:
                image = image.convertToFormat(QImage::Format_Grayscale8);
                break;
            case 2:
                image = image.convertToFormat(QImage::Format_RGB888);
                break;
            case 3:
                image = image.convertToFormat(QImage::Format_Indexed8);
                break;
            default:
                return fail("BMP 仅支持黑白、灰度、RGB 和调色板像素类型");
        }
        image.setDotsPerMeterX(qRound(xdpi / 0.0254));
        image.setDotsPerMeterY(qRound(ydpi / 0.0254));
        transfer = encode(image, "BMP");
        if (transfer.isEmpty())
            return fail("无法转换为 BMP 图片");
        frame = image;
        update();
        QPointer<Scanner> guard(this);
        send({transfer, image.width(), image.height()});
        if (guard)
            transfer.clear();
        return true;
    }

public:
    explicit Scanner(const QJsonObject &settings, QWidget *parent) : Device(parent) {
        for (auto it = settings.constBegin(); it != settings.constEnd(); ++it)
            if (it.key() == "像素类型" || it.key().endsWith("分辨率") || edges.contains(it.key()))
                write(it.key(), it.value().toVariant().toString());
    }
    std::optional<QString> read(const QString &key) const override {
        if (key == "像素类型")
            return QString::number(pixels);
        int dx = dpi(source.dotsPerMeterX()), dy = dpi(source.dotsPerMeterY());
        if (key == "横向分辨率")
            return QString::number(dpiX ? dpiX : dx);
        if (key == "纵向分辨率")
            return QString::number(dpiY ? dpiY : dy);
        int index = edges.indexOf(key);
        if (index < 0)
            return Device::read(key);
        double n = inches[index];
        if (!n && index == 2)
            n = double(source.width()) / dx;
        if (!n && index == 3)
            n = double(source.height()) / dy;
        return QString::number(n, 'g', 15);
    }
    bool write(const QString &key, const QString &value) override {
        int i = edges.indexOf(key);
        bool ok = false;
        if (i >= 0) {
            auto n = value.toDouble(&ok);
            if (ok && std::isfinite(n) && n >= 0 && n <= 16384)
                inches[i] = n;
            else
                fail("图像边界必须是非负的英寸值");
            return true;
        }
        auto n = value.toInt(&ok);
        if (key == "像素类型") {
            if (ok && n >= 0 && n <= 8)
                pixels = n;
            else
                fail("未知的像素类型");
        } else if (key == "横向分辨率" || key == "纵向分辨率") {
            if (ok && n >= 1 && n <= 9600)
                (key == "横向分辨率" ? dpiX : dpiY) = n;
            else
                fail("分辨率应在 1 至 9600 DPI 之间");
        } else
            return Device::write(key, value);
        return true;
    }
    std::optional<QVariant> command(int op, const QVariantList &args) override {
        error.clear();
        switch (op) {
            case 0: {
                if (args.value(0).toBool())
                    return 1;
                auto n = args.value(1).isValid() ? args.at(1).toInt() : -1;
                if (n == -1)
                    return choose();
                if (n == 0 || n == 1)
                    return 1;
                fail("来源选项超出范围");
                return -1;
            }
            case 1:
                if (inEvent)
                    return fail("正在传送图片");
                if (args.value(0).toBool() && choose() != 1)
                    return false;
                return acquire();
            case 2:
                if (!inEvent || transfer.isEmpty())
                    return fail("请在图片传送完毕事件中保存");
                return saveImage(args.value(0).toString(), transfer) || fail("保存 BMP 图片失败");
            case 3:
                if (inEvent)
                    return fail("正在传送图片");
                return (QImageReader::supportedImageFormats().contains("bmp") &&
                        QImageWriter::supportedImageFormats().contains("bmp")) ||
                       fail("本地来源缺少 BMP 编解码器");
            case 17:
                return openFile(args.value(0).toString());
            default:
                return std::nullopt;
        }
    }
};

// Uncompressed 24-bit DIB frames in a single-stream AVI. Write to a
// QSaveFile while capturing and commit only after the header and index agree.
class AviWriter {
    QSaveFile file;
    QSize dimensions;
    int stride = 0, interval = 0, count = 0;
    QByteArray header() const {
        quint32 bytes = stride * dimensions.height();
        quint32 movie = quint32(count) * (bytes + 8);
        quint32 size = 224 + movie + 8 + quint32(count) * 16;
        quint32 w = dimensions.width(), h = dimensions.height();
        QByteArray data;
        QDataStream out(&data, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        auto tag = [&](const char *value) {
            out.writeRawData(value, 4);
        };
        tag("RIFF");
        out << quint32(size - 8);
        tag("AVI ");
        tag("LIST");
        out << quint32(192);
        tag("hdrl");
        tag("avih");
        out << quint32(56) << quint32(interval * 1000)
            << quint32(qMin<quint64>(quint64(bytes) * 1000 / interval, 0xffffffffu)) << quint32(0)
            << quint32(16) << quint32(count) << quint32(0) << quint32(1) << bytes << w << h << quint64(0)
            << quint64(0);
        tag("LIST");
        out << quint32(116);
        tag("strl");
        tag("strh");
        out << quint32(56);
        tag("vids");
        tag("DIB ");
        out << quint64(0) << quint32(0) << quint32(interval) << quint32(1000) << quint32(0)
            << quint32(count) << bytes << quint32(0xffffffffu) << quint32(0) << quint32(0) << quint16(w)
            << quint16(h);
        tag("strf");
        out << quint32(40) << quint32(40) << w << h << quint16(1) << quint16(24) << quint32(0) << bytes
            << quint64(0) << quint64(0);
        tag("LIST");
        out << quint32(4 + movie);
        tag("movi");
        return data;
    }

public:
    bool start(const QString &path, QSize size, int delay) {
        if (path.isEmpty() || !fitsFrame(size) || delay < 1 || delay > 60000)
            return false;
        dimensions = size;
        stride = (size.width() * 3 + 3) & ~3;
        interval = delay;
        file.setFileName(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        auto bytes = header();
        return bytes.size() == 224 && file.write(bytes) == bytes.size();
    }
    bool append(const QImage &image) {
        if (image.size() != dimensions || count == 4096 ||
            qint64(count + 1) * dimensions.width() * dimensions.height() > 32 * 1024 * 1024)
            return false;
        auto data = bitmap(image, 24);
        int length = stride * dimensions.height();
        if (data.size() != length + 54)
            return false;
        QByteArray chunk("00db", 4);
        auto n = qToLittleEndian<quint32>(length);
        chunk.append(reinterpret_cast<const char *>(&n), 4);
        if (file.write(chunk) != 8 || file.write(data.constData() + 54, length) != length)
            return false;
        ++count;
        return true;
    }
    bool finish() {
        if (!count)
            return false;
        QByteArray index;
        QDataStream out(&index, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("idx1", 4);
        out << quint32(count * 16);
        auto length = quint32(stride * dimensions.height());
        for (int i = 0; i < count; ++i) {
            out.writeRawData("00db", 4);
            out << quint32(16) << quint32(4 + i * (length + 8)) << length;
        }
        auto bytes = header();
        return file.write(index) == index.size() && file.seek(0) && file.write(bytes) == bytes.size() &&
               file.commit();
    }
};

class Video final : public Device {
    QImage latest;
    QSize output;
    QByteArray codec;
    playback::Player player;
    std::unique_ptr<AviWriter> writer;
    QTimer preview, capture, deadline;
    QElapsedTimer elapsed;
    qint64 duration = -1;
    bool leftStop = true, rightStop = true;
    bool video() const override { return true; }
    bool busy() const { return capture.isActive() || inEvent; }
    int defaultDelay() const {
        return player.rate() > 0 ? qBound(1, qRound(1000. / player.rate()), 60000) : 66;
    }
    QImage current() const {
        return output.isEmpty() || output == latest.size()
                   ? latest
                   : latest.scaled(output, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    bool chooseCodec(QString value) {
        value = value.trimmed().toUpper();
        codec.clear();
        if (value == "JPG")
            value = "JPEG";
        if (value != "PNG" && value != "JPEG")
            return fail("不支持此压缩格式。旧 WMV9 编码器不可用，请指定 PNG 或 JPEG");
        auto name = value.toLatin1();
        if (!QImageWriter::supportedImageFormats().contains(name.toLower()))
            return fail("系统没有安装对应图像编码器");
        codec = name;
        return true;
    }
    bool openSource(const QString &name) {
        if (busy())
            return fail("捕获期间不能切换来源");
        auto path = local(name);
        if (path.isEmpty() || !player.openFrames(path))
            return fail("本地来源需为 BMP、PNG、JPEG、GIF 或未压缩及 MJPEG 的 AVI");
        preview.stop();
        player.repeat(true);
        frame = current();
        update();
        return true;
    }
    bool chooseFile() {
        if (busy())
            return fail("捕获期间不能切换来源");
        if (!interactive())
            return fail("当前环境不显示视频来源对话框");
        QPointer<Video> guard(this);
        auto path = QFileDialog::getOpenFileName(
            this, "选择本地视频或图片", {}, "本地画面 (*.avi *.gif *.bmp *.png *.jpg *.jpeg)", nullptr,
            QFileDialog::DontUseNativeDialog | QFileDialog::DontResolveSymlinks);
        return guard && !path.isEmpty() && openSource(path);
    }
    bool options(int op) {
        if (!interactive())
            return fail("当前环境不显示视频设置对话框");
        QPointer<Video> guard(this);
        if (op == 5) {
            if (busy())
                return fail("捕获期间不能更改视频尺寸");
            bool ok = false;
            auto size = output.isEmpty() ? latest.size() : output;
            int width = QInputDialog::getInt(this, "视频格式", "帧宽度（像素）", qMax(1, size.width()), 1,
                                             16384, 1, &ok);
            if (!guard || !ok)
                return false;
            int height = QInputDialog::getInt(this, "视频格式", "帧高度（像素）", qMax(1, size.height()), 1,
                                              16384, 1, &ok);
            if (!guard || !ok)
                return false;
            if (!fitsFrame({width, height}))
                return fail("输出画面尺寸过大");
            output = QSize(width, height);
            if (!latest.isNull())
                frame = current();
            update();
            return true;
        }
        QStringList choices =
            op == 6 ? QStringList{"等比缩放", "居中显示", "拉伸填满"} : QStringList{"PNG", "JPEG"};
        bool ok = false;
        auto label =
            QInputDialog::getItem(this, op == 6 ? "视频显示" : "设置压缩格式",
                                  op == 6 ? "视频窗口显示方式" : "单帧编码格式（旧版 WMV9 不可用）",
                                  choices, op == 6 ? display : int(codec == "JPEG"), false, &ok);
        if (!guard || !ok)
            return false;
        if (op == 10)
            return chooseCodec(label);
        display = choices.indexOf(label);
        update();
        return true;
    }
    bool showPreview(bool enabled, int delay) {
        if (!enabled) {
            preview.stop();
            if (!capture.isActive() && player.mode() == 1)
                player.pause();
            return true;
        }
        if (delay == -1)
            delay = defaultDelay();
        if (delay < 1 || delay > 60000)
            return fail("预览间隔无效");
        if (latest.isNull() || (player.mode() != 1 && !player.play()))
            return fail("请先设置本地视频输入");
        preview.start(delay);
        frame = current();
        update();
        return true;
    }
    bool stop() {
        if (!capture.isActive())
            return fail("没有正在进行的捕获");
        capture.stop();
        deadline.stop();
        if (!preview.isActive())
            player.pause();
        auto pending = std::move(writer);
        return !pending || pending->finish() || fail("无法完成 AVI 文件写入");
    }
    bool sample() {
        if (inEvent || !capture.isActive())
            return false;
        if (duration >= 0 && elapsed.elapsed() >= duration)
            return stop();
        auto image = current();
        if (image.isNull() || (writer && !writer->append(image))) {
            writer.reset();
            stop();
            return fail("AVI 帧数、总像素数越界或写入失败");
        }
        if (!preview.isActive()) {
            frame = image;
            update();
        }
        if (handler)
            send({bitmap(image, 24)});
        return true;
    }
    bool record(const QVariantList &args) {
        if (busy())
            return fail("已经在捕获图像");
        if (latest.isNull())
            return fail("请先设置本地视频输入");
        auto number = [&](int i, int fallback) {
            return args.value(i).isValid() ? args.at(i).toInt() : fallback;
        };
        const bool defaults = args.value(0).toBool();
        auto name = args.value(1).toString();
        int interval = defaults ? defaultDelay() : number(2, 66);
        int seconds = defaults ? -1 : number(6, -1);
        if (interval < 1 || interval > 60000 || seconds < -1 || seconds == 0)
            return fail("捕获间隔或时长无效");
        if (!defaults && number(3, 0)) {
            if (!interactive())
                return fail("当前环境不显示确认对话框");
            QPointer<Video> guard(this);
            auto reply = QMessageBox::question(this, "捕获视频", "从所选本地文件捕获画面？");
            if (!guard || reply != QMessageBox::Yes || busy())
                return false;
        }
        if (!name.isEmpty()) {
            auto next = std::make_unique<AviWriter>();
            if (!next->start(local(name), current().size(), interval))
                return fail("无法创建保存画面的 AVI 文件");
            writer = std::move(next);
        }
        if (player.mode() != 1 && !player.play()) {
            writer.reset();
            return fail("无法开始接收本地视频");
        }
        leftStop = defaults || number(4, 1);
        rightStop = defaults || number(5, 1);
        duration = seconds < 0 ? -1 : qint64(seconds) * 1000;
        elapsed.start();
        capture.start(interval);
        if (duration > 0 && duration <= INT_MAX)
            deadline.start(int(duration));
        return sample();
    }
    QByteArray compress(const QByteArray &bytes) {
        if (codec.isEmpty()) {
            fail("原版 WMV9 编码器不可用，请先选择 PNG 或 JPEG 压缩格式");
            return {};
        }
        auto result = encode(readFrame(bytes, false), codec);
        if (result.isEmpty())
            fail("压缩失败，请检查图像字节集");
        return result;
    }

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (capture.isActive() && ((leftStop && event->button() == Qt::LeftButton) ||
                                   (rightStop && event->button() == Qt::RightButton))) {
            stop();
            event->accept();
        } else
            Device::mousePressEvent(event);
    }

public:
    explicit Video(QWidget *parent) : Device(parent) {
        player.setFrameHandler([this](const QImage &image) { latest = image; });
        preview.setTimerType(Qt::PreciseTimer);
        capture.setTimerType(Qt::PreciseTimer);
        deadline.setSingleShot(true);
        deadline.setTimerType(Qt::PreciseTimer);
        connect(&deadline, &QTimer::timeout, this, [this] {
            if (capture.isActive())
                stop();
        });
        connect(&preview, &QTimer::timeout, this, [this] {
            frame = current();
            update();
        });
        connect(&capture, &QTimer::timeout, this, [this] { sample(); });
    }
    ~Video() override {
        if (capture.isActive())
            stop();
    }
    std::optional<QVariant> command(int op, const QVariantList &args) override {
        if (op == 16)
            return !busy();
        error.clear();
        auto arg = args.value(0);
        switch (op) {
            case 4:
                return chooseFile();
            case 5:
            case 6:
            case 10:
                return options(op);
            case 7:
                return showPreview(arg.toBool(), args.value(1).isValid() ? args.at(1).toInt() : -1);
            case 8:
                return fail("硬件视频重叠不可用，本地来源仅支持软件显示");
            case 9:
                return record(args);
            case 11:
                if (frame.isNull())
                    return fail("没有可保存的视频帧");
                return saveImage(arg.toString(), bitmap(frame, 24)) || fail("保存 BMP 图片失败");
            case 12:
                return stop();
            case 13:
                return compress(arg.toByteArray());
            case 14:
            case 15: {
                auto image = readFrame(arg.toByteArray(), true);
                if (image.isNull()) {
                    fail("无法识别压缩帧，仅支持 PNG 和 JPEG，原版 WMV9 数据不兼容");
                    if (op == 14)
                        return QByteArray{};
                    return false;
                }
                if (op == 14)
                    return bitmap(image, 24);
                frame = image;
                update();
                return true;
            }
            case 18:
                return openSource(arg.toString());
            case 19:
                return chooseCodec(arg.toString());
            default:
                return std::nullopt;
        }
    }
};
} // namespace

QWidget *makeCapture(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "数码设备")
        return new Scanner(settings, parent);
    if (kind == "视频设备")
        return new Video(parent);
    return nullptr;
}
bool bindCapture(QObject *obj, const QString &event, EventHandler handler) {
    if ((event == "图片传送完毕" && dynamic_cast<Scanner *>(obj)) ||
        (event == "收到一帧数据后" && dynamic_cast<Video *>(obj))) {
        static_cast<Device *>(obj)->handler = std::move(handler);
        return true;
    }
    return false;
}
std::optional<QString> readCapture(QObject *obj, const QString &key) {
    if (auto widget = dynamic_cast<Device *>(obj))
        return widget->read(key);
    return std::nullopt;
}
bool writeCapture(QObject *obj, const QString &key, const QString &value) {
    auto widget = dynamic_cast<Device *>(obj);
    return widget && widget->write(key, value);
}
std::optional<QVariant> captureCommand(QObject *obj, int op, const QVariantList &args) {
    if (auto widget = dynamic_cast<Device *>(obj))
        return widget->command(op, args);
    return std::nullopt;
}
} // namespace e::rt
