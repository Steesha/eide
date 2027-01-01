#pragma once
#include <QtWidgets>
#include <optional>
#include "events.hpp"

namespace e::rt {
struct CalendarInfo {
    int year = 0, month = 0, day = 0;
    bool extra = false;
    QString lunarYear, lunarMonth, lunarDay, animal, term;
    int monthDays = 0, yearDays = 0;
    QString format(const QDate &date, QString pattern) const;
};
CalendarInfo calendarInfo(QDate solar);
QDate fromLunar(int year, int month, int day, bool extra);
QWidget *makeDateControl(const QString &kind, const QJsonObject &settings, QWidget *parent);
std::optional<QString> readDateControl(QObject *obj, const QString &name);
bool writeDateControl(QObject *obj, const QString &name, const QString &value);
bool bindDateControl(QObject *obj, const QString &name, EventHandler handler);
bool changeDate(QObject *obj, int command, int year, int month, int day, int extra);
} // namespace e::rt
