#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeHtmlView(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindHtmlView(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readHtmlView(QObject *object, const QString &key);
bool writeHtmlView(QObject *object, const QString &key, const QString &value);
std::optional<QVariant> htmlviewCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
