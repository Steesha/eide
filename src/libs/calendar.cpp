#include "../rt.hpp"
#include "datecontrols.hpp"
#include "calendar_tables.hpp"
#include <array>
#include <cmath>

using namespace e::rt;
namespace {
using namespace lunar;
constexpr int first = 1901, last = 2049;
const QDate epoch(1899, 12, 30);
int leap(int y) {
    return y < first || y > last ? -1 : int(years[y - first] >> 13);
}
int monthDays(int y, int m, bool extra) {
    if (y < first || y > last || m < 1 || m > 12 || (extra && m != leap(y)))
        return 0;
    return 29 + ((years[y - first] >> (extra ? 0 : m)) & 1);
}
int yearDays(int y) {
    if (y < first || y > last)
        return 0;
    auto days = monthDays(y, leap(y), true);
    for (int m = 1; m <= 12; ++m)
        days += monthDays(y, m, false);
    return days;
}
const auto newYear = [] {
    std::array<int, last - first + 2> starts{};
    starts[0] = 416;
    for (int y = first; y <= last; ++y)
        starts[y - first + 1] = starts[y - first] + yearDays(y);
    return starts;
}();
struct Lunar {
    int year = 0, month = 0, day = 0;
    bool extra = false;
};
Lunar lunarDate(double serial) {
    if (!(serial >= newYear.front() && serial < epoch.daysTo(QDate(2049, 1, 1))))
        return {};
    int offset =
        int(std::upper_bound(newYear.cbegin(), newYear.cend(), int(serial)) - newYear.cbegin()) - 1;
    int day = int(serial) - newYear[offset], y = first + offset;
    for (int m = 1; m <= 12; ++m) {
        int n = monthDays(y, m, false);
        if (day < n)
            return {y, m, day + 1, false};
        day -= n;
        n = monthDays(y, m, true);
        if (day < n)
            return {y, m, day + 1, true};
        day -= n;
    }
    return {};
}
int solarDate(int y, int m, int d, bool extra) {
    if (y <= first || y >= last || m < 1 || m > 12)
        return 0;
    extra = extra && m == leap(y);
    if (d < 1 || d > monthDays(y, m, extra))
        return 0;
    int day = newYear[y - first] + d - 1;
    for (int i = 1; i < m; ++i)
        day += monthDays(y, i, false) + monthDays(y, i, true);
    if (extra)
        day += monthDays(y, m, false);
    return day;
}
QString ordinal(const QString &s, int i) {
    return i > 0 && i <= s.size() ? s.mid(i - 1, 1) : QString{};
}
QString stem(int i) {
    return ordinal("甲乙丙丁戊己庚辛壬癸", i);
}
QString branch(int i) {
    return ordinal("子丑寅卯辰巳午未申酉戌亥", i);
}
QString cycle(int i) {
    return i < 1 || i > 60 ? QString{} : stem((i - 1) % 10 + 1) + branch((i - 1) % 12 + 1);
}
QString animal(int y, i32 *index = nullptr) {
    int n = y < 4 ? 0 : (y - 4) % 12 + 1;
    if (index)
        *index = n;
    return ordinal("鼠牛虎兔龙蛇马羊猴鸡狗猪", n);
}
QString monthName(Lunar d) {
    return (d.extra ? QString("闰") : QString{}) + ordinal("正二三四五六七八九十冬腊", d.month) + "月";
}
QString dayName(int day) {
    if (day == 30)
        return "三十";
    return ordinal("初十廿", day == 10 ? 1 : day / 10 + 1) +
           ordinal("一二三四五六七八九十", (day - 1) % 10 + 1);
}
i64 termTime(int y, int index) {
    return termBase[index - 1] + (y - 2000) * 31556926LL + termOffsets[y - 1880][index - 1];
}
struct Pillars {
    int year = 0, month = 0, day = 0, hour = 0;
};
Pillars pillars(double serial) {
    if (!lunarDate(serial).year)
        return {};
    auto seconds = qRound64(serial * 86400.);
    int day = int(seconds / 86400);
    int y = epoch.addDays(day).year();
    // A solar year begins with Lichun. Xiaohan is the last month's start.
    int m = -2;
    if (seconds >= termTime(y, 23))
        m = -1;
    for (int i = 1; i < 23 && seconds >= termTime(y, i); i += 2)
        m = (i - 1) / 2;
    int hour = int(seconds % 86400) / 3600;
    int dayIndex = (day + 8 + (hour == 23)) % 60;
    return {(y - 4 - (m < 0)) % 60 + 1, ((y - 4) % 5 * 12 + 2 + m) % 60 + 1, dayIndex + 1,
            (dayIndex % 5) * 12 + (hour + 1) / 2 % 12 + 1};
}
} // namespace

