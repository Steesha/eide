#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeIext5(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindIext5(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readIext5(QObject *object, const QString &key);
bool writeIext5(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> readIext5Bytes(QObject *object, const QString &key);
bool writeIext5Bytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> iext5Command(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
