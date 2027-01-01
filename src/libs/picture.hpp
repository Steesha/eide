#pragma once
#include <QtWidgets>
#include <optional>

namespace e::rt {
const QJsonObject &labelDefaults();
QWidget *makePicture(const QString &kind, const QJsonObject &settings, QWidget *parent, bool preview);
std::optional<QString> pictureProperty(QObject *object, const QString &name);
bool setPictureProperty(QObject *object, const QString &name, const QString &text);
std::optional<QByteArray> pictureData(QObject *object, const QString &name);
bool setPictureData(QObject *object, const QString &name, const QByteArray &value);
void visitLink(QObject *object);
} // namespace e::rt
