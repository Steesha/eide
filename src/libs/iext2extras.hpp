#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeIext2Extras(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindIext2Extras(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readIext2Extras(QObject *object, const QString &key);
bool writeIext2Extras(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> readIext2ExtrasBytes(QObject *object, const QString &key);
bool writeIext2ExtrasBytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> iext2ExtrasCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
