#pragma once
#include "java_vm.hpp"
#include "../libs/variant.hpp"
#include "../rt_array.hpp"
#include <cmath>

namespace e::rt::java {
// The primitive code, JNI suffix, C type and jvalue member must agree.
#define ECC_JAVA_PRIMITIVES(X)                                                                             \
    X('Z', Boolean, jboolean, z)                                                                           \
    X('B', Byte, jbyte, b)                                                                                 \
    X('C', Char, jchar, c)                                                                                 \
    X('S', Short, jshort, s)                                                                               \
    X('I', Int, jint, i) X('J', Long, jlong, j) X('F', Float, jfloat, f) X('D', Double, jdouble, d)

inline QString unicode(Object *value) {
    auto raw = bytes(value);
    if (raw.size() > 4 * maxStrings)
        fail("Java 文本过长");
    auto result = QString::fromUtf8(raw.constData(), raw.size());
    if (result.size() > maxStrings || result.toUtf8() != raw)
        fail("Java 文本无效或过长");
    return result;
}
inline jstring javaString(Session &s, const QString &value, bool utf = false) {
    if (value.size() > maxStrings)
        fail("Java 文本过长");
    if (!utf)
        return s.checked(s.e->NewString(value.utf16(), value.size()));
    // JNI modified UTF-8 encodes U+0000 with two bytes and each UTF-16
    // surrogate separately, so standard UTF-8 cannot be passed verbatim.
    QByteArray data;
    data.reserve(3 * value.size());
    for (auto ch : value) {
        auto u = ch.unicode();
        if (u && u <= 0x7f)
            data += char(u);
        else {
            if (u <= 0x7ff)
                data += char(0xc0 | (u >> 6));
            else {
                data += char(0xe0 | (u >> 12));
                data += char(0x80 | ((u >> 6) & 63));
            }
            data += char(0x80 | (u & 63));
        }
    }
    return s.checked(s.e->NewStringUTF(data.constData()));
}
inline jstring stringObject(Session &s, int id) {
    auto obj = s.object(id);
    s.requireType(obj, "java/lang/String");
    return static_cast<jstring>(obj);
}
inline QString borrow(Session &s, int id, bool utf) {
    auto text = s.string(stringObject(s, id));
    auto &n = s.entry(id).borrows[int(utf)];
    if (n == std::numeric_limits<int>::max())
        fail("字符串借用次数过多");
    ++n;
    return text;
}
inline bool releaseText(Session &s, int id, Object *value, bool utf) {
    // Java memory was released as soon as the text was copied. Match the
    // caller's release to the correct kind and handle without using pointers.
    auto text = s.string(stringObject(s, id));
    auto &n = s.entry(id).borrows[int(utf)];
    if (!n || unicode(value) != text)
        fail("文本与原引用不一致，或已归还");
    --n;
    return true;
}

inline qlonglong integerValue(const QVariant &v, qlonglong low, qlonglong high) {
    if (!v.isValid() || v.type() == QVariant::String || v.type() == QVariant::ByteArray ||
        v.type() == QVariant::DateTime)
        fail("Java 方法需要数值或有效的整数引用");
    if (v.userType() == QMetaType::Double || v.userType() == QMetaType::Float) {
        auto x = v.toDouble();
        if (!(x >= -0x1p63 && x < 0x1p63) || std::trunc(x) != x)
            fail("Java 整数参数无效");
    }
    bool ok = false;
    auto n = v.toLongLong(&ok);
    if (!ok || n < low || n > high)
        fail("数值超出 Java 参数范围");
    return n;
}
inline jvalue scalar(char type, const QVariant &v) {
    jvalue result{};
    switch (type) {
        case 'Z':
            result.z = jboolean(integerValue(v, 0, 1));
            break;
        case 'B':
            result.b = jbyte(integerValue(v, -128, 255));
            break;
        case 'C':
            result.c = jchar(integerValue(v, 0, 65535));
            break;
        case 'S':
            result.s = jshort(integerValue(v, -32768, 32767));
            break;
        case 'I':
            result.i = jint(integerValue(v, INT_MIN, INT_MAX));
            break;
        case 'J':
            result.j = jlong(integerValue(v, std::numeric_limits<qlonglong>::min(),
                                          std::numeric_limits<qlonglong>::max()));
            break;
        case 'F':
        case 'D': {
            bool ok = false;
            double x = v.toDouble(&ok);
            if (!ok || v.type() == QVariant::String || v.type() == QVariant::ByteArray ||
                (type == 'F' && std::isfinite(x) && std::abs(x) > std::numeric_limits<float>::max()))
                fail("Java 浮点参数无效");
            if (type == 'F')
                result.f = float(x);
            else
                result.d = x;
            break;
        }
        default:
            fail("不支持的 Java 基本类型");
    }
    return result;
}
inline QVariant resultValue(char type, jvalue v) {
    switch (type) {
        case 'Z':
            return bool(v.z);
        case 'B':
            return QVariant::fromValue(quint8(v.b));
        case 'C':
            return int(v.c);
        case 'S':
            return QVariant::fromValue(qint16(v.s));
        case 'I':
            return int(v.i);
        case 'J':
            return qlonglong(v.j);
        case 'F':
            return QVariant::fromValue(float(v.f));
        case 'D':
            return v.d;
        default:
            fail("不支持的 Java 返回类型");
    }
}

inline void sizeLimit(int n) {
    if (n < 0 || n > maxArray)
        fail("Java 数组长度应在 0 到 262144 之间");
}
inline int newArray(Session &s, int n, int type) {
    sizeLimit(n);
    if (type < 1 || type > 8)
        fail("无效的数组类型");
    switch ("ZBCSIJFD"[type - 1]) {
#define CREATE(tag, suffix, T, member)                                                                     \
    case tag:                                                                                              \
        return s.keep(s.e->New##suffix##Array(n));
        ECC_JAVA_PRIMITIVES(CREATE)
#undef CREATE
    }
    fail("无效的数组类型");
}
struct ArrayRef {
    Session &s;
    jarray value;
    QByteArray signature;
    int size;

    ArrayRef(Session &s, int id) : s(s) {
        auto obj = s.object(id);
        signature = s.type(obj);
        if (signature.size() < 2 || !signature.startsWith('['))
            fail("标志符没有引用 Java 数组");
        value = static_cast<jarray>(obj);
        size = s.checked(s.e->GetArrayLength(value));
    }
    void check(int index, bool objects) const {
        if (index < 0 || index >= size)
            fail("Java 数组从 0 开始计数，当前下标越界");
        if (objects != (signature[1] == 'L' || signature[1] == '['))
            fail("Java 数组种类不匹配");
    }
    QVariant read(int index) const {
        check(index, false);
        jvalue v{};
        switch (signature.at(1)) {
#define READ(tag, suffix, T, member)                                                                       \
    case tag:                                                                                              \
        s.e->Get##suffix##ArrayRegion(static_cast<T##Array>(value), index, 1, &v.member);                  \
        break;
            ECC_JAVA_PRIMITIVES(READ)
#undef READ
            default:
                fail("Java 数组元素类型无效");
        }
        s.check();
        return resultValue(signature.at(1), v);
    }
    bool write(int index, const QVariant &item) const {
        check(index, false);
        auto v = scalar(signature.at(1), item);
        switch (signature.at(1)) {
#define WRITE(tag, suffix, T, member)                                                                      \
    case tag:                                                                                              \
        s.e->Set##suffix##ArrayRegion(static_cast<T##Array>(value), index, 1, &v.member);                  \
        break;
            ECC_JAVA_PRIMITIVES(WRITE)
#undef WRITE
            default:
                fail("Java 数组元素类型无效");
        }
        s.check();
        return true;
    }
    int readObject(int index) const {
        check(index, true);
        return s.keep(s.e->GetObjectArrayElement(static_cast<jobjectArray>(value), index));
    }
    bool writeObject(int index, int id) const {
        check(index, true);
        jobject obj = id ? s.object(id) : nullptr;
        if (obj) {
            auto element = signature.mid(1);
            if (element.startsWith('L'))
                element = element.mid(1, element.size() - 2);
            s.requireType(obj, element);
        }
        s.e->SetObjectArrayElement(static_cast<jobjectArray>(value), index, obj);
        s.check();
        return true;
    }
};

inline int newObjects(Session &s, int n, int classId, int initial) {
    sizeLimit(n);
    auto klass = s.klass(classId);
    if (s.name(klass).startsWith('['))
        fail("只支持一维 Java 对象数组");
    auto item = initial ? s.object(initial) : nullptr;
    if (item && !s.checked(s.e->IsInstanceOf(item, klass)))
        fail("Java 对象数组的初始值类型不匹配");
    return s.keep(s.e->NewObjectArray(n, klass, item));
}
} // namespace e::rt::java
