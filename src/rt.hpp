#pragma once
#include <QtCore>
#include "gb18030.hpp"
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace e::rt {
using i32 = int32_t;
using i64 = int64_t;
inline void (*restoreConsole)() = nullptr;
#ifdef Q_OS_WIN
// XInput has no duration parameter. "结束" bypasses object destructors.
inline std::atomic<void (*)()> stopGamepadMotors{nullptr};
#endif
// A fatal error or 结束 may be raised inside an active Qt signal. Running
// the global widget destructors then can re-enter half-destroyed receivers.
// Normal returns still release the windows through e_ui_run's cleanup.
[[noreturn]] inline void endProgram(int status) {
#ifdef Q_OS_WIN
    if (auto stop = stopGamepadMotors.load())
        stop();
#endif
    if (restoreConsole)
        restoreConsole();
    std::fflush(nullptr);
    std::_Exit(status);
}
[[noreturn]] inline void error(const QString &msg) {
    std::fprintf(stderr, "运行错误  %s\n", msg.toUtf8().constData());
    endProgram(1);
}
struct Object {
    std::atomic<int> refs{1};
    virtual ~Object() = default;
};
struct NativeObject : Object {
    using Handler = i32 (*)(const QVariantList *);
    // Events belong to the object placed on the form. Copies start unbound.
    QHash<QString, Handler> handlers;
    i32 notify(const QString &name, const QVariantList &args = {}) const {
        auto handler = handlers.value(name.toCaseFolded());
        return handler ? handler(&args) : -1;
    }
    virtual QVariant property(const QString &) const { return {}; }
    virtual bool setProperty(const QString &, const QVariant &) { return false; }
    NativeObject() = default;
    NativeObject(const NativeObject &) : Object() {}
    // Some copies wrap the same underlying resource (e.g. an ADO session).
    virtual bool same(const NativeObject *other) const { return this == other; }
    virtual NativeObject *clone() const = 0;
};
struct Text : Object {
    QByteArray data;
    // Most strings only need UTF-8. Byte-oriented commands may produce
    // incomplete GB characters or foreign encodings that cannot round-trip.
    QByteArray original;
    explicit Text(QByteArray s, QByteArray raw = {}) : data(std::move(s)), original(std::move(raw)) {}
};
inline void release(Object *o) {
    if (o && o->refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
        delete o;
}
inline Object *retain(Object *o) {
    if (o)
        o->refs.fetch_add(1, std::memory_order_relaxed);
    return o;
}
inline QByteArray bytes(const Object *t) {
    return t ? static_cast<const Text *>(t)->data : QByteArray{};
}
inline QString str(const Object *o) {
    return QString::fromUtf8(bytes(o));
}
inline Object *text(const QString &s) {
    return new Text(s.toUtf8());
}
inline Object *text(const char *s) {
    return new Text(s);
}
inline QByteArray ansi(const QString &s) {
    return QTextCodec::codecForName("GB18030")->fromUnicode(s);
}
inline QString decode(const QByteArray &s) {
    return gb18030::decode(QTextCodec::codecForName("GB18030"), s);
}
inline QByteArray ansiBytes(const Object *value) {
    if (!value)
        return {};
    auto &raw = static_cast<const Text *>(value)->original;
    return raw.isNull() ? ansi(str(value)) : raw;
}
inline Object *fromAnsi(const QByteArray &data) {
    return new Text(decode(data).toUtf8(), data);
}
inline void replace(Object **dst, const QString &value) {
    if (!dst)
        return;
    auto next = text(value);
    release(*dst);
    *dst = next;
}
} // namespace e::rt
