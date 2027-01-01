#include "numeric.hpp"
#include <numeric>

using namespace e::rt;
using namespace e::rt::math;
namespace {
// Householder QR keeps the condition number of the design matrix rather
// than squaring it through the normal equations. Reuse R for error bars.
bool leastSquares(Values a, Values y, int n, int p, Values &coef, Values &deviation) {
    Values scale(p);
    for (int j = 0; j < p; ++j) {
        for (int i = 0; i < n; ++i)
            scale[j] = std::hypot(scale[j], a[i * p + j]);
        if (!std::isfinite(scale[j]) || !scale[j])
            return false;
        for (int i = 0; i < n; ++i)
            a[i * p + j] /= scale[j];
    }
    for (int j = 0; j < p; ++j) {
        double norm = 0;
        for (int i = j; i < n; ++i)
            norm = std::hypot(norm, a[i * p + j]);
        if (norm <= n * std::numeric_limits<double>::epsilon())
            return false;
        double alpha = -std::copysign(norm, a[j * p + j]);
        a[j * p + j] -= alpha;
        double factor = -1. / (alpha * a[j * p + j]);
        for (int k = j + 1; k < p; ++k) {
            double prod = 0;
            for (int i = j; i < n; ++i)
                prod += a[i * p + j] * a[i * p + k];
            for (int i = j; i < n; ++i)
                a[i * p + k] -= prod * factor * a[i * p + j];
        }
        double prod = 0;
        for (int i = j; i < n; ++i)
            prod += a[i * p + j] * y[i];
        for (int i = j; i < n; ++i)
            y[i] -= prod * factor * a[i * p + j];
        a[j * p + j] = alpha;
    }
    auto backSubstitute = [&](Values &rhs) {
        for (int i = p - 1; i >= 0; --i) {
            for (int j = i + 1; j < p; ++j)
                rhs[i] -= a[i * p + j] * rhs[j];
            rhs[i] /= a[i * p + i];
        }
    };
    backSubstitute(y);
    Values col(p);
    for (int j = 0; j < p; ++j) {
        coef[j] = y[j] / scale[j];
        std::fill(col.begin(), col.end(), 0.);
        col[j] = 1;
        backSubstitute(col);
        for (int i = 0; i <= j; ++i)
            deviation[i] = std::hypot(deviation[i], col[i] / scale[i]);
    }
    return finiteValues(coef) && finiteValues(deviation);
}

i32 fit(Array *x, Array *y, Array *coefficients, Array *fitted, Array *residual, double *se, Array *errors,
        double *r2, double *r, i32 *singular, bool polynomial) {
    *singular = 0;
    int n = length(y), p = length(coefficients);
    if (p < 1 || n <= p || length(errors) != p || length(fitted) != n || length(residual) != n ||
        i64(n) * p > 32000000 || (polynomial ? length(x) != n : (rows(x) != n || cols(x) != p)))
        return 0;
    Values design;
    if (polynomial) {
        design.resize(n * p);
        for (int i = 0; i < n; ++i) {
            design[i * p] = 1;
            for (int j = 1; j < p; ++j)
                design[i * p + j] = design[i * p + j - 1] * get(x, i);
        }
    } else
        design = read(x);
    auto observed = read(y);
    Values c(p), deviation(p), predicted(n), diff(n);
    if (!leastSquares(design, observed, n, p, c, deviation)) {
        *singular = 1;
        return 0;
    }
    double mean = std::accumulate(observed.begin(), observed.end(), 0.) / n;
    double sse = 0, total = 0, scale = 0;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < p; ++j)
            predicted[i] += c[j] * design[i * p + j];
        diff[i] = predicted[i] - observed[i];
        sse += diff[i] * diff[i];
        total += (observed[i] - mean) * (observed[i] - mean);
        scale += observed[i] * observed[i];
    }
    if (!std::isfinite(sse) || !std::isfinite(total))
        return 0;
    if (sse <= scale * std::pow(n * std::numeric_limits<double>::epsilon(), 2))
        sse = 0;
    *se = std::sqrt(sse / (n - p));
    *r2 = total > 0 ? 1 - sse / total : double(sse == 0);
    *r = std::sqrt(std::max(*r2, 0.));
    for (auto &v : deviation)
        v *= *se;
    write(coefficients, c);
    write(fitted, predicted);
    write(residual, diff);
    write(errors, deviation);
    return 1;
}
} // namespace

