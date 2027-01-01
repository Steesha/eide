#pragma once
#include <QtCore>
#include <cmath>

namespace e::rt {
// Easy Language date values are local calendar readings, without a time zone.
// UTC here prevents arithmetic from skipping hours at DST transitions.
inline QDateTime civil(QDate day, QTime time = QTime(0, 0)) {
    return QDateTime(day, time, Qt::UTC);
}
inline double serial(QDate date, QTime time = QTime(0, 0)) {
    return QDate(1899, 12, 30).daysTo(date) + time.msecsSinceStartOfDay() / 86400000.;
}
inline QDateTime civil(double value) {
    if (!(value >= -657434. && value < 2958466.))
        return {};
    return civil(QDate(1899, 12, 30)).addSecs(qRound64(value * 86400.));
}
inline QString dateText(const QDateTime &d, int part = 1) {
    if (part == 3)
        return d.toString("H时m分s秒");
    if (!d.isValid())
        return {};
    auto value = QString::number(d.date().year()) + d.date().toString("年M月d日");
    if (part == 2)
        return value;
    auto t = d.time();
    if (t.second())
        return value + t.toString("H时m分s秒");
    if (t.minute())
        return value + t.toString("H时m分");
    if (t.hour())
        return value + t.toString("H时");
    return value;
}
inline QDateTime parseDate(QString x) {
    x = x.trimmed();
    if (x.size() > 3 && x.at(3) == QChar(0x5e74) && x.left(3).toInt() >= 100)
        x.prepend('0');
    for (auto f : {"yyyyMMdd", "yyyy-M-d", "yyyy/M/d", "yyyy.M.d", "yyyy年M月d日", "yyyy年M月d日H时m分s秒",
                   "yyyy年M月d日H时m分", "yyyy年M月d日H时", "yyyy-M-d H:m:s", "yyyy/M/d H:m:s",
                   "yyyy.M.d H:m:s", "yyyy-M-d H:m"}) {
        auto d = QDateTime::fromString(x, f);
        if (d.isValid())
            return civil(d.date(), d.time());
    }
    return {};
}
} // namespace e::rt
