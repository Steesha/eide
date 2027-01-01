#include "../libs/variant.hpp"
#include "../rt_array.hpp"

namespace e::rt::java {
// Retain the ABI in SDKs built without a JDK. No library is loaded and no
// successful reference, value or status can be manufactured in this branch.
namespace {
struct Client final : NativeObject {
    Client *clone() const override { return new Client; }
};
ComponentValue *unavailable(quint8 *ok) {
    if (ok)
        *ok = 0;
    return new ComponentValue({});
}
} // namespace
extern "C" {
Object *e_java_owner() {
    return new Client;
}
i32 e_java_start(i32) {
    return 0;
}
void e_java_stop() {
}
i32 e_java_attach(i32) {
    return 0;
}
i32 e_java_version() {
    return 0;
}
i32 e_java_class(Object *) {
    return 0;
}
i32 e_java_type(i32, i32) {
    return 0;
}
i32 e_java_compare(i32, i32, i32) {
    return 0;
}
i32 e_java_global(i32) {
    return 0;
}
i32 e_java_delete(i32, i32) {
    return 0;
}
i32 e_java_symbol(i32, Object *, Object *, i32) {
    return 0;
}
ComponentValue *e_java_field(i32, i32, i32, quint8 *ok) {
    return unavailable(ok);
}
i32 e_java_new(i32, i32, Array *) {
    return 0;
}
ComponentValue *e_java_invoke(i32, i32, i32, i32, Array *, quint8 *ok) {
    return unavailable(ok);
}
i32 e_java_string(Object *, i32) {
    return 0;
}
i32 e_java_length(i32, i32) {
    return 0;
}
Object *e_java_text(i32, i32, quint8 *ok) {
    if (ok)
        *ok = 0;
    return text("");
}
i32 e_java_release(i32, Object *, i32) {
    return 0;
}
i32 e_java_count(i32) {
    return 0;
}
i32 e_java_array(i32, i32) {
    return 0;
}
ComponentValue *e_java_get(i32, i32, quint8 *ok) {
    return unavailable(ok);
}
i32 e_java_set(i32, i32, const void *, i32) {
    return 0;
}
i32 e_java_objects(i32, i32, i32) {
    return 0;
}
i32 e_java_object_get(i32, i32) {
    return 0;
}
i32 e_java_object_set(i32, i32, i32) {
    return 0;
}
i32 e_java_throw(i32, Object *, i32) {
    return 0;
}
i32 e_java_exception(i32) {
    return 0;
}
Object *e_java_describe() {
    return text("");
}
Object *e_java_error() {
    return text("当前运行库未启用 JNI。请安装本机 JDK，配置 ECC_JAVA_HOME 后重新构建运行库。");
}
}
} // namespace e::rt::java
