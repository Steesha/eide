#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeEndpoints(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindEndpoints(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readEndpoints(QObject *object, const QString &key);
bool writeEndpoints(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> endpointsCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
