#include "numeric.hpp"
#include <complex>

using namespace e::rt;
using namespace e::rt::math;

namespace {
using Complex = std::complex<double>;
using Samples = std::vector<Complex>;
constexpr double pi = 3.14159265358979323846;
bool validSize(int n, int limit) {
    return n >= 2 && n <= limit && !(n & (n - 1));
}
bool series(const Array *x, const Array *y, int n) {
    return x != y && validSize(n, 8192) && length(x) >= n && length(y) >= n;
}
Samples samples(const Array *x, const Array *y, int n) {
    Samples data(n);
    for (int i = 0; i < n; ++i)
        data[i] = {get(x, i), get(y, i)};
    return data;
}
void store(Array *x, Array *y, const Samples &data) {
    for (int i = 0; i < int(data.size()); ++i) {
        set(x, i, data[i].real());
        set(y, i, data[i].imag());
    }
}
// Strides let the same radix-2 transform work on rows and columns without
// reordering the arrays or treating non-square images as square.
void transform(Complex *v, int n, int stride, bool inverse) {
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(v[i * stride], v[j * stride]);
    }
    for (int m = 2; m <= n; m *= 2) {
        Complex root = std::polar(1., (inverse ? 2 : -2) * pi / m);
        for (int start = 0; start < n; start += m) {
            Complex phase = 1.;
            for (int i = start; i < start + m / 2; ++i) {
                Complex &left = v[i * stride], &right = v[(i + m / 2) * stride];
                auto tmp = phase * right;
                right = left - tmp;
                left += tmp;
                phase *= root;
            }
        }
    }
    if (inverse)
        for (int i = 0; i < n; ++i)
            v[i * stride] /= n;
}
i32 transform1D(Array *x, Array *y, int n, bool inverse) {
    if (!series(x, y, n))
        return 0;
    auto data = samples(x, y, n);
    transform(data.data(), n, 1, inverse);
    store(x, y, data);
    return 1;
}
} // namespace

extern "C" {
i32 e_fft(Array *x, Array *y, i32 n, i32 inverse) {
    return transform1D(x, y, n, inverse != 0);
}
i32 e_fft_2d(Array *x, Array *y, i32 inverse) {
    int h = rows(x), w = cols(x);
    if (x == y || !validSize(h, 128) || !validSize(w, 128) || rows(y) != h || cols(y) != w)
        return 0;
    auto data = samples(x, y, h * w);
    for (int i = 0; i < h; ++i)
        transform(data.data() + w * i, w, 1, inverse != 0);
    for (int i = 0; i < w; ++i)
        transform(data.data() + i, h, w, inverse != 0);
    store(x, y, data);
    return 1;
}
i32 e_fft_window(Array *x, Array *y, i32 n, i32 window) {
    if (!series(x, y, n) || window < 0 || window > 5)
        return 0;
    for (int i = 0; i < n; ++i) {
        double normalized = double(i) / (n - 1), t = std::abs(2 * normalized - 1), a = 2 * pi * normalized;
        double weight = 1;
        switch (window) {
            case 1:
                weight = t < 0.5 ? 1 - 6 * t * t * (1 - t) : 2 * (1 - t) * (1 - t) * (1 - t);
                break;
            case 2:
                weight = .5 - .5 * std::cos(a);
                break;
            case 3:
                weight = 1 - t * t;
                break;
            case 4:
                weight = .54 - .46 * std::cos(a);
                break;
            case 5:
                weight = (7938. - 9240. * std::cos(a) + 1430. * std::cos(2 * a)) / 18608.;
                break;
        }
        set(x, i, get(x, i) * weight);
        set(y, i, get(y, i) * weight);
    }
    return 1;
}
i32 e_fft_power(Array *x, Array *y, double dt) {
    int n = length(x);
    if (!series(x, y, n) || length(y) != n || !(dt > 0) || !std::isfinite(dt))
        return 0;
    auto data = samples(x, y, n);
    transform(data.data(), n, 1, false);
    // The legacy API leaves the second half at its FFT values. Combine
    // positive and negative energy, except for DC and the Nyquist bin.
    for (int i = 0; i <= n / 2; ++i) {
        double energy = std::norm(data[i]);
        if (i && i != n / 2)
            energy += std::norm(data[n - i]);
        data[i] = {energy / (n * n), i / (n * dt)};
    }
    store(x, y, data);
    return 1;
}
}
