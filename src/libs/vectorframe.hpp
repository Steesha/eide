#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeVectorFrame(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindVectorFrame(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readVectorFrame(QObject *object, const QString &key);
bool writeVectorFrame(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> vectorframeCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
