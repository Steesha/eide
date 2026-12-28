#pragma once
#include <QStringList>

namespace e::pinyin {
QString initials(const QString &name);
QStringList readings(const QString &text,int part=0);
bool sameSound(const QString &a,const QString &b,bool southern,bool prefix);
bool inputMatches(QString input,const QString &text,bool southern,int mode);
bool completion(const QString &prefix,const QString &name);
} // namespace e::pinyin
