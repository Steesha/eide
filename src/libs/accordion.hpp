#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeAccordion(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindAccordion(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readAccordion(QObject *object, const QString &key);
bool writeAccordion(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> readAccordionBytes(QObject *object, const QString &key);
bool writeAccordionBytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> accordionCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
