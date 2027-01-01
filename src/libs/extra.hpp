#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeExtraControl(const QString &kind, const QJsonObject &settings, QWidget *parent);
std::optional<QString> readExtraControl(QObject *obj, const QString &key);
bool writeExtraControl(QObject *obj, const QString &key, const QString &value);
std::optional<QByteArray> extraBytes(QObject *obj, const QString &key);
bool writeExtraBytes(QObject *obj, const QString &key, const QByteArray &value);
bool bindExtraControl(QObject *obj, const QString &key, EventHandler handler);
QString statusCommand(QObject *obj, int op, int index, const QString &value, int width, const QString &tip,
                      int icon, int style);
} // namespace e::rt
