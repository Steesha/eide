#pragma once
#include "events.hpp"
#include <optional>

namespace e::rt {
// All pointers here are supplied by the statically linked runtime. Form data
// can select a supported control kind, never a factory address or DLL.
struct Extension {
    QWidget *(*make)(const QString &, const QJsonObject &, QWidget *);
    std::optional<QString> (*read)(QObject *, const QString &);
    bool (*write)(QObject *, const QString &, const QString &);
    bool (*bind)(QObject *, const QString &, EventHandler);
    std::optional<QVariant> (*command)(QObject *, int, const QVariantList &);
    std::optional<QByteArray> (*readBytes)(QObject *, const QString &) = nullptr;
    bool (*writeBytes)(QObject *, const QString &, const QByteArray &) = nullptr;
};
QWidget *makeExtension(const QString &kind, const QJsonObject &settings, QWidget *parent);
const Extension *extension(QObject *object);
// Application-local IDs keep a 32-bit SDK handle independent of the OS ABI.
int controlHandle(QObject *object);
QObject *controlFromHandle(int handle);
int projectControlHandle(QObject *object);
QWidget *projectWidget(int handle);
int controlFeedback(int handle, int first, int second);
} // namespace e::rt
