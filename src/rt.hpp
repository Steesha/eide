#pragma once
#include <QtCore>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace e::rt {
using i32=int32_t;
using i64=int64_t;
// A fatal error or 结束 may be raised inside an active Qt signal. Running
// the global widget destructors then can re-enter half-destroyed receivers.
// Normal returns still release the windows through e_ui_run's cleanup.
[[noreturn]] inline void endProgram(int status) {
    std::fflush(nullptr);
    std::_Exit(status);
}
[[noreturn]] inline void error(const QString &msg) {
    std::fprintf(stderr,"运行错误  %s\n",msg.toUtf8().constData());
    endProgram(1);
}
struct Object {
    int refs=1;
    virtual ~Object()=default;
};
struct NativeObject: Object {
    NativeObject()=default;
    NativeObject(const NativeObject &):Object(){}
    virtual NativeObject *clone() const=0;
};
struct Text: Object {
    QByteArray data;
    explicit Text(QByteArray s):data(std::move(s)){}
};
inline void release(Object *o) {if(o && --o->refs==0) delete o;}
inline Object *retain(Object *o) {if(o) ++o->refs;return o;}
inline QByteArray bytes(const Object *t) {return t?static_cast<const Text*>(t)->data:QByteArray{};}
inline QString str(const Object *o) {return QString::fromUtf8(bytes(o));}
inline Object *text(const QString &s) {return new Text(s.toUtf8());}
inline Object *text(const char *s) {return new Text(s);}
inline QByteArray ansi(const QString &s) {return QTextCodec::codecForName("GB18030")->fromUnicode(s);}
inline QString decode(const QByteArray &s) {return QTextCodec::codecForName("GB18030")->toUnicode(s);}
inline void replace(Object **dst,const QString &value) {
    if(!dst) return;
    auto next=text(value);
    release(*dst);
    *dst=next;
}
} // namespace e::rt
