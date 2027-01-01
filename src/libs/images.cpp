#include "images.hpp"
#include "drawing.hpp"
#include "../rt.hpp"
#include <QtEndian>
#ifdef Q_OS_WIN
#include <QScopeGuard>
#include <qt_windows.h>
#include <commctrl.h>
#endif

namespace e::rt {
namespace {
constexpr int maxItems = 16384, maxPixels = 32000000;
quint16 u16(const QByteArray &b, int pos) {
    return qFromLittleEndian<quint16>(b.constData() + pos);
}
quint32 u32(const QByteArray &b, int pos) {
    return qFromLittleEndian<quint32>(b.constData() + pos);
}
bool fits(const QByteArray &b, qint64 pos, qint64 size) {
    return pos >= 0 && size >= 0 && pos <= b.size() && size <= b.size() - pos;
}
void set16(QByteArray &b, int pos, quint16 value) {
    qToLittleEndian(value, b.data() + pos);
}
void set32(QByteArray &b, int pos, quint32 value) {
    qToLittleEndian(value, b.data() + pos);
}

QImage raster(const QByteArray &data) {
    QByteArray format;
    if (data.startsWith("BM"))
        format = "BMP";
    else if (data.startsWith("\x89PNG\r\n\x1a\n"))
        format = "PNG";
    else if (data.startsWith("\xff\xd8\xff"))
        format = "JPEG";
    else if (data.startsWith("GIF87a") || data.startsWith("GIF89a"))
        format = "GIF";
    else if (data.startsWith("RIFF") && data.mid(8, 4) == "WEBP")
        format = "WEBP";
    else
        return {};
    QBuffer input;
    input.setData(data);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input, format);
    reader.setAutoDetectImageFormat(false);
    auto size = reader.size();
    if (size.isEmpty() || size.width() > 32768 || size.height() > 65536 ||
        qint64(size.width()) * size.height() > maxPixels)
        return {};
    return reader.read().convertToFormat(QImage::Format_ARGB32);
}

// .ico and PE resources share the same PNG/DIB payload. For uncompressed
// DIBs the stored height contains both the color image and its AND mask.
QImage iconPixels(const QByteArray &raw) {
    if (raw.startsWith("\x89PNG\r\n\x1a\n"))
        return raster(raw);
    if (raw.size() < 40)
        return {};
    auto header = u32(raw, 0);
    int width = int(u32(raw, 4)), full = int(u32(raw, 8)), bits = u16(raw, 14);
    if (header < 40 || header > quint32(raw.size()) || width <= 0 || width > 4096 || full <= 0 ||
        full > 8192 || full % 2 || u16(raw, 12) != 1 || u32(raw, 16) != 0 ||
        (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32))
        return {};
    auto palette = u32(raw, 32);
    if (palette > 256)
        return {};
    if (!palette && bits <= 8)
        palette = 1u << bits;
    int offset = int(header) + int(palette) * 4;
    int height = full / 2, rowSize = ((width * bits + 31) / 32) * 4, maskStride = ((width + 31) / 32) * 4;
    if (!fits(raw, offset, qint64(rowSize) * height))
        return {};
    int mask = offset + rowSize * height;
    QByteArray bmp(14, 0);
    bmp[0] = 'B';
    bmp[1] = 'M';
    set32(bmp, 2, 14 + mask);
    set32(bmp, 10, 14 + offset);
    bmp += raw.left(mask);
    set32(bmp, 22, height);
    set32(bmp, 34, rowSize * height);
    auto image = raster(bmp);
    if (image.size() != QSize(width, height))
        return {};
    bool alpha = false;
    if (bits == 32) {
        for (int i = offset + 3; i < mask; i += 4)
            if (raw.at(i)) {
                alpha = true;
                break;
            }
    }
    bool hasMask = fits(raw, mask, qint64(maskStride) * height);
    for (int y = 0; y < height; ++y) {
        auto dest = reinterpret_cast<QRgb *>(image.scanLine(height - 1 - y));
        for (int x = 0; x < width; ++x) {
            if (alpha)
                dest[x] = (dest[x] & 0xffffffu) |
                          (quint32(uchar(raw.at(offset + y * rowSize + x * 4 + 3))) << 24);
            else if (hasMask && (uchar(raw.at(mask + y * maskStride + x / 8)) & (0x80 >> (x % 8))))
                dest[x] = 0;
            else
                dest[x] |= 0xff000000u;
        }
    }
    return image;
}

struct Block {
    int pos = 0, size = 0;
    explicit operator bool() const { return size > 0; }
};
// Only walk the three-level icon resource tree. No platform executable
// loader is involved; offsets are checked against the input file and the
// declared resource directory, even when the PE header is malformed.
class IconSource {
    const QByteArray &file;
    struct Section {
        quint32 address, offset, length;
    };
    QVector<Section> sections;
    QVector<Block> groups;
    QHash<int, Block> pictures;
    Block resources;
    bool standalone = false;
    Block locate(quint32 address, quint32 length) const {
        for (auto s : sections) {
            if (address < s.address)
                continue;
            quint32 start = address - s.address;
            if (start > s.length || length > s.length - start)
                continue;
            auto index = qint64(s.offset) + start;
            if (fits(file, index, length))
                return {int(index), int(length)};
        }
        return {};
    }
    int relative(quint32 offset, int size) const {
        if (size < 0 || size > resources.size || offset > quint32(resources.size - size))
            return -1;
        return resources.pos + int(offset);
    }
    struct Entry {
        quint32 id, offset;
    };
    QVector<Entry> directory(quint32 offset) const {
        QVector<Entry> table;
        int at = relative(offset & 0x7fffffff, 16);
        if (at < 0)
            return table;
        int n = u16(file, at + 12) + u16(file, at + 14);
        if (n > maxItems || relative((offset & 0x7fffffff) + 16, n * 8) < 0)
            return table;
        for (int i = 0; i < n; ++i) {
            int item = at + 16 + 8 * i;
            table.append(Entry{u32(file, item), u32(file, item + 4)});
        }
        return table;
    }
    void readResources() {
        if (!fits(file, 0, 64) || !file.startsWith("MZ"))
            return;
        auto start = u32(file, 60);
        if (!fits(file, start, 24) || u32(file, int(start)) != 0x4550)
            return;
        int nt = int(start), n = u16(file, nt + 6), size = u16(file, nt + 20), opt = nt + 24;
        if (!n || n > 96 || size < 2 || !fits(file, opt, size + 40 * n))
            return;
        int machine = u16(file, opt);
        int data = machine == 0x10b ? 96 : machine == 0x20b ? 112 : 0;
        if (!data || size < data + 24 || u32(file, opt + data - 4) < 3)
            return;
        for (int i = 0; i < n; ++i) {
            int p = opt + size + 40 * i;
            sections.append(Section{u32(file, p + 12), u32(file, p + 20), u32(file, p + 16)});
        }
        resources = locate(u32(file, opt + data + 16), u32(file, opt + data + 20));
        if (!resources)
            return;
        int budget = 65536;
        for (auto type : directory(0)) {
            if ((type.id != 14 && type.id != 3) || !(type.offset & 0x80000000u))
                continue;
            for (auto name : directory(type.offset)) {
                if (--budget < 0 || groups.size() >= maxItems || pictures.size() >= maxItems)
                    return;
                if (!(name.offset & 0x80000000u))
                    continue;
                auto languages = directory(name.offset);
                budget -= languages.size();
                if (budget < 0)
                    return;
                for (auto language : languages) {
                    int pos = relative(language.offset, 16);
                    if (pos < 0)
                        continue;
                    auto blob = locate(u32(file, pos), u32(file, pos + 4));
                    if (!blob)
                        continue;
                    if (type.id == 14 && blob.size >= 6)
                        groups.append(blob);
                    if (type.id == 3 && name.id <= 65535)
                        pictures.insert(int(name.id), blob);
                    break;
                }
            }
        }
    }

public:
    explicit IconSource(const QByteArray &raw) : file(raw) {
        if (file.size() >= 6 && !u16(file, 0) && (u16(file, 2) == 1 || u16(file, 2) == 2)) {
            int n = u16(file, 4);
            if (!n || n > 1024 || !fits(file, 6, 16 * n))
                return;
            standalone = true;
            groups.append(Block{0, file.size()});
        } else
            readResources();
    }
    int count() const { return groups.size(); }
    QImage read(int index, int preferred) const {
        if (index < 0 || index >= groups.size())
            return {};
        auto group = groups[index];
        int p = group.pos, n = u16(file, p + 4), stride = standalone ? 16 : 14;
        if (u16(file, p) != 0 || !n || n > 1024 || group.size < 6 + n * stride)
            return {};
        int best = INT_MAX;
        Block choice;
        for (int i = 0; i < n; ++i) {
            int at = p + 6 + i * stride;
            int width = uchar(file[at]), height = uchar(file[at + 1]);
            if (!width)
                width = 256;
            if (!height)
                height = 256;
            Block ref;
            if (standalone) {
                quint32 size = u32(file, at + 8), offset = u32(file, at + 12);
                if (!size || !fits(file, offset, size))
                    continue;
                ref = {int(offset), int(size)};
            } else
                ref = pictures.value(u16(file, at + 12));
            if (!ref || ref.size > 64 * 1024 * 1024)
                continue;
            int score = (qAbs(width - preferred) + qAbs(height - preferred)) * 64;
            if (!standalone || u16(file, 2) == 1)
                score -= qMin<int>(32, u16(file, at + 6));
            if (score < best) {
                best = score;
                choice = ref;
            }
        }
        return choice ? iconPixels(file.mid(choice.pos, choice.size)) : QImage{};
    }
};
QByteArray iconFile(const QString &name) {
    auto normalized = QDir::fromNativeSeparators(name);
    if (normalized.isEmpty() || normalized.startsWith("//") || normalized.startsWith("\\\\"))
        return {};
    QFile file(name);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024 * 1024)
        return {};
    return file.read(256 * 1024 * 1024);
}

