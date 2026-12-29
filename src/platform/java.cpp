#include "../libs/variant.hpp"
#include "../rt_array.hpp"
#ifdef ECC_HAS_JNI
#include "java_members.hpp"
#endif

namespace e::rt::java {
#ifdef ECC_HAS_JNI
namespace {
ComponentValue *boxed(const QVariant &v,quint8 *ok) {
    if(ok) *ok=v.isValid();
    return new ComponentValue(v);
}
template<typename F> i32 lifecycle(F task) {
    auto &vm=machine();
    QMutexLocker guard(&vm.lock);
    thread.error.clear();
    try {task(vm);return 1;}
    catch(const Failure &error) {thread.error=error.reason;return 0;}
}
bool raise(Session &s,int id,Object *message,bool create) {
    auto throwable=s.builtin("java/lang/Throwable");
    jobject value=nullptr;
    if(create) {
        auto klass=id?s.klass(id):throwable;
        if(!s.checked(s.e->IsAssignableFrom(klass,throwable))) fail("需要继承自 Throwable 的异常类");
        auto constructor=s.checked(s.e->GetMethodID(klass,"<init>","(Ljava/lang/String;)V"));
        if(!constructor) fail("该异常没有文本构造函数");
        auto description=javaString(s,unicode(message));
        value=s.checked(s.e->NewObject(klass,constructor,description));
    } else {
        value=s.object(id);
        s.requireType(value,"java/lang/Throwable");
    }
    if(!value || s.e->Throw(static_cast<jthrowable>(value))!=JNI_OK) {
        s.check();
        fail("不能抛出 Java 异常");
    }
    return s.capture();
}
int exception(Session &s,int mode) {
    auto previous=s.state.pending.value(thread.id);
    switch(mode) {
    case 0:return previous!=nullptr;
    case 1:return s.keep(previous);
    case 2:
        if(!previous) return 0;
        s.e->Throw(previous);
        s.e->ExceptionDescribe();
        s.e->ExceptionClear();
        s.clear();
        return 1;
    case 3:s.clear();return 1;
    default:fail("未知的 Java 异常操作");
    }
}
QString describe(Session &s) {
    auto previous=s.state.pending.value(thread.id);
    if(!previous) return {};
    auto type=s.builtin("java/lang/Throwable");
    auto method=s.checked(s.e->GetMethodID(type,"toString","()Ljava/lang/String;"));
    if(!method) fail("当前 JDK 不支持异常描述");
    auto value=s.checked(s.e->CallObjectMethod(previous,method));
    auto result=s.string(static_cast<jstring>(value));
    s.clear();
    return result;
}
} // namespace

extern "C" {
Object *e_java_owner() {return new Client;}
i32 e_java_start(i32 custom) {
    return lifecycle([&](Machine &m) {
        if(custom) fail("仅支持 JDK 内置类，用户类路径和本地库路径必须留空");
        m.env();
    });
}
void e_java_stop() {lifecycle([](Machine &m){m.stop();});}
i32 e_java_attach(i32 connect) {
    return lifecycle([&](Machine &m) {
        if(connect) m.env();
        else {
            if(!m.vm || !thread.attached) fail("当前线程尚未连接 Java 虚拟机");
            m.detach();
        }
    });
}
i32 e_java_version() {return query([](Session &s){return s.e->GetVersion();}).toInt();}
i32 e_java_class(Object *name) {
    return query([&](Session &s){return s.keep(s.builtin(classLabel(name)));}).toInt();
}
i32 e_java_type(i32 object,i32 parent) {
    return query([&](Session &s) {
        return s.keep(parent?s.e->GetSuperclass(s.klass(object)):s.e->GetObjectClass(s.object(object)));
    }).toInt();
}
i32 e_java_compare(i32 mode,i32 left,i32 right) {
    return query([&](Session &s)->bool {
        if(!left || !right) return false;
        switch(mode) {
        case 0:return s.e->IsInstanceOf(s.object(left),s.klass(right));
        case 1:return s.e->IsSameObject(s.object(left),s.object(right));
        case 2:return s.e->IsAssignableFrom(s.klass(left),s.klass(right));
        default:fail("未知的 Java 类型检查方式");
        }
    }).toBool();
}
i32 e_java_global(i32 object) {return query([&](Session &s){return s.keep(s.object(object),true);}).toInt();}
i32 e_java_delete(i32 object,i32 global) {
    return query([&](Session &s){return s.discard(object,global!=0);},true).toBool();
}
i32 e_java_symbol(i32 klass,Object *name,Object *signature,i32 mode) {
    return query([&](Session &s){return lookup(s,klass,name,signature,mode);}).toInt();
}
ComponentValue *e_java_field(i32 klass,i32 member,i32 object,quint8 *ok) {
    return boxed(query([&](Session &s){return field(s,klass,member,object!=0);}),ok);
}
i32 e_java_new(i32 klass,i32 constructor,Array *args) {
    return query([&](Session &s){return construct(s,klass,constructor,args);}).toInt();
}
ComponentValue *e_java_invoke(i32 target,i32 klass,i32 method,i32 mode,Array *args,quint8 *ok) {
    return boxed(query([&](Session &s){return invoke(s,target,klass,method,mode,args);}),ok);
}
i32 e_java_string(Object *value,i32 utf) {
    return query([&](Session &s){return s.keep(javaString(s,unicode(value),utf!=0));}).toInt();
}
i32 e_java_length(i32 string,i32 utf) {
    return query([&](Session &s) {
        auto value=stringObject(s,string);
        return utf?s.e->GetStringUTFLength(value):s.e->GetStringLength(value);
    }).toInt();
}
Object *e_java_text(i32 string,i32 utf,quint8 *ok) {
    auto result=query([&](Session &s){return borrow(s,string,utf!=0);});
    if(ok) *ok=result.isValid();
    return text(result.toString());
}
i32 e_java_release(i32 string,Object *value,i32 utf) {
    return query([&](Session &s){return releaseText(s,string,value,utf!=0);}).toBool();
}
i32 e_java_count(i32 array) {return query([&](Session &s){return ArrayRef(s,array).size;}).toInt();}
i32 e_java_array(i32 length,i32 type) {return query([&](Session &s){return newArray(s,length,type);}).toInt();}
ComponentValue *e_java_get(i32 array,i32 index,quint8 *ok) {
    return boxed(query([&](Session &s){return ArrayRef(s,array).read(index);}),ok);
}
i32 e_java_set(i32 array,i32 index,const void *slot,i32 type) {
    return query([&](Session &s){return ArrayRef(s,array).write(index,readValue(slot,type));}).toBool();
}
i32 e_java_objects(i32 length,i32 klass,i32 first) {
    return query([&](Session &s){return newObjects(s,length,klass,first);}).toInt();
}
i32 e_java_object_get(i32 array,i32 index) {
    return query([&](Session &s){return ArrayRef(s,array).readObject(index);}).toInt();
}
i32 e_java_object_set(i32 array,i32 index,i32 value) {
    return query([&](Session &s){return ArrayRef(s,array).writeObject(index,value);}).toBool();
}
i32 e_java_throw(i32 object,Object *message,i32 create) {
    return query([&](Session &s){return raise(s,object,message,create!=0);}).toBool();
}
i32 e_java_exception(i32 mode) {
    return query([&](Session &s){return exception(s,mode);},true).toInt();
}
Object *e_java_describe() {return text(query([](Session &s){return describe(s);},true).toString());}
Object *e_java_error() {return text(thread.error);}
}
#else
// Retain the ABI in SDKs built without a JDK. No library is loaded and no
// successful reference, value or status can be manufactured in this branch.
namespace {
struct Client final:NativeObject {
    Client *clone() const override {return new Client;}
};
ComponentValue *unavailable(quint8 *ok) {
    if(ok) *ok=0;
    return new ComponentValue({});
}
}
extern "C" {
Object *e_java_owner() {return new Client;}
i32 e_java_start(i32) {return 0;}
void e_java_stop() {}
i32 e_java_attach(i32) {return 0;}
i32 e_java_version() {return 0;}
i32 e_java_class(Object *) {return 0;}
i32 e_java_type(i32,i32) {return 0;}
i32 e_java_compare(i32,i32,i32) {return 0;}
i32 e_java_global(i32) {return 0;}
i32 e_java_delete(i32,i32) {return 0;}
i32 e_java_symbol(i32,Object *,Object *,i32) {return 0;}
ComponentValue *e_java_field(i32,i32,i32,quint8 *ok) {return unavailable(ok);}
i32 e_java_new(i32,i32,Array *) {return 0;}
ComponentValue *e_java_invoke(i32,i32,i32,i32,Array *,quint8 *ok) {return unavailable(ok);}
i32 e_java_string(Object *,i32) {return 0;}
i32 e_java_length(i32,i32) {return 0;}
Object *e_java_text(i32,i32,quint8 *ok) {if(ok) *ok=0;return text("");}
i32 e_java_release(i32,Object *,i32) {return 0;}
i32 e_java_count(i32) {return 0;}
i32 e_java_array(i32,i32) {return 0;}
ComponentValue *e_java_get(i32,i32,quint8 *ok) {return unavailable(ok);}
i32 e_java_set(i32,i32,const void *,i32) {return 0;}
i32 e_java_objects(i32,i32,i32) {return 0;}
i32 e_java_object_get(i32,i32) {return 0;}
i32 e_java_object_set(i32,i32,i32) {return 0;}
i32 e_java_throw(i32,Object *,i32) {return 0;}
i32 e_java_exception(i32) {return 0;}
Object *e_java_describe() {return text("");}
Object *e_java_error() {return text("当前运行库未启用 JNI。请安装本机 JDK，配置 ECC_JAVA_HOME 后重新构建运行库。");}
}
#endif
} // namespace e::rt::java
