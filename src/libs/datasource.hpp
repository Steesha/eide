#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
// Read an explicitly selected WEDB v1 table without registering an open
// database, moving its record pointer, writing a lock or touching indexes.
bool readDataTable(const QString &path, QStringList &fields, QVector<QVariantList> &rows, QString &error);
QWidget *makeDataSource(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindDataSource(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readDataSource(QObject *object, const QString &key);
bool writeDataSource(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> dataSourceCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
