#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeCodeEdit(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindCodeEdit(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readCodeEdit(QObject *object, const QString &key);
bool writeCodeEdit(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> codeeditCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
