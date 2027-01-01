#pragma once
#include "../libs/events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeCapture(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindCapture(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readCapture(QObject *object, const QString &key);
bool writeCapture(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> captureCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
