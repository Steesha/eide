#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeGrid(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindGrid(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readGrid(QObject *object, const QString &key);
bool writeGrid(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> gridCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
