#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeLogo(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindLogo(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readLogo(QObject *object, const QString &key);
bool writeLogo(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> readLogoBytes(QObject *object, const QString &key);
bool writeLogoBytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> logoCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
