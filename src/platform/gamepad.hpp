#pragma once
#include <QPointF>
#include <QString>
#include <array>
#include <memory>

class QWidget;
namespace e::rt {
struct Object;
struct PadState {
    QString name;
    QPointF stick;
    QPoint dpad;
    // Legacy ordinals 260..272: A B X Y L1 R1 L2 R2 Back Start L3 R3 Guide
    std::array<bool, 13> buttons{};
};

class Gamepad {
public:
    virtual ~Gamepad() = default;
    virtual bool poll(PadState &state) = 0;
    // Only affect the device selected by poll(). Never acquire a replacement
    // in response to a renewal or stop request.
    virtual bool rumble(quint16 low, quint16 high) = 0;
    virtual bool sustain(quint16 low, quint16 high) { return rumble(low, high); }
    virtual void close() = 0;
};
std::unique_ptr<Gamepad> systemGamepad();
Object *makeWindowInput(QWidget *widget, std::unique_ptr<Gamepad> gamepad);
} // namespace e::rt