extern "C" {
i32 e_regress(Array *x, Array *y, Array *coefficients, Array *fitted, Array *residual, double *se,
              Array *errors, double *r2, double *r, i32 *singular) {
    return fit(x, y, coefficients, fitted, residual, se, errors, r2, r, singular, false);
}
i32 e_fit_curve(Array *x, Array *y, Array *coefficients, Array *fitted, Array *residual, double *se,
                Array *errors, double *r2, double *r, i32 *singular) {
    return fit(x, y, coefficients, fitted, residual, se, errors, r2, r, singular, true);
}

i32 e_spline(Array *xs, Array *ys, Array *coefficients) {
    int n = length(xs);
    if (n < 2 || length(ys) != n || rows(coefficients) != n || cols(coefficients) != 4)
        return 0;
    auto x = read(xs), y = read(ys);
    if (!finiteValues(x) || !finiteValues(y))
        return 0;
    // eCalc returns n coefficient rows. Its last segment ends at the
    // origin, which also affects the penultimate interval's curvature.
    x.push_back(0);
    y.push_back(0);
    Values h(n), slope(n), c(n + 1), upper(n);
    for (int i = 0; i < n; ++i) {
        h[i] = x[i + 1] - x[i];
        if (i < n - 1 && h[i] <= 0)
            return 0;
        if (h[i])
            slope[i] = (y[i + 1] - y[i]) / h[i];
    }
    for (int i = 1; i < n; ++i) {
        if (!h[i])
            break;
        double d = 2 * (h[i - 1] + h[i]) - h[i - 1] * upper[i - 1];
        if (!d)
            break;
        upper[i] = h[i] / d;
        c[i] = (3 * (slope[i] - slope[i - 1]) - h[i - 1] * c[i - 1]) / d;
    }
    for (int i = n - 2; i >= 0; --i)
        c[i] -= upper[i] * c[i + 1];
    if (!finiteValues(c))
        return 0;
    for (int i = 0; i < n; ++i) {
        set(coefficients, 4 * i, y[i]);
        set(coefficients, 4 * i + 1, slope[i] - h[i] * (2 * c[i] + c[i + 1]) / 3);
        set(coefficients, 4 * i + 2, c[i]);
        set(coefficients, 4 * i + 3, h[i] ? (c[i + 1] - c[i]) / (3 * h[i]) : 0);
    }
    return 1;
}
i32 e_interpolate(Array *xs, Array *coefficients, double x, double *y) {
    int n = length(xs);
    if (n < 2 || rows(coefficients) != n || cols(coefficients) != 4 ||
        !(get(xs, 0) <= x && x <= get(xs, n - 1)))
        return 0;
    int lo = 0, hi = n;
    while (lo + 1 < hi) {
        int mid = (lo + hi) / 2;
        if (get(xs, mid) <= x)
            lo = mid;
        else
            hi = mid;
    }
    double dx = x - get(xs, lo), v = 0;
    for (int j = 3; j >= 0; --j)
        v = v * dx + get(coefficients, 4 * lo + j);
    *y = v;
    return 1;
}

i32 e_statistics(Array *data, Array *minimum, Array *maximum, Array *range, Array *sum, Array *average,
                 Array *variance, Array *deviation, Array *errorOfMean, Array *mode) {
    int n = rows(data), m = cols(data);
    if (!n || m < 2)
        return 0;
    for (auto output : {minimum, maximum, range, sum, average, variance, deviation, errorOfMean, mode})
        if (length(output) != n)
            return 0;
    Values v(m);
    for (int j = 0; j < n; ++j) {
        double total = 0, mean = 0, squares = 0;
        for (int i = 0; i < m; ++i) {
            double x = v[i] = get(data, i * n + j);
            if (!std::isfinite(x))
                return 0;
            total += x;
            double delta = x - mean;
            mean += delta / (i + 1);
            squares += delta * (x - mean);
        }
        std::sort(v.begin(), v.end());
        double var = squares / (m - 1);
        set(minimum, j, v.front());
        set(maximum, j, v.back());
        set(range, j, v.back() - v.front());
        set(sum, j, total);
        set(average, j, mean);
        set(variance, j, var);
        set(deviation, j, std::sqrt(var));
        set(errorOfMean, j, std::sqrt(var / m));
        // The SDK calls this output 众数值. eCalc 2.3 actually picks the
        // central entry or the upper pair, including a zero past a pair of two.
        double middle = v[m / 2];
        if (!(m & 1))
            middle = (middle + (m > 2 ? v[m / 2 + 1] : 0)) / 2;
        set(mode, j, middle);
    }
    return 1;
}
}
