#pragma once
#include "../rt_record.hpp"
#include <QtWidgets>
namespace e::rt {
QByteArray encodeFont(const Object *data);
Object *controlFont(QWidget *target);
void setControlFont(QWidget *target,Object *data);
} // namespace e::rt
