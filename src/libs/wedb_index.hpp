// WENX v1 uses a header block followed by fixed-size B+ tree pages. All
// page numbers are relative to the file start. A leaf stores zero-based
// record numbers; each interior entry stores its child's upper bound.
QString indexPath(QString name) {
    if (name.trimmed().isEmpty())
        fail("索引文件名称为空");
    if (QFileInfo(name).suffix().isEmpty())
        name += ".edx";
    return filePath(name);
}
void checkIndex(const Table &db, Index &index) {
    if (index.name.isEmpty() || index.columns.isEmpty() || index.columns.size() > 8 || index.mode < 1 ||
        index.mode > 3 || (index.options & ~3) != 0)
        fail("索引参数无效");
    for (const auto &item : db.indexes)
        if (item.name.compare(index.name, Qt::CaseInsensitive) == 0)
            fail("索引名称重复");
    index.width = 0;
    for (int i : index.columns) {
        const auto &col = db.columns.at(i);
        if (col.extended())
            fail("不能对备注或字节集建立索引");
        if (fieldName(col.name).size() > 16)
            fail("索引字段名超过 16 字节");
        index.width += col.width;
    }
    if (index.block < blockSize || index.block > 10 * blockSize || index.block % blockSize ||
        (index.block - 8) / (4 + index.width) < 3)
        fail("索引块尺寸过小或无效");
    if (qint64(db.count()) * (index.width + 4) > maxFile)
        fail("索引超出本地表大小限制");
}
int packedCompare(const Table &db, const QVector<int> &columns, const char *a, const char *b) {
    auto number = [](auto x, auto y) {
        if constexpr (std::is_floating_point_v<decltype(x)>)
            if (std::isnan(x) || std::isnan(y))
                return int(std::isnan(x)) - int(std::isnan(y));
        return int(x > y) - int(x < y);
    };
    auto scalar = [&](auto value) {
        using T = decltype(value);
        return number(qFromLittleEndian<T>(a), qFromLittleEndian<T>(b));
    };
    auto decimal = [](auto bits, auto value) {
        static_assert(sizeof(bits) == sizeof(value));
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    };
    for (int i : columns) {
        const auto &col = db.columns.at(i);
        int result = 0;
        switch (col.type) {
            case Bool:
            case Byte:
                result = int(uchar(*a)) - int(uchar(*b));
                break;
            case Short:
                result = scalar(qint16{});
                break;
            case Int:
                result = scalar(i32{});
                break;
            case Long:
                result = scalar(i64{});
                break;
            case Float:
                result = number(decimal(qFromLittleEndian<quint32>(a), 0.f),
                                decimal(qFromLittleEndian<quint32>(b), 0.f));
                break;
            case Date:
            case Double:
                result = number(decimal(qFromLittleEndian<quint64>(a), 0.),
                                decimal(qFromLittleEndian<quint64>(b), 0.));
                break;
            default:
                result = std::memcmp(a, b, size_t(col.width));
                break;
        }
        if (result)
            return result;
        a += col.width;
        b += col.width;
    }
    return 0;
}
// Each Mandarin initial and final has a one-byte code. A syllable
// without an initial encodes the entire reading followed by the empty code.
QByteArray phonetic(const QChar c, bool southern) {
    static const auto codes = [] {
        const QStringList parts{
            "",    "zh",  "ch",  "sh", "b",  "p",  "m",  "f",  "d",    "t",    "n",    "l",   "g",   "k",
            "h",   "j",   "q",   "x",  "r",  "z",  "c",  "s",  "y",    "w",    "ang",  "eng", "an",  "ai",
            "ao",  "ou",  "er",  "en", "ei", "a",  "o",  "e",  "uang", "iang", "iong", "ing", "ong", "uai",
            "uan", "iao", "ian", "ui", "iu", "ie", "ue", "in", "un",   "ia",   "ua",   "uo",  "i",   "u"};
        QHash<QString, char> table;
        for (int i = 0; i < parts.size(); ++i)
            table.insert(parts.at(i), char(0xb0 + i));
        return table;
    }();
    const QString letter(c);
    auto start = e::pinyin::readings(letter, 1).value(0);
    if (start.isEmpty())
        return ansi(letter);
    auto end = e::pinyin::readings(letter, 2).value(0);
    if (southern) {
        auto merge = [](QString &part) {
            if (part == "zh" || part == "ch" || part == "sh")
                part.chop(1);
            else if (part == "l")
                part = "n";
            else if (part == "en" || part == "in")
                part += "g";
            else if (part == "ie")
                part = "ue";
        };
        merge(start);
        merge(end);
        if (start == "j" || start == "q" || start == "x" || start == "y" || start == "n") {
            if (end == "u")
                end = "i";
            else if ((end == "ian" && start != "n") || (start == "y" && end == "an"))
                end = "uan";
        }
    }
    if (!codes.contains(start) || !codes.contains(end))
        return ansi(letter);
    QByteArray bytes(2, 0);
    bytes[0] = codes.value(start);
    bytes[1] = codes.value(end);
    return bytes;
}
QByteArray Index::key(const Table &db, int row) const {
    QByteArray result;
    result.reserve(width);
    for (int col : columns) {
        const auto &field = db.columns.at(col);
        if (field.type != TextField) {
            result.append(db.rows.constData() + db.offset(row) + field.at, field.width);
            continue;
        }
        auto s = db.readField(row, col).toString();
        if (options & 2)
            s.remove(' ').remove(QChar(0x3000));
        QByteArray part;
        for (QChar c : s) {
            if ((options & 1) && c >= 'a' && c <= 'z')
                c = c.toUpper();
            if (c.unicode() < 128)
                part += char(c.unicode());
            else if (mode == 1)
                part += ansi(QString(c));
            else
                part += phonetic(c, mode == 3);
        }
        result.append(part.leftJustified(field.width, '\0', true));
    }
    return result;
}
int Index::seek(const Table &db, const Arguments &args) const {
    if (args.count != columns.size())
        fail("搜寻值数目与索引字段数不一致");
    QVector<Column> fields;
    for (auto i : columns)
        fields.append(db.columns.at(i));
    Table one = Table::schema({}, fields);
    one.append();
    Index selector;
    selector.mode = mode;
    selector.options = options;
    selector.width = width;
    for (int i = 0; i < args.count; ++i) {
        one.put(1, i, args.get(i));
        selector.columns.append(i);
    }
    auto needle = selector.key(one, 1);
    auto cmp = [&](int r) {
        return packedCompare(db, columns, keys.constData() + width * (r - 1), needle.constData());
    };
    auto found = std::lower_bound(order.cbegin(), order.cend(), db.position, [&](int r, int start) {
        int c = cmp(r);
        return c < 0 || (!c && r < start);
    });
    return found != order.cend() && !cmp(*found) ? *found : 0;
}
void indexRows(Index &index, const Table &db) {
    const int n = db.count();
    index.order.clear();
    index.order.reserve(n);
    index.keys.clear();
    index.keys.reserve(n * index.width);
    for (int r = 1; r <= n; ++r) {
        index.order.append(r);
        index.keys += index.key(db, r);
    }
    const auto *first = index.keys.constData();
    std::sort(index.order.begin(), index.order.end(), [&](int a, int b) {
        auto c =
            packedCompare(db, index.columns, first + (a - 1) * index.width, first + (b - 1) * index.width);
        return c < 0 || (!c && a < b);
    });
}
void Index::build(const Table &db) {
    if (qint64(db.count()) * (width + 4) > maxFile)
        fail("索引超出本地表大小限制");
    indexRows(*this, db);
    raw = QByteArray(block, 0);
    raw.replace(0, 4, "WENX");
    write<i32>(raw, 4, 0x10000);
    putReal(raw, 8, created);
    write<i32>(raw, 16, mode - 1);
    write<i32>(raw, 20, options);
    write<i32>(raw, 40, block);
    write<i32>(raw, 44, width);
    write<i32>(raw, 48, columns.size());
    for (int i = 0; i < columns.size(); ++i) {
        const auto &field = db.columns.at(columns.at(i));
        auto bytes = fieldName(field.name);
        if (bytes.size() > 16)
            fail("索引字段名超过 16 字节");
        raw.replace(52 + i * 17, bytes.size(), bytes);
        write<i32>(raw, 188 + i * 4, field.type == TextField ? -field.width : field.type);
    }
    const int stride = width + 4, capacity = (block - 8) / stride;
    struct Page {
        int id, last;
    };
    auto allocate = [&] {
        if (raw.size() > maxFile - block)
            fail("索引超出本地表大小限制");
        int id = raw.size() / block;
        raw += QByteArray(block, 0);
        return id;
    };
    auto entry = [&](int at, int child, int r) {
        write<i32>(raw, at, child);
        std::memcpy(raw.data() + at + 4, keys.constData() + (r - 1) * width, size_t(width));
    };
    QVector<Page> level;
    int reserved = 0, first = 0;
    do {
        int left = order.size() - first;
        int count = left > capacity ? capacity / 2 : left;
        int id = allocate(), at = id * block;
        write<quint16>(raw, at + 2, quint16(count));
        for (int i = 0; i < count; ++i) {
            int r = order.at(first + i);
            entry(at + 4 + i * stride, r - 1, r);
        }
        first += count;
        level.append(Page{id, first ? order.at(first - 1) : 0});
        if (level.size() == 2)
            reserved = allocate();
    } while (first < order.size());
    while (level.size() > 1) {
        QVector<Page> next;
        for (int begin = 0; begin < level.size();) {
            int left = level.size() - begin;
            int count = left > capacity + 1 ? (capacity + 1) / 2 : left;
            int id = reserved ? reserved : allocate(), at = id * block;
            reserved = 0;
            write<quint16>(raw, at, 1);
            write<quint16>(raw, at + 2, quint16(count - 1));
            for (int i = 0; i < count - 1; ++i) {
                auto page = level.at(begin + i);
                entry(at + 4 + i * stride, page.id, page.last);
            }
            begin += count;
            auto page = level.at(begin - 1);
            write<i32>(raw, at + 4 + (count - 1) * stride, page.id);
            next.append(Page{id, page.last});
        }
        level.swap(next);
    }
    write<i32>(raw, 24, raw.size() / block);
    write<i32>(raw, 36, level.first().id);
}
// Check every reachable page. Never follow saved process pointers or rely on
// an obsolete index for lookups, and never overwrite a mismatched table.
void Index::validate(const Table &db, const QByteArray &data) const {
    int blocks = read<i32>(data, 24), root = read<i32>(data, 36);
    verify(blocks > 0 && blocks <= data.size() / block);
    if (!root && !db.count())
        return;
    QVector<int> pending{root};
    QBitArray seen(blocks), records(db.count());
    int found = 0;
    const int stride = width + 4;
    while (!pending.isEmpty()) {
        int id = pending.takeLast();
        verify(id > 0 && id < blocks && !seen.testBit(id));
        seen.setBit(id);
        int at = id * block;
        auto type = read<quint16>(data, at);
        auto n = read<quint16>(data, at + 2);
        verify(type <= 1 && n <= (block - 4 - type * 4) / stride);
        if (type) {
            verify(n > 0 && pending.size() <= blocks - 1 - n);
            for (int i = 0; i <= n; ++i)
                pending.append(read<i32>(data, at + 4 + i * stride));
        } else {
            for (int i = 0; i < n; ++i) {
                int pos = at + 4 + i * stride;
                int r = read<i32>(data, pos);
                verify(r >= 0 && r < db.count() && !records.testBit(r));
                records.setBit(r);
                if (std::memcmp(keys.constData() + r * width, data.constData() + pos + 4, size_t(width)) !=
                    0)
                    fail("索引键与当前数据库不匹配");
                ++found;
            }
        }
    }
    if (found != db.count())
        fail("索引记录数与数据库不匹配");
}
void attachIndex(Table &db, const QString &name) {
    Index index;
    index.path = indexPath(name);
    index.name = QFileInfo(index.path).completeBaseName();
    index.raw = load(index.path);
    const auto &d = index.raw;
    if (d.size() < blockSize || !d.startsWith("WENX") || read<i32>(d, 4) != 0x10000)
        fail("不是 WENX 版本 1 索引");
    index.created = real(d, 8);
    int type = read<i32>(d, 16);
    verify(type >= 0 && type < 3);
    index.mode = 1 + type;
    index.options = read<i32>(d, 20);
    index.block = read<i32>(d, 40);
    int n = read<i32>(d, 48);
    verify(n >= 1 && n <= 8);
    for (int i = 0; i < n; ++i) {
        auto encoded = d.mid(52 + i * 17, 17);
        int length = encoded.indexOf('\0');
        verify(length > 0);
        int col = db.column(decode(encoded.left(length)));
        const auto &field = db.columns.at(col);
        int expected = field.type == TextField ? -field.width : field.type;
        verify(read<i32>(d, 188 + i * 4) == expected && !index.columns.contains(col));
        index.columns.append(col);
    }
    checkIndex(db, index);
    verify(read<i32>(d, 44) == index.width);
    indexRows(index, db);
    index.validate(db, d);
    db.currentIndex = db.indexes.size();
    db.indexes.append(index);
}
void Table::commit(const Table &old) {
    requireWritable();
    TableAccess::Guard guard(access.get());
    if (access && rows != old.rows) {
        if (count() != old.count())
            guard.count();
        // Neighbouring rows share a single check. Inserts only affect the
        // count, whereas compaction also invalidates old physical positions.
        for (int first = 1, limit = old.count(); first <= limit;) {
            auto differs = [&](int r) {
                return r > count() || width != old.width ||
                       std::memcmp(old.rows.constData() + old.offset(r), rows.constData() + offset(r),
                                   size_t(width)) != 0;
            };
            if (!differs(first)) {
                ++first;
                continue;
            }
            int end = first;
            while (end < limit && differs(end + 1))
                ++end;
            guard.rows(first, end);
            first = end + 1;
        }
    }
    guard.transfer(true);
    if (access && rows == old.rows && access->changed(old.rows))
        fail("数据库已被外部修改");
    struct Change {
        QString path;
        QByteArray before, after;
    };
    QVector<Change> changes;
    auto add = [&](const QString &name, const QByteArray &before, const QByteArray &after) {
        if (before == after)
            return;
        if (before.isEmpty()) {
            if (QFileInfo::exists(name))
                fail("目标文件已存在");
        } else if ((access && path == name ? access->snapshot() : load(name)) != before)
            fail("数据库已被外部修改");
        changes.append(Change{name, before, after});
    };
    if (extra != old.extra)
        add(memoPath(path), old.extra, extra);
    for (int i = 0; i < indexes.size(); ++i) {
        auto &item = indexes[i];
        if (rows != old.rows)
            item.build(*this);
        add(item.path, i < old.indexes.size() ? old.indexes.at(i).raw : QByteArray{}, item.raw);
    }
    add(path, old.rows, rows);
    // Write dependencies first. If a later write fails, restore the files
    // already written, but only if no other writer has since changed them.
    int done = 0;
    try {
        for (const auto &file : std::as_const(changes)) {
            if (access && file.path == path)
                access->writeTable(file.before, file.after);
            else
                save(file.path, file.after, file.before);
            ++done;
        }
    } catch (const Failure &) {
        while (done > 0) {
            const auto &file = changes.at(--done);
            if (!file.before.isEmpty())
                save(file.path, file.before, file.after);
            else if (load(file.path) == file.after && !QFile::remove(file.path))
                fail("数据库写入回滚失败");
        }
        throw;
    }
}
