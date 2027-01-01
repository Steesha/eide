#include "numeric.hpp"

using namespace e::rt;
using namespace e::rt::math;
namespace {
struct Calculator : NativeObject {
    Calculator *clone() const override { return new Calculator; }
};

// Gauss-Jordan elimination with scaled partial pivoting. Only publish the
// inverse and the solution after all pivots have succeeded.
bool invert(Values a, int n, Values &inverse, double &det) {
    Values scale(n);
    inverse.assign(n * n, 0);
    det = 1;
    for (int i = 0; i < n; ++i) {
        inverse[i * n + i] = 1;
        for (int j = 0; j < n; ++j)
            scale[i] = std::max(scale[i], std::abs(a[i * n + j]));
        if (!scale[i])
            return false;
    }
    for (int j = 0; j < n; ++j) {
        int pivot = j;
        for (int i = j + 1; i < n; ++i)
            if (std::abs(a[i * n + j]) / scale[i] > std::abs(a[pivot * n + j]) / scale[pivot])
                pivot = i;
        if (std::abs(a[pivot * n + j]) <= scale[pivot] * n * std::numeric_limits<double>::epsilon())
            return false;
        if (pivot != j) {
            for (int k = 0; k < n; ++k) {
                std::swap(a[j * n + k], a[pivot * n + k]);
                std::swap(inverse[j * n + k], inverse[pivot * n + k]);
            }
            std::swap(scale[j], scale[pivot]);
            det = -det;
        }
        double d = a[j * n + j];
        det *= d;
        for (int k = 0; k < n; ++k) {
            a[j * n + k] /= d;
            inverse[j * n + k] /= d;
        }
        for (int i = 0; i < n; ++i)
            if (i != j) {
                double f = a[i * n + j];
                if (!f)
                    continue;
                for (int k = 0; k < n; ++k) {
                    a[i * n + k] -= f * a[j * n + k];
                    inverse[i * n + k] -= f * inverse[j * n + k];
                }
            }
    }
    return finiteValues(inverse);
}
void rotate(double &x, double &y, double c, double s) {
    double tmp = c * x + s * y;
    y = c * y - s * x;
    x = tmp;
}
} // namespace

extern "C" {
Object *e_science_new() {
    return new Calculator;
}
Array *e_matrix_mul(Array *a, Array *b) {
    int n = rows(a), m = cols(a), p = cols(b);
    if (!n || !p || m != rows(b) || i64(n) * p > 32000000)
        return create();
    auto result = create(n, p);
    for (int i = 0; i < n; ++i)
        for (int k = 0; k < m; ++k) {
            double factor = get(a, i * m + k);
            for (int j = 0; j < p; ++j)
                set(result, i * p + j, get(result, i * p + j) + factor * get(b, k * p + j));
        }
    return result;
}
Array *e_matrix_inverse(Array *a) {
    int n = rows(a);
    Values result;
    double det;
    if (!n || n != cols(a) || !invert(read(a), n, result, det))
        return create();
    auto out = create(n, n);
    write(out, result);
    return out;
}
void e_matrix_eigen(Array *input, Array *values, Array *vectors, i32 *limit, bool *converged) {
    int n = rows(input), sweeps = *limit;
    *limit = 0;
    *converged = false;
    if (!n || cols(input) != n || length(values) != n || rows(vectors) != n || cols(vectors) != n ||
        vectors == input || sweeps <= 0)
        return;
    auto a = read(input);
    if (!finiteValues(a))
        return;
    Values v(n * n), eigen(n);
    double scale = 0;
    for (int i = 0; i < n; ++i) {
        v[i * n + i] = 1;
        for (int j = 0; j < n; ++j)
            scale = std::max(scale, std::abs(a[i * n + j]));
    }
    double tolerance = scale * 1.e-10;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            if (std::abs(a[i * n + j] - a[j * n + i]) > tolerance)
                return;
    // The legacy API counts a final sweep which finds no rotations and
    // exposes the transformed matrix through the first argument.
    while (*limit < sweeps) {
        ++*limit;
        bool changed = false;
        for (int p = 0; p < n; ++p)
            for (int q = p + 1; q < n; ++q) {
                double x = a[p * n + p], y = a[q * n + q], z = a[p * n + q];
                if (std::abs(z) <= tolerance)
                    continue;
                double tau = (x - y) / (2 * z);
                double t = std::copysign(1., tau) / (std::abs(tau) + std::hypot(1., tau));
                double c = 1. / std::hypot(1., t), s = c * t;
                for (int i = 0; i < n; ++i) {
                    if (i != p && i != q) {
                        rotate(a[i * n + p], a[i * n + q], c, s);
                        a[p * n + i] = a[i * n + p];
                        a[q * n + i] = a[i * n + q];
                    }
                    rotate(v[i * n + p], v[i * n + q], c, s);
                }
                a[p * n + p] = x + t * z;
                a[q * n + q] = y - t * z;
                a[p * n + q] = a[q * n + p] = 0;
                changed = true;
            }
        if (!changed) {
            *converged = true;
            break;
        }
    }
    for (int i = 0; i < n; ++i)
        eigen[i] = a[i * n + i];
    write(values, eigen);
    write(vectors, v);
    write(input, a);
}
i32 e_linear_solve(Array *a, Array *y, Array *x, Array *inverse, double *det) {
    int n = rows(a);
    if (!n || n > 50 || n != cols(a) || length(y) != n || length(x) != n || rows(inverse) != n ||
        cols(inverse) != n)
        return 0;
    Values inv, solution(n);
    double determinant;
    if (!invert(read(a), n, inv, determinant)) {
        *det = 0;
        return 0;
    }
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            solution[i] += inv[i * n + j] * get(y, j);
    if (!finiteValues(solution))
        return 0;
    write(inverse, inv);
    write(y, solution);
    write(x, solution);
    *det = determinant;
    return 1;
}
}
