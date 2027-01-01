#include "mixer.hpp"
#if defined(Q_OS_MACOS)
#include <CoreAudio/CoreAudio.h>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>
#elif defined(ECC_HAS_ALSA)
#include <alsa/asoundlib.h>
#endif

using namespace e::rt;
namespace {
using namespace e::rt::mixer;
#if defined(Q_OS_MACOS)
#include "mixer_mac.hpp"
#elif defined(Q_OS_WIN)
#include "mixer_win.hpp"
#elif defined(ECC_HAS_ALSA)
#include "mixer_linux.hpp"
#endif

std::shared_ptr<Device> defaultOutput() {
    // Headless applications and tests can opt out even on a host with a
    // fully functional mixer. Construction and metadata queries do no I/O.
    if (qEnvironmentVariableIsSet("ECC_DISABLE_MIXER"))
        return {};
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN) || defined(ECC_HAS_ALSA)
    auto output = std::make_shared<SystemOutput>();
    if (output->connect())
        return output;
#endif
    return {};
}
Controller *controller(Object *object) {
    return dynamic_cast<Controller *>(object);
}
} // namespace

extern "C" {
Object *e_mixer_new() {
    return new Controller;
}
i32 e_mixer_open(Object *o) {
    auto c = controller(o);
    return c ? c->open(defaultOutput()) : 0;
}
i32 e_mixer_state(Object *o) {
    auto c = controller(o);
    return c ? c->state() : 0;
}
i32 e_mixer_close(Object *o, i32 volume, i32 mute) {
    auto c = controller(o);
    return c && c->close(volume, mute);
}
i32 e_mixer_muted(Object *o) {
    auto c = controller(o);
    return c && c->muted();
}
i32 e_mixer_mute(Object *o, i32 value) {
    auto c = controller(o);
    return c && c->mute(value);
}
i32 e_mixer_levels(Object *o, i32 *left, i32 *right) {
    auto c = controller(o);
    return c && c->levels(left, right);
}
i32 e_mixer_set_levels(Object *o, i32 left, i32 right) {
    auto c = controller(o);
    return c && c->setLevels({left, right});
}
Object *e_mixer_name(Object *o) {
    auto c = controller(o);
    return text(c ? c->name() : QString{});
}
} // extern "C"
