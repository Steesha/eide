#pragma once
#include "events.hpp"
#include <optional>
namespace e::rt {
QWidget *makeListControl(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindListControl(QObject *object, const QString &event, EventHandler handler);
std::optional<QByteArray> listBytes(QObject *object, const QString &key);
bool setListBytes(QObject *object, const QString &key, const QByteArray &data);
std::optional<QString> readList(QObject *object, const QString &key);
bool writeList(QObject *object, const QString &key, const QString &value);
QVariant listCommand(QObject *object, int op, int index, const QString &value, int number);
} // namespace e::rt
