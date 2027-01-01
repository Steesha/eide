#include "../rt_array.hpp"
#include "wide.hpp"
#include <algorithm>
#include <limits>
#include <memory>

using namespace e::rt;
namespace {
// RegEx searches an ANSI byte sequence. A one-to-one map to Latin-1 retains
// its byte offsets, including for slices starting inside multibyte text.
// DEELX instead addresses UTF-16 code units, even on its non-W entry points.
QString narrow(Object *value) {
    return QString::fromLatin1(ansiBytes(value));
}
Object *toAnsi(const QString &s) {
    return fromAnsi(s.toLatin1());
}
QString fromWide(Object *value) {
    return decodeWide(bytes(value));
}
Object *toWide(const QString &s) {
    return new Text(encodeWide(s));
}
struct Groups {
    QVector<int> index;
    QMap<QString, int> names;
    int number(const QString &key) const {
        bool numeric = false;
        int n = key.toInt(&numeric);
        return numeric ? n : names.value(key, -3);
    }
    int id(int n) const { return index.value(n, -1); }
    int size() const { return qMax(0, index.size() - 1); }
};
struct Match : NativeObject {
    bool valid = false;
    Groups groups;
    QVector<QPair<int, int>> ranges;
    QString subject;
    Match() = default;
    Match(const Groups &g, const QRegularExpressionMatch &m, const QString &text = {}, int base = 0)
        : valid(m.hasMatch()), groups(g), subject(text) {
        if (!valid)
            return;
        ranges.reserve(g.index.size());
        for (auto i : g.index) {
            int first = m.capturedStart(i), end = m.capturedEnd(i);
            ranges.append(qMakePair(first < 0 ? -1 : first + base, end < 0 ? -1 : end + base));
        }
    }
    Match *clone() const override { return new Match(*this); }
    int begin(int n) const { return n >= 0 && n < ranges.size() ? ranges[n].first : -1; }
    int end(int n) const { return n >= 0 && n < ranges.size() ? ranges[n].second : -1; }
    QString part(int n) const {
        int first = begin(n);
        return first < 0 ? QString{} : subject.mid(first, end(n) - first);
    }
};
Object *makeMatch() {
    return new Match;
}
struct Results {
    std::unique_ptr<Array> array = std::make_unique<Array>(true);
    explicit Results(bool matches = false) {
        if (matches)
            array->make = makeMatch;
    }
    void append(Object *value) {
        if (array->data.size() >= 32000000)
            error("正则表达式结果过多");
        array->data.emplace_back();
        array->data.back().object = value;
    }
    int size() const { return int(array->data.size()); }
    Object *take() {
        array->dims = {size()};
        return array.release();
    }
};
struct Search {
    QRegularExpressionMatchIterator iter;
    QVector<QRegularExpressionMatch> reversed;
    Search() = default;
    Search(const QRegularExpression &pattern, const QString &s, int offset, bool rtl) {
        if (offset > s.size())
            return;
        if (!rtl)
            iter = pattern.globalMatch(s, qMax(0, offset));
        else {
            auto it = pattern.globalMatch(s.left(qMax(0, offset)));
            while (it.hasNext())
                reversed.append(it.next());
        }
    }
    bool hasNext() const { return iter.hasNext() || !reversed.isEmpty(); }
    QRegularExpressionMatch next() {
        if (!reversed.isEmpty())
            return reversed.takeLast();
        if (iter.hasNext())
            return iter.next();
        return {};
    }
};
struct Regex : NativeObject {
    QString original, subject;
    Groups groups;
    QRegularExpression pattern;
    Search cursor;
    bool valid = false, rtl = false, multiline = true;
    QVariant property(const QString &key) const override {
        return key == "多行模式" ? QVariant(multiline) : QVariant{};
    }
    bool setProperty(const QString &key, const QVariant &value) override {
        if (key != "多行模式")
            return false;
        multiline = value.toBool();
        auto options = pattern.patternOptions();
        options.setFlag(QRegularExpression::MultilineOption, multiline);
        pattern.setPatternOptions(options);
        return true;
    }
    Regex *clone() const override { return new Regex(*this); }
    bool create(QString source, int flags, bool legacy) {
        valid = false;
        original.clear();
        subject.clear();
        cursor = {};
        groups = {};
        if (source.isEmpty())
            return false;
        QRegularExpression::PatternOptions options;
        if (flags & 1)
            options |= QRegularExpression::DotMatchesEverythingOption;
        if (flags & 2)
            options |= QRegularExpression::MultilineOption;
        if (flags & 8)
            options |= QRegularExpression::CaseInsensitiveOption;
        if (flags & 32)
            options |= QRegularExpression::ExtendedPatternSyntaxOption;
        rtl = (flags & 16) != 0;
        pattern = QRegularExpression("(*ANYCRLF)" + source, options);
        if (!pattern.isValid())
            return false;
        original = source;
        valid = true;
        // DEELX numbers the unnamed captures first, then the named captures
        // in source order. PCRE2 numbers both kinds in source order.
        auto names = pattern.namedCaptureGroups();
        groups.index.append(0);
        for (int i = 1; i <= pattern.captureCount(); ++i)
            if (legacy || names.value(i).isEmpty())
                groups.index.append(i);
        for (int i = 1; i <= pattern.captureCount(); ++i) {
            auto name = names.value(i);
            if (name.isEmpty())
                continue;
            if (!legacy)
                groups.index.append(i);
            groups.names.insert(name, legacy ? i : groups.index.size() - 1);
        }
        return true;
    }
    QRegularExpressionMatch full(const QString &s) const {
        if (!valid)
            return {};
        auto regex = pattern;
        auto body = pattern.pattern().mid(10);
        regex.setPattern("(*ANYCRLF)" + QRegularExpression::anchoredPattern(body));
        if (!regex.isValid())
            return {};
        return regex.match(s);
    }
    void search(const QString &s, int offset) {
        subject = s;
        cursor = valid ? Search(pattern, s, offset, rtl) : Search{};
    }
    Object *next() {
        auto m = cursor.next();
        // The SDK advances 搜索下一个 by the previous *end* offset, even
        // for right-to-left searches. A repeated end is also the stop
        // condition used by 搜索全部 to avoid adding duplicates.
        if (rtl && m.hasMatch())
            cursor.reversed = {m};
        return new Match(groups, m, subject);
    }
    Object *find(const QString &s, int offset) {
        search(s, offset);
        return next();
    }
    Object *all(const QString &s, int offset) {
        Results result(true);
        search(s, offset);
        while (cursor.hasNext()) {
            result.append(next());
            if (rtl)
                break;
        }
        return result.take();
    }
    Object *absolute(const QString &s) {
        subject = s;
        cursor = {};
        return new Match(groups, full(subject), subject);
    }
    QString slice(int begin, int end) const {
        if (begin < 0 || begin >= subject.size())
            return {};
        return end < begin ? subject.mid(begin) : subject.mid(begin, end - begin);
    }
};

// Both libraries use dollar references. RegEx also accepts conditional
// replacement sections, e.g. "(?1&lt;)(?2&gt;)" in its HTML example.
QString expand(const QString &format, const QString &source, const QRegularExpressionMatch &m,
               const Groups &groups, bool legacy, int depth = 0) {
    if (depth > 64)
        error("正则替换格式嵌套太深");
    QString result;
    auto capture = [&](int n) {
        auto id = groups.id(n);
        return id < 0 ? QString{} : m.captured(id);
    };
    for (int i = 0; i < format.size(); ++i) {
        auto c = format[i];
        if (i + 1 >= format.size()) {
            result += c;
            continue;
        }
        auto next = format.at(i + 1);
        if (c == '$') {
            if (next == '$') {
                result += '$';
                ++i;
                continue;
            }
            if (next == '&') {
                result += m.captured();
                ++i;
                continue;
            }
            if (next == '\x60') {
                result += source.left(m.capturedStart());
                ++i;
                continue;
            }
            if (next == '\'') {
                result += source.mid(m.capturedEnd());
                ++i;
                continue;
            }
            if (next == '_') {
                result += source;
                ++i;
                continue;
            }
            if (next == '+') {
                result += capture(groups.size());
                ++i;
                continue;
            }
            if (next == '{') {
                int close = format.indexOf('}', i + 2);
                if (close >= 0) {
                    auto name = format.mid(i + 2, close - i - 2);
                    result += capture(groups.number(name));
                    i = close;
                    continue;
                }
            }
            if (next.isDigit()) {
                int start = ++i;
                while (i + 1 < format.size() && format[i + 1].isDigit())
                    ++i;
                result += capture(format.mid(start, i - start + 1).toInt());
                continue;
            }
        }
        if (legacy && c == '\\') {
            ++i;
            if (next.isDigit())
                result += capture(next.digitValue());
            else if (next == 'n')
                result += '\n';
            else if (next == 'r')
                result += '\r';
            else if (next == 't')
                result += '\t';
            else
                result += next;
            continue;
        }
        if (legacy && c == '(' && next == '?' && i + 2 < format.size() && format[i + 2].isDigit()) {
            int start = i + 2;
            while (start < format.size() && format[start].isDigit())
                ++start;
            auto id = groups.id(format.mid(i + 2, start - i - 2).toInt());
            int level = 0, colon = -1, end = start;
            for (; end < format.size(); ++end) {
                auto ch = format[end];
                if (ch == '\\') {
                    ++end;
                    continue;
                }
                if (ch == '(')
                    ++level;
                if (ch == ')' && --level < 0)
                    break;
                if (ch == ':' && !level && colon < 0)
                    colon = end;
            }
            if (end < format.size()) {
                if (id >= 0 && m.capturedStart(id) >= 0)
                    result += expand(format.mid(start, (colon < 0 ? end : colon) - start), source, m,
                                     groups, true, depth + 1);
                else if (colon >= 0)
                    result +=
                        expand(format.mid(colon + 1, end - colon - 1), source, m, groups, true, depth + 1);
                i = end;
                continue;
            }
        }
        result += c;
    }
    return result;
}
QString substitute(Regex *expr, const QString &s, const QString &replacement, int start, int count,
                   bool legacy = false, bool keep = true) {
    if (!expr->valid || !count || start > s.size())
        return keep ? s : QString{};
    if (start < 0)
        start = expr->rtl ? s.size() : 0;
    Search cursor(expr->pattern, s, start, expr->rtl);
    QVector<QRegularExpressionMatch> matches;
    while (cursor.hasNext() && (count < 0 || matches.size() < count))
        matches.append(cursor.next());
    if (expr->rtl)
        std::reverse(matches.begin(), matches.end());
    QString out;
    int position = 0;
    for (auto &m : matches) {
        if (keep)
            out += s.mid(position, m.capturedStart() - position);
        out += expand(replacement, s, m, expr->groups, legacy);
        position = m.capturedEnd();
    }
    if (keep)
        out += s.mid(position);
    return out;
}
Object *pieces(Regex *expr, const QString &s, int limit, bool split) {
    Results result;
    if (!expr->valid)
        return result.take();
    auto append = [&](const QString &data) {
        if (split && data.isEmpty())
            return;
        result.append(toWide(data));
    };
    auto it = expr->pattern.globalMatch(s);
    int offset = 0;
    while (it.hasNext()) {
        auto m = it.next();
        if (split)
            append(s.mid(offset, m.capturedStart() - offset));
        else
            append(m.captured());
        offset = m.capturedEnd();
        if (limit > 0 && result.size() >= limit)
            return result.take();
    }
    if (split)
        append(s.mid(offset));
    return result.take();
}
} // namespace

