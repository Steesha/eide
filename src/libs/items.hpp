#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeItems(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindItems(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readItems(QObject *object, const QString &key);
bool writeItems(QObject *object, const QString &key, const QString &value);
QByteArray readItemBytes(QObject *object, const QString &key);
void writeItemBytes(QObject *object, const QString &key, const QByteArray &bytes);
QVariant itemCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
