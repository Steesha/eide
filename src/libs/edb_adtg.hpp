#pragma once

// Included next to the eDB Grid definition. MS-ADTG 2.2.3.14 defines the
// TableGram, row maps and DBTYPE layout. The persistence provider uses a
// flat little-endian TableGram even when no database is connected.
namespace adtg {
constexpr int maxFile = 64 * 1024 * 1024, maxColumns = 4096, maxRows = 1000000, maxCells = 2000000;
constexpr quint32 fixed = 16, nullable = 32 | 64, longData = 128;
struct Invalid {};
inline void check(bool ok) {
    if (!ok)
        throw Invalid{};
}

struct Column {
    int type = 0, length = 0, precision = 0, scale = 0;
    quint32 flags = 0;
    bool stringOrBytes() const { return type >= 128 && type <= 130; }
    bool variable() const { return stringOrBytes() && !(flags & fixed); }
    qint64 capacity() const { return qint64(length) * (type == 130 ? 2 : 1); }
    int ado() const {
        if (!variable())
            return type;
        const bool large = flags & longData;
        return type == 128 ? 204 + large : type == 129 ? 200 + large : 202 + large;
    }
};

struct Decimal {
    QByteArray digits;
    bool negative = false;
    int scale = 0;
    // Integer conversion through decimal digits retains all 38 ADO digits.
    static Decimal parse(const QVariant &value) {
        auto s = value.type() == QVariant::Double ? QString::number(value.toDouble(), 'g', 15)
                                                  : value.toString().trimmed();
        static const QRegularExpression number(
            R"(^([+-]?)([0-9]+)(?:\.([0-9]*))?(?:[eE]([+-]?[0-9]{1,3}))?$)");
        check(s.size() <= 96);
        auto match = number.match(s);
        check(match.hasMatch());
        Decimal d;
        d.digits = (match.captured(2) + match.captured(3)).toLatin1();
        while (d.digits.size() > 1 && d.digits.startsWith('0'))
            d.digits.remove(0, 1);
        d.negative = match.captured(1) == "-" && d.digits != "0";
        d.scale = match.captured(3).size() - match.captured(4).toInt();
        check(qAbs(d.scale) <= 38);
        if (d.scale < 0) {
            d.digits.append(QByteArray(-d.scale, '0'));
            d.scale = 0;
        }
        check(d.digits.size() <= 38);
        return d;
    }
    QByteArray magnitude(int places, int bytes) const {
        int count = digits.size() + places - scale;
        check(places >= 0 && places <= 38 && count <= 38);
        for (int i = qMax(count, 0); i < digits.size(); ++i)
            check(digits.at(i) == '0');
        QByteArray out(bytes, 0);
        for (int i = 0; i < count; ++i) {
            int carry = i < digits.size() ? digits.at(i) - '0' : 0;
            for (int j = 0; j < bytes; ++j) {
                carry += uchar(out.at(j)) * 10;
                out[j] = char(carry);
                carry >>= 8;
            }
            check(!carry);
        }
        return out;
    }
    static QString text(QByteArray magnitude, int places, bool minus) {
        check(places >= 0 && places <= 38);
        QByteArray decimal(1, '0');
        for (int i = magnitude.size() - 1; i >= 0; --i) {
            int carry = uchar(magnitude.at(i));
            for (int j = decimal.size() - 1; j >= 0; --j) {
                carry += (decimal.at(j) - '0') * 256;
                decimal[j] = char('0' + carry % 10);
                carry /= 10;
            }
            if (carry)
                decimal.prepend(QByteArray::number(carry));
        }
        if (places) {
            decimal = decimal.rightJustified(places + 1, '0');
            decimal.insert(decimal.size() - places, '.');
        }
        if (minus)
            decimal.prepend('-');
        return QString::fromLatin1(decimal);
    }
};

QByteArray wide(const QString &text) {
    check(text.size() <= maxFile / 2);
    QByteArray data(text.size() * 2, 0);
    for (int i = 0; i < text.size(); ++i)
        qToLittleEndian<quint16>(text.at(i).unicode(), data.data() + i * 2);
    return data;
}

Column describe(const Grid &grid, const QVector<int> &view, int index) {
    const auto &field = grid.fields.at(index);
    int type = field.type;
    if (type == 12) {
        type = 202;
        for (auto i : view) {
            const auto &v = grid.rows.at(i).at(index);
            if (!v.isNull()) {
                type = adoType(v.type());
                break;
            }
        }
    }
    Column c;
    c.type = type;
    c.precision = field.precision;
    c.scale = field.scale;
    if (type == 14 || type == 131)
        check(c.precision >= 0 && c.precision <= 38 && c.scale >= 0 && c.scale <= 38);
    c.flags = quint32(field.attrs) & (nullable | 256 | 512 | 32768);
    c.flags |= 4;
    if (type == 204 || type == 205)
        c.type = 128;
    if (type == 200 || type == 201)
        c.type = 129;
    if (type == 202 || type == 203 || type == 8)
        c.type = 130;
    if (type == 201 || type == 203 || type == 205)
        c.flags |= longData;
    if (!c.stringOrBytes() || (type >= 128 && type <= 130))
        c.flags |= fixed;
    c.length = c.stringOrBytes() ? qMax(1, field.length) : width(c.type);
    check(c.length > 0 && (c.variable() || c.capacity() <= maxFile));
    int whole = 0;
    for (int i : view) {
        const auto &value = grid.rows.at(i).at(index);
        if (value.isNull()) {
            c.flags |= 32;
            continue;
        }
        if (c.stringOrBytes()) {
            int size = c.type == 128   ? value.toByteArray().size()
                       : c.type == 129 ? ansi(value.toString()).size()
                                       : value.toString().size();
            c.length = qMax(c.length, size);
        } else if (c.type == 131 || c.type == 14) {
            auto d = Decimal::parse(value);
            whole = qMax(whole, d.digits.size() - d.scale);
            c.scale = qMax(c.scale, d.scale);
        }
    }
    if (c.type == 131 || c.type == 14) {
        if (c.type == 131 || c.scale)
            c.precision = qMax(c.precision, qMax(1, whole + c.scale));
        check(c.precision <= 38 && c.scale >= 0 && c.scale <= (c.type == 14 ? 28 : 38));
    }
    return c;
}

struct Encoder {
    QByteArray data;
    void put8(int v) { data.append(char(v)); }
    void put16(quint16 v) {
        v = qToLittleEndian(v);
        data.append(reinterpret_cast<const char *>(&v), 2);
    }
    void put32(quint32 v) {
        v = qToLittleEndian(v);
        data.append(reinterpret_cast<const char *>(&v), 4);
    }
    void put64(quint64 v) {
        v = qToLittleEndian(v);
        data.append(reinterpret_cast<const char *>(&v), 8);
    }
    void append(const QByteArray &bytes) {
        check(bytes.size() <= maxFile - data.size());
        data.append(bytes);
    }
    void guid(const QUuid &value) {
        put32(value.data1);
        put16(value.data2);
        put16(value.data3);
        data.append(reinterpret_cast<const char *>(value.data4), 8);
    }
    int start(int token) {
        put8(token);
        put16(0);
        return data.size();
    }
    void finish(int pos) {
        int length = data.size() - pos;
        check(length <= 65535);
        qToLittleEndian<quint16>(quint16(length), data.data() + pos - 2);
    }
    void property(int id, int value) {
        put32(id);
        put16(4);
        put32(value);
    }
    void header(int columns, int rows) {
        // Version 1.7, TG! signature, flags and the default persistence handler.
        put8(1);
        put8(7);
        append("TG!");
        put32(0);
        auto pos = start(2);
        guid("{3ff292b6-b204-11cf-8d23-00aa005ffe58}");
        put32(1);
        put32(0);
        put8(0);
        finish(pos);
        pos = start(3);
        guid("{f663add2-eb02-11cf-b0e3-00aa003f000f}");
        put8(0);
        put8(0);
        put8(0);
        put16(columns);
        put16(columns);
        put16(0);
        put16(0);
        put16(0);
        put32(rows);
        // ADO client cursor property sets for an unbound static rowset.
        constexpr auto adc = "{b68e3cc1-6deb-11d0-8df6-00aa005ffe58}";
        put16(1);
        guid(adc);
        put16(7);
        property(11, 1);
        property(19, 1);
        for (int key : {13, 14, 15, 16, 18}) {
            put32(key);
            put16(0);
        }
        finish(pos);
        pos = start(16);
        put16(2);
        guid("{c8b522be-5cf3-11ce-ade5-00aa0044773d}");
        put16(4);
        for (int key : {127, 134}) {
            put32(key);
            put16(2);
            put16(65535);
        }
        property(34, 0);
        property(73, 0);
        guid(adc);
        put16(5);
        property(4, 15);
        property(5, 2);
        property(3, 15);
        property(7, 50);
        property(8, 3);
        finish(pos);
    }
    void descriptor(const QString &name, const Column &c, int ordinal) {
        check(!name.isEmpty() && name.size() <= 32750 && !name.contains(QChar::Null));
        auto pos = start(6);
        put8(0x80);
        put8(1);
        put8(0); // Friendly name and IsAutoIncrement.
        put16(ordinal);
        put16(name.size());
        append(wide(name));
        put16(c.type);
        put32(c.length);
        put32(c.precision);
        put32(c.scale);
        put32(c.flags);
        put16(0);
        put16(65535);
        finish(pos);
    }
    void putDouble(double v) {
        quint64 bits;
        check(std::isfinite(v));
        std::memcpy(&bits, &v, 8);
        put64(bits);
    }
    void variable(const Column &c, const QVariant &v) {
        auto bytes = c.type == 128   ? v.toByteArray()
                     : c.type == 129 ? ansi(v.toString())
                                     : wide(v.toString());
        check(bytes.size() <= c.capacity());
        if (c.variable()) {
            if (c.capacity() < 256)
                put8(bytes.size());
            else
                put32(bytes.size());
            append(bytes);
        } else {
            check(c.capacity() <= maxFile - data.size());
            append(bytes);
            int remaining = int(c.capacity()) - bytes.size();
            if (c.type == 130)
                append(wide(QString(remaining / 2, ' ')));
            else
                append(QByteArray(remaining, c.type == 128 ? '\0' : ' '));
        }
    }
    void field(const Column &c, const QVariant &v) {
        if (c.stringOrBytes())
            return variable(c, v);
        bool ok = true;
        switch (c.type) {
            case 2:
            case 3:
            case 10:
            case 16:
            case 17:
            case 18:
            case 19:
            case 20:
            case 21: {
                const bool uns = c.type == 17 || c.type == 18 || c.type == 19 || c.type == 21;
                quint64 n = uns ? v.toULongLong(&ok) : quint64(v.toLongLong(&ok));
                check(ok);
                switch (c.length) {
                    case 1:
                        check(uns ? n <= UINT8_MAX : quint64(qint8(n)) == n);
                        put8(int(n & 255));
                        break;
                    case 2:
                        check(uns ? n <= UINT16_MAX : quint64(qint16(n)) == n);
                        put16(quint16(n));
                        break;
                    case 4:
                        check(uns ? n <= UINT32_MAX : quint64(qint32(n)) == n);
                        put32(quint32(n));
                        break;
                    case 8:
                        put64(n);
                        break;
                    default:
                        throw Invalid{};
                }
                break;
            }
            case 4: {
                float value = v.toFloat(&ok);
                quint32 bits;
                check(ok && std::isfinite(value));
                std::memcpy(&bits, &value, 4);
                put32(bits);
                break;
            }
            case 5:
                putDouble(v.toDouble(&ok));
                check(ok);
                break;
            case 11:
                put16(v.toBool() ? 65535 : 0);
                break;
            case 6:
            case 14:
            case 131: {
                const auto d = Decimal::parse(v);
                if (c.type == 6) {
                    auto number = qFromLittleEndian<quint64>(d.magnitude(4, 8).constData());
                    check(number <= quint64(INT64_MAX) + d.negative);
                    put64(d.negative ? quint64(0) - number : number);
                } else if (c.type == 14) {
                    auto bytes = d.magnitude(c.scale, 12);
                    put16(0);
                    put8(c.scale);
                    put8(d.negative ? 128 : 0);
                    append(bytes.mid(8, 4));
                    append(bytes.left(8));
                } else {
                    put8(c.precision);
                    put8(c.scale);
                    put8(!d.negative);
                    append(d.magnitude(c.scale, 16));
                }
                break;
            }
            case 72: {
                auto id = QUuid::fromString(v.toString());
                check(!id.isNull() || id.toString() == v.toString() ||
                      id.toString(QUuid::WithoutBraces) == v.toString());
                guid(id);
                break;
            }
            case 7:
            case 133:
            case 134:
            case 135: {
                auto value = temporal(v, c.type).toDateTime();
                check(value.isValid());
                auto date = value.date();
                auto time = value.time();
                if (c.type == 7) {
                    auto days = QDate(1899, 12, 30).daysTo(date);
                    double frac = time.msecsSinceStartOfDay() / 86400000.;
                    putDouble(days + (days < 0 ? -frac : frac));
                    break;
                }
                if (c.type != 134) {
                    put16(date.year());
                    put16(date.month());
                    put16(date.day());
                }
                if (c.type != 133) {
                    put16(time.hour());
                    put16(time.minute());
                    put16(time.second());
                }
                if (c.type == 135)
                    put32(time.msec() * 1000000);
                break;
            }
            default:
                throw Invalid{};
        }
    }
    void write(const Grid &grid, const QVector<int> &view) {
        const auto count = grid.fields.size();
        check(count > 0 && count <= maxColumns && view.size() <= maxRows &&
              qint64(count) * view.size() <= maxCells);
        for (int i : view)
            check(i >= 0 && i < grid.rows.size() && grid.rows.at(i).size() == count);
        header(count, view.size());
        QVector<Column> columns;
        for (int i = 0; i < count; ++i) {
            auto c = describe(grid, view, i);
            descriptor(grid.fields.at(i).name, c, i + 1);
            columns << c;
        }
        // An unbound recordset consists of inserted rows. A missing value is
        // represented by a clear bit; an empty string or blob remains present.
        for (int i : view) {
            const auto &row = grid.rows.at(i);
            QByteArray mask((count + 7) / 8, 0);
            for (int j = 0; j < count; ++j)
                if (!row.at(j).isNull())
                    mask[j / 8] = char(uchar(mask.at(j / 8)) | (128 >> (j % 8)));
            put8(13);
            append(mask);
            append(QByteArray(mask.size(), 0));
            for (int j = 0; j < count; ++j)
                if (!row.at(j).isNull())
                    field(columns.at(j), row.at(j));
            check(data.size() < maxFile);
        }
        put8(15);
        check(data.size() <= maxFile);
    }
};
bool save(const Grid &grid, const QVector<int> &view, const QString &fileName) {
    if (!localDocumentPath(fileName))
        return false;
    Encoder encoder;
    try {
        encoder.write(grid, view);
    } catch (const Invalid &) {
        return false;
    }
    QSaveFile file(fileName);
    return file.open(QIODevice::WriteOnly) && file.write(encoder.data) == encoder.data.size() &&
           file.commit();
}

struct Reader {
    const char *p;
    int left;
    const char *take(int n) {
        check(n >= 0 && n <= left);
        const char *start = p;
        p += n;
        left -= n;
        return start;
    }
    int peek() const {
        check(left > 0);
        return uchar(*p);
    }
    int get8() { return uchar(*take(1)); }
    int get16() { return qFromLittleEndian<quint16>(take(2)); }
    quint32 get32() { return qFromLittleEndian<quint32>(take(4)); }
    quint64 get64() { return qFromLittleEndian<quint64>(take(8)); }
    QByteArray bytes(int n) { return QByteArray(take(n), n); }
    Reader section(int tag) {
        check(get8() == tag);
        int n = get16();
        return {take(n), n};
    }
    QString string(int n) {
        check(n >= 0 && n <= left / 2);
        if (!n)
            return QString("");
        QString result(n, Qt::Uninitialized);
        for (int i = 0; i < n; ++i)
            result[i] = QChar(ushort(get16()));
        return result;
    }
    QString name() { return string(get16()); }
    double floating() {
        auto bits = get64();
        double v;
        std::memcpy(&v, &bits, 8);
        check(std::isfinite(v));
        return v;
    }
    void properties() {
        if (!left)
            return;
        for (int sets = get16(); sets > 0; --sets) {
            take(16);
            for (int count = get16(); count > 0; --count) {
                get32();
                take(get16());
            }
        }
        check(!left);
    }
    void descriptor(Column &c, Field &field, int expected) {
        const int a = get8(), b = get8(), d = get8();
        check(get16() == expected);
        if (a & 128)
            field.name = name();
        if (a & 64)
            get16();
        if (a & 32)
            get16();
        if (a & 16) {
            auto base = name();
            if (field.name.isEmpty())
                field.name = base;
        }
        if (field.name.isEmpty())
            field.name = "Column" + QString::number(expected);
        check(!field.name.contains(QChar::Null));
        c.type = get16();
        const auto length = get32();
        c.length = int(qMin(length, quint32(INT_MAX)));
        c.precision = int(get32());
        c.scale = int(get32());
        c.flags = get32();
        check(!(c.flags & 8192) && !(d & 4)); // No chaptered or computed child recordsets.
        if (c.stringOrBytes())
            check(c.variable() || c.capacity() <= maxFile);
        else
            check(c.length == width(c.type) && c.length > 0);
        if (a & 2)
            name();
        if (a & 1)
            name();
        if (b & 128)
            get32();
        if (b & 64)
            get32();
        if (b & 32)
            get32();
        if (b & 16)
            take(16);
        if (b & 1)
            get16();
        for (int bit : {128, 64, 32, 16})
            if (d & bit)
                get16();
        if (d & 8)
            get32();
        check(get16() == 65535 && !left);
        field.type = c.ado();
        field.length = c.length;
        field.attrs = int(c.flags);
        if (c.type == 14 || c.type == 131) {
            field.precision = c.precision;
            field.scale = c.scale == 255 ? 0 : c.scale;
            check(field.precision >= 0 && field.precision <= 38 && field.scale >= 0 && field.scale <= 38);
        }
    }
    QVariant value(const Column &c, QTextCodec *codec) {
        if (c.stringOrBytes()) {
            qint64 n = c.capacity();
            if (c.variable())
                n = c.capacity() < 256 ? quint32(get8()) : get32();
            check(n <= left && n <= c.capacity());
            if (c.type == 130) {
                check(!(n % 2));
                return string(int(n / 2));
            }
            auto raw = bytes(int(n));
            if (c.type == 128)
                return raw;
            if (raw.isEmpty())
                return QString("");
            return codec ? codec->toUnicode(raw) : decode(raw);
        }
        switch (c.type) {
            case 2:
                return int(qint16(get16()));
            case 3:
            case 10:
                return int(qint32(get32()));
            case 4: {
                auto bits = get32();
                float value;
                std::memcpy(&value, &bits, 4);
                check(std::isfinite(value));
                return value;
            }
            case 5:
                return floating();
            case 6: {
                qint64 scaled = qint64(get64());
                auto number = scaled < 0 ? quint64(0) - quint64(scaled) : quint64(scaled);
                number = qToLittleEndian(number);
                return Decimal::text(QByteArray(reinterpret_cast<const char *>(&number), 8), 4, scaled < 0);
            }
            case 7: {
                double date = floating();
                check(date >= -657435 && date < 2958466);
                const double days = std::trunc(date);
                auto v = civil(QDate(1899, 12, 30).addDays(qint64(days)))
                             .addMSecs(qRound64(qAbs(date - days) * 86400000.));
                check(v.isValid());
                return v;
            }
            case 11:
                return get16() != 0;
            case 14: {
                get16();
                int scale = get8(), sign = get8();
                check(scale <= 28 && (sign == 0 || sign == 128));
                auto high = bytes(4);
                return Decimal::text(bytes(8) + high, scale, sign == 128);
            }
            case 16:
                return int(qint8(get8()));
            case 17:
                return get8();
            case 18:
                return get16();
            case 19:
                return get32();
            case 20:
                return qlonglong(get64());
            case 21:
                return qulonglong(get64());
            case 72: {
                QUuid guid;
                guid.data1 = get32();
                guid.data2 = ushort(get16());
                guid.data3 = ushort(get16());
                std::memcpy(guid.data4, take(8), 8);
                return guid.toString().toUpper();
            }
            case 131: {
                int precision = get8(), scale = get8(), sign = get8();
                check(precision > 0 && precision <= 38 && scale <= precision && sign <= 1);
                return Decimal::text(bytes(16), scale, !sign);
            }
            case 133:
            case 134:
            case 135: {
                QDate date(1899, 12, 30);
                QTime time(0, 0);
                if (c.type != 134) {
                    int year = get16(), month = get16(), day = get16();
                    date = QDate(year, month, day);
                }
                if (c.type != 133) {
                    int hour = get16(), minute = get16(), second = get16();
                    quint32 fraction = c.type == 135 ? get32() : 0;
                    check(fraction < 1000000000);
                    time = QTime(hour, minute, second, int(fraction / 1000000));
                }
                check(date.isValid() && time.isValid());
                return civil(date, time);
            }
            default:
                throw Invalid{};
        }
    }
    static bool bit(const QByteArray &mask, int i) { return uchar(mask.at(i / 8)) & (128 >> (i % 8)); }
    void rows(Grid &grid, const QVector<Column> &fields, quint32 expected, QTextCodec *codec) {
        int optional = 0;
        for (const auto &c : fields)
            optional += bool(c.flags & nullable);
        int count = 0, size = fields.size();
        while (peek() != 15) {
            ++count;
            check(count <= maxRows && qint64(count) * size <= maxCells);
            Row row(size);
            bool update = false;
            auto tag = get8();
            if (tag == 7) {
                auto mask = bytes((optional + 7) / 8);
                int k = 0;
                for (int i = 0; i < size; ++i) {
                    auto &c = fields.at(i);
                    if (!(c.flags & nullable) || bit(mask, k++))
                        row[i] = value(c, codec);
                }
                if (peek() == 12) {
                    get8();
                    continue;
                }
                if (peek() == 10) {
                    get8();
                    update = true;
                }
            } else {
                check(tag == 13);
                update = true;
            }
            if (update) {
                auto mask = bytes((size + 7) / 8);
                auto nulls = bytes((size + 7) / 8);
                for (int i = 0; i < size; ++i) {
                    if (bit(nulls, i))
                        row[i] = QVariant{};
                    else if (bit(mask, i))
                        row[i] = value(fields.at(i), codec);
                }
            }
            grid.rows.append(std::move(row));
        }
        check(get8() == 15 && !left);
        check(!expected || expected == quint32(count) || expected == quint32(grid.rows.size()));
    }
    void read(Grid &grid) {
        check(get8() == 1 && get8() == 7 && bytes(3) == "TG!");
        get32();
        auto handler = section(2);
        // Provider options and properties describe the original data source.
        // Never instantiate that provider or execute a command stored here.
        check(handler.left >= 16);
        auto meta = section(3);
        meta.take(16);
        meta.get8();
        check(meta.get8() <= 3 && !meta.get8());
        int visible = meta.get16(), total = meta.get16(), computed = meta.get16(), tables = meta.get16();
        meta.get16();
        auto count = meta.get32();
        check(!computed && visible == total && total > 0 && total <= maxColumns && tables <= maxColumns);
        check(count <= maxRows && qint64(count) * total <= maxCells);
        meta.properties();
        section(16).properties();
        QTextCodec *codec = nullptr;
        for (int i = 0; i < tables; ++i) {
            auto table = section(5);
            table.get16();
            table.name();
            table.name();
            auto code = table.get16();
            if (code == 65001)
                codec = QTextCodec::codecForName("UTF-8");
            else if (code && code != 936 && code != 2052)
                codec = QTextCodec::codecForName("CP" + QByteArray::number(code));
            table.get16();
            table.take(table.get16() * 2);
            check(!table.left);
        }
        QVector<Column> fields(total);
        grid.fields.resize(total);
        for (int i = 0; i < total; ++i)
            section(6).descriptor(fields[i], grid.fields[i], i + 1);
        rows(grid, fields, count, codec);
    }
};
bool load(Grid &grid, const QByteArray &bytes) {
    if (bytes.isEmpty() || bytes.size() > maxFile)
        return false;
    try {
        Grid next;
        Reader{bytes.constData(), bytes.size()}.read(next);
        grid = std::move(next);
        return true;
    } catch (const Invalid &) {
        return false;
    }
}
} // namespace adtg
