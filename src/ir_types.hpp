#pragma once

namespace e::ir {
inline constexpr unsigned maxWorkerArgs = 10;
enum T : unsigned {
    Void,
    Byte,
    Short,
    Int,
    Long,
    Float,
    Real,
    Bool,
    Date,
    Text,
    Binary,
    Array,
    Pointer,
    Widget,
    Dynamic,
    Native = 32,
    Named = 65536
};
inline bool nativeObject(T t) {
    return t >= Native && t < Named;
}
inline bool managed(T t) {
    return t == Text || t == Binary || t == Array || t == Dynamic || t >= Native;
}
inline bool fp(T t) {
    return t == Float || t == Real || t == Date;
}
inline bool numeric(T t) {
    return t >= Byte && t <= Real;
}
// Binary/file representation. A serialized logical value occupies four bytes.
inline int storedWidth(T t) {
    switch (t) {
        case Byte:
            return 1;
        case Short:
            return 2;
        case Int:
        case Float:
        case Bool:
            return 4;
        case Long:
        case Real:
        case Date:
            return 8;
        default:
            return 0;
    }
}
} // namespace e::ir
