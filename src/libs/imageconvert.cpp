#include "../rt.hpp"
#include <QtEndian>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QImageWriter>
#include <QtGui/QTransform>
#include <cstring>
#include <new>
#include <utility>

using namespace e::rt;
namespace {
enum class Format { Jpg, Bmp, Tif, Png, Pnm, Pcx, Pic, Sgi };
enum Status : i32 {
    Ok = 1,
    Unknown = 0,
    Missing = -1,
    ReadMemory = -2,
    Unsupported = -3,
    WriteError = -4,
    WriteMemory = -6,
    Invalid = -7
};
struct Options {
    Format format;
    int pnm = 0;
    bool gray = false;
    int quality = 0;
    bool optimize = false;
    int smooth = 0;
};

quint16 be16(const QByteArray &data, int at) {
    return qFromBigEndian<quint16>(data.constData() + at);
}
quint32 be32(const QByteArray &data, int at) {
    return qFromBigEndian<quint32>(data.constData() + at);
}
quint16 le16(const QByteArray &data, int at) {
    return qFromLittleEndian<quint16>(data.constData() + at);
}
void set16(QByteArray &data, int at, int value) {
    qToBigEndian<quint16>(quint16(value), data.data() + at);
}
void set32(QByteArray &data, int at, quint32 value) {
    qToBigEndian(value, data.data() + at);
}
bool fits(int width, int height) {
    return width > 0 && height > 0 && i64(width) * height <= 32000000;
}
QImage rgb(int width, int height) {
    if (!fits(width, height))
        return {};
    QImage image(width, height, QImage::Format_RGB888);
    if (image.isNull())
        throw std::bad_alloc();
    return image;
}

QImage readPcx(const QByteArray &data) {
    if (data.size() < 128 || uchar(data[0]) != 10 || uchar(data[3]) != 8)
        return {};
    int width = le16(data, 8) - le16(data, 4) + 1, height = le16(data, 10) - le16(data, 6) + 1;
    int planes = uchar(data[65]), stride = le16(data, 66), encoding = uchar(data[2]);
    if ((planes != 1 && planes != 3) || stride < width || encoding > 1)
        return {};
    int end = data.size(), pos = 128;
    if (planes == 1) {
        end -= 769;
        if (end < 128 || data[end] != 12)
            return {};
    }
    auto image = rgb(width, height);
    if (image.isNull())
        return {};
    if (le16(data, 12))
        image.setDotsPerMeterX(qRound(le16(data, 12) / .0254));
    if (le16(data, 14))
        image.setDotsPerMeterY(qRound(le16(data, 14) / .0254));
    QByteArray scanline(stride * planes, '\0');
    auto input = reinterpret_cast<const uchar *>(data.constData());
    for (int y = 0; y < height; ++y) {
        int size = 0;
        while (size < scanline.size()) {
            if (pos >= end)
                return {};
            int count = 1, value = input[pos++];
            if (encoding && value >= 192) {
                count = value & 63;
                if (!count || pos >= end || count > scanline.size() - size)
                    return {};
                value = input[pos++];
            }
            std::memset(scanline.data() + size, value, size_t(count));
            size += count;
        }
        auto row = image.scanLine(y);
        for (int x = 0; x < width; ++x) {
            if (planes == 1)
                std::memcpy(row + 3 * x, input + end + 1 + 3 * uchar(scanline[x]), 3);
            else
                for (int c = 0; c < 3; ++c)
                    row[3 * x + c] = uchar(scanline[c * stride + x]);
        }
    }
    return image;
}

QImage readSgi(const QByteArray &data) {
    if (data.size() < 512 || be16(data, 0) != 474 || uchar(data[3]) != 1 || be32(data, 104) != 0)
        return {};
    int packed = uchar(data[2]), w = be16(data, 6), h = be16(data, 8), planes = be16(data, 10);
    if (planes < 1 || planes > 4 || packed > 1 || !fits(w, h))
        return {};
    int lines = h * planes;
    if (data.size() < 512 + (packed ? lines * 8 : lines * w))
        return {};
    auto image = rgb(w, h);
    auto input = reinterpret_cast<const uchar *>(data.constData());
    QByteArray row(w, '\0');
    for (int line = 0; line < lines; ++line) {
        auto channel = line / h, y = h - 1 - line % h;
        if (!packed)
            std::memcpy(row.data(), input + 512 + line * w, size_t(w));
        else {
            auto start = be32(data, 512 + 4 * line), size = be32(data, 512 + 4 * (line + lines));
            if (start < quint32(512 + 8 * lines) || quint64(start) + size > quint32(data.size()))
                return {};
            int x = 0;
            auto p = input + start, end = p + size;
            while (p < end) {
                int tag = *p++, count = tag & 127;
                if (!count)
                    break;
                if (count > w - x || p == end)
                    return {};
                if (tag & 128) {
                    if (count > end - p)
                        return {};
                    std::memcpy(row.data() + x, p, size_t(count));
                    p += count;
                } else
                    std::memset(row.data() + x, *p++, size_t(count));
                x += count;
            }
            if (x != w)
                return {};
        }
        if (planes <= 2 && channel == 0) {
            auto dest = image.scanLine(y);
            for (int x = 0; x < w; ++x)
                std::memset(dest + 3 * x, uchar(row[x]), 3);
        } else if (planes >= 3 && channel < 3) {
            auto dest = image.scanLine(y);
            for (int x = 0; x < w; ++x)
                dest[3 * x + channel] = uchar(row[x]);
        }
    }
    return image;
}

// Softimage PIC. Each packet describes the channels written together for
// one scanline. RGB and alpha can be interleaved or in separate packets.
QImage readPic(const QByteArray &data) {
    if (data.size() < 108 || be32(data, 0) != 0x5380f634 || data.mid(88, 4) != "PICT")
        return {};
    int w = be16(data, 92), h = be16(data, 94), pos = 104, seen = 0;
    struct Packet {
        int compression, channels;
    };
    QVector<Packet> packets;
    bool more = true;
    while (more) {
        if (pos > data.size() - 4 || data[pos + 1] != 8)
            return {};
        more = data[pos] != 0;
        int compression = uchar(data[pos + 2]), channels = uchar(data[pos + 3]);
        if (compression > 2 || !channels || (channels & 15) || (seen & channels))
            return {};
        packets.append({compression, channels});
        seen |= channels;
        pos += 4;
    }
    if ((seen & 0xe0) != 0xe0)
        return {};
    auto image = rgb(w, h);
    if (image.isNull())
        return {};
    for (int y = 0; y < h; ++y) {
        auto row = image.scanLine(y);
        for (auto packet : std::as_const(packets)) {
            int x = 0;
            while (x < w) {
                int count = w - x;
                bool repeat = false;
                if (packet.compression) {
                    if (pos >= data.size())
                        return {};
                    int code = uchar(data[pos++]);
                    repeat = packet.compression == 1 || code >= 128;
                    if (packet.compression == 1)
                        count = code;
                    else if (code == 128) {
                        if (pos > data.size() - 2)
                            return {};
                        count = be16(data, pos);
                        pos += 2;
                    } else
                        count = code < 128 ? code + 1 : code - 127;
                }
                if (count <= 0 || count > w - x)
                    return {};
                for (int i = 0; i < count; ++i)
                    for (int channel = 0; channel < 4; ++channel) {
                        if (!(packet.channels & (0x80 >> channel)))
                            continue;
                        if (repeat && i) {
                            if (channel < 3)
                                row[3 * (x + i) + channel] = row[3 * x + channel];
                        } else {
                            if (pos >= data.size())
                                return {};
                            auto sample = uchar(data[pos++]);
                            if (channel < 3)
                                row[3 * (x + i) + channel] = sample;
                        }
                    }
                x += count;
            }
        }
    }
    return image;
}

QImage readPhotoCd(QFile &file) {
    // The SDK selects the third (Base) frame, the last uncompressed level.
    // Each pair of luminance lines shares one half-width row of each chroma.
    constexpr int w = 768, h = 512, start = 196608;
    if (!file.seek(0xe02))
        return {};
    char orientation = 0;
    if (!file.getChar(&orientation) || !file.seek(start))
        return {};
    auto image = rgb(w, h);
    auto sample = [](double value) {
        return uchar(qBound(0, qRound(value), 255));
    };
    for (int y = 0; y < h; y += 2) {
        auto pair = file.read(3 * w);
        if (pair.size() != 3 * w)
            return {};
        auto p = reinterpret_cast<const uchar *>(pair.constData());
        for (int j = 0; j < 2; ++j) {
            auto dest = image.scanLine(y + j);
            for (int x = 0; x < w; ++x) {
                double luma = 1.3584 * p[w * j + x], c1 = p[2 * w + x / 2] - 156,
                       c2 = p[2 * w + w / 2 + x / 2] - 137;
                dest[3 * x] = sample(luma + 1.8215 * c2);
                dest[3 * x + 1] = sample(luma - .4303 * c1 - .9271 * c2);
                dest[3 * x + 2] = sample(luma + 2.2179 * c1);
            }
        }
    }
    int turn = orientation & 3;
    return turn ? image.transformed(QTransform().rotate(-90 * turn)) : image;
}

Status readImage(const QString &path, QImage &image) {
    QFile file(path);
    if (!file.exists())
        return Missing;
    if (!file.open(QIODevice::ReadOnly))
        return Unknown;
    auto header = file.peek(2056);
    if (header.size() < 2)
        return Unsupported;
    if (header.mid(2048, 7) == "PCD_IPI")
        image = readPhotoCd(file);
    else if (file.size() > 128 * 1024 * 1024)
        return ReadMemory;
    else if (uchar(header[0]) == 10)
        image = readPcx(file.readAll());
    else if (be16(header, 0) == 474)
        image = readSgi(file.readAll());
    else if (header.size() >= 4 && be32(header, 0) == 0x5380f634)
        image = readPic(file.readAll());
    else {
        auto format = QImageReader::imageFormat(&file);
        if (format != "bmp" && format != "jpeg" && format != "jpg" && format != "tiff" && format != "tif" &&
            format != "png" && format != "ppm" && format != "pgm" && format != "pbm")
            return Unsupported;
        QImageReader reader(&file, format);
        auto size = reader.size();
        if (size.isEmpty())
            return Unsupported;
        if (!fits(size.width(), size.height()))
            return ReadMemory;
        image = reader.read();
    }
    if (image.isNull())
        return Unsupported;
    image = image.convertToFormat(QImage::Format_RGB888);
    return image.isNull() ? ReadMemory : Ok;
}

uchar luminance(const uchar *p) {
    return uchar((299 * p[0] + 587 * p[1] + 114 * p[2] + 500) / 1000);
}
QImage grayscale(const QImage &image) {
    QImage out(image.size(), QImage::Format_Grayscale8);
    if (out.isNull())
        return {};
    out.setDotsPerMeterX(image.dotsPerMeterX());
    out.setDotsPerMeterY(image.dotsPerMeterY());
    for (int y = 0; y < out.height(); ++y) {
        auto src = image.constScanLine(y);
        auto dst = out.scanLine(y);
        for (int x = 0; x < out.width(); ++x)
            dst[x] = luminance(src + 3 * x);
    }
    return out;
}
QImage soften(const QImage &image, int amount) {
    auto out = image.copy();
    if (out.isNull())
        return {};
    for (int y = 0; y < image.height(); ++y) {
        auto above = image.constScanLine(qMax(y - 1, 0)), current = image.constScanLine(y);
        auto below = image.constScanLine(qMin(y + 1, image.height() - 1));
        auto dst = out.scanLine(y);
        for (int i = 0; i < image.width() * 3; ++i) {
            int left = i < 3 ? i : i - 3, right = i >= image.width() * 3 - 3 ? i : i + 3;
            int neighbors = above[left] + above[i] + above[right] + current[left] + current[right] +
                            below[left] + below[i] + below[right];
            dst[i] = uchar((current[i] * (1024 - 8 * amount) + neighbors * amount + 512) / 1024);
        }
    }
    return out;
}
bool write(QIODevice &device, const QByteArray &data) {
    return device.write(data) == data.size();
}

bool writePnm(QIODevice &device, const QImage &image, int variant) {
    bool color = variant == 3 || variant == 6, mono = variant == 1;
    int w = image.width(), h = image.height();
    if (!write(device, "P" + QByteArray::number(variant) + "\n" + QByteArray::number(w) + " " +
                           QByteArray::number(h) + (mono ? "\n" : "\n255\n")))
        return false;
    for (int y = 0; y < h; ++y) {
        auto src = image.constScanLine(y);
        if (variant == 6) {
            if (device.write(reinterpret_cast<const char *>(src), 3 * w) != 3 * w)
                return false;
        } else if (variant == 5) {
            QByteArray line(w, '\0');
            for (int x = 0; x < w; ++x)
                line[x] = char(luminance(src + 3 * x));
            if (!write(device, line))
                return false;
        } else {
            QByteArray line;
            for (int i = 0; i < (color ? 3 * w : w); ++i) {
                int sample = color ? src[i] : luminance(src + 3 * i);
                auto token = QByteArray::number(mono ? int(sample < 128) : sample);
                if (line.size() + token.size() + 1 > 70) {
                    if (!write(device, line + '\n'))
                        return false;
                    line.clear();
                }
                if (!line.isEmpty())
                    line += ' ';
                line += token;
            }
            if (!write(device, line + '\n'))
                return false;
        }
    }
    return true;
}

bool writePcx(QIODevice &device, const QImage &image) {
    int w = image.width(), h = image.height(), stride = (w + 1) & ~1;
    QByteArray header(128, '\0');
    header[0] = 10;
    header[1] = 5;
    header[2] = 1;
    header[3] = 8;
    qToLittleEndian<quint16>(w - 1, header.data() + 8);
    qToLittleEndian<quint16>(h - 1, header.data() + 10);
    qToLittleEndian<quint16>(qBound(1, qRound(image.dotsPerMeterX() * .0254), 65535), header.data() + 12);
    qToLittleEndian<quint16>(qBound(1, qRound(image.dotsPerMeterY() * .0254), 65535), header.data() + 14);
    header[65] = 3;
    qToLittleEndian<quint16>(stride, header.data() + 66);
    qToLittleEndian<quint16>(1, header.data() + 68);
    if (!write(device, header))
        return false;
    QByteArray line;
    line.reserve(stride * 6);
    for (int y = 0; y < h; ++y) {
        line.clear();
        auto data = image.constScanLine(y);
        for (int channel = 0; channel < 3; ++channel) {
            auto value = [&](int x) {
                return x < w ? data[3 * x + channel] : uchar(0);
            };
            for (int x = 0; x < stride;) {
                auto sample = value(x++);
                int count = 1;
                while (x < stride && count < 63 && value(x) == sample) {
                    ++x;
                    ++count;
                }
                if (count > 1 || sample >= 192)
                    line += char(192 | count);
                line += char(sample);
            }
        }
        if (!write(device, line))
            return false;
    }
    return true;
}

bool writePic(QIODevice &device, const QImage &image) {
    QByteArray header(108, '\0');
    set32(header, 0, 0x5380f634);
    set32(header, 4, 0x40600000);  // version 3.5
    set32(header, 88, 0x50494354); // PICT
    set16(header, 92, image.width());
    set16(header, 94, image.height());
    set32(header, 96, 0x3f800000); // square pixels
    set16(header, 100, 3);
    header[105] = 8;
    header[107] = char(0xe0); // one uncompressed RGB packet
    if (!write(device, header))
        return false;
    int size = 3 * image.width();
    for (int y = 0; y < image.height(); ++y)
        if (device.write(reinterpret_cast<const char *>(image.constScanLine(y)), size) != size)
            return false;
    return true;
}

bool writeSgi(QIODevice &device, const QImage &image) {
    QByteArray header(512, '\0');
    set16(header, 0, 474);
    header[3] = 1;
    set16(header, 4, 3);
    set16(header, 6, image.width());
    set16(header, 8, image.height());
    set16(header, 10, 3);
    set32(header, 16, 255);
    if (!write(device, header))
        return false;
    QByteArray line(image.width(), '\0');
    for (int channel = 0; channel < 3; ++channel)
        for (int y = image.height() - 1; y >= 0; --y) {
            auto src = image.constScanLine(y);
            for (int x = 0; x < image.width(); ++x)
                line[x] = char(src[3 * x + channel]);
            if (!write(device, line))
                return false;
        }
    return true;
}

Status convert(Object *source, Object *destination, Options options) {
    bool encoding = false;
    try {
        QImage image;
        auto result = readImage(str(source), image);
        if (result != Ok)
            return result;
        encoding = true;
        if ((options.format == Format::Pcx || options.format == Format::Sgi ||
             options.format == Format::Pic) &&
            (image.height() > 65535 || image.width() > (options.format == Format::Pcx ? 65534 : 65535)))
            return Invalid;
        if (options.smooth)
            image = soften(image, options.smooth);
        if (options.gray)
            image = grayscale(image);
        if (image.isNull())
            return WriteMemory;
        QSaveFile output(str(destination));
        if (!output.open(QIODevice::WriteOnly))
            return WriteError;
        bool ok = false;
        switch (options.format) {
            case Format::Pnm:
                ok = writePnm(output, image, options.pnm);
                break;
            case Format::Pcx:
                ok = writePcx(output, image);
                break;
            case Format::Pic:
                ok = writePic(output, image);
                break;
            case Format::Sgi:
                ok = writeSgi(output, image);
                break;
            default: {
                const char *format = options.format == Format::Bmp   ? "bmp"
                                     : options.format == Format::Png ? "png"
                                     : options.format == Format::Tif ? "tiff"
                                                                     : "jpeg";
                QImageWriter writer(&output, format);
                if (options.format == Format::Jpg) {
                    writer.setQuality(options.quality);
                    writer.setOptimizedWrite(options.optimize);
                }
                ok = writer.write(image);
                break;
            }
        }
        return ok && output.commit() ? Ok : WriteError;
    } catch (const std::bad_alloc &) {
        return encoding ? WriteMemory : ReadMemory;
    }
}
} // namespace

