#include "pinyin.hpp"
#include "pinyin_table.hpp"
#include <QHash>
#include <QSet>
#include <QVector>
#include <array>

namespace e::pinyin {
namespace {
struct Reading {
    QString first, last, full, similar;
    QStringList doubleKeys;
};
QString fuzzy(QString first, QString last) {
    if (first == "n")
        first = "l";
    if (first == "zh" || first == "ch" || first == "sh")
        first.chop(1);
    if (last == "eng" || last == "ing")
        last.chop(1);
    if (last == "ue")
        last = "ie";
    if (first == "j" || first == "q" || first == "x" || first == "l" || first == "y") {
        if (last == "u")
            last = "i";
        if (last == "uan")
            last = "ian";
    }
    return first + last;
}
QStringList shuangpin(const QString &first, const QString &last) {
    if (last.isEmpty())
        return {first};
    static const QHash<QString, QString> finals{
        {"a", "a"},    {"ai", "l"},   {"an", "j"},  {"ang", "h"}, {"ao", "k"}, {"ei", "z"},  {"en", "f"},
        {"eng", "g"},  {"i", "i"},    {"ian", "m"}, {"iao", "c"}, {"ie", "x"}, {"in", "n"},  {"ing", ";"},
        {"o", "o"},    {"u", "uy"},   {"e", "e"},   {"ong", "s"}, {"ou", "b"}, {"uai", "y"}, {"uan", "r"},
        {"uang", "d"}, {"ui", "v"},   {"un", "p"},  {"uo", "o"},  {"iu", "q"}, {"ua", "w"},  {"ia", "w"},
        {"iang", "d"}, {"iong", "s"}, {"ue", "tv"}};
    QString start = first == "zh" ? "v" : first == "ch" ? "i" : first == "sh" ? "u" : first;
    QStringList result;
    for (QChar end : finals.value(last))
        result.append(start + end);
    return result;
}
struct Dictionary {
    QHash<QChar, QVector<int>> index;
    QHash<QString, QVector<int>> equivalent;
    QVector<Reading> items;
    Dictionary() {
        for (auto &entry : syllables) {
            QString first = entry.initial, last = entry.final;
            auto key = fuzzy(first, last);
            equivalent[key].append(items.size());
            items.append({first, last, first + last, key, shuangpin(first, last)});
        }
        for (int rank = 0; rank < 3; ++rank) {
            int id = 0;
            for (auto &entry : syllables) {
                for (auto c : QString::fromUtf8(entry.characters[rank]))
                    index[c].append(id);
                ++id;
            }
        }
    }
    const QVector<int> &find(QChar c) const {
        static const QVector<int> empty;
        auto it = index.constFind(c);
        return it == index.cend() ? empty : *it;
    }
};
const Dictionary &dictionary() {
    static const Dictionary data;
    return data;
}
enum class Mode { Abbreviated, Full, Double, Complete, Spelling };
bool match(const QString &input, const QString &name, Mode mode, bool southern, bool prefix = false) {
    const auto &dict = dictionary();
    const bool completion = mode == Mode::Complete || prefix;
    const bool mixed = completion || mode == Mode::Spelling;
    // Track the offsets still reachable after each character. Polyphonic
    // identifiers never require enumerating all combinations of readings.
    QVector<int> offsets{0}, next;
    for (auto c : name) {
        next.clear();
        auto accept = [&](int n) {
            if (!next.contains(n))
                next.append(n);
        };
        for (int at : offsets) {
            if (at == input.size()) {
                if (completion)
                    return true;
                continue;
            }
            if (input.at(at) == c || (mixed && input.at(at) == c.toLower()))
                accept(at + 1);
            auto check = [&](const QString &s) {
                int length = qMin(input.size() - at, s.size());
                if ((completion || length == s.size()) && input.midRef(at, length) == s.leftRef(length))
                    accept(at + length);
            };
            auto test = [&](const Reading &p) {
                if (mode == Mode::Double) {
                    for (auto &code : p.doubleKeys)
                        check(code);
                } else if (mode == Mode::Abbreviated) {
                    if (input.at(at) == p.first.front())
                        accept(at + 1);
                    if (p.first.size() == 2 && p.first.endsWith('h'))
                        check(p.first);
                } else {
                    check(p.full);
                    if (p.last.startsWith('u') && (p.first == "l" || p.first == "n"))
                        check(p.first + "v" + p.last.mid(1));
                    if (mixed && input.at(at) == p.first.front())
                        accept(at + 1);
                }
            };
            for (int index : dict.find(c)) {
                const auto &p = dict.items.at(index);
                if (!southern)
                    test(p);
                else
                    for (int id : dict.equivalent.value(p.similar))
                        test(dict.items.at(id));
            }
        }
        if (next.isEmpty())
            return false;
        offsets.swap(next);
    }
    return offsets.contains(input.size());
}
} // namespace
QString initials(const QString &name) {
    auto &dict = dictionary();
    QString result;
    for (auto c : name) {
        const auto &ids = dict.find(c);
        result += ids.isEmpty() ? c.toLower() : dict.items.at(ids.first()).first.front();
    }
    return result;
}
QStringList readings(const QString &text, int part) {
    QStringList values;
    if (text.isEmpty())
        return values;
    auto &dict = dictionary();
    for (int id : dict.find(text.front())) {
        auto &p = dict.items.at(id);
        values << (part == 1 ? p.first : part == 2 ? p.last : p.full);
    }
    return values;
}
bool sameSound(const QString &a, const QString &b, bool southern, bool prefix) {
    if (a.size() != b.size() && !prefix)
        return false;
    auto &dict = dictionary();
    for (int i = 0; i < qMin(a.size(), b.size()); ++i) {
        if (a.at(i) == b.at(i))
            continue;
        bool hit = false;
        for (int x : dict.find(a.at(i)))
            for (int y : dict.find(b.at(i)))
                if (x == y || (southern && dict.items.at(x).similar == dict.items.at(y).similar))
                    hit = true;
        if (!hit)
            return false;
    }
    return true;
}
bool inputMatches(QString input, const QString &text, bool southern, int mode) {
    if (mode == 3) {
        mode = input.startsWith(':') ? 2 : 1;
        if (mode == 2 || input.startsWith(';'))
            input.remove(0, 1);
    }
    if (mode == 2)
        return match(input, text, Mode::Double, southern);
    return match(input, text, Mode::Abbreviated, southern) || match(input, text, Mode::Full, southern);
}
bool completion(const QString &prefix, const QString &name, bool southern) {
    return !prefix.isEmpty() && match(prefix, name, Mode::Complete, southern);
}
bool spelling(const QString &code, const QString &name, bool southern) {
    return !code.isEmpty() && code.size() >= name.size() && match(code, name, Mode::Spelling, southern);
}
bool doubleInput(const QString &code, const QString &name, bool southern, bool prefix) {
    return !code.isEmpty() && match(code, name, Mode::Double, southern, prefix);
}
} // namespace e::pinyin
