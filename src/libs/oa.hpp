#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeOA(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindOA(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readOA(QObject *object, const QString &key);
bool writeOA(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> oaCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