extern "C" {
i32 e_lunar_month_days(i32 y, i32 m, i32 extra) {
    return monthDays(y, m, extra);
}
i32 e_lunar_leap(i32 y) {
    return leap(y);
}
i32 e_lunar_to_solar(i32 y, i32 m, i32 d, i32 extra, double *dest) {
    int result = solarDate(y, m, d, extra);
    if (!result)
        return 0;
    *dest = result;
    return 1;
}
i32 e_solar_to_lunar(double serial, i32 *y, i32 *m, i32 *d, bool *extra) {
    auto result = lunarDate(serial);
    if (!result.year)
        return 0;
    *y = result.year;
    *m = result.month;
    *d = result.day;
    *extra = result.extra;
    return 1;
}
Object *e_stem_branch(i32 a, i32 b) {
    return text(stem(a) + branch(b));
}
Object *e_year_animal(i32 y, i32 *index) {
    return text(animal(y, index));
}
Object *e_solar_animal(double serial, i32 *index) {
    int y = pillars(serial).year;
    return text(animal(y ? y + 3 : 0, index));
}
Object *e_cycle_element(Object *value) {
    static const auto names =
        QString("海中金 炉中火 大林木 路边土 剑锋金 山头火 涧下水 城墙土 白蜡金 杨柳木 "
                "泉中水 屋上土 霹雳火 松柏木 长流水 沙中金 山下火 平地木 壁上土 金泊金 "
                "佛灯火 天河水 大驿土 钗钏金 桑松木 大溪水 沙中土 天上火 石榴木 大海水")
            .split(' ');
    auto name = str(value);
    for (int i = 1; i <= 60; ++i)
        if (cycle(i) == name)
            return text(names.at((i - 1) / 2));
    return text("");
}
i32 e_pillar_numbers(double serial, i32 *y, i32 *m, i32 *d, i32 *h) {
    auto p = pillars(serial);
    if (!p.year)
        return 0;
    if (y)
        *y = p.year;
    if (m)
        *m = p.month;
    if (d)
        *d = p.day;
    if (h)
        *h = p.hour;
    return 1;
}
double e_solar_term(i32 y, i32 index) {
    if (y < 1880 || y > 2079 || index < 1 || index > 24)
        return -657434;
    return termTime(y, index) / 86400.;
}
static QString termForDay(int day, i32 *index) {
    static const auto names = QString("立春 雨水 惊蛰 春分 清明 谷雨 立夏 小满 芒种 夏至 小暑 大暑 "
                                      "立秋 处暑 白露 秋分 寒露 霜降 立冬 小雪 大雪 冬至 小寒 大寒")
                                  .split(' ');
    if (day) {
        int year = epoch.addDays(day).year();
        for (int i = 1; i <= 24; ++i)
            if (termTime(year, i) / 86400 == day) {
                if (index)
                    *index = i;
                return names.at(i - 1);
            }
    }
    if (index)
        *index = 0;
    return {};
}
Object *e_lunar_term(i32 y, i32 m, i32 d, i32 extra, i32 *index) {
    return text(termForDay(solarDate(y, m, d, extra), index));
}
Object *e_lunar_format(double serial, Object *pattern) {
    auto date = lunarDate(serial);
    if (!date.year)
        return text("");
    auto solar = epoch.addDays(int(serial));
    auto result = str(pattern);
    if (result.isEmpty())
        result = "%Y年(%S)%M%D %y-%m-%d";
    auto y = pillars(serial).year;
    result.replace("%Y", cycle(y))
        .replace("%S", animal(y + 3))
        .replace("%M", monthName(date))
        .replace("%D", dayName(date.day))
        .replace("%y", QString::number(solar.year()))
        .replace("%m", QString::number(solar.month()))
        .replace("%d", QString::number(solar.day()));
    return text(result);
}
} // extern "C"

namespace e::rt {
CalendarInfo calendarInfo(QDate solar) {
    int day = int(epoch.daysTo(solar));
    auto date = lunarDate(day);
    if (!date.year)
        return {};
    auto year = pillars(day).year;
    return {date.year,
            date.month,
            date.day,
            date.extra,
            cycle(year),
            monthName(date),
            dayName(date.day),
            animal(year + 3),
            termForDay(day, nullptr),
            monthDays(date.year, date.month, date.extra),
            yearDays(date.year)};
}
QString CalendarInfo::format(const QDate &date, QString pattern) const {
    if (!year)
        return {};
    if (pattern.isEmpty())
        pattern = "%Y年(%S)%M%D %y-%m-%d";
    return pattern.replace("%Y", lunarYear)
        .replace("%S", animal)
        .replace("%M", lunarMonth)
        .replace("%D", lunarDay)
        .replace("%y", QString::number(date.year()))
        .replace("%m", QString::number(date.month()))
        .replace("%d", QString::number(date.day()));
}
QDate fromLunar(int year, int month, int day, bool extra) {
    int value = solarDate(year, month, day, extra);
    return value ? epoch.addDays(value) : QDate{};
}
} // namespace e::rt
