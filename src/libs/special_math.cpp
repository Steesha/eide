#include "../rt.hpp"
#include <boost/math/special_functions/beta.hpp>
#include <boost/math/special_functions/bessel.hpp>
#include <boost/math/special_functions/gamma.hpp>
#include <boost/math/special_functions/jacobi.hpp>
#include <cmath>
#include <limits>

using namespace e::rt;
namespace {
constexpr double pi = 3.14159265358979323846;
template <class F> double evaluate(F function, i32 *code = nullptr) {
    if (code)
        *code = 0;
    try {
        double value = function();
        if (std::isfinite(value))
            return value;
    } catch (const std::exception &) {
        // Never unwind a Boost domain or overflow exception into generated IR.
    }
    if (code)
        *code = 1;
    return 0;
}
template <class F> double polynomial(i32 n, double first, i32 *code, F next) {
    if (n < 0 || n > 1000000) {
        *code = 3;
        return 0;
    }
    *code = 0;
    if (!n)
        return 1;
    double prev = 1, value = first;
    for (int k = 2; k <= n; ++k) {
        auto v = next(double(k), value, prev);
        if (!std::isfinite(v)) {
            *code = 1;
            return 0;
        }
        prev = value;
        value = v;
    }
    return value;
}
} // namespace

extern "C" {
double e_tanh(double x) {
    return std::tanh(x);
}
double e_cosh(double x) {
    return std::cosh(x);
}
double e_sinh(double x) {
    return std::sinh(x);
}
double e_atanh(double x) {
    return std::atanh(x);
}
double e_gamma(double x, i32 *code) {
    if (x <= 0) {
        *code = x == 0 ? 1 : 2;
        return 0;
    }
    return evaluate([=] { return std::tgamma(x); }, code);
}
double e_log_gamma(double x) {
    return evaluate([=] { return std::lgamma(x); });
}
double e_gamma_p(double a, double x) {
    return evaluate([=] { return boost::math::gamma_p(a, x); });
}
double e_gamma_q(double a, double x) {
    return evaluate([=] { return boost::math::gamma_q(a, x); });
}
double e_beta(double a, double b, i32 *code) {
    if (a <= 0 || b <= 0) {
        *code = (a < 0 || b < 0) ? 2 : 1;
        return 0;
    }
    return evaluate([=] { return boost::math::beta(a, b); }, code);
}
double e_beta_i(double a, double b, double x) {
    return evaluate([=] { return boost::math::ibeta(a, b, x); });
}
double e_bessel_j(double n, double x, i32 *code) {
    if (n < 0 || n > 1000000) {
        *code = 3;
        return 0;
    }
    if (x == 0) {
        *code = 1;
        return 0;
    }
    return evaluate([=] { return boost::math::cyl_bessel_j(n, x); }, code);
}
double e_bessel_i(double n, double x, i32 *code) {
    if (n < 0 || n > 1000000) {
        *code = 1;
        return 0;
    }
    return evaluate([=] { return boost::math::cyl_bessel_i(n, x); }, code);
}
double e_bessel_r(double n, double x, i32 *code) {
    if (n < 0 || n > 1000000 || x < 0) {
        *code = 2;
        return 0;
    }
    return evaluate([=] { return boost::math::cyl_bessel_k(n, x); }, code);
}
double e_erf(double x, i32 *code) {
    *code = x == 0;
    return std::erf(x);
}
double e_erfc(double x, i32 *code) {
    *code = x == 0;
    return std::erfc(x);
}
double e_erf_real(double x, double y, i32 *code) {
    if (x == 0) {
        *code = 1;
        return 0;
    }
    // Integrate the vertical segment from x to x+iy. Its real part is
    // even in y. Pair the exponents to avoid an unnecessary overflow.
    return evaluate(
        [=] {
            if (y == 0 || std::abs(x) > std::abs(y) + 28)
                return std::erf(x);
            if (!std::isfinite(x + y) || std::abs(y) > 1000)
                return std::numeric_limits<double>::quiet_NaN();
            int n = 2 * int(16 + std::abs(y) * (std::abs(x) + std::abs(y)) * 12);
            double h = std::abs(y) / n, integral = 0;
            for (int i = 1; i <= n; ++i) {
                double t = i * h;
                integral += (i == n    ? 1
                             : (i & 1) ? 4
                                       : 2) *
                            std::exp((t - x) * (t + x)) * std::sin(2 * x * t);
            }
            return std::erf(x) + 2 * h * integral / (3 * std::sqrt(pi));
        },
        code);
}
double e_erf_imag(double x, double y) {
    // eCalc 2.3 exposes the first Fourier term here, including y/pi at x=0.
    return x == 0 ? y / pi : std::exp(-x * x) * std::sin(2 * x * y) / (2 * pi * x);
}
double e_hermite(i32 n, double x, i32 *code) {
    return polynomial(n, 2 * x, code,
                      [=](double k, double v, double u) { return 2 * (x * v - (k - 1) * u); });
}
double e_legendre(i32 n, double x, i32 *code) {
    return polynomial(
        n, x, code, [=](double k, double v, double u) { return ((2 * k - 1) * x * v - (k - 1) * u) / k; });
}
double e_laguerre(i32 n, double a, double x, i32 *code) {
    if (a <= -1) {
        *code = 4;
        return 0;
    }
    // The original checks a, then evaluates the ordinary Laguerre series.
    return polynomial(n, 1 - x, code, [=](double k, double v, double u) {
        return ((2 * k - 1 - x) * v - (k - 1) * u) / k;
    });
}
double e_jacobi(i32 n, double a, double b, double x, i32 *code) {
    if (n <= 0 || n > 1000000) {
        *code = n == 0 ? 1 : 3;
        return 0;
    }
    if (a <= -1 || b <= -1) {
        *code = 4;
        return 0;
    }
    return evaluate([=] { return boost::math::jacobi(unsigned(n), a, b, x); }, code);
}
double e_chebyshev(i32 n, double x, i32 *code) {
    return polynomial(n, x, code, [=](double, double v, double u) { return 2 * x * v - u; });
}
}
