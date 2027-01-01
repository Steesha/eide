#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeIext6(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindIext6(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readIext6(QObject *object, const QString &key);
bool writeIext6(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> readIext6Bytes(QObject *object, const QString &key);
bool writeIext6Bytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> iext6Command(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