// ImageList_Write stores two DIBs back to back. bfSize may describe just
// the headers, even when the entire bitmap is present.
QImage groupBitmap(const QByteArray &data, int &pos) {
    if (data.size() - pos < 54 || data.mid(pos, 2) != "BM" || u32(data, pos + 14) != 40)
        return {};
    quint32 width = u32(data, pos + 18), height = u32(data, pos + 22), offset = u32(data, pos + 10);
    int depth = u16(data, pos + 28);
    if (!width || width > 32768 || !height || height > 65536 || qint64(width) * height > maxPixels ||
        !depth || depth > 32 || u32(data, pos + 30) != 0 || offset < 54)
        return {};
    auto length = offset + 4LL * ((width * depth + 31) / 32) * height;
    if (length > data.size() - pos)
        return {};
    auto bytes = data.mid(pos, int(length));
    set32(bytes, 2, quint32(length));
    pos += int(length);
    return raster(bytes);
}
struct Group {
    int width = 0, height = 0;
    QVector<QImage> items;
    int growth = 4;
    quint32 background = 0xffffffffu;
    bool valid(int count) const {
        if (width < 1 || height < 1 || width > 8192 || height > 8192 || count < 0 || count > maxItems)
            return false;
        auto rows = (count + 4) / 4;
        return qint64(width) * 4 * height * rows <= maxPixels && height * rows <= 65536;
    }
    bool parse(const QByteArray &raw) {
        int start = raw.startsWith("MITL") ? 8 : 0;
        if (raw.size() < start + 28 || raw.mid(start, 2) != "IL")
            return false;
        int count = u16(raw, start + 4);
        width = u16(raw, start + 10);
        height = u16(raw, start + 12);
        background = u32(raw, start + 14);
        growth = qBound(4, int(u16(raw, start + 8)) + 8, 256);
        if (!valid(count))
            return false;
        int pos = start + 28;
        if (!count && raw.size() == pos)
            return true;
        auto pixels = groupBitmap(raw, pos);
        if (pixels.isNull() || (pixels.width() / width) * (pixels.height() / height) < count)
            return false;
        if (u16(raw, start + 18) & 1) {
            auto mask = groupBitmap(raw, pos);
            if (mask.size() != pixels.size())
                return false;
            for (int y = 0; y < pixels.height(); ++y) {
                auto row = reinterpret_cast<QRgb *>(pixels.scanLine(y));
                auto bits = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
                for (int x = 0; x < pixels.width(); ++x)
                    if (qGray(bits[x]) > 127)
                        row[x] = 0;
            }
        }
        int columns = pixels.width() / width;
        items.reserve(count);
        for (int i = 0; i < count; ++i)
            items.append(pixels.copy(i % columns * width, i / columns * height, width, height));
        return true;
    }
    bool append(QImage image, int key, bool keyColor) {
        if (image.isNull())
            return false;
        // ImageList_AddMasked takes a horizontal strip. Extra pixels below
        // the first row do not form additional icons.
        int columns = image.width() % width == 0 ? qMax(1, image.width() / width) : 1;
        if (columns > maxItems - items.size() || !valid(items.size() + columns))
            return false;
        if (keyColor) {
            auto transparent = key == defaultColor ? image.pixel(0, 0) : rgbOf(key).rgb();
            for (int y = 0; y < image.height(); ++y) {
                auto data = reinterpret_cast<QRgb *>(image.scanLine(y));
                for (int x = 0; x < image.width(); ++x)
                    if (((data[x] ^ transparent) & 0xffffffu) == 0)
                        data[x] = 0;
            }
        }
        if (image.width() != width * columns || image.height() < height)
            image = image.scaled(width * columns, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (image.isNull())
            return false;
        for (int x = 0; x < columns; ++x)
            items.append(image.copy(x * width, 0, width, height));
        return true;
    }
    QByteArray encode() const {
        if (!valid(items.size()))
            return {};
        // Comctl32 6.2 writes one vertical strip followed by per-image
        // flags. The older 1.1 stream uses a four-column bitmap instead.
        int capacity = (items.size() / 4 + 1) * 4;
        bool modern = height * capacity <= 65536;
        int columns = modern ? 1 : 4, rows = capacity / columns;
        int cx = columns * width, cy = rows * height, maskStride = ((cx + 31) / 32) * 4;
        QByteArray out(36, 0);
        out.replace(0, 4, "MITL");
        set32(out, 4, quint32(defaultColor));
        out.replace(8, 2, "IL");
        set16(out, 10, modern ? 0x620 : 0x101);
        set16(out, 12, items.size());
        set16(out, 14, capacity);
        set16(out, 16, growth);
        set16(out, 18, width);
        set16(out, 20, height);
        set32(out, 22, background);
        set16(out, 26, 0x21);
        for (int i = 28; i < 36; ++i)
            out[i] = char(255);
        auto dib = [&](int bits, int stride) {
            int offset = bits == 1 ? 62 : 54;
            QByteArray b(offset + stride * cy, 0);
            b[0] = 'B';
            b[1] = 'M';
            set32(b, 2, offset);
            set32(b, 10, offset);
            set32(b, 14, 40);
            set32(b, 18, cx);
            set32(b, 22, cy);
            set16(b, 26, 1);
            set16(b, 28, bits);
            set32(b, 34, stride * cy);
            if (bits == 1)
                set32(b, 58, 0xffffff);
            return b;
        };
        auto pixels = dib(32, cx * 4), mask = dib(1, maskStride);
        for (int i = 0; i < items.size(); ++i) {
            int x0 = i % columns * width, y0 = i / columns * height;
            auto image = items[i].convertToFormat(QImage::Format_ARGB32);
            if (image.size() != QSize(width, height))
                return {};
            for (int y = 0; y < height; ++y) {
                auto src = reinterpret_cast<const QRgb *>(image.constScanLine(y));
                int row = cy - 1 - y0 - y;
                auto dest = pixels.data() + 54 + 4 * (row * cx + x0);
                auto bits = reinterpret_cast<uchar *>(mask.data() + 62 + maskStride * row);
                for (int x = 0; x < width; ++x) {
                    if (qAlpha(src[x]) < 128)
                        bits[(x + x0) / 8] |= uchar(0x80 >> ((x + x0) % 8));
                    else
                        qToLittleEndian<quint32>(src[x] & 0xffffffu, dest + x * 4);
                }
            }
        }
        out.reserve(out.size() + pixels.size() + mask.size());
        out += pixels;
        out += mask;
        if (modern) {
            QByteArray extra(20 + 8 * items.size(), 0);
            set32(extra, 0, 1);
            set32(extra, 4, 8);
            set32(extra, 8, items.size());
            set32(extra, 12, capacity);
            set32(extra, 16, extra.size());
            out += extra;
        }
        return out;
    }
    bool store(Object **slot) const {
        auto output = encode();
        if (output.isEmpty() || !slot)
            return false;
        auto next = new Text(std::move(output));
        release(*slot);
        *slot = next;
        return true;
    }
};
#ifdef Q_OS_WIN
// Keep native handles at the edge. Only the shared Group codec reads or
// writes IL/MITL data, including the older four-column bitmap layout.
HBITMAP surface(int w, int h, void **bits) {
    BITMAPINFO info{};
    auto &header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = w;
    header.biHeight = -h;
    header.biPlanes = 1;
    header.biBitCount = 32;
    return CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, bits, nullptr, 0);
}
QByteArray saveNative(HIMAGELIST list) {
    Group group;
    if (!list || !ImageList_GetIconSize(list, &group.width, &group.height))
        return {};
    int count = ImageList_GetImageCount(list);
    if (!group.valid(count))
        return {};
    group.background = ImageList_GetBkColor(list);
    if (!count)
        return group.encode();
    const int w = group.width, h = group.height;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return {};
    auto freeDC = qScopeGuard([&] { DeleteDC(dc); });
    void *bits = nullptr;
    HBITMAP bmp = surface(2 * w, h, &bits);
    if (!bmp)
        return {};
    auto freeBitmap = qScopeGuard([&] { DeleteObject(bmp); });
    HGDIOBJ old = SelectObject(dc, bmp);
    if (!old || old == HGDI_ERROR)
        return {};
    auto deselect = qScopeGuard([&] { SelectObject(dc, old); });
    // Ask comctl32 to composite on black and white. This works with both
    // masked and unmasked lists, without reading their private backing store.
    auto pixels = static_cast<QRgb *>(bits);
    for (int i = 0; i < count; ++i) {
        for (int y = 0; y < h; ++y) {
            auto row = pixels + 2 * y * w;
            std::fill_n(row, w, 0u);
            std::fill_n(row + w, w, 0xffffffu);
        }
        if (!ImageList_Draw(list, i, dc, 0, 0, ILD_TRANSPARENT) ||
            !ImageList_Draw(list, i, dc, w, 0, ILD_TRANSPARENT) || !GdiFlush())
            return {};
        QImage image(w, h, QImage::Format_ARGB32);
        if (image.isNull())
            return {};
        for (int y = 0; y < h; ++y) {
            auto row = pixels + 2 * y * w;
            auto dest = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < w; ++x) {
                int alpha = qBound(0, 255 + qGray(row[x]) - qGray(row[x + w]), 255);
                dest[x] = qUnpremultiply((row[x] & 0xffffffu) | (quint32(alpha) << 24));
            }
        }
        group.items.append(std::move(image));
    }
    return group.encode();
}
HIMAGELIST loadNative(const QByteArray &raw) {
    Group group;
    if (!group.parse(raw))
        return nullptr;
    const int w = group.width, h = group.height;
    HIMAGELIST list = ImageList_Create(w, h, ILC_COLOR32 | ILC_MASK, group.items.size(), 4);
    if (!list)
        return nullptr;
    auto cleanup = qScopeGuard([&] { ImageList_Destroy(list); });
    ImageList_SetBkColor(list, group.background);
    if (!group.items.isEmpty()) {
        void *bits = nullptr;
        HBITMAP bmp = surface(w, h, &bits);
        if (!bmp)
            return nullptr;
        auto freeBitmap = qScopeGuard([&] { DeleteObject(bmp); });
        // CreateBitmap requires WORD-aligned, monochrome scan lines.
        int stride = ((w + 15) / 16) * 2;
        for (int i = 0; i < group.items.size(); ++i) {
            const auto &image = group.items.at(i);
            if (image.size() != QSize(w, h))
                return nullptr;
            QByteArray mask(stride * h, 0);
            for (int y = 0; y < h; ++y) {
                auto row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
                auto pixels = static_cast<QRgb *>(bits) + y * w;
                auto line = reinterpret_cast<uchar *>(mask.data() + y * stride);
                for (int x = 0; x < w; ++x) {
                    pixels[x] = qPremultiply(row[x]);
                    if (!qAlpha(row[x]))
                        line[x / 8] |= uchar(0x80 >> (x % 8));
                }
            }
            HBITMAP mono = CreateBitmap(w, h, 1, 1, mask.constData());
            if (!mono)
                return nullptr;
            auto freeMask = qScopeGuard([&] { DeleteObject(mono); });
            if (ImageList_Add(list, bmp, mono) != i || !GdiFlush())
                return nullptr;
        }
    }
    cleanup.dismiss();
    return list;
}
#endif
} // namespace
QImage controlImage(const QByteArray &raw, int preferred) {
    auto image = raster(raw);
    if (image.isNull() && raw.startsWith(QByteArray(2, 0)))
        image = IconSource(raw).read(0, qBound(1, preferred, 8192));
    return image;
}
QVector<QImage> imageGroup(const QByteArray &raw) {
    Group group;
    if (!group.parse(raw))
        return {};
    return group.items;
}
QVector<QPixmap> imageList(const QByteArray &raw) {
    auto images = imageGroup(raw);
    QVector<QPixmap> result;
    result.reserve(images.size());
    for (auto &image : images)
        result.append(QPixmap::fromImage(std::move(image)));
    return result;
}
extern "C" {
Object *e_image_group_save_native(i64 handle) {
#ifdef Q_OS_WIN
    return new Text(saveNative(reinterpret_cast<HIMAGELIST>(quintptr(handle))));
#else
    Q_UNUSED(handle)
    return new Text({});
#endif
}
i64 e_image_group_load_native(Object *data) {
#ifdef Q_OS_WIN
    return i64(quintptr(loadNative(bytes(data))));
#else
    Q_UNUSED(data)
    return 0;
#endif
}
Object *e_image_group_create(i32 width, i32 height) {
    return new Text(Group{width, height, {}}.encode());
}
i32 e_image_group_add(Object **slot, Object *data, i32 key) {
    Group group;
    if (!slot || !group.parse(bytes(*slot)))
        return -1;
    auto image = controlImage(bytes(data), group.width);
    int index = group.items.size();
    return group.append(image, key, true) && group.store(slot) ? index : -1;
}
Object *e_image_group_merge(Object *first, Object *second) {
    Group a, b;
    if (!a.parse(bytes(first)) || !b.parse(bytes(second)) || !a.valid(a.items.size() + b.items.size()))
        return new Text({});
    // Merging retains one cell per source icon, even for differently sized
    // groups. Splitting into strips only applies to 加入图片.
    for (const auto &image : qAsConst(b.items))
        a.items.append(image.scaled(a.width, a.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    return new Text(a.encode());
}
i32 e_image_group_extract(Object **slot, Object *path, i32 index, i32 smallIcon) {
    Group group;
    if (!slot || !group.parse(bytes(*slot)))
        return -1;
    auto file = iconFile(str(path));
    auto icon = IconSource(file).read(index, smallIcon ? 16 : 32);
    if (icon.isNull() || !group.valid(group.items.size() + 1))
        return -1;
    int result = group.items.size();
    group.items.append(
        icon.scaled(group.width, group.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    return group.store(slot) ? result : -1;
}
i32 e_icon_count(Object *path) {
    auto file = iconFile(str(path));
    return IconSource(file).count();
}
i32 e_image_group_remove(Object **slot, i32 index, i32 count) {
    Group group;
    if (!slot || !group.parse(bytes(*slot)) || index < 0 || index >= group.items.size() || count <= 0)
        return 0;
    group.items.remove(index, qMin(count, group.items.size() - index));
    return group.store(slot);
}
i32 e_image_group_count(Object *slot) {
    return imageGroup(bytes(slot)).size();
}
Object *e_image_group_get(Object *slot, i32 index, i32 fill) {
    auto group = imageGroup(bytes(slot));
    if (index < 0 || index >= group.size())
        return new Text({});
    auto image = group[index];
    auto bg = rgbOf(fill).rgb();
    for (int y = 0; y < image.height(); ++y) {
        auto row = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if (!qAlpha(row[x]))
                row[x] = bg;
    }
    return new Text(bitmap(image, 24));
}
}
} // namespace e::rt
