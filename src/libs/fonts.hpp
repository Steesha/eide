#pragma once
#include "../rt_record.hpp"
#include <QtWidgets>
namespace e::rt {
QByteArray encodeFont(const Object *data);
Object *decodeFont(const QByteArray &bytes, const QFont &baseline = QFont());
Object *controlFont(QWidget *target, const QString &key);
void setControlFont(QWidget *target, const QString &key, Object *data);
} // namespace e::rt
