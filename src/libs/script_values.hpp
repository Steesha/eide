#pragma once
#include "script_ast.hpp"
#include <cmath>
#include <limits>

namespace e::rt::script {
using Value = QVariant;
using Args = QVariantList;
inline bool null(const Value &v) {
    return v.userType() == QMetaType::Nullptr;
}
inline bool text(const Value &v) {
    return v.type() == QVariant::String;
}
inline bool boolean(const Value &v) {
    return v.type() == QVariant::Bool;
}
inline QString decimal(double n) {
    if (std::isnan(n))
        return "NaN";
    if (!std::isfinite(n))
        return n < 0 ? "-Infinity" : "Infinity";
    if (n == 0)
        return "0";
    return QString::number(n, 'g', 15);
}
// The SDK returns the integer representation of VARIANT_BOOL to the caller.
// Inside the script, string conversion follows the selected language instead.
inline QString result(const Value &v) {
    if (!v.isValid() || null(v))
        return {};
    if (boolean(v))
        return v.toBool() ? "-1" : "0";
    return text(v) ? v.toString() : decimal(v.toDouble());
}
class Scalars {
protected:
    Budget &budget;
    bool vb;
    int line = 1;
    [[noreturn]] void error(const QString &reason) const { fail(line, reason); }
    QString checked(const QString &s) {
        budget.text(line, s.size());
        return s;
    }
    QString str(const Value &v) {
        if (!v.isValid())
            return vb ? "" : "undefined";
        if (null(v))
            return vb ? "" : "null";
        if (boolean(v))
            return vb ? (v.toBool() ? "True" : "False") : (v.toBool() ? "true" : "false");
        return checked(result(v));
    }
    double number(const Value &v) {
        if (!v.isValid())
            return vb ? 0. : qQNaN();
        if (null(v))
            return 0.;
        if (boolean(v))
            return v.toBool() ? (vb ? -1. : 1.) : 0.;
        if (!text(v))
            return v.toDouble();
        auto s = checked(v.toString()).trimmed();
        if (s.isEmpty() && !vb)
            return 0.;
        bool ok = false;
        if (!vb && s.startsWith("0x", Qt::CaseInsensitive)) {
            auto x = s.mid(2).toULongLong(&ok, 16);
            if (ok)
                return double(x);
        }
        auto x = s.toDouble(&ok);
        if (!ok && vb)
            error("文本不能转换为数值");
        return ok ? x : qQNaN();
    }
    static qint32 bits(double n) {
        if (!std::isfinite(n))
            return 0;
        auto r = std::fmod(std::trunc(n), 4294967296.);
        return qint32(r < -2147483648. ? r + 4294967296. : r >= 2147483648. ? r - 4294967296. : r);
    }
    int integer(const Value &v) {
        double n = number(v);
        return std::isnan(n) ? 0 : int(qBound(-2147483647., n, 2147483647.));
    }
    bool truth(const Value &v) {
        if (null(v) || !v.isValid())
            return false;
        if (text(v)) {
            if (!vb)
                return !v.toString().isEmpty();
            auto s = checked(v.toString()).trimmed().toLower();
            if (s == "true")
                return true;
            if (s == "false")
                return false;
        }
        auto n = number(v);
        return n != 0 && !std::isnan(n);
    }
    Value unary(const QString &op, const Value &v) {
        if (op == "typeof") {
            if (!v.isValid())
                return "undefined";
            if (null(v))
                return "object";
            return text(v) ? "string" : boolean(v) ? "boolean" : "number";
        }
        if (op == "!" || (op == "not" && boolean(v)))
            return !truth(v);
        auto n = number(v);
        if (op == "~" || op == "not")
            return double(~bits(n));
        return op == "-" ? -n : n;
    }
    Value binary(const QString &op, const Value &x, const Value &y) {
        if ((vb && op == "&") || (op == "+" && (vb ? (text(x) && text(y)) : (text(x) || text(y)))))
            return checked(str(x) + str(y));
        bool eq = op == "=" || op == "==" || op == "===" || op == "!=" || op == "!==" || op == "<>";
        if (eq || op == "<" || op == ">" || op == "<=" || op == ">=") {
            bool same = false;
            if (eq && (op == "===" || op == "!==") && x.userType() != y.userType())
                same = false;
            else if (eq && (!x.isValid() || !y.isValid() || null(x) || null(y)))
                same = (!x.isValid() || null(x)) && (!y.isValid() || null(y));
            else {
                double a, b;
                if (text(x) && text(y)) {
                    a = QString::compare(str(x), str(y));
                    b = 0;
                } else {
                    a = number(x);
                    b = number(y);
                }
                if (op == "<")
                    return a < b;
                if (op == ">")
                    return a > b;
                if (op == "<=")
                    return a <= b;
                if (op == ">=")
                    return a >= b;
                same = a == b;
            }
            return (op == "!=" || op == "!==" || op == "<>") ? !same : same;
        }
        if (vb && boolean(x) && boolean(y)) {
            if (op == "and")
                return x.toBool() && y.toBool();
            if (op == "or")
                return x.toBool() || y.toBool();
            if (op == "xor")
                return x.toBool() != y.toBool();
        }
        auto a = number(x), b = number(y);
        if (op == "+")
            return a + b;
        if (op == "-")
            return a - b;
        if (op == "*")
            return a * b;
        if (op == "**" || (vb && op == "^"))
            return std::pow(a, b);
        if (vb && (op == "mod" || op == "\\")) {
            a = std::nearbyint(a);
            b = std::nearbyint(b);
            if (!b)
                error("除数不能为零");
            return op == "mod" ? std::fmod(a, b) : std::trunc(a / b);
        }
        if (op == "/") {
            if (vb && !b)
                error("除数不能为零");
            return a / b;
        }
        if (op == "%")
            return std::fmod(a, b);
        auto u = bits(a), v = bits(b);
        if (op == "&" || op == "and")
            return double(u & v);
        if (op == "|" || op == "or")
            return double(u | v);
        if (op == "^" || op == "xor")
            return double(u ^ v);
        int shift = v & 31;
        if (op == "<<")
            return double(bits(quint32(u) << shift));
        if (op == ">>")
            return double(u >> shift);
        if (op == ">>>")
            return double(quint32(u) >> shift);
        error("不支持运算符 " + op);
    }
    void count(const Args &args, int min, int max = -1) const {
        if (args.size() < min || args.size() > (max < 0 ? min : max))
            error("函数参数数量不匹配");
    }
    // Literal replacement only. Preflight expansions before constructing the
    // output, including strings that match at every character.
    QString replace(const QString &s, const QString &from, const QString &to, bool all) {
        if (from.isEmpty())
            return all ? s : checked(to + s);
        QString out;
        int p = 0;
        while (true) {
            auto next = s.indexOf(from, p);
            if (next < 0)
                break;
            budget.tick(line);
            int length = next - p + to.size();
            if (out.size() + length > maxText)
                error("替换结果过长");
            out += s.midRef(p, next - p);
            out += to;
            p = next + from.size();
            if (!all)
                break;
        }
        return checked(out + s.mid(p));
    }
    Value math(const QString &key, const Args &args) {
        if (!vb && (key == "min" || key == "max")) {
            double best = key == "min" ? qInf() : -qInf();
            for (auto &v : args) {
                auto n = number(v);
                if (std::isnan(n))
                    return n;
                best = key == "min" ? qMin(best, n) : qMax(best, n);
            }
            return best;
        }
        if (!vb && (key == "pow" || key == "atan2")) {
            count(args, 2);
            auto a = number(args[0]), b = number(args[1]);
            return key == "pow" ? std::pow(a, b) : std::atan2(a, b);
        }
        if (vb && key == "round") {
            count(args, 1, 2);
            auto digits = integer(args.value(1));
            if (digits < 0 || digits > 15)
                error("小数位数不正确");
            auto scale = std::pow(10., digits);
            return std::nearbyint(number(args[0]) * scale) / scale;
        }
        count(args, 1);
        auto n = number(args[0]);
        if (key == "abs")
            return std::abs(n);
        if (key == "sin")
            return std::sin(n);
        if (key == "cos")
            return std::cos(n);
        if (key == "tan")
            return std::tan(n);
        if (key == "log")
            return std::log(n);
        if (key == "exp")
            return std::exp(n);
        if (vb) {
            if (key == "int")
                return std::floor(n);
            if (key == "fix")
                return std::trunc(n);
            if (key == "sgn")
                return n == 0 ? 0. : n > 0 ? 1. : -1.;
            if (key == "atn")
                return std::atan(n);
            if (key == "sqr")
                return std::sqrt(n);
        } else {
            if (key == "sqrt")
                return std::sqrt(n);
            if (key == "floor")
                return std::floor(n);
            if (key == "ceil")
                return std::ceil(n);
            if (key == "trunc")
                return std::trunc(n);
            if (key == "round")
                return std::floor(n + .5);
            if (key == "asin")
                return std::asin(n);
            if (key == "acos")
                return std::acos(n);
            if (key == "atan")
                return std::atan(n);
        }
        error("不支持的数学函数 " + key);
    }
    Value mathConstant(const QString &key) const {
        if (key == "PI")
            return std::acos(-1.);
        if (key == "E")
            return std::exp(1.);
        if (key == "LN2")
            return std::log(2.);
        if (key == "LN10")
            return std::log(10.);
        if (key == "LOG2E")
            return std::log2(std::exp(1.));
        if (key == "LOG10E")
            return std::log10(std::exp(1.));
        if (key == "SQRT2")
            return std::sqrt(2.);
        if (key == "SQRT1_2")
            return std::sqrt(.5);
        error("不支持的数学常量 " + key);
    }
    Value method(const Value &v, const QString &key, const Args &args) {
        if (null(v) || !v.isValid())
            error("空值不能调用方法");
        if (key == "toString") {
            count(args, 0, 1);
            if (args.isEmpty())
                return str(v);
            auto base = integer(args[0]);
            auto n = number(v);
            if (base < 2 || base > 36 || std::abs(n) > 9007199254740991. || !std::isfinite(n))
                error("进制或数值错误");
            return QString::number(qint64(n), base);
        }
        if (key == "toFixed" && !text(v) && !boolean(v)) {
            count(args, 0, 1);
            auto digits = integer(args.value(0));
            if (digits < 0 || digits > 20)
                error("小数位数不正确");
            return QString::number(number(v), 'f', digits);
        }
        if (!text(v))
            error("此类型没有方法 " + key);
        auto s = str(v);
        if (key == "toUpperCase" || key == "toLowerCase" || key == "trim") {
            count(args, 0);
            if (key == "trim")
                return s.trimmed();
            return checked(key == "toUpperCase" ? s.toUpper() : s.toLower());
        }
        if (key == "concat") {
            for (auto &arg : args)
                s = checked(s + str(arg));
            return s;
        }
        if (key == "replace") {
            count(args, 2);
            return replace(s, str(args[0]), str(args[1]), false);
        }
        if (key == "indexOf" || key == "lastIndexOf" || key == "includes") {
            count(args, 1, 2);
            int start = args.size() == 1 && key == "lastIndexOf"
                            ? s.size()
                            : qBound(0, integer(args.value(1)), s.size());
            auto what = str(args[0]);
            int index = what.isEmpty()         ? start
                        : key == "lastIndexOf" ? s.lastIndexOf(what, qMin(start, s.size() - 1))
                                               : s.indexOf(what, start);
            if (key == "includes")
                return index >= 0;
            return double(index);
        }
        if (key == "charAt" || key == "charCodeAt") {
            count(args, 0, 1);
            int n = integer(args.value(0));
            bool valid = n >= 0 && n < s.size();
            if (key == "charAt")
                return valid ? s.mid(n, 1) : QString{};
            return valid ? double(s.at(n).unicode()) : qQNaN();
        }
        if (key == "slice" || key == "substring" || key == "substr") {
            count(args, 0, 2);
            auto offset = [&](int n) {
                return qBound(0, n < 0 && key != "substring" ? s.size() + n : n, s.size());
            };
            auto first = offset(integer(args.value(0)));
            if (args.size() < 2)
                return s.mid(first);
            auto second = integer(args.at(1));
            if (key == "substr")
                return s.mid(first, qBound(0, second, s.size() - first));
            auto last = offset(second);
            if (first > last && key == "substring")
                std::swap(first, last);
            return s.mid(first, qMax(0, last - first));
        }
        error("不支持的文本方法 " + key);
    }
    Value jsBuiltin(const QString &key, const Args &args) {
        if (key == "parseInt") {
            count(args, 1, 2);
            auto s = str(args[0]).trimmed();
            bool neg = s.startsWith('-');
            if (neg || s.startsWith('+'))
                s.remove(0, 1);
            int base = integer(args.value(1));
            if ((base == 0 || base == 16) && s.startsWith("0x", Qt::CaseInsensitive)) {
                base = 16;
                s.remove(0, 2);
            }
            if (!base)
                base = 10;
            if (base < 2 || base > 36)
                return qQNaN();
            double n = 0;
            int digits = 0;
            for (auto c : s) {
                auto ch = c.toLower().unicode();
                int digit = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'z' ? ch - 'a' + 10 : 36;
                if (digit >= base)
                    break;
                ++digits;
                n = n * base + digit;
            }
            return !digits ? qQNaN() : neg ? -n : n;
        }
        if (key == "parseFloat") {
            count(args, 1);
            auto s = str(args[0]).trimmed();
            int end = (s.startsWith('-') || s.startsWith('+')) ? 1 : 0;
            auto c = [&] {
                return end < s.size() ? s.at(end) : QChar{};
            };
            while (c().isDigit())
                ++end;
            if (c() == '.') {
                ++end;
                while (c().isDigit())
                    ++end;
            }
            if (c().toLower() == 'e') {
                int e = end++;
                if (c() == '+' || c() == '-')
                    ++end;
                if (!c().isDigit())
                    end = e;
                else
                    while (c().isDigit())
                        ++end;
            }
            return end ? number(s.left(end)) : qQNaN();
        }
        if (key == "isNaN" || key == "isFinite") {
            count(args, 1);
            return key == "isNaN" ? std::isnan(number(args[0])) : std::isfinite(number(args[0]));
        }
        if (key == "Number" || key == "Boolean" || key == "String") {
            count(args, 0, 1);
            if (key == "String")
                return args.isEmpty() ? QString{} : str(args[0]);
            if (key == "Boolean")
                return !args.isEmpty() && truth(args[0]);
            return args.isEmpty() ? 0. : number(args[0]);
        }
        error("未定义的函数 " + key);
    }
    Value vbBuiltin(const QString &key, const Args &args) {
        if (key == "replace") {
            count(args, 3);
            return replace(str(args[0]), str(args[1]), str(args[2]), true);
        }
        if (key == "instr" || key == "instrrev") {
            count(args, 2, 4);
            bool reverse = key == "instrrev";
            int offset = !reverse && args.size() > 2 ? 1 : 0;
            auto s = str(args[offset]), pattern = str(args[offset + 1]);
            auto mode = args.size() == 4 && truth(args[3]) ? Qt::CaseInsensitive : Qt::CaseSensitive;
            if (reverse) {
                int n = args.size() == 2 ? -1 : integer(args[2]);
                if (n == -1)
                    n = s.size();
                if (n < 1 || n > s.size())
                    return 0.;
                return double(s.left(n).lastIndexOf(pattern, -1, mode) + 1);
            }
            int n = offset ? integer(args[0]) : 1;
            return n < 1 ? 0. : double(s.indexOf(pattern, n - 1, mode) + 1);
        }
        if (key == "left" || key == "right" || key == "mid") {
            count(args, 2, key == "mid" ? 3 : 2);
            auto s = str(args[0]);
            auto n = integer(args[1]);
            if (n < 0 || (!n && key == "mid"))
                error("文本位置或长度无效");
            if (key == "left")
                return s.left(n);
            if (key == "right")
                return s.right(n);
            int length = args.size() == 3 ? integer(args[2]) : s.size();
            if (length < 0)
                error("文本长度无效");
            return s.mid(n - 1, qMin(length, s.size()));
        }
        if (key == "space" || key == "string") {
            count(args, key == "space" ? 1 : 2);
            int n = integer(args[0]);
            budget.text(line, n);
            QChar c = ' ';
            if (key == "string") {
                if (text(args[1])) {
                    auto chars = str(args[1]);
                    if (chars.isEmpty())
                        error("重复的文本不能为空");
                    c = chars.at(0);
                } else
                    c = QChar(ushort(integer(args[1])));
            }
            return QString(n, c);
        }
        if (key == "abs" || key == "sin" || key == "cos" || key == "tan" || key == "atn" || key == "sqr" ||
            key == "log" || key == "exp" || key == "int" || key == "fix" || key == "sgn" || key == "round")
            return math(key, args);
        count(args, 1);
        auto &v = args[0];
        if (key == "isempty")
            return !v.isValid();
        if (key == "isnull")
            return null(v);
        if (key == "cbool")
            return truth(v);
        if (key == "cdbl" || key == "csng")
            return number(v);
        if (key == "cint" || key == "clng" || key == "cbyte") {
            double n = std::nearbyint(number(v));
            if (!std::isfinite(n) || n < -2147483648. || n > 2147483647. ||
                (key == "cint" && (n < -32768 || n > 32767)) || (key == "cbyte" && (n < 0 || n > 255)))
                error("数值溢出");
            return n;
        }
        if (key == "hex")
            return QString::number(quint32(bits(number(v))), 16).toUpper();
        if (key == "chr" || key == "chrw")
            return QString(QChar(ushort(integer(v))));
        auto s = str(v);
        if (key == "isnumeric") {
            bool ok = false;
            s.toDouble(&ok);
            return ok;
        }
        if (key == "cstr")
            return s;
        if (key == "len")
            return double(s.size());
        if (key == "asc" || key == "ascw") {
            if (s.isEmpty())
                error("不能取空文本的字符码");
            return double(s.at(0).unicode());
        }
        if (key == "lcase")
            return checked(s.toLower());
        if (key == "ucase")
            return checked(s.toUpper());
        if (key == "trim")
            return s.trimmed();
        if (key == "ltrim") {
            int n = 0;
            while (n < s.size() && s.at(n).isSpace())
                ++n;
            return s.mid(n);
        }
        if (key == "rtrim") {
            int n = s.size();
            while (n && s.at(n - 1).isSpace())
                --n;
            return s.left(n);
        }
        if (key == "strreverse") {
            std::reverse(s.begin(), s.end());
            return s;
        }
        error("未定义的函数 " + key);
    }

public:
    Scalars(Budget &budget, bool vb) : budget(budget), vb(vb) {}
};
} // namespace e::rt::script
