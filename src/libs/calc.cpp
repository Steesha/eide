#include "variant.hpp"
#include <boost/multiprecision/cpp_int.hpp>
#include <complex>
#include <limits>

using namespace e::rt;
namespace {
using boost::multiprecision::cpp_int;
cpp_int ten(i64 exponent) {
    if (exponent < 0 || exponent > 16 * 1024 * 1024)
        error("大数的小数位数超出范围");
    return boost::multiprecision::pow(cpp_int(10), unsigned(exponent));
}
int digits(const cpp_int &value) {
    return int(value.str().size());
}

// The sign and the stored fractional part are observable, even for zero.
// Keep the decimal coefficient exact and only trim trailing zeroes on output.
struct Decimal {
    cpp_int value;
    int scale = 0;
    bool negative = false;

    bool read(const QByteArray &s) {
        *this = {};
        bool minus = s.startsWith('-');
        int start = minus ? 1 : 0;
        if (start >= s.size() || s[start] < '0' || s[start] > '9')
            return false;
        if (minus && s[1] == '0' && (s.size() <= 3 || s[2] != '.'))
            return false;
        int point = -1;
        for (int i = start; i < s.size(); ++i) {
            if (s.at(i) == '.' && point < 0)
                point = i;
            else if (s.at(i) < '0' || s.at(i) > '9')
                return false;
        }
        if (point >= 0)
            scale = s.size() - 1 - point;
        negative = minus;
        // Import in base 10^9, without cpp_int's leading-zero octal convention.
        unsigned block = 0, factor = 1;
        for (int i = start; i < s.size(); ++i)
            if (i != point) {
                block = 10 * block + unsigned(s.at(i) - '0');
                factor *= 10;
                if (factor == 1000000000) {
                    value *= factor;
                    value += block;
                    block = 0;
                    factor = 1;
                }
            }
        if (factor > 1) {
            value *= factor;
            value += block;
        }
        return true;
    }
    QByteArray display() const {
        auto s = QByteArray::fromStdString(value.str());
        if (scale) {
            if (s.size() <= scale)
                s.prepend(QByteArray(scale + 1 - s.size(), '0'));
            s.insert(s.size() - scale, '.');
            while (s.endsWith('0'))
                s.chop(1);
            if (s.endsWith('.'))
                s.chop(1);
        }
        if (negative)
            s.prepend('-');
        return s;
    }
    cpp_int whole() const { return scale ? value / ten(scale) : value; }
    int order() const { return digits(value) - scale; }
    int storage() const { return (scale + 8) / 9 * 9; }
    int kind() const {
        if (!scale) {
            if (!negative && value <= 255)
                return 1;
            if (value <= 32767 + int(negative))
                return 2;
            if (value <= 2147483647ULL + negative)
                return 3;
            if (value <= 9223372036854775807ULL + negative)
                return 4;
        }
        if (!value)
            return 0;
        static const cpp_int maxFloat(std::numeric_limits<float>::max());
        static const cpp_int maxDouble(std::numeric_limits<double>::max());
        auto unit = ten(scale);
        if (value <= maxFloat * unit)
            return 5;
        if (value <= maxDouble * unit)
            return 6;
        return 0;
    }
    template <class T> T integer() const {
        if (scale || (negative && !std::numeric_limits<T>::is_signed))
            return 0;
        if (value > cpp_int(std::numeric_limits<T>::max()) + int(negative))
            return 0;
        return (negative ? -value : value).convert_to<T>();
    }
    cpp_int scaled(int n) const { return scale == n ? value : value * ten(n - scale); }
    int compare(const Decimal &rhs) const {
        if (negative != rhs.negative)
            return negative ? -1 : 1;
        int places = qMax(scale, rhs.scale);
        auto a = scaled(places), b = rhs.scaled(places);
        return (a == b ? 0 : a > b ? 1 : -1) * (negative ? -1 : 1);
    }
    Decimal add(const Decimal &rhs, bool subtract = false) const {
        int n = qMax(scale, rhs.scale);
        auto a = scaled(n), b = rhs.scaled(n);
        if (negative == (rhs.negative != subtract))
            return {a + b, n, negative};
        if (a == b)
            return {};
        if (a > b)
            return {a - b, n, negative};
        return {b - a, n, !negative};
    }
    Decimal product(const Decimal &rhs) const {
        if (!value || !rhs.value)
            return {};
        if (i64(scale) + rhs.scale > 16 * 1024 * 1024)
            error("大数乘积的小数位数超出范围");
        return {value * rhs.value, scale + rhs.scale, negative != rhs.negative};
    }
    Decimal divide(const Decimal &rhs, int precision, bool integral = false) const {
        if (!rhs.value || !value)
            return {};
        // Original division carries existing groups of nine fractional digits
        // and aligns the leading digits before truncating the quotient.
        int n =
            integral ? 0 : qMax(0, qMax(precision, qMax(storage() - rhs.storage(), rhs.order() - order())));
        i64 exponent = i64(n) + rhs.scale - scale;
        cpp_int quotient;
        if (exponent >= 0)
            quotient = value * ten(exponent) / rhs.value;
        else
            quotient = value / (rhs.value * ten(-exponent));
        if (!quotient)
            n = 0;
        return {quotient, n, negative != rhs.negative};
    }
    Decimal round(int n) const {
        if (n >= scale || (n < 0 && -i64(n) >= qMax(1, order())))
            return *this;
        auto factor = ten(i64(scale) - n);
        cpp_int q = (value + factor / 2) / factor;
        if (n < 0)
            q *= ten(-i64(n));
        return {q, qMax(0, n), negative};
    }
    void trim() {
        while (scale >= 9 && value % 1000000000 == 0) {
            value /= 1000000000;
            scale -= 9;
        }
        while (scale && value % 10 == 0) {
            value /= 10;
            --scale;
        }
    }
};
struct Big : NativeObject {
    Decimal n;
    Big() = default;
    explicit Big(Decimal value) : n(std::move(value)) {}
    Big *clone() const override { return new Big(n); }
};
QString path(Object *name) {
    return str(name).replace('\\', '/');
}

cpp_int atanReciprocal(int d, const cpp_int &one) {
    cpp_int term = one / d, result = term;
    for (int i = 3; term != 0; i += 2) {
        term /= -(d * d);
        result += term / i;
    }
    return result;
}
Decimal trig(const Decimal &angle, int terms, bool cosine) {
    if (terms < 1)
        terms = 1;
    if (terms > 16384)
        error("大数三角函数的计算精度超出范围");
    int d = (angle.whole() % 360).convert_to<int>();
    bool minus = cosine ? (d > 90 && d <= 270) : angle.negative;
    if (!cosine && d > 180 && d != 270)
        minus = !minus;
    if (d > 180)
        d = 360 - d;
    if (d > 90)
        d = 180 - d;
    if (cosine)
        d = 90 - d;
    if (!d || d == 90)
        return {int(d == 90), 0, minus};
    // Angles are integral degrees. Precision counts sine series terms in this
    // library; even the low-precision results differ from rounded std::sin.
    auto one = ten(terms + 14);
    cpp_int pi = 16 * atanReciprocal(5, one) - 4 * atanReciprocal(239, one);
    cpp_int x = pi * d / 180;
    cpp_int square = x * x / one;
    cpp_int term = x, sum = x;
    for (int i = 1; i < terms && term != 0; ++i) {
        term = -term * square / one / (i * 2) / (i * 2 + 1);
        sum += term;
    }
    return Decimal{sum, terms + 14, minus}.round(terms + 2);
}
struct Complex : NativeObject {
    std::complex<double> z;
    explicit Complex(std::complex<double> v = {}) : z(v) {}
    Complex *clone() const override { return new Complex(z); }
};
} // namespace

