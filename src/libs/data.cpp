#include "data.hpp"
#include "../rt.hpp"
#include <QtEndian>
#include <boost/beast/zlib/inflate_stream.hpp>
#include <boost/crc.hpp>
#include <cstring>
#include <new>

namespace e::rt {
namespace {
constexpr int maxExpanded = 512 * 1024 * 1024;

// Both containers use raw DEFLATE. Leave the position on the first trailer
// byte, accounting for any whole bytes still in the decoder's bit buffer.
bool inflateMember(const QByteArray &source, int &position, int limit, QByteArray &out) {
    namespace z = boost::beast::zlib;
    z::inflate_stream decoder;
    z::z_params stream{};
    stream.next_in = source.constData() + position;
    stream.avail_in = size_t(source.size() - position);
    // Grow with actual output. A corrupt length must not trigger a large
    // allocation, and an overlong stream must stop at its first extra byte.
    QByteArray block(qMin(limit + 1, 65536), Qt::Uninitialized);
    for (;;) {
        int room = qMin(block.size(), limit - out.size() + 1);
        const auto before = stream.avail_in;
        stream.next_out = block.data();
        stream.avail_out = size_t(room);
        boost::beast::error_code error;
        decoder.write(stream, z::Flush::none, error);
        const int produced = room - int(stream.avail_out);
        if (produced > limit - out.size())
            return false;
        out.append(block.constData(), produced);
        if (error == z::error::end_of_stream)
            break;
        if ((error && error != z::error::need_buffers) || (!produced && stream.avail_in == before))
            return false;
    }
    const int end = source.size() - int(stream.avail_in) - (stream.data_type & 63) / 8;
    if (end <= position)
        return false;
    position = end;
    return true;
}

quint32 crc32(const char *data, int size) {
    boost::crc_32_type check;
    check.process_bytes(data, size_t(size));
    return check.checksum();
}

QByteArray gzip(const QByteArray &input) {
    if (input.size() > maxExpanded)
        return {};
    // Strip Qt's size field, the zlib header and Adler trailer. Qt has a
    // special empty representation, so emit a final empty block explicitly.
    QByteArray result = QByteArray::fromHex("1f8b0800000000000003");
    if (input.isEmpty())
        result.append("\x03\x00", 2);
    else {
        const auto compressed = qCompress(input);
        if (compressed.size() <= 10)
            return {};
        result.append(compressed.constData() + 6, compressed.size() - 10);
    }
    char trailer[8];
    qToLittleEndian<quint32>(crc32(input.constData(), input.size()), trailer);
    qToLittleEndian<quint32>(quint32(input.size()), trailer + 4);
    result.append(trailer, 8);
    return result;
}

QByteArray gunzip(const QByteArray &input) {
    const auto *p = input.constData();
    QByteArray out;
    int offset = 0;
    while (offset < input.size()) {
        const int header = offset;
        if (input.size() - offset < 20 || std::memcmp(p + offset, "\x1f\x8b\x08", 3))
            return {};
        const auto flags = uchar(p[offset + 3]);
        if (flags & 0xe0)
            return {};
        offset += 10;
        if (flags & 4) {
            const int length = qFromLittleEndian<quint16>(p + offset);
            if (length > input.size() - offset - 2)
                return {};
            offset += 2 + length;
        }
        for (int mask : {8, 16}) { // Optional zero-terminated name and comment.
            if (!(flags & mask))
                continue;
            const int end = input.indexOf('\0', offset);
            if (end < 0)
                return {};
            offset = end + 1;
        }
        if (flags & 2) {
            if (input.size() - offset < 2 ||
                qFromLittleEndian<quint16>(p + offset) != quint16(crc32(p + header, offset - header)))
                return {};
            offset += 2;
        }
        const int start = out.size();
        if (input.size() - offset < 10 || !inflateMember(input, offset, maxExpanded, out) ||
            input.size() - offset < 8)
            return {};
        const int size = out.size() - start;
        if (qFromLittleEndian<quint32>(p + offset + 4) != quint32(size) ||
            qFromLittleEndian<quint32>(p + offset) != crc32(out.constData() + start, size))
            return {};
        offset += 8;
    }
    return out;
}
} // namespace

InflateResult inflateZlib(const QByteArray &source, int expected, QByteArray &destination) {
    if (expected <= 0 || expected > maxExpanded || source.size() < 8)
        return InflateResult::Invalid;
    const auto header = qFromBigEndian<quint16>(source.constData());
    if (header % 31 || (header & 0x0f20) != 0x0800 || header >= 0x8000)
        return InflateResult::Invalid;
    int offset = 2;
    QByteArray out;
    if (!inflateMember(source, offset, expected, out) || offset != source.size() - 4 ||
        out.size() != expected)
        return InflateResult::Invalid;
    quint32 s1 = 1, s2 = 0;
    for (char value : out) {
        s1 = (s1 + uchar(value)) % 65521;
        s2 = (s2 + s1) % 65521;
    }
    if (qFromBigEndian<quint32>(source.constData() + source.size() - 4) != (s2 << 16 | s1))
        return InflateResult::ChecksumMismatch;
    destination = std::move(out);
    return InflateResult::Ok;
}
} // namespace e::rt

using namespace e::rt;
extern "C" {
Object *e_gzip_compress(Object *data) {
    try {
        return new Text(gzip(bytes(data)));
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}
Object *e_gzip_uncompress(Object *data) {
    try {
        return new Text(gunzip(bytes(data)));
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}
Object *e_zlib_compress(Object *data) {
    // qCompress prepends a four-byte length to the zlib stream.
    auto encoded = qCompress(bytes(data));
    return encoded.size() > 4 ? new Text(encoded.mid(4)) : nullptr;
}
Object *e_zlib_uncompress(Object *data, i32 expected) {
    QByteArray result;
    if (inflateZlib(bytes(data), expected, result) != InflateResult::Ok)
        return nullptr;
    return new Text(std::move(result));
}
Object *e_md5(Object *data) {
    return new Text(QCryptographicHash::hash(bytes(data), QCryptographicHash::Md5).toHex());
}
} // extern "C"
