// Included privately by scene_image.cpp. DDS stores each cube face's whole
// mip chain in turn, while a volume stores all z-slices of a level together.
struct ImageSource {
    int type = 3, file = 0, format = 21;
    QVector<QVector<QImage>> levels;
    QRgb firstPaletteEntry = 0;
    const QImage &first() const { return levels.front().front(); }
    int depth() const { return type == 4 ? levels.front().size() : 1; }
    bool describe(Object *record, Object *palette = nullptr) const {
        Fields fields(record, 7), entry(palette, 4);
        if (!fields || (palette && !entry))
            return false;
        fields.put(0, first().width());
        fields.put(1, first().height());
        fields.put(2, depth());
        fields.put(3, levels.size());
        fields.put(4, format);
        fields.put(5, type);
        fields.put(6, file);
        if (entry) {
            // The SDK exposes one palette entry here, not a 256-entry array.
            entry.put(0, qRed(firstPaletteEntry));
            entry.put(1, qGreen(firstPaletteEntry));
            entry.put(2, qBlue(firstPaletteEntry));
            entry.put(3, qAlpha(firstPaletteEntry));
        }
        return true;
    }
};
int levelCount(int w, int h, int d) {
    int n = 1;
    for (int side = qMax(d, qMax(w, h)); side > 1; side /= 2)
        ++n;
    return n;
}
QRgb rgb565(quint16 a) {
    int r = a >> 11, g = (a >> 5) & 63, b = a & 31;
    return qRgb((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2));
}
QRgb mixRgb(QRgb a, QRgb b, int x, int y) {
    return qRgb((x * qRed(a) + y * qRed(b)) / (x + y), (x * qGreen(a) + y * qGreen(b)) / (x + y),
                (x * qBlue(a) + y * qBlue(b)) / (x + y));
}
void decodeBlock(const uchar *row, int version, QImage &image, int x, int y) {
    const auto *p = row + (version == 1 ? 0 : 8);
    auto c0 = qFromLittleEndian<quint16>(p), c1 = qFromLittleEndian<quint16>(p + 2);
    QRgb colors[4] = {rgb565(c0), rgb565(c1), 0, 0};
    if (version == 1 && c0 <= c1)
        colors[2] = mixRgb(colors[0], colors[1], 1, 1);
    else {
        colors[2] = mixRgb(colors[0], colors[1], 2, 1);
        colors[3] = mixRgb(colors[0], colors[1], 1, 2);
    }
    quint32 selectors = qFromLittleEndian<quint32>(p + 4);
    quint64 alphas = qFromLittleEndian<quint64>(row);
    int opacity[8] = {row[0], row[1], 0, 0, 0, 0, 0, 255};
    if (version >= 4) {
        int d = opacity[0] > opacity[1] ? 7 : 5;
        for (int i = 1; i < d; ++i)
            opacity[1 + i] = ((d - i) * opacity[0] + i * opacity[1]) / d;
        alphas >>= 16;
    }
    for (int k = 0; k < 16; ++k) {
        int u = x + k % 4, v = y + k / 4;
        if (u >= image.width() || v >= image.height())
            continue;
        QRgb color = colors[(selectors >> (k * 2)) & 3];
        if (version > 1) {
            int a = version <= 3 ? int((alphas >> (k * 4)) & 15) * 17 : opacity[(alphas >> (k * 3)) & 7];
            color = (color & 0x00ffffffu) | (quint32(a) << 24);
            if (version == 2 || version == 4)
                color = qUnpremultiply(color);
        }
        reinterpret_cast<QRgb *>(image.scanLine(v))[u] = color;
    }
}
bool decodeDDS(const QByteArray &data, ImageSource &source) {
    if (data.size() < 128 || !data.startsWith("DDS "))
        return false;
    const auto *raw = reinterpret_cast<const uchar *>(data.constData());
    auto get = [&](int offset) {
        return qFromLittleEndian<quint32>(raw + offset);
    };
    if (get(4) != 124 || get(76) != 32)
        return false;
    const bool cube = (get(112) & 0x200) != 0, volume = (get(112) & 0x200000) != 0;
    int w = int(get(16)), h = int(get(12)), d = volume ? int(get(24)) : 1;
    if (!validSize(w, h) || d <= 0 || d > 2048 ||
        (cube && (volume || w != h || (get(112) & 0xfc00) != 0xfc00)))
        return false;
    int count = get(28) ? int(get(28)) : 1;
    if (count < 1 || count > levelCount(w, h, d))
        return false;
    int version = 0, format = 0;
    if (get(80) & 4) {
        if (std::memcmp(raw + 84, "DXT", 3) != 0 || raw[87] < '1' || raw[87] > '5')
            return false;
        version = raw[87] - '0';
        format = int(get(84));
    } else {
        struct Spec {
            int format;
            quint32 r, g, b, a;
        };
        static constexpr Spec pixels[] = {{20, 0xff0000, 0xff00, 0xff, 0},
                                          {21, 0xff0000, 0xff00, 0xff, 0xff000000},
                                          {22, 0xff0000, 0xff00, 0xff, 0},
                                          {23, 0xf800, 0x7e0, 0x1f, 0},
                                          {24, 0x7c00, 0x3e0, 0x1f, 0},
                                          {25, 0x7c00, 0x3e0, 0x1f, 0x8000},
                                          {26, 0xf00, 0xf0, 0xf, 0xf000},
                                          {27, 0xe0, 0x1c, 3, 0},
                                          {28, 0, 0, 0, 0xff},
                                          {29, 0xe0, 0x1c, 3, 0xff00},
                                          {30, 0xf00, 0xf0, 0xf, 0},
                                          {32, 0xff, 0xff00, 0xff0000, 0xff000000},
                                          {33, 0xff, 0xff00, 0xff0000, 0},
                                          {50, 0xff, 0, 0, 0},
                                          {51, 0xff, 0, 0, 0xff00},
                                          {81, 0xffff, 0, 0, 0}};
        for (const auto &p : pixels)
            if (int(get(88)) == 8 * pixelSize(p.format) && get(92) == p.r && get(96) == p.g &&
                get(100) == p.b && get(104) == p.a) {
                format = p.format;
                break;
            }
        if (!format)
            return false;
    }
    source.file = 4;
    source.format = format;
    source.type = cube ? 5 : volume ? 4 : 3;
    source.levels.resize(count);
    i64 used = 0;
    int cursor = 128;
    const int pitch = (get(8) & 8) ? int(get(20)) : 0;
    for (int face = 0; face < (cube ? 6 : 1); ++face)
        for (int i = 0; i < count; ++i) {
            int width = qMax(1, w >> i), height = qMax(1, h >> i), depth = qMax(1, d >> i);
            int stride = version ? ((width + 3) / 4) * (version == 1 ? 8 : 16) : width * pixelSize(format);
            if (!version && !i && pitch > 0) {
                if (pitch < stride || pitch > maxBytes)
                    return false;
                stride = pitch;
            }
            const i64 size = i64(stride) * (version ? (height + 3) / 4 : height);
            used += i64(width) * height * depth * 4;
            if (used > maxBytes || size * depth > data.size() - cursor)
                return false;
            for (int z = 0; z < depth; ++z) {
                auto output = makeSurface(width, height, version ? 21 : format, 0, 1);
                if (!output)
                    return false;
                if (version) {
                    for (int y = 0; y < height; y += 4)
                        for (int x = 0; x < width; x += 4)
                            decodeBlock(raw + cursor + (y / 4) * stride + (x / 4) * (version == 1 ? 8 : 16),
                                        version, output->pixels, x, y);
                } else {
                    for (int y = 0; y < height; ++y)
                        if (!transferPixels(output, QRect(0, y, width, 1),
                                            const_cast<uchar *>(raw + cursor + y * stride), true))
                            return false;
                }
                source.levels[i].append(output->pixels);
                cursor += int(size);
            }
        }
    return true;
}
bool encodeDDS(QIODevice &output, const ImageSource &source) {
    int width = source.first().width(), height = source.first().height(), levels = source.levels.size();
    bool cube = source.type == 5, volume = source.type == 4;
    QByteArray header(128, 0);
    std::memcpy(header.data(), "DDS ", 4);
    auto set = [&](int offset, quint32 value) {
        qToLittleEndian<quint32>(value, header.data() + offset);
    };
    set(4, 124);
    set(8, 0x100f | (levels > 1 ? 0x20000 : 0) | (volume ? 0x800000 : 0));
    set(12, height);
    set(16, width);
    set(20, width * 4);
    set(24, volume ? source.depth() : 0);
    set(28, levels);
    set(76, 32);
    set(80, 0x41);
    set(88, 32);
    set(92, 0xff0000);
    set(96, 0xff00);
    set(100, 0xff);
    set(104, 0xff000000);
    set(108, 0x1000 | ((cube || volume || levels > 1) ? 8 : 0) | (levels > 1 ? 0x400000 : 0));
    set(112, cube ? 0xfe00 : volume ? 0x200000 : 0);
    if (output.write(header) != header.size())
        return false;
    for (int face = 0; face < (cube ? 6 : 1); ++face)
        for (const auto &level : source.levels) {
            int end = cube ? face + 1 : level.size();
            if (end > level.size())
                return false;
            for (int slice = face; slice < end; ++slice) {
                const auto &image = level.at(slice);
                if (image.format() != QImage::Format_ARGB32 || image.isNull())
                    return false;
                QByteArray row(image.width() * 4, Qt::Uninitialized);
                for (int y = 0; y < image.height(); ++y) {
                    const auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x)
                        qToLittleEndian<quint32>(pixels[x], row.data() + x * 4);
                    if (output.write(row) != row.size())
                        return false;
                }
            }
        }
    return true;
}