extern "C" i32 e_image_convert(Object *source, Object *target, Object *format, i32 gray, i32 quality,
                               i32 optimize, i32 smooth) {
    // ePlatform can be called directly. In particular RGB encoders must never
    // receive a one-byte-per-pixel scanline via an invalid gray flag.
    if (bytes(format).size() > 4)
        return Invalid;
    const auto name = str(format);
    if (name == "JPEG") {
        if (quality < 1 || quality > 100 || smooth < 0 || smooth > 100)
            return Invalid;
        return convert(source, target, {Format::Jpg, 0, bool(gray), quality, bool(optimize), smooth});
    }
    if (quality || optimize || smooth)
        return Invalid;
    if (name == "TIFF")
        return convert(source, target, {Format::Tif, 0, bool(gray)});
    if (gray)
        return Invalid;
    if (name == "BMP")
        return convert(source, target, {Format::Bmp});
    if (name == "PNG")
        return convert(source, target, {Format::Png});
    if (name == "PCX")
        return convert(source, target, {Format::Pcx});
    if (name == "PIC")
        return convert(source, target, {Format::Pic});
    if (name == "SGI")
        return convert(source, target, {Format::Sgi});
    if (name == "P1" || name == "P2" || name == "P3" || name == "P5" || name == "P6")
        return convert(source, target, {Format::Pnm, name.at(1).digitValue()});
    return Invalid;
}
