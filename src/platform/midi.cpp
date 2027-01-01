#include "../rt.hpp"
#include "midi.hpp"
#if defined(Q_OS_MACOS)
#include <CoreMIDI/CoreMIDI.h>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <setupapi.h>
#elif defined(ECC_HAS_ALSA)
#include <alsa/asoundlib.h>
#endif

using namespace e::rt;
namespace {
using namespace e::rt::midi;
#if defined(Q_OS_MACOS)
#include "midi_mac.hpp"
#elif defined(Q_OS_WIN)
#include "midi_win.hpp"
#elif defined(ECC_HAS_ALSA)
#include "midi_linux.hpp"
#endif
Backend systemOutput() {
    // One-way opt-out for headless sessions, including the compiler tests.
    // No system MIDI client is created until the caller requests a device.
    if (qEnvironmentVariableIsSet("ECC_DISABLE_MIDI"))
        return {};
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN) || defined(ECC_HAS_ALSA)
    return {listDevices, [](const Device &device) { return std::make_unique<SystemPort>(device); }};
#else
    return {};
#endif
}
struct Controller final : NativeObject {
    std::shared_ptr<Session> session = std::make_shared<Session>(systemOutput());
    Controller *clone() const override { return new Controller(*this); }
    bool same(const NativeObject *other) const override {
        auto copy = dynamic_cast<const Controller *>(other);
        return copy && copy->session == session;
    }
};
Session *state(Object *object) {
    auto controller = dynamic_cast<Controller *>(object);
    return controller ? controller->session.get() : nullptr;
}
} // namespace

extern "C" {
Object *e_midi_new() {
    return new Controller;
}
i32 e_midi_count(Object *object) {
    auto s = state(object);
    return s ? s->count() : 0;
}
Object *e_midi_name(Object *object, i32 index) {
    auto s = state(object);
    return text(s ? s->name(index) : QString{});
}
i32 e_midi_open(Object *object, i32 index) {
    auto s = state(object);
    return s && s->select(index);
}
i32 e_midi_connected(Object *object) {
    auto s = state(object);
    return s && s->connected();
}
i32 e_midi_close(Object *object) {
    auto s = state(object);
    return s && s->close();
}
i32 e_midi_set_program(Object *object, i32 channel, i32 program) {
    auto s = state(object);
    return s && s->send({midi::Event::Program, channel, program});
}
i32 e_midi_program(Object *object, i32 channel) {
    auto s = state(object);
    return s ? s->program(channel) : -1;
}
i32 e_midi_note(Object *object, i32 channel, i32 key, i32 down) {
    auto s = state(object);
    return s && s->send({down ? midi::Event::On : midi::Event::Off, channel, key});
}
}