extern "C" {
Object *e_regex_new() {
    return new Regex;
}
Object *e_legacy_regex_new() {
    return new Regex;
}
Object *e_regex_match_new() {
    return makeMatch();
}
Object *e_deelx_match_new() {
    return makeMatch();
}
i32 e_regex_create(Regex *r, Object *s, i32 sensitive) {
    // The original leaves a usable expression in place after a failed
    // compilation. Build the replacement before changing the receiver.
    Regex next;
    const int flags = 1 | (r->multiline ? 2 : 0) | (sensitive ? 0 : 8);
    if (!next.create(narrow(s), flags, true))
        return false;
    r->pattern = std::move(next.pattern);
    r->original = std::move(next.original);
    r->groups = std::move(next.groups);
    r->valid = true;
    return true;
}
i32 e_regex_empty(Regex *r) {
    return !r->valid;
}
Object *e_legacy_regex_pattern(Regex *r) {
    return toAnsi(r->original);
}
i32 e_regex_groups(Regex *r) {
    return r->groups.size();
}
i32 e_regex_test(Regex *r, Object *s) {
    return r->full(narrow(s)).hasMatch();
}
Object *e_regex_find_slice(Regex *r, Object *s, i32 offset) {
    if (!r->valid || offset < 0)
        return makeMatch();
    const auto subject = narrow(s);
    if (offset > std::numeric_limits<i32>::max() - subject.size())
        return makeMatch();
    return new Match(r->groups, r->pattern.match(subject), {}, offset);
}
Object *e_regex_all(Regex *r, Object *s) {
    Results result(true);
    if (r->valid) {
        auto it = r->pattern.globalMatch(narrow(s));
        while (it.hasNext())
            result.append(new Match(r->groups, it.next()));
    }
    return result.take();
}
i32 e_regex_range(Match *m, i32 n, i32 *offset, i32 *length) {
    const int first = m->begin(n);
    if (first < 0 || !offset || !length)
        return false;
    *offset = first;
    *length = m->end(n) - first;
    return true;
}
i32 e_regex_match_empty(Match *m) {
    return !m->valid;
}
Object *e_regex_replace_slice(Regex *r, Object *s, Object *format, i32 count, i32 keep) {
    return toAnsi(substitute(r, narrow(s), narrow(format), 0, count, true, keep));
}

i32 e_deelx_create_w(Regex *r, Object *s, i32 mode) {
    return r->create(fromWide(s), mode, false);
}
Object *e_deelx_pattern_w(Regex *r) {
    return toWide(r->original);
}
Object *e_deelx_find_w(Regex *r, Object *s, i32 start) {
    return r->find(fromWide(s), start);
}
Object *e_deelx_all_w(Regex *r, Object *s, i32 start) {
    return r->all(fromWide(s), start);
}
Object *e_deelx_next(Regex *r) {
    return r->next();
}
Object *e_deelx_full_w(Regex *r, Object *s) {
    return r->absolute(fromWide(s));
}
i32 e_deelx_test_w(Regex *r, Object *s) {
    return r->full(fromWide(s)).hasMatch();
}
i32 e_deelx_id(Regex *r, Object *name) {
    return r->groups.names.value(str(name), -3);
}
Object *e_deelx_slice_w(Regex *r, i32 start, i32 end) {
    return toWide(r->slice(start, end));
}
i32 e_deelx_ok(Match *m) {
    return m->valid;
}
i32 e_deelx_group_begin(Match *m, i32 n) {
    return m->begin(n);
}
i32 e_deelx_group_end(Match *m, i32 n) {
    return m->end(n);
}
i32 e_deelx_groups(Match *m) {
    return m->groups.size();
}
Object *e_deelx_capture_w(Match *m, Object *name) {
    return toWide(m->part(m->groups.number(str(name))));
}
Object *e_deelx_replace_w(Regex *r, Object *s, Object *format, i32 start, i32 count) {
    return toWide(substitute(r, fromWide(s), fromWide(format), start, count));
}
Object *e_deelx_pieces_w(Regex *r, Object *s, i32 limit, i32 split) {
    return pieces(r, fromWide(s), limit, split);
}
} // extern "C"
