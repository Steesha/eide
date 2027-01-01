#pragma once
#include "../rt.hpp"
#include <jni.h>
#include <limits>

namespace e::rt::java {
struct Failure {
    QString reason;
};
[[noreturn]] inline void fail(const QString &reason) {
    throw Failure{reason};
}
constexpr int maxStrings = 1024 * 1024, maxEntries = 4096, maxArray = 262144;
struct Thread {
    quint64 id = 0;
    bool attached = false;
    QString error;
    ~Thread();
};
inline thread_local Thread thread;

struct Entry {
    // All stored JNI references survive PopLocalFrame. A local handle is
    // nevertheless valid only on its originating thread, until detach.
    jobject object = nullptr;
    quint64 owner = 0;
    jmethodID method = nullptr;
    jfieldID field = nullptr;
    bool isStatic = false;
    QByteArray name, signature;
    int borrows[2] = {};
    bool isObject() const { return !method && !field; }
};
struct Machine {
    QMutex lock;
    QLibrary library;
    JavaVM *vm = nullptr;
    quint64 owner = 0, lastThread = 0;
    int clients = 0, nextId = 1;
    bool stopped = false;
    QHash<int, Entry> entries;
    QHash<quint64, jthrowable> pending;

    static QString path() {
#ifdef Q_OS_WIN
        const QString suffix = "/bin/server/jvm.dll";
#elif defined(Q_OS_MACOS)
        const QString suffix = "/lib/server/libjvm.dylib";
#else
        const QString suffix = "/lib/server/libjvm.so";
#endif
        QStringList choices;
#ifdef ECC_JVM_FILE
        choices << QString::fromUtf8(ECC_JVM_FILE);
#endif
        auto home = qEnvironmentVariable("JAVA_HOME");
        if (!home.isEmpty())
            choices << QDir(home).filePath(suffix.mid(1));
        for (auto name : choices) {
            name = QDir::fromNativeSeparators(name);
            if (name.startsWith("//") || !name.endsWith(suffix) || !QDir::isAbsolutePath(name))
                continue;
            const QFileInfo file(name);
            if (!file.isFile() || file.isSymLink())
                continue;
            auto root = QDir(name.left(name.size() - suffix.size())).canonicalPath();
            if (root.isEmpty() || root.startsWith("//") || file.canonicalFilePath() != root + suffix)
                continue;
            if (!QFileInfo(root + "/include/jni.h").isFile() || !QFileInfo(root + "/release").isFile())
                continue;
            return root + suffix;
        }
        fail("没有找到本机 JDK，请配置 JAVA_HOME 指向包含标准 JNI 头文件和服务器虚拟机的 JDK");
    }
    JNIEnv *start() {
        if (stopped)
            fail("本进程的 Java 虚拟机已经关闭，不能再次创建");
        for (auto name : {"JAVA_TOOL_OPTIONS", "_JAVA_OPTIONS", "JDK_JAVA_OPTIONS"})
            if (!qgetenv(name).trimmed().isEmpty())
                fail("未启动 Java 虚拟机，请先清除自定义 Java 选项 " + QString::fromLatin1(name));
        const auto file = path();
        library.setFileName(file);
        library.setLoadHints(QLibrary::ResolveAllSymbolsHint | QLibrary::PreventUnloadHint);
        if (!library.load())
            fail("无法加载与本程序同架构的 Java 虚拟机。" + library.errorString());
        auto create = reinterpret_cast<decltype(&JNI_CreateJavaVM)>(library.resolve("JNI_CreateJavaVM"));
        auto existing =
            reinterpret_cast<decltype(&JNI_GetCreatedJavaVMs)>(library.resolve("JNI_GetCreatedJavaVMs"));
        if (!create || !existing)
            fail("JDK 缺少标准虚拟机调用接口");
        jsize count = 0;
        if (existing(nullptr, 0, &count) != JNI_OK || count)
            fail("不接管当前进程已有的 Java 虚拟机");
        auto base = QDir::cleanPath(QFileInfo(file).absolutePath() + "/..");
        // Restrict class and native lookup paths to the selected JDK. The
        // symbol table additionally admits only exact java.base signatures.
        QVector<QByteArray> settings{"-Xms8m",
                                     "-Xmx128m",
                                     "-Xrs",
                                     "-XX:-UsePerfData",
                                     "-XX:+DisableAttachMechanism",
                                     "-Djava.class.path=" + base.toLocal8Bit(),
                                     "-Djava.library.path=" + base.toLocal8Bit()};
        QVector<JavaVMOption> options;
        for (auto &option : settings)
            options.append(JavaVMOption{option.data(), nullptr});
        JavaVMInitArgs init{JNI_VERSION_1_8, options.size(), options.data(), JNI_FALSE};
        void *result = nullptr;
        JavaVM *created = nullptr;
        auto status = create(&created, &result, &init);
        if (status != JNI_OK || !result || !created) {
            stopped = true;
            fail("本机 Java 虚拟机初始化失败，JNI 状态码 " + QString::number(status));
        }
        vm = created;
        owner = thread.id;
        thread.attached = true;
        return static_cast<JNIEnv *>(result);
    }
    JNIEnv *env() {
        if (!thread.id)
            thread.id = ++lastThread;
        if (!vm)
            return start();
        void *result = nullptr;
        auto status = vm->GetEnv(&result, JNI_VERSION_1_8);
        if (status == JNI_EDETACHED)
            status = vm->AttachCurrentThreadAsDaemon(&result, nullptr);
        if (status != JNI_OK || !result)
            fail("当前线程无法连接本机 Java 虚拟机");
        thread.attached = true;
        return static_cast<JNIEnv *>(result);
    }
    void detach(bool leaving = false) {
        if (!vm || !thread.attached)
            return;
        if (owner == thread.id && !leaving)
            fail("创建 Java 虚拟机的线程应使用销毁，不能直接断开");
        auto e = env();
        for (auto i = entries.begin(); i != entries.end();) {
            if (i->owner == thread.id) {
                e->DeleteGlobalRef(i->object);
                i = entries.erase(i);
            } else
                ++i;
        }
        if (auto error = pending.take(thread.id))
            e->DeleteGlobalRef(error);
        if (vm->DetachCurrentThread() != JNI_OK)
            fail("当前线程无法断开 Java 虚拟机");
        if (owner == thread.id)
            owner = 0;
        thread.attached = false;
    }
    void stop() {
        if (!vm)
            return;
        if (owner && thread.id != owner)
            fail("只有创建线程可以关闭 Java 虚拟机");
        auto e = env();
        for (auto &entry : entries)
            e->DeleteGlobalRef(entry.object);
        for (auto error : pending)
            e->DeleteGlobalRef(error);
        pending.clear();
        entries.clear();
        if (vm->DestroyJavaVM() != JNI_OK)
            fail("Java 虚拟机未能正常销毁");
        vm = nullptr;
        thread.attached = false;
        stopped = true;
    }
};
// A TLS destructor can run after other static destructors. Keep the small
// registry and the module loaded for that case. Owners release JVM resources.
inline Machine &machine() {
    static Machine *shared = new Machine;
    return *shared;
}
inline Thread::~Thread() {
    if (!attached)
        return;
    auto &state = machine();
    QMutexLocker guard(&state.lock);
    try {
        if (!state.clients && state.owner == id)
            state.stop();
        else
            state.detach(true);
    } catch (const Failure &) {
    }
}
struct Client final : NativeObject {
    Client() {
        auto &vm = machine();
        QMutexLocker guard(&vm.lock);
        ++vm.clients;
    }
    ~Client() override {
        auto &vm = machine();
        QMutexLocker guard(&vm.lock);
        if (--vm.clients == 0 && vm.vm && (!vm.owner || thread.id == vm.owner)) {
            try {
                vm.stop();
            } catch (const Failure &error) {
                thread.error = error.reason;
            }
        }
    }
    Client *clone() const override { return new Client; }
};

struct Session {
    Machine &state;
    JNIEnv *e;
    explicit Session(Machine &state) : state(state), e(state.env()) {
        if (e->PushLocalFrame(96) < 0) {
            e->ExceptionClear();
            fail("无法分配 Java 局部引用空间");
        }
    }
    Session(const Session &) = delete;
    ~Session() { e->PopLocalFrame(nullptr); }
    bool capture() {
        if (!e->ExceptionCheck())
            return false;
        auto exception = e->ExceptionOccurred();
        e->ExceptionClear();
        auto global = static_cast<jthrowable>(e->NewGlobalRef(exception));
        if (e->ExceptionCheck() || !global) {
            e->ExceptionClear();
            fail("无法保留 Java 异常信息");
        }
        clear();
        state.pending[thread.id] = global;
        return true;
    }
    void clear() {
        if (auto previous = state.pending.take(thread.id))
            e->DeleteGlobalRef(previous);
    }
    void check() {
        if (capture())
            fail("Java 调用抛出异常，请调用取异常文本或清除异常");
    }
    template <class T> T checked(T value) {
        check();
        return value;
    }
    Entry &entry(int id) {
        auto it = state.entries.find(id);
        if (id < 1 || it == state.entries.end() || (it->owner && it->owner != thread.id))
            fail("Java 标志符已失效或属于其他线程");
        return it.value();
    }
    jobject object(int id) {
        const auto &item = entry(id);
        if (!item.isObject())
            fail("此标志符不能作为 Java 对象引用");
        return item.object;
    }
    int store(Entry entry) {
        if (!entry.object)
            return 0;
        if (state.entries.size() >= maxEntries || state.nextId == std::numeric_limits<int>::max())
            fail("Java 引用数量已达上限，请释放不再使用的引用");
        entry.object = checked(e->NewGlobalRef(entry.object));
        if (!entry.object)
            fail("不能建立 Java 引用");
        int id = state.nextId++;
        state.entries.insert(id, entry);
        return id;
    }
    int keep(jobject value, bool global = false) {
        check();
        Entry ref;
        ref.object = value;
        ref.owner = global ? 0 : thread.id;
        return store(ref);
    }
    bool discard(int id, bool global) {
        auto &ref = entry(id);
        if (!ref.isObject() || (ref.owner == 0) != global)
            fail("Java 引用种类不匹配");
        e->DeleteGlobalRef(ref.object);
        state.entries.remove(id);
        return true;
    }
    jclass builtin(const QByteArray &name) {
        auto type = checked(e->FindClass(name.constData()));
        if (!type)
            fail("本机 JDK 缺少所需的内置类型");
        return type;
    }
    void requireType(jobject object, const QByteArray &name) {
        if (!object || !checked(e->IsInstanceOf(object, builtin(name))))
            fail("Java 引用类型不匹配");
    }
    jclass klass(int id) {
        auto value = object(id);
        requireType(value, "java/lang/Class");
        return static_cast<jclass>(value);
    }
    QString string(jstring value) {
        if (!value)
            return {};
        auto n = checked(e->GetStringLength(value));
        if (n > maxStrings)
            fail("Java 字符串过长");
        auto chars = checked(e->GetStringChars(value, nullptr));
        if (!chars)
            fail("不能读取 Java 字符串");
        auto result = QString::fromUtf16(chars, n);
        e->ReleaseStringChars(value, chars);
        return result;
    }
    QByteArray name(jclass klass) {
        auto getName =
            checked(e->GetMethodID(builtin("java/lang/Class"), "getName", "()Ljava/lang/String;"));
        if (!getName)
            fail("无法取得 Java 类名称");
        auto result = checked(e->CallObjectMethod(klass, getName));
        return string(static_cast<jstring>(result)).replace('.', '/').toLatin1();
    }
    QByteArray type(jobject value) { return name(checked(e->GetObjectClass(value))); }
};

template <class F> QVariant query(F task, bool allowException = false) {
    auto &vm = machine();
    QMutexLocker guard(&vm.lock);
    thread.error.clear();
    try {
        Session context(vm);
        if (!allowException && vm.pending.contains(thread.id))
            fail("请先处理当前线程待处理的 Java 异常");
        auto result = QVariant(task(context));
        context.check();
        return result;
    } catch (const Failure &error) {
        thread.error = error.reason;
        return {};
    }
}
} // namespace e::rt::java
