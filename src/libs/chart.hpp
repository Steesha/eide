#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeChart(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindChart(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readChart(QObject *object, const QString &key);
bool writeChart(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> chartBytes(QObject *object, const QString &key);
bool writeChartBytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> chartCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
