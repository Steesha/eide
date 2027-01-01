#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeEditBox(const QJsonObject &settings, QWidget *parent);
std::optional<QString> readEditBox(QObject *object, const QString &key);
bool writeEditBox(QObject *object, const QString &key, const QString &value);
std::optional<int> editMessage(QWidget *widget, int message, int first, int second);
bool bindEditBox(QObject *object, const QString &event, EventHandler handler);
bool appendEditBox(QObject *object, const QString &value);
// Changing 是否允许多行 exchanges the two native editors. The caller retains
// the Easy Language identity and connects the same window event dispatch.
QWidget *changeEditMode(QWidget *previous, bool multiline);
} // namespace e::rt
