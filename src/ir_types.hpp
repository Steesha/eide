#pragma once

namespace e::ir {
enum T : unsigned { Void, Byte, Short, Int, Long, Float, Real, Bool, Date, Text, Binary,
                    Array, Pointer, Widget, Native=32, Named=65536 };
inline bool nativeObject(T t) {return t>=Native && t<Named;}
inline bool managed(T t) {return t==Text || t==Binary || t==Array || t>=Native;}
inline bool fp(T t) {return t==Float || t==Real || t==Date;}
inline bool numeric(T t) {return t>=Byte && t<=Real;}
} // namespace e::ir
