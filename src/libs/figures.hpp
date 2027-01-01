#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeFigures(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindFigures(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readFigures(QObject *object, const QString &key);
bool writeFigures(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> readFiguresBytes(QObject *object, const QString &key);
bool writeFiguresBytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> figuresCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
