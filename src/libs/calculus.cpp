#include "numeric.hpp"
#include <utility>

using namespace e::rt;
using namespace e::rt::math;
namespace {
// Simpson 1/3 for pairs of intervals, with a final 3/8 panel for an
// odd interval count. Both endpoints are inclusive and zero based.
template <class F> double integrate(int count, double dx, F sample) {
    if (count == 1)
        return dx * (sample(0) + sample(1)) / 2;
    int end = count % 2 ? count - 3 : count;
    double value = 0;
    for (int k = 0; k < end; k += 2)
        value += (sample(k) + 4 * sample(k + 1) + sample(k + 2)) / 3;
    if (end != count)
        value += 3 * (sample(end) + 3 * sample(end + 1) + 3 * sample(end + 2) + sample(end + 3)) / 8;
    return value * dx;
}

double rk4(double x, double y, double step) {
    auto f = [](double x, double y) {
        return y + std::exp(2 * x);
    };
    double k1 = step * f(x, y);
    double k2 = step * f(x + step / 2, y + k1 / 2);
    double k3 = step * f(x + step / 2, y + k2 / 2);
    double k4 = step * f(x + step, y + k3);
    return y + (k1 + 2 * k2 + 2 * k3 + k4) / 6;
}

// Parse once to a compact postfix expression: integration can require
// thousands of evaluations, and the input is data, never host code.
class Integrand {
    enum Op {
        Number,
        Variable,
        Add,
        Sub,
        Mul,
        Div,
        Power,
        Negative,
        Sin,
        Cos,
        Tan,
        Asin,
        Acos,
        Atan,
        Sinh,
        Cosh,
        Tanh,
        Exp,
        Sqrt,
        Log,
        Ln,
        Abs,
        Floor,
        Ceil,
        Atan2,
        Min,
        Max,
        Mod
    };
    struct Instruction {
        Op code;
        double value;
    };
    QVector<Instruction> program;
    Values stack;
    QString text;
    int pos = 0, slotsUsed = 0, maxSlots = 0;
    int budget = 32000000;
    void space() {
        while (pos < text.size() && text[pos].isSpace())
            ++pos;
    }
    bool take(QChar c) {
        space();
        if (pos == text.size() || text[pos] != c)
            return false;
        ++pos;
        return true;
    }
    void push(Op op, double value = 0) {
        if (op == Number || op == Variable)
            maxSlots = std::max(maxSlots, ++slotsUsed);
        else if ((op >= Add && op <= Power) || op >= Atan2)
            --slotsUsed;
        program.append({op, value});
    }
    bool expression(int depth, int priority = 0) {
        if (depth > 96 || !primary(depth))
            return false;
        while (true) {
            space();
            if (pos == text.size())
                break;
            Op op;
            int p;
            switch (text[pos].unicode()) {
                case '+':
                    op = Add;
                    p = 1;
                    break;
                case '-':
                    op = Sub;
                    p = 1;
                    break;
                case '*':
                    op = Mul;
                    p = 2;
                    break;
                case '/':
                    op = Div;
                    p = 2;
                    break;
                case '^':
                    op = Power;
                    p = 4;
                    break;
                default:
                    return true;
            }
            if (p < priority)
                break;
            ++pos;
            if (!expression(depth + 1, p + (op != Power)))
                return false;
            push(op);
        }
        return true;
    }
    bool primary(int depth) {
        if (take('+'))
            return expression(depth + 1, 3);
        if (take('-')) {
            if (!expression(depth + 1, 3))
                return false;
            push(Negative);
            return true;
        }
        if (take('('))
            return expression(depth + 1) && take(')');
        if (pos == text.size())
            return false;
        int start = pos;
        if (text[pos].isDigit() || text[pos] == '.') {
            while (pos < text.size() && text[pos].isDigit())
                ++pos;
            if (pos < text.size() && text[pos] == '.') {
                ++pos;
                while (pos < text.size() && text[pos].isDigit())
                    ++pos;
            }
            if (pos < text.size() && text[pos] == 'e') {
                ++pos;
                if (pos < text.size() && (text[pos] == '+' || text[pos] == '-'))
                    ++pos;
                while (pos < text.size() && text[pos].isDigit())
                    ++pos;
            }
            bool ok = false;
            double value = text.mid(start, pos - start).toDouble(&ok);
            if (!ok || !std::isfinite(value))
                return false;
            push(Number, value);
            return true;
        }
        while (pos < text.size() && text[pos].isLetterOrNumber())
            ++pos;
        auto name = text.mid(start, pos - start);
        if (name == "x") {
            push(Variable);
            return true;
        }
        if (name == "pi" || name == "π") {
            push(Number, std::acos(-1.));
            return true;
        }
        if (name == "e") {
            push(Number, std::exp(1.));
            return true;
        }
        static const QMap<QString, Op> functions{
            {"sin", Sin},   {"cos", Cos},     {"tan", Tan},   {"asin", Asin}, {"acos", Acos},
            {"atan", Atan}, {"sinh", Sinh},   {"cosh", Cosh}, {"tanh", Tanh}, {"exp", Exp},
            {"sqrt", Sqrt}, {"log", Log},     {"log10", Log}, {"ln", Ln},     {"abs", Abs},
            {"fabs", Abs},  {"floor", Floor}, {"ceil", Ceil}, {"pow", Power}, {"atan2", Atan2},
            {"min", Min},   {"max", Max},     {"fmod", Mod}};
        auto it = functions.constFind(name);
        if (it == functions.cend() || !take('(') || !expression(depth + 1))
            return false;
        if ((it.value() == Power || it.value() >= Atan2) && (!take(',') || !expression(depth + 1)))
            return false;
        if (!take(')'))
            return false;
        push(it.value());
        return true;
    }
    double eval(double x) {
        budget -= program.size();
        if (budget < 0)
            return std::numeric_limits<double>::quiet_NaN();
        int top = 0;
        for (const auto &op : std::as_const(program)) {
            if (op.code == Number || op.code == Variable) {
                stack[top++] = op.code == Number ? op.value : x;
                continue;
            }
            double rhs = 0;
            if ((op.code >= Add && op.code <= Power) || op.code >= Atan2)
                rhs = stack[--top];
            double &a = stack[top - 1];
            switch (op.code) {
                case Add:
                    a += rhs;
                    break;
                case Sub:
                    a -= rhs;
                    break;
                case Mul:
                    a *= rhs;
                    break;
                case Div:
                    a /= rhs;
                    break;
                case Negative:
                    a = -a;
                    break;
                case Power:
                    a = std::pow(a, rhs);
                    break;
                case Sin:
                    a = std::sin(a);
                    break;
                case Cos:
                    a = std::cos(a);
                    break;
                case Tan:
                    a = std::tan(a);
                    break;
                case Asin:
                    a = std::asin(a);
                    break;
                case Acos:
                    a = std::acos(a);
                    break;
                case Atan:
                    a = std::atan(a);
                    break;
                case Sinh:
                    a = std::sinh(a);
                    break;
                case Cosh:
                    a = std::cosh(a);
                    break;
                case Tanh:
                    a = std::tanh(a);
                    break;
                case Exp:
                    a = std::exp(a);
                    break;
                case Sqrt:
                    a = std::sqrt(a);
                    break;
                case Ln:
                    a = std::log(a);
                    break;
                case Log:
                    a = std::log10(a);
                    break;
                case Abs:
                    a = std::abs(a);
                    break;
                case Floor:
                    a = std::floor(a);
                    break;
                case Ceil:
                    a = std::ceil(a);
                    break;
                case Atan2:
                    a = std::atan2(a, rhs);
                    break;
                case Min:
                    a = std::min(a, rhs);
                    break;
                case Max:
                    a = std::max(a, rhs);
                    break;
                case Mod:
                    a = std::fmod(a, rhs);
                    break;
                default:
                    break;
            }
            if (!std::isfinite(a))
                return std::numeric_limits<double>::quiet_NaN();
        }
        return stack.front();
    }
    double refine(double a, double b, double left, double center, double right, double area, double eps,
                  int depth) {
        double m = (a + b) / 2, f = eval((a + m) / 2), g = eval((m + b) / 2);
        double l = (m - a) * (left + 4 * f + center) / 6, r = (b - m) * (center + 4 * g + right) / 6;
        double err = l + r - area;
        if (!std::isfinite(err))
            return std::numeric_limits<double>::quiet_NaN();
        if (depth >= 3 && std::abs(err) <= 15 * eps)
            return l + r + err / 15;
        if (depth >= 36 || m == a || m == b)
            return std::numeric_limits<double>::quiet_NaN();
        double v = refine(a, m, left, f, center, l, eps / 2, depth + 1);
        if (!std::isfinite(v))
            return v;
        return v + refine(m, b, center, g, right, r, eps / 2, depth + 1);
    }

public:
    bool calculate(QString source, double a, double b, double eps, double *out) {
        if (eps <= 0 || !std::isfinite(eps) || !std::isfinite(a + b) || source.size() > 16384)
            return false;
        text = source.normalized(QString::NormalizationForm_KC)
                   .toLower()
                   .replace("×", "*")
                   .replace("÷", "/")
                   .replace("−", "-");
        if (!expression(0) || pos != text.size() || slotsUsed != 1)
            return false;
        stack.resize(maxSlots);
        double left = eval(a), center = eval((a + b) / 2), right = eval(b);
        double area = (b - a) * (left + 4 * center + right) / 6;
        if (!std::isfinite(area))
            return false;
        double result = a == b ? 0 : refine(a, b, left, center, right, area, eps, 0);
        if (!std::isfinite(result))
            return false;
        *out = result;
        return true;
    }
};
} // namespace

