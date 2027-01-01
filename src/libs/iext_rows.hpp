#pragma once
#include "../wire.hpp"
namespace e::wire {
List unpackRows(const Str &key, const Bytes &value);
Bytes packRows(const Str &key, const List &rows);
} // namespace e::wire
