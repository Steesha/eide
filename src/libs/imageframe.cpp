#include "../rt.hpp"
#include "drawing.hpp"
#include "images.hpp"
#include <new>

namespace e::rt {
namespace {
struct Frame final : NativeObject {
    QImage pixels;
    Frame *clone() const override { return new Frame(*this); }
};

QImage composite(const QImage &image, QColor color) {
    auto result = checkedImage(image.size(), QImage::Format_RGB32);
    if (!result.isNull()) {
        result.fill(color);
        QPainter painter(&result);
        painter.drawImage(0, 0, image);
    }
    return result;
}

// Qt 5 normally ships only a GIF reader. Encode one indexed frame with
// GIF89a variable-width LZW codes, packed least-significant bit first.
QByteArray gif(const QImage &image) {
    auto indexed =
        image.convertToFormat(QImage::Format_Indexed8, Qt::ThresholdAlphaDither | Qt::DiffuseDither);
    if (indexed.isNull() || !indexed.colorCount())
        return {};
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("GIF89a", 6);
    out << quint16(indexed.width()) << quint16(indexed.height()) << quint8(0xf7) << quint8(0) << quint8(0);
    int transparent = -1;
    quint8 paletteIndex[256];
    for (int i = 0; i < 256; ++i) {
        const QRgb c = i < indexed.colorCount() ? indexed.color(i) : qRgb(0, 0, 0);
        out << quint8(qRed(c)) << quint8(qGreen(c)) << quint8(qBlue(c));
        if (qAlpha(c) < 128 && transparent < 0)
            transparent = i;
        paletteIndex[i] = quint8(qAlpha(c) < 128 ? transparent : i);
    }
    if (transparent >= 0)
        out << quint8(0x21) << quint8(0xf9) << quint8(4) << quint8(1) << quint16(0) << quint8(transparent)
            << quint8(0);
    out << quint8(0x2c) << quint16(0) << quint16(0) << quint16(indexed.width()) << quint16(indexed.height())
        << quint8(0) << quint8(8);

    QByteArray block;
    block.reserve(255);
    auto flush = [&] {
        if (block.isEmpty())
            return;
        out << quint8(block.size());
        out.writeRawData(block.constData(), block.size());
        block.resize(0);
    };
    constexpr int clear = 256, end = 257;
    int next = end + 1, width = 9, remaining = 0;
    quint32 bits = 0;
    auto code = [&](int value) {
        bits |= quint32(value) << remaining;
        remaining += width;
        while (remaining >= 8) {
            block.append(char(bits & 255));
            if (block.size() == 255)
                flush();
            bits >>= 8;
            remaining -= 8;
        }
        // The decoder adds the previous pair after consuming this code.
        if (width < 12 && next == (1 << width))
            ++width;
    };
    QHash<int, int> dictionary;
    dictionary.reserve(4096);
    int prefix = -1;
    code(clear);
    for (int y = 0; y < indexed.height(); ++y) {
        const auto row = indexed.constScanLine(y);
        for (int x = 0; x < indexed.width(); ++x) {
            const int pixel = paletteIndex[row[x]];
            if (prefix < 0) {
                prefix = pixel;
                continue;
            }
            const int pair = prefix * 256 + pixel;
            const int found = dictionary.value(pair, -1);
            if (found >= 0) {
                prefix = found;
                continue;
            }
            code(prefix);
            if (next < 4096)
                dictionary.insert(pair, next++);
            else {
                code(clear);
                dictionary.clear();
                next = end + 1;
                width = 9;
            }
            prefix = pixel;
        }
    }
    code(prefix);
    code(end);
    if (remaining)
        block.append(char(bits));
    flush();
    out << quint8(0) << quint8(0x3b);
    return out.status() == QDataStream::Ok ? data : QByteArray{};
}

QByteArray encode(const QImage &src, const QByteArray &format, int quality) {
    if (src.isNull())
        return {};
    if (format == "GIF")
        return gif(src);
    if (format != "JPEG" && format != "BMP" && format != "PNG" && format != "TIFF")
        return {};
    if (format == "JPEG" && (quality < 1 || quality > 100))
        return {};
    const bool opaque = format == "BMP" || format == "JPEG";
    auto image = opaque && src.hasAlphaChannel() ? composite(src, Qt::white) : src;
    if (image.isNull())
        return {};
    if (format == "BMP")
        return bitmap(image, 24);
    QBuffer output;
    if (!output.open(QIODevice::WriteOnly))
        return {};
    QImageWriter writer(&output, format);
    if (format == "JPEG")
        writer.setQuality(quality);
    return writer.write(image) ? output.data() : QByteArray{};
}
} // namespace

extern "C" {
Object *e_frame_new() {
    return new Frame;
}
i32 e_frame_load(Frame *frame, Object *input) {
    frame->pixels = {};
    const auto data = bytes(input);
    if (data.isEmpty() || data.size() > 128 * 1024 * 1024)
        return false;
    try {
        frame->pixels = data.startsWith(QByteArray(2, 0)) ? controlImage(data) : decodeImage(data);
    } catch (const std::bad_alloc &) {
        return false;
    }
    return !frame->pixels.isNull();
}
i32 e_frame_width(Frame *frame) {
    return frame->pixels.width();
}
i32 e_frame_height(Frame *frame) {
    return frame->pixels.height();
}
Object *e_frame_region(Frame *frame, i32 x, i32 y, i32 width, i32 height, i32 w, i32 h, i32 smooth) {
    auto result = new Frame;
    const auto &source = frame->pixels;
    if (x < 0 || y < 0 || width <= 0 || height <= 0 || x > source.width() - width ||
        y > source.height() - height || w <= 0 || h <= 0 || w > 32768 || h > 32768 || i64(w) * h > 32000000)
        return result;
    try {
        auto part = source.size() == QSize(width, height) ? source : source.copy(x, y, width, height);
        if (!part.isNull())
            result->pixels = part.scaled(w, h, Qt::IgnoreAspectRatio,
                                         smooth ? Qt::SmoothTransformation : Qt::FastTransformation);
    } catch (const std::bad_alloc &) {
    }
    return result;
}
i32 e_frame_flatten(Frame *frame, i32 background) {
    if (frame->pixels.isNull())
        return false;
    if (!frame->pixels.hasAlphaChannel())
        return true;
    try {
        auto opaque = composite(frame->pixels, rgbOf(background));
        if (opaque.isNull())
            return false;
        frame->pixels = std::move(opaque);
    } catch (const std::bad_alloc &) {
        return false;
    }
    return true;
}
Object *e_frame_encode(Frame *frame, Object *format, i32 quality) {
    try {
        auto name = bytes(format);
        if (name.size() <= 4)
            return new Text(encode(frame->pixels, name.toUpper(), quality));
    } catch (const std::bad_alloc &) {
    }
    return new Text({});
}
}
} // namespace e::rt