extern "C" {
double e_sample_integral(Array *samples, double dx, i32 lo, i32 hi) {
    if (lo < 0 || lo >= hi || hi >= length(samples))
        return 0;
    return integrate(hi - lo, dx, [&](int k) { return get(samples, lo + k); });
}
double e_exp_integral(i32 count, double lo, double hi) {
    if (count <= 0 || count > 32000000 || lo >= hi)
        return 0;
    double dx = (hi - lo) / count;
    return integrate(count, dx, [&](int i) { return std::exp(lo + i * dx); });
}
i32 e_first_order(double x, double y, double goal, double eps, double step, double minimum, double *result,
                  bool *ok) {
    *ok = false;
    if (!(step > 0 && minimum > 0 && eps > 0) || !std::isfinite(x + y + goal + step + minimum + eps))
        return 0;
    *result = y;
    for (int i = 0; i < 1000000 && x != goal; ++i) {
        double h = std::copysign(std::min(step, std::abs(goal - x)), goal - x);
        if (step < minimum || x + h == x)
            return 1;
        double full = rk4(x, y, h);
        double halves = rk4(x + h / 2, rk4(x, y, h / 2), h / 2);
        double error = (halves - full) / 15;
        if (!std::isfinite(error))
            return 0;
        double tolerance = eps * std::abs(h);
        if (std::abs(error) > tolerance) {
            step /= 2;
            continue;
        }
        y = halves + error;
        *result = y;
        x = h == goal - x ? goal : x + h;
        if (std::abs(error) < tolerance / 32)
            step *= 2;
    }
    *ok = x == goal;
    return 1;
}
i32 e_integral_expression(Object *input, double hi, double lo, double eps, double *result) {
    return Integrand{}.calculate(str(input), lo, hi, eps, result);
}
}
