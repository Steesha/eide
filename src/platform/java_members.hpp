#pragma once
#include "java_values.hpp"

namespace e::rt::java {
// Resolve only exact signatures known to this bridge. Class/field/method
// queries are checked *before* JNI, which can initialize a type on lookup.
inline bool allowedClass(const QByteArray &name) {
    static const QSet<QByteArray> classes{"java/lang/Object",
                                          "java/lang/Class",
                                          "java/lang/String",
                                          "java/lang/CharSequence",
                                          "java/lang/Comparable",
                                          "java/io/Serializable",
                                          "java/lang/Number",
                                          "java/lang/Math",
                                          "java/lang/StrictMath",
                                          "java/lang/Boolean",
                                          "java/lang/Character",
                                          "java/lang/Byte",
                                          "java/lang/Short",
                                          "java/lang/Integer",
                                          "java/lang/Long",
                                          "java/lang/Float",
                                          "java/lang/Double",
                                          "java/lang/Throwable",
                                          "java/lang/Exception",
                                          "java/lang/RuntimeException",
                                          "java/lang/IllegalArgumentException",
                                          "java/lang/NullPointerException",
                                          "java/lang/ArithmeticException",
                                          "java/lang/IndexOutOfBoundsException",
                                          "java/lang/StringIndexOutOfBoundsException",
                                          "java/lang/ArrayIndexOutOfBoundsException",
                                          "java/lang/NumberFormatException",
                                          "java/util/Arrays"};
    if (classes.contains(name))
        return true;
    if (name.size() == 2 && name.at(0) == '[')
        return QByteArray("ZBCSIJFD").contains(name.at(1));
    return name.startsWith("[L") && name.endsWith(';') && classes.contains(name.mid(2, name.size() - 3));
}
inline QByteArray classLabel(Object *name) {
    auto raw = bytes(name);
    if (raw.size() > 128 || raw.contains('\0') || !allowedClass(raw.replace('.', '/')))
        fail("仅允许内置的 JDK 文本、数值、数组和异常类型，不加载用户类");
    return raw;
}
inline char wrapperType(const QByteArray &owner) {
    static const QHash<QByteArray, char> kinds{{"java/lang/Boolean", 'Z'},   {"java/lang/Byte", 'B'},
                                               {"java/lang/Character", 'C'}, {"java/lang/Short", 'S'},
                                               {"java/lang/Integer", 'I'},   {"java/lang/Long", 'J'},
                                               {"java/lang/Float", 'F'},     {"java/lang/Double", 'D'}};
    return kinds.value(owner);
}
inline bool allowedField(const QByteArray &owner, const QByteArray &name, const QByteArray &signature) {
    if (owner == "java/lang/Math" || owner == "java/lang/StrictMath")
        return signature == "D" && (name == "PI" || name == "E");
    auto kind = wrapperType(owner);
    if (kind == 'Z')
        return signature == "Ljava/lang/Boolean;" && (name == "TRUE" || name == "FALSE");
    if (!kind)
        return false;
    if (name == "BYTES" || name == "SIZE")
        return signature == "I";
    if (signature != QByteArray(1, kind))
        return false;
    if (name == "MAX_VALUE" || name == "MIN_VALUE")
        return true;
    return (kind == 'F' || kind == 'D') && (name == "NaN" || name == "MIN_NORMAL" ||
                                            name == "POSITIVE_INFINITY" || name == "NEGATIVE_INFINITY");
}
inline bool allowedMethod(const QByteArray &owner, const QByteArray &key, bool stat) {
    if (!allowedClass(owner))
        return false;
    if (stat && (owner == "java/lang/Math" || owner == "java/lang/StrictMath")) {
        static const QSet<QByteArray> methods{"abs(I)I",
                                              "abs(J)J",
                                              "abs(F)F",
                                              "abs(D)D",
                                              "max(II)I",
                                              "max(JJ)J",
                                              "max(FF)F",
                                              "max(DD)D",
                                              "min(II)I",
                                              "min(JJ)J",
                                              "min(FF)F",
                                              "min(DD)D",
                                              "sqrt(D)D",
                                              "cbrt(D)D",
                                              "hypot(DD)D",
                                              "pow(DD)D",
                                              "exp(D)D",
                                              "log(D)D",
                                              "log10(D)D",
                                              "sin(D)D",
                                              "cos(D)D",
                                              "tan(D)D",
                                              "asin(D)D",
                                              "acos(D)D",
                                              "atan(D)D",
                                              "atan2(DD)D",
                                              "sinh(D)D",
                                              "cosh(D)D",
                                              "tanh(D)D",
                                              "ceil(D)D",
                                              "floor(D)D",
                                              "round(F)I",
                                              "round(D)J",
                                              "rint(D)D",
                                              "signum(F)F",
                                              "signum(D)D",
                                              "toRadians(D)D",
                                              "toDegrees(D)D",
                                              "addExact(II)I",
                                              "addExact(JJ)J",
                                              "multiplyExact(II)I",
                                              "multiplyExact(JJ)J",
                                              "floorDiv(II)I",
                                              "floorDiv(JJ)J",
                                              "floorMod(II)I",
                                              "floorMod(JJ)J"};
        return methods.contains(key);
    }
    if (owner == "java/lang/String") {
        static const QSet<QByteArray> instance{"<init>()V",
                                               "<init>(Ljava/lang/String;)V",
                                               "<init>([C)V",
                                               "length()I",
                                               "isEmpty()Z",
                                               "charAt(I)C",
                                               "codePointAt(I)I",
                                               "codePointCount(II)I",
                                               "equals(Ljava/lang/Object;)Z",
                                               "equalsIgnoreCase(Ljava/lang/String;)Z",
                                               "compareTo(Ljava/lang/String;)I",
                                               "contains(Ljava/lang/CharSequence;)Z",
                                               "startsWith(Ljava/lang/String;)Z",
                                               "endsWith(Ljava/lang/String;)Z",
                                               "indexOf(I)I",
                                               "indexOf(Ljava/lang/String;)I",
                                               "lastIndexOf(I)I",
                                               "lastIndexOf(Ljava/lang/String;)I",
                                               "hashCode()I",
                                               "substring(I)Ljava/lang/String;",
                                               "substring(II)Ljava/lang/String;",
                                               "concat(Ljava/lang/String;)Ljava/lang/String;",
                                               "trim()Ljava/lang/String;",
                                               "toString()Ljava/lang/String;",
                                               "toUpperCase()Ljava/lang/String;",
                                               "toLowerCase()Ljava/lang/String;",
                                               "toCharArray()[C",
                                               "getChars(II[CI)V"};
        static const QSet<QByteArray> factory{
            "valueOf(Z)Ljava/lang/String;", "valueOf(C)Ljava/lang/String;", "valueOf(I)Ljava/lang/String;",
            "valueOf(J)Ljava/lang/String;", "valueOf(F)Ljava/lang/String;", "valueOf(D)Ljava/lang/String;",
            "valueOf([C)Ljava/lang/String;"};
        return stat ? factory.contains(key) : instance.contains(key);
    }
    if (stat && owner == "java/util/Arrays") {
        for (char kind : QByteArray("ZBCSIJFD")) {
            auto arg = QByteArray("[") + kind;
            if (key == "equals(" + arg + arg + ")Z" || key == "hashCode(" + arg + ")I" ||
                key == "toString(" + arg + ")Ljava/lang/String;" || key == "fill(" + arg + kind + ")V" ||
                (kind != 'Z' && key == "sort(" + arg + ")V"))
                return true;
        }
        return false;
    }
    if (!stat && owner == "java/lang/Object")
        return key == "<init>()V" || key == "equals(Ljava/lang/Object;)Z" || key == "hashCode()I" ||
               key == "toString()Ljava/lang/String;" || key == "getClass()Ljava/lang/Class;";
    if (!stat && owner == "java/lang/Class")
        return key == "getName()Ljava/lang/String;" || key == "isArray()Z";
    if (!stat && (owner.endsWith("Exception") || owner == "java/lang/Throwable"))
        return key == "<init>()V" || key == "<init>(Ljava/lang/String;)V" ||
               key == "getMessage()Ljava/lang/String;" || key == "toString()Ljava/lang/String;";
    const auto kind = wrapperType(owner);
    if (!kind)
        return false;
    if (stat) {
        if (key == QByteArray("valueOf(") + kind + ")L" + owner + ';' ||
            key == QByteArray("toString(") + kind + ")Ljava/lang/String;" ||
            key == QByteArray("compare(") + kind + kind + ")I")
            return true;
        if (kind == 'C')
            return key == "isDigit(C)Z" || key == "isLetter(C)Z" || key == "toUpperCase(C)C" ||
                   key == "toLowerCase(C)C" || key == "isWhitespace(C)Z";
        const auto suffix = kind == 'I' ? QByteArray("Int") : owner.mid(10);
        return key == "parse" + suffix + "(Ljava/lang/String;)" + kind ||
               key == "valueOf(Ljava/lang/String;)L" + owner + ';' ||
               ((kind == 'I' || kind == 'J') &&
                (key == "toHexString(" + QByteArray(1, kind) + ")Ljava/lang/String;" ||
                 key == "parse" + suffix + "(Ljava/lang/String;I)" + kind));
    }
    if (key == QByteArray("<init>(") + kind + ")V" || key == "equals(Ljava/lang/Object;)Z" ||
        key == "hashCode()I" || key == "toString()Ljava/lang/String;")
        return true;
    if (kind == 'Z')
        return key == "booleanValue()Z";
    if (kind == 'C')
        return key == "charValue()C";
    return key == "intValue()I" || key == "longValue()J" || key == "shortValue()S" ||
           key == "byteValue()B" || key == "floatValue()F" || key == "doubleValue()D";
}

inline int lookup(Session &s, int type, Object *member, Object *descriptor, int mode) {
    auto klass = s.klass(type);
    auto owner = s.name(klass);
    auto name = bytes(member), sign = bytes(descriptor);
    if (name.isEmpty() || sign.isEmpty() || name.size() > 96 || sign.size() > 256 || name.contains('\0') ||
        sign.contains('\0') || mode < 0 || mode > 2)
        fail("Java 成员名称或签名无效");
    sign.replace('.', '/');
    if (mode == 0) {
        if (!allowedField(owner, name, sign))
            fail("不支持此静态常量或签名不匹配");
    } else if (name.contains('(') || !sign.startsWith('(') || !allowedMethod(owner, name + sign, mode == 2))
        fail("只允许标准库中指定的文本和数值操作，请检查名称与方法签名");
    auto &map = s.state.entries;
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        if (!it->isObject() && it->name == name && it->signature == sign && it->isStatic == (mode != 1) &&
            bool(it->field) == (mode == 0) && s.e->IsSameObject(klass, it->object))
            return it.key();
    Entry entry;
    entry.object = klass;
    entry.name = name;
    entry.signature = sign;
    entry.isStatic = mode != 1;
    auto n = name.constData(), p = sign.constData();
    if (!mode)
        entry.field = s.checked(s.e->GetStaticFieldID(klass, n, p));
    else if (mode == 1)
        entry.method = s.checked(s.e->GetMethodID(klass, n, p));
    else
        entry.method = s.checked(s.e->GetStaticMethodID(klass, n, p));
    if (!entry.field && !entry.method)
        fail("JDK 中没有此成员");
    return s.store(entry);
}

inline QVariant field(Session &s, int type, int field, bool object) {
    auto cls = s.klass(type);
    auto member = s.entry(field);
    if (!member.field || !s.e->IsSameObject(cls, member.object))
        fail("静态常量与声明类不匹配");
    auto tag = member.signature.at(0);
    if (object != (tag == 'L'))
        fail("静态字段返回种类不匹配");
    if (object)
        return s.keep(s.e->GetStaticObjectField(cls, member.field));
    jvalue result{};
    switch (tag) {
#define GET_FIELD(tag, suffix, T, v)                                                                       \
    case tag:                                                                                              \
        result.v = s.checked(s.e->GetStatic##suffix##Field(cls, member.field));                            \
        break;
        ECC_JAVA_PRIMITIVES(GET_FIELD)
#undef GET_FIELD
        default:
            fail("Java 静态字段类型无效");
    }
    return resultValue(tag, result);
}

inline QVector<jvalue> arguments(Session &s, const QByteArray &signature, Array *args, bool constructor) {
    if (!args || args->managed == constructor || args->make || args->dims.size() > 1 ||
        args->data.size() > 16)
        fail("Java 方法参数表无效");
    const int end = signature.indexOf(')');
    int at = 1;
    QVector<jvalue> values;
    for (auto slot : args->data) {
        if (at >= end)
            fail("Java 方法参数过多");
        QVariant v;
        if (constructor)
            v = int(i32(slot.value));
        else {
            auto boxed = dynamic_cast<ComponentValue *>(slot.object);
            if (!boxed)
                fail("Java 可变参数需要基本类型或对象标志符");
            v = boxed->value;
        }
        auto type = signature.at(at++);
        jvalue value{};
        if (type == 'L' || type == '[') {
            QByteArray expected;
            if (type == 'L') {
                auto next = signature.indexOf(';', at);
                if (next < at || next >= end)
                    fail("Java 对象描述符无效");
                expected = signature.mid(at, next - at);
                at = next + 1;
            } else {
                if (at >= end)
                    fail("Java 数组描述符无效");
                expected = signature.mid(at - 1, 2);
                ++at;
            }
            if (v.type() == QVariant::String &&
                (expected == "java/lang/String" || expected == "java/lang/CharSequence"))
                value.l = javaString(s, v.toString());
            else {
                int id = int(integerValue(v, 0, INT_MAX));
                if (id) {
                    value.l = s.object(id);
                    s.requireType(value.l, expected);
                }
            }
        } else
            value = scalar(type, v);
        values.append(value);
    }
    if (at != end)
        fail("Java 方法参数不足");
    return values;
}
inline int construct(Session &s, int type, int constructor, Array *args) {
    auto klass = s.klass(type);
    auto member = s.entry(constructor);
    if (!member.method || member.isStatic || member.name != "<init>" ||
        !s.e->IsSameObject(klass, member.object))
        fail("请提供该类的构造函数标志符");
    auto values = arguments(s, member.signature, args, true);
    return s.keep(s.e->NewObjectA(klass, member.method, values.constData()));
}
inline QVariant invoke(Session &s, int target, int owner, int method, int mode, Array *args) {
    auto member = s.entry(method);
    if (!member.method || mode < 0 || mode > 8 || member.name == "<init>" || member.isStatic != (mode >= 6))
        fail("Java 方法的调用方式不匹配");
    auto cls = static_cast<jclass>(member.object);
    auto receiver = s.object(target);
    if (member.isStatic) {
        if (!s.e->IsSameObject(receiver, cls))
            fail("Java 静态方法的类不匹配");
    } else {
        if (!s.checked(s.e->IsInstanceOf(receiver, cls)))
            fail("Java 方法需要兼容的对象引用");
        if (mode >= 3 && !s.e->IsSameObject(s.klass(owner), cls))
            fail("非虚拟方法的类不匹配");
    }
    auto result = member.signature.at(member.signature.indexOf(')') + 1);
    auto kind = result == 'V' ? 2 : result == 'L' || result == '[' ? 1 : 0;
    if (mode % 3 != kind)
        fail("方法返回类型不匹配，请选择基本类型、对象或空方法");
    auto input = arguments(s, member.signature, args, false);
    auto values = input.constData();
    auto id = member.method;
#define DISPATCH(t)                                                                                        \
    (member.isStatic ? s.e->CallStatic##t##MethodA(cls, id, values)                                        \
     : mode >= 3     ? s.e->CallNonvirtual##t##MethodA(receiver, cls, id, values)                          \
                     : s.e->Call##t##MethodA(receiver, id, values))
    if (kind == 1) {
        auto object = s.checked(DISPATCH(Object));
        if (object && s.type(object) == "java/lang/String" &&
            s.e->GetStringLength(static_cast<jstring>(object)) > maxStrings)
            fail("Java 方法返回的文本过长");
        return s.keep(object);
    }
    if (kind == 2) {
        DISPATCH(Void);
        s.check();
        return true;
    }
    jvalue value{};
    switch (result) {
#define CALL(tag, suffix, T, v)                                                                            \
    case tag:                                                                                              \
        value.v = s.checked(DISPATCH(suffix));                                                             \
        break;
        ECC_JAVA_PRIMITIVES(CALL)
#undef CALL
        default:
            fail("不支持的 Java 返回值类型");
    }
#undef DISPATCH
#undef ECC_JAVA_PRIMITIVES
    return resultValue(result, value);
}
} // namespace e::rt::java
