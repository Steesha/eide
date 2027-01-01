#pragma once
#include <QtWidgets>
namespace e::rt {
QImage controlImage(const QByteArray &data, int preferred = 32);
QVector<QImage> imageGroup(const QByteArray &data);
QVector<QPixmap> imageList(const QByteArray &data);
} // namespace e::rt
