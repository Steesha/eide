#include "scene.hpp"
#include <cmath>
#include <cstring>

namespace e::scene {
namespace {
int component(int kind, const QString &name) {
    if (kind == 4 && name.size() == 3 && name.front() == '_' && name[1] >= '1' && name[1] <= '4' &&
        name[2] >= '1' && name[2] <= '4')
        return 4 * (name[1].unicode() - '1') + name[2].unicode() - '1';
    if (name.size() != 1)
        return -1;
    if (kind == 2 || kind == 3)
        return (kind == 2 ? QStringLiteral("XYZ") : QStringLiteral("XYZW")).indexOf(name.front());
    if (kind == 5)
        return QStringLiteral("abcd").indexOf(name.front());
    return -1;
}
} // namespace
QVariant Value::property(const QString &name) const {
    int index = component(kind, name);
    return index < 0 ? QVariant{} : QVariant(numbers[size_t(index)]);
}
bool Value::setProperty(const QString &name, const QVariant &value) {
    int index = component(kind, name);
    if (index < 0)
        return false;
    numbers[size_t(index)] = value.toFloat();
    return true;
}
Device::~Device() {
    if (display)
        display->deleteLater();
}
} // namespace e::scene

using namespace e::scene;
extern "C" {
Object *e_scene_new_2() {
    return new Value(2);
}
Object *e_scene_new_3() {
    return new Value(3);
}
Object *e_scene_new_4() {
    return new Value(4);
}
Object *e_scene_new_5() {
    return new Value(5);
}
Object *e_scene_new_8() {
    return new Value(8);
}
Object *e_scene_new_9() {
    return new Value(9);
}
Object *e_scene_new_14() {
    return new Value(14);
}
Object *e_scene_new_15() {
    return new Value(15);
}
Object *e_scene_new_16() {
    return new Value(16);
}
Object *e_scene_new_17() {
    return new Value(17);
}
Object *e_scene_new_18() {
    return new Value(18);
}
Object *e_scene_new_19() {
    return new Value(19);
}
Object *e_scene_new_21() {
    return new Value(21);
}
Object *e_scene_new_23() {
    return new Value(23);
}
Object *e_scene_new_24() {
    return new Value(24);
}
Object *e_scene_new_26() {
    return new Value(26);
}
Object *e_scene_new_32() {
    return new Value(32);
}
Object *e_scene_new_33() {
    return new Value(33);
}
Object *e_scene_new_37() {
    return new Value(37);
}
Object *e_scene_new_39() {
    return new Value(39);
}
i32 e_scene_float_bits(float number) {
    i32 bits;
    static_assert(sizeof(number) == sizeof(bits));
    std::memcpy(&bits, &number, sizeof(bits));
    return bits;
}
float e_scene_determinant(Value *value) {
    return float(value->matrix().determinant());
}
Object *e_scene_inverse(Value *value) {
    bool valid = false;
    auto inverse = value->matrix().inverted(&valid);
    auto out = new Value(4);
    if (valid)
        out->setMatrix(inverse);
    return out;
}
} // extern "C"
