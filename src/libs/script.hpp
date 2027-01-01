#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeScript(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindScript(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readScript(QObject *object, const QString &key);
bool writeScript(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> scriptCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
