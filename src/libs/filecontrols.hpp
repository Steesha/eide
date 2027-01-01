#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
QWidget *makeFileControl(const QString &kind, const QJsonObject &c, QWidget *parent);
bool bindFileControl(QObject *obj, const QString &event, EventHandler handler);
std::optional<QString> readFileControl(QObject *obj, const QString &key);
bool writeFileControl(QObject *obj, const QString &key, const QString &value);
bool openDialog(QObject *obj, const QStringList &args);
QStringList chooseFiles(QWidget *parent, const QString &title, const QString &filter, int selected,
                        const QString &directory, bool keepDirectory, const QStringList &args);
} // namespace e::rt
