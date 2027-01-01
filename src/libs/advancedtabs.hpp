#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeAdvancedTabs(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool advancedTabsGeometry(const QWidget *control, QRect &page, QVector<QRect> &headers);
bool bindAdvancedTabs(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readAdvancedTabs(QObject *object, const QString &key);
bool writeAdvancedTabs(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> readAdvancedTabsBytes(QObject *object, const QString &key);
bool writeAdvancedTabsBytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> advancedTabsCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