extern "C" {
Object *e_complex_new() {
    return new Complex;
}
Object *e_complex_mul(Complex *a, Complex *b) {
    return new Complex(a->z * b->z);
}
Object *e_complex_div(Complex *a, Complex *b) {
    return new Complex(a->z / b->z);
}
Object *e_complex_exp(Complex *a) {
    return new Complex(std::exp(a->z));
}
double e_complex_abs(Complex *a) {
    return std::abs(a->z);
}
double e_complex_arg(Complex *a) {
    return std::arg(a->z);
}
double e_complex_real(Complex *a) {
    return a->z.real();
}
double e_complex_imag(Complex *a) {
    return a->z.imag();
}
i32 e_complex_set_real(Complex *a, double value) {
    a->z.real(value);
    return 1;
}
i32 e_complex_set_imag(Complex *a, double value) {
    a->z.imag(value);
    return 1;
}

Object *e_big_new() {
    return new Big;
}
i32 e_big_clear(Big *a) {
    a->n = {};
    return 1;
}
i32 e_big_load(Big *a, Object *name, i32 ignore) {
    QFile f(path(name));
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    auto data = f.readAll();
    if (f.error() != QFileDevice::NoError)
        return 0;
    if (ignore) {
        int size = 0;
        for (auto ch : data)
            if (ch == '.' || ch == '-' || (ch >= '0' && ch <= '9'))
                data[size++] = ch;
        data.truncate(size);
    }
    return a->n.read(data);
}
i32 e_big_save(Big *a, Object *name, i32 overwrite) {
    auto data = a->n.display();
    if (!overwrite) {
        QFile f(path(name));
        if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return 0;
        return f.write(data) == data.size() && f.flush();
    }
    QSaveFile f(path(name));
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}
i32 e_big_read(Big *a, Object *value) {
    return a->n.read(bytes(value));
}
Object *e_big_text(Big *a) {
    return new Text(a->n.display());
}
i32 e_calc_number(Big *a, const ComponentValue *input) {
    // Do not round integer arguments through a floating-point intermediate.
    if (input && e::ir::numeric(input->kind())) {
        if (e::ir::fp(input->kind()))
            return a->n.read(QByteArray::number(input->value.toDouble(), 'g', 13));
        return a->n.read(QByteArray::number(input->value.toLongLong()));
    }
    a->n = {};
    return 0;
}
i32 e_big_type(Big *a) {
    return a->n.kind();
}
i32 e_big_length(Big *a) {
    return a->n.display().size();
}
i32 e_big_integral_length(Big *a) {
    return qMax(1, a->n.order());
}
i32 e_big_fraction_length(Big *a) {
    auto s = a->n.display();
    int point = s.indexOf('.');
    return point < 0 ? 0 : s.size() - 1 - point;
}
uint8_t e_big_char(Big *a, i32 index) {
    auto s = a->n.display();
    return index > 0 && index <= s.size() ? uint8_t(s.at(index - 1)) : 0;
}
uint8_t e_big_byte(Big *a) {
    return a->n.integer<uint8_t>();
}
int16_t e_big_short(Big *a) {
    return a->n.integer<int16_t>();
}
i32 e_big_int(Big *a) {
    return a->n.integer<i32>();
}
i64 e_big_long(Big *a) {
    return a->n.integer<i64>();
}
i32 e_big_copy(Big *a, Big *b) {
    b->n = a->n;
    return 1;
}
i32 e_big_positive(Big *a) {
    return !a->n.negative;
}
i32 e_big_has_fraction(Big *a) {
    return bool(a->n.scale);
}
i32 e_big_is_zero(Big *a) {
    return !a->n.value;
}
i32 e_big_compare(Big *a, Big *b) {
    return a->n.compare(b->n);
}
Object *e_big_trunc(Big *a) {
    return new Big({a->n.whole(), 0, a->n.negative});
}
Object *e_big_fraction(Big *a) {
    if (!a->n.scale)
        return new Big;
    a->n.value %= ten(a->n.scale);
    return a->clone();
}
Object *e_big_add_sub(Big *a, Big *b, i32 subtract) {
    return new Big(a->n.add(b->n, subtract != 0));
}
Object *e_big_mul(Big *a, Big *b) {
    return new Big(a->n.product(b->n));
}
Object *e_big_div(Big *a, Big *b, i32 precision) {
    return new Big(a->n.divide(b->n, precision));
}
Object *e_big_quotient(Big *a, Big *b) {
    return new Big(a->n.divide(b->n, 0, true));
}
Object *e_big_mod(Big *a, Big *b) {
    return new Big(a->n.add(a->n.divide(b->n, 0, true).product(b->n), true));
}
Object *e_big_abs(Big *a) {
    auto r = a->clone();
    r->n.negative = false;
    return r;
}
i32 e_big_flip(Big *a) {
    a->n.negative = !a->n.negative;
    return 1;
}
Object *e_big_round(Big *a, i32 n) {
    return new Big(a->n.round(n));
}
i32 e_big_drop_fraction(Big *a) {
    a->n.value = a->n.whole();
    a->n.scale = 0;
    return 1;
}
i32 e_big_drop_integral(Big *a) {
    a->n.value %= ten(a->n.scale);
    return 1;
}
i32 e_big_trim(Big *a) {
    a->n.trim();
    return 1;
}
Object *e_big_sin(Big *a, i32 n) {
    return new Big(trig(a->n, n, false));
}
Object *e_big_cos(Big *a, i32 n) {
    return new Big(trig(a->n, n, true));
}
Object *e_big_tan(Big *a, i32 n) {
    return new Big(trig(a->n, n, false).divide(trig(a->n, n, true), n));
}
Object *e_big_cot(Big *a, i32 n) {
    return new Big(trig(a->n, n, true).divide(trig(a->n, n, false), n));
}
}
