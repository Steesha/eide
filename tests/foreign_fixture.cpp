#include <cstdint>
#include <cstring>
#include <cerrno>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {
struct Point {
    std::int16_t x, y;
};
struct Detail {
    std::int32_t count;
    char *label;
    std::int32_t *index;
    std::int32_t last;
};
struct Nested {
    Detail *data, *optional;
    std::int32_t *after;
};
struct References {
    std::int16_t tag;
    std::int32_t *integer;
    double *real;
    std::int32_t *logical;
    std::int16_t *other;
    std::int32_t tail;
};
struct Entry {
    std::uint8_t id;
    double weight;
    Point points[2];
    std::int32_t flag;
    std::uint8_t name[5];
    char *label;
    char *messages[2];
    std::uint8_t *data;
};
} // namespace
#ifdef _WIN32
#define EXPORTED __declspec(dllexport)
#else
#define EXPORTED __attribute__((visibility("default")))
#endif
extern "C" EXPORTED int update_nested(Nested *n) {
    if (!n || !n->data || n->optional || !n->after || *n->after != 5)
        return -1;
    auto d = n->data;
    if (d->count != 2 || !d->label || std::strcmp(d->label, "abc") || !d->index || *d->index != 4 ||
        d->last != 7)
        return -2;
    d->count = 3;
    d->label[0] = 'A';
    *d->index = 8;
    d->last = 9;
    *n->after = 6;
    return 1;
}
// The caller reads only this fixture's own bytes. The first GB character
// straddles a 4 KiB boundary. Numeric payloads deliberately start unaligned.
extern "C" EXPORTED std::int64_t pointer_sample() {
    alignas(4096) static std::uint8_t data[8192]{};
    auto base = data + 4095;
    constexpr std::uint8_t content[] = {0xd6, 0xd0, 0xce, 0xc4, 0, 0xff, 0, 0x80};
    const std::int32_t integer = -1234567;
    const float single = 1.25f;
    const double real = -2.75;
    std::memcpy(base, content, sizeof(content));
    std::memcpy(base + 8, &integer, sizeof(integer));
    std::memcpy(base + 12, &single, sizeof(single));
    std::memcpy(base + 16, &real, sizeof(real));
    return std::int64_t(reinterpret_cast<std::uintptr_t>(base));
}
extern "C" EXPORTED std::int64_t buffer_start(void *buffer) {
    return std::int64_t(reinterpret_cast<std::uintptr_t>(buffer));
}
extern "C" EXPORTED void set_buffer_error(char *buffer, int code) {
    if (buffer)
        std::memcpy(buffer, "ok", 3);
#ifdef _WIN32
    SetLastError(DWORD(code));
#else
    errno = code;
#endif
}

extern "C" EXPORTED int update_entry(Entry *first, Entry *second, Point *offsets, std::int32_t *flag,
                                     std::int32_t *optional, char *text, char *alias, std::uint8_t *data) {
    if (!first || first != second || !offsets || !flag || optional)
        return -1;
    if (first->id != 7 || first->weight != 1.25 || first->points[1].x != -6 || first->flag != 1)
        return -2;
    if (first->name[0] != 'A' || offsets[0].y != 17 || *flag != 0)
        return -3;
    if (!first->label || std::strcmp(first->label, u8"中文") || !first->messages[0] ||
        std::strcmp(first->messages[0], "abc") || !first->data || first->data[2] != 255)
        return -4;
    if (!text || text != alias || !data || data[1] != 0 || data[2] != 1)
        return -5;
    std::memcpy(first->label, "new", 4);
    first->messages[0][2] = '!';
    first->messages[1] = nullptr;
    first->data[2] = 7;
    std::memcpy(text, u8"测试", 7);
    data[2] = 2;
    first->weight = 2.5;
    first->points[0].y = 47;
    first->flag = 0;
    first->name[1] = 'B';
    offsets[1].x = -13;
    *flag = 256;
    return 42;
}
extern "C" EXPORTED int update_references(References *data, References *other, std::int32_t *number) {
    if (!data || !other || !data->integer || !data->real || !data->logical || !data->other || !number ||
        !other->integer)
        return -1;
    if (data->tag != 7 || *data->integer != -9 || *data->real != 1.25 || *data->logical != 1 ||
        *data->other != 10 || data->tail != 300 || *number != 5)
        return -2;
    *data->integer = 42;
    *data->real = -1.75;
    *data->logical = 512;
    data->other = nullptr;
    static std::int32_t replacement = -7;
    other->integer = &replacement;
    *number = 2;
    return 1;
}
