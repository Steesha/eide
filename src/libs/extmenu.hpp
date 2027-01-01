#pragma once
#include "extensions.hpp"
namespace e::rt {
QWidget *makeExtMenu(const QString &kind, const QJsonObject &settings, QWidget *parent);
std::optional<QString> readExtMenu(QObject *object, const QString &key);
bool writeExtMenu(QObject *object, const QString &key, const QString &value);
bool bindExtMenu(QObject *object, const QString &event, EventHandler handler);
std::optional<QVariant> extmenuCommand(QObject *object, int op, const QVariantList &args);
std::optional<QByteArray> readExtMenuBytes(QObject *object, const QString &key);
bool writeExtMenuBytes(QObject *object, const QString &key, const QByteArray &bytes);
} // namespace e::rt
