#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeAnimation(const QString &kind, const QJsonObject &settings, QWidget *parent, bool manual);
bool bindAnimation(QObject *obj, const QString &event, EventHandler handler);
std::optional<QString> readAnimation(QObject *obj, const QString &key);
std::optional<QByteArray> animationBytes(QObject *obj, const QString &key);
bool writeAnimation(QObject *obj, const QString &key, const QVariant &value);
std::optional<QVariant> animationCommand(QObject *obj, int op, const QVariantList &args);
QImage animationPixels(QObject *obj);
void advanceAnimation(QObject *obj, int ms);
} // namespace e::rt
