#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeFilm(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindFilm(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readFilm(QObject *object, const QString &key);
bool writeFilm(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> filmCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
