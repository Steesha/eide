#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeRichEdit(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindRichEdit(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readRichEdit(QObject *object, const QString &key);
bool writeRichEdit(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> richEditCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
