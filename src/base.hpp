#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <stdexcept>
#include <optional>

namespace e {
using Json = QJsonObject;
using List = QJsonArray;
using Bytes = QByteArray;
using Str = QString;
using Id = quint32;

struct Error : std::runtime_error {
    Str message;
    explicit Error(const Str &s) : std::runtime_error(s.toStdString()), message(s) {}
};
[[noreturn]] inline void fail(const Str &s) {
    throw Error(s);
}
inline void require(bool ok, const Str &s) {
    if (!ok)
        fail(s);
}

Str hex(Id v);
inline Str symbolPlaceholder(Id id) {
    return "_符号_" + hex(id);
}
Str quote(Str s);
Str unquote(const Str &s);
Str gb(const Bytes &s);
Bytes toGb(const Str &s);
Str basicType(Id type);
Id basicId(const Str &name);

} // namespace e
