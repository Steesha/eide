#pragma once
#include "../rt.hpp"
#include <QtEndian>

namespace e::rt {
// Wide E strings use little-endian 16-bit units on every host. An embedded
// terminator must be aligned. A trailing byte is not a complete unit.
inline QString decodeWide(const QByteArray &data) {
    const int size = data.size() / 2;
    QString value(size, Qt::Uninitialized);
    if (size)
        qFromLittleEndian<quint16>(data.constData(), size, value.data());
    const int end = value.indexOf(QChar::Null);
    if (end >= 0)
        value.truncate(end);
    return value;
}
inline QByteArray encodeWide(const QString &value, bool terminated = true) {
    const auto length = qint64(value.size()) + int(terminated);
    if (length > 256 * 1024 * 1024)
        error("转换后的宽文本过长");
    QByteArray data(int(length * 2), Qt::Uninitialized);
    if (value.size())
        qToLittleEndian<quint16>(value.utf16(), value.size(), data.data());
    if (terminated)
        qToLittleEndian<quint16>(0, data.data() + value.size() * 2);
    return data;
}
} // namespace e::rt
