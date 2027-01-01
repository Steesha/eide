#include "rt.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>

using namespace e::rt;
extern "C" {
double e_to_number(Object *a) {
    auto b = bytes(a).trimmed();
    return std::strtod(b.constData(), nullptr);
}
i64 e_parse_long(Object *value) {
    // The original long integer conversion consumes a decimal prefix and
    // accepts both full-width and ASCII digits. Overflow wraps at 64 bits.
    const auto s = str(value).trimmed();
    int i = 0;
    const bool negative = s.startsWith('-') || s.startsWith(QChar(0xff0d));
    if (negative || s.startsWith('+') || s.startsWith(QChar(0xff0b)))
        ++i;
    quint64 result = 0;
    for (; i < s.size(); ++i) {
        int c = s.at(i).unicode();
        if (c >= 0xff10 && c <= 0xff19)
            c -= 0xfee0;
        if (c < '0' || c > '9')
            break;
        result = result * 10 + quint64(c - '0');
    }
    if (negative)
        result = quint64(0) - result;
    return result > quint64(INT64_MAX) ? -1 - i64(~result) : i64(result);
}
i64 e_integer(double x) {
    if (!std::isfinite(x) || x >= 9223372036854775808.0 || x < -9223372036854775808.0)
        error("整数转换超出范围");
    return i64(x);
}
i64 e_divide(i64 a, i64 b, i32 mod) {
    if (!b)
        error("除数不能为零");
    if (a == std::numeric_limits<i64>::min() && b == -1)
        return mod ? 0 : a;
    return mod ? a % b : a / b;
}
double e_math(i32 op, double x, double y) {
    switch (op) {
        case 22:
            return (x > 0) - (x < 0);
        case 23:
            return std::abs(x);
        case 24:
            return std::floor(x);
        case 25:
            return std::trunc(x);
        case 26: {
            auto scale = std::pow(10.0, std::clamp(y, -300., 300.));
            return std::round(x * scale) / scale;
        }
        case 27:
            return std::pow(x, y);
        case 28:
            return std::sqrt(x);
        case 29:
            return std::sin(x);
        case 30:
            return std::cos(x);
        case 31:
            return std::tan(x);
        case 32:
            return std::atan(x);
        case 33:
            return std::log(x);
        case 34:
            return std::exp(x);
        default:
            error("未知数学命令");
    }
}
static std::mt19937 rng{std::random_device{}()};
void e_seed(i32 n) {
    rng.seed(n);
}
i32 e_finite(double x) {
    return std::isfinite(x);
}
i32 e_rand(i32 low, i32 high) {
    if (low > high)
        std::swap(low, high);
    return std::uniform_int_distribution<i32>(low, high)(rng);
}
i32 e_os_rand(i32 low, i32 high) {
    if (low > high)
        std::swap(low, high);
    return std::uniform_int_distribution<i32>(low, high)(*QRandomGenerator::system());
}
} // extern "C"
