#pragma once
#include <QByteArray>

namespace e::rt {
enum class InflateResult { Ok, Invalid, ChecksumMismatch };
// The caller supplies the expected length from the surrounding container.
// The destination changes only when the entire stream is valid.
InflateResult inflateZlib(const QByteArray &source, int expected, QByteArray &destination);
} // namespace e::rt
