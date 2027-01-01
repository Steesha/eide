#pragma once
#include <cstdint>

namespace e::abi {
// A preorder table of target-layout words emitted into the LLVM module.
// Children of a record have byte offsets. An array has one element layout,
// with Count == 0 only for a variable-size array passed as a parameter.
enum Word { Kind, Size, Offset, Count, Span, Header };
// A reference occupies a target pointer; its single child describes the
// scalar or record in separately owned storage, including Win32's four-byte BOOL.
enum Form : std::uint32_t { Scalar, Boolean, Record, Array, AnsiText, Utf8Text, Bytes, Reference };
// Top-level DLL arguments only. Other native calls keep a writable terminator
// even for a default-initialized text or byte string.
inline constexpr std::uint32_t nullIfUnset = 1u << 31;
inline constexpr std::uint32_t maxBytes = 256u * 1024u * 1024u;
} // namespace e::abi
