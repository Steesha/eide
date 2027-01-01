#include "gamepad.hpp"
#if defined(Q_OS_WIN)
#include "../rt.hpp"
#include <windows.h>
#include <Xinput.h>
#elif defined(ECC_SDL_GAMEPAD)
#include <SDL_gamecontroller.h>
#include <SDL.h>
#elif defined(ECC_HAS_GAMEPAD)
#include <QGamepad>
#include <QGamepadManager>
#endif

namespace e::rt {
namespace {
#if defined(Q_OS_WIN) || defined(ECC_SDL_GAMEPAD)
double normalized(qint16 n) {
    return n / (n < 0 ? 32768. : 32767.);
}
#endif

#ifdef Q_OS_WIN
std::atomic<DWORD> activeSlot{XUSER_MAX_COUNT};
void stopOnExit() {
    const auto n = activeSlot.exchange(XUSER_MAX_COUNT);
    if (n < XUSER_MAX_COUNT) {
        XINPUT_VIBRATION zero{};
        XInputSetState(n, &zero);
    }
}
class Device final : public Gamepad {
    DWORD slot = XUSER_MAX_COUNT;
    bool vibrating = false;

public:
    ~Device() override { close(); }
    bool poll(PadState &s) override {
        XINPUT_STATE state{};
        if (slot == XUSER_MAX_COUNT) {
            for (DWORD n = 0; n < XUSER_MAX_COUNT; ++n) {
                if (XInputGetState(n, &state) == ERROR_SUCCESS) {
                    slot = n;
                    break;
                }
            }
            if (slot == XUSER_MAX_COUNT)
                return false;
        } else if (XInputGetState(slot, &state) != ERROR_SUCCESS) {
            close();
            return false;
        }
        const auto &p = state.Gamepad;
        auto key = [&](WORD mask) {
            return (p.wButtons & mask) != 0;
        };
        s.name = QStringLiteral("XInput %1").arg(slot + 1);
        s.stick = {normalized(p.sThumbLX), -normalized(p.sThumbLY)};
        s.dpad = {key(XINPUT_GAMEPAD_DPAD_RIGHT) - key(XINPUT_GAMEPAD_DPAD_LEFT),
                  key(XINPUT_GAMEPAD_DPAD_DOWN) - key(XINPUT_GAMEPAD_DPAD_UP)};
        s.buttons = {key(XINPUT_GAMEPAD_A),
                     key(XINPUT_GAMEPAD_B),
                     key(XINPUT_GAMEPAD_X),
                     key(XINPUT_GAMEPAD_Y),
                     key(XINPUT_GAMEPAD_LEFT_SHOULDER),
                     key(XINPUT_GAMEPAD_RIGHT_SHOULDER),
                     p.bLeftTrigger > 127,
                     p.bRightTrigger > 127,
                     key(XINPUT_GAMEPAD_BACK),
                     key(XINPUT_GAMEPAD_START),
                     key(XINPUT_GAMEPAD_LEFT_THUMB),
                     key(XINPUT_GAMEPAD_RIGHT_THUMB),
                     false};
        return true;
    }
    bool rumble(quint16 low, quint16 high) override {
        if (slot == XUSER_MAX_COUNT)
            return false;
        XINPUT_VIBRATION motors{low, high};
        if (XInputSetState(slot, &motors) != ERROR_SUCCESS)
            return false;
        stopGamepadMotors = stopOnExit;
        vibrating = low || high;
        activeSlot = vibrating ? slot : XUSER_MAX_COUNT;
        return true;
    }
    bool sustain(quint16, quint16) override {
        // XInput already keeps the effect running. Do not restart it on
        // another device if the user reuses this controller slot.
        XINPUT_STATE state{};
        return vibrating && XInputGetState(slot, &state) == ERROR_SUCCESS;
    }
    void close() override {
        if (vibrating)
            stopOnExit();
        vibrating = false;
        slot = XUSER_MAX_COUNT;
    }
};
#elif defined(ECC_SDL_GAMEPAD)
class Device final : public Gamepad {
    bool initialized = false;
    SDL_GameController *pad = nullptr;

public:
    ~Device() override { close(); }
    void close() override {
        if (pad)
            SDL_GameControllerClose(pad);
        pad = nullptr;
        if (initialized)
            SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
        initialized = false;
    }
    bool poll(PadState &s) override {
        if (!initialized) {
            bool ownEvents = !SDL_WasInit(SDL_INIT_JOYSTICK);
            if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0)
                return false;
            initialized = true;
            if (ownEvents) {
                // Qt owns the event loop. Poll without filling an SDL queue.
                SDL_GameControllerEventState(SDL_IGNORE);
                SDL_JoystickEventState(SDL_IGNORE);
            }
        }
        SDL_GameControllerUpdate();
        if (pad && !SDL_GameControllerGetAttached(pad)) {
            SDL_GameControllerClose(pad);
            pad = nullptr;
            return false;
        }
        if (!pad) {
            const int count = SDL_NumJoysticks();
            for (int n = 0; n < count && !pad; ++n)
                if (SDL_IsGameController(n))
                    pad = SDL_GameControllerOpen(n);
            if (!pad)
                return false;
        }
        auto axis = [this](SDL_GameControllerAxis a) {
            return SDL_GameControllerGetAxis(pad, a);
        };
        auto key = [this](SDL_GameControllerButton b) {
            return SDL_GameControllerGetButton(pad, b) != 0;
        };
        s.name = QString::fromUtf8(SDL_GameControllerName(pad));
        s.stick = {normalized(axis(SDL_CONTROLLER_AXIS_LEFTX)),
                   normalized(axis(SDL_CONTROLLER_AXIS_LEFTY))};
        s.dpad = {key(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) - key(SDL_CONTROLLER_BUTTON_DPAD_LEFT),
                  key(SDL_CONTROLLER_BUTTON_DPAD_DOWN) - key(SDL_CONTROLLER_BUTTON_DPAD_UP)};
        s.buttons = {key(SDL_CONTROLLER_BUTTON_A),
                     key(SDL_CONTROLLER_BUTTON_B),
                     key(SDL_CONTROLLER_BUTTON_X),
                     key(SDL_CONTROLLER_BUTTON_Y),
                     key(SDL_CONTROLLER_BUTTON_LEFTSHOULDER),
                     key(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER),
                     axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16383,
                     axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16383,
                     key(SDL_CONTROLLER_BUTTON_BACK),
                     key(SDL_CONTROLLER_BUTTON_START),
                     key(SDL_CONTROLLER_BUTTON_LEFTSTICK),
                     key(SDL_CONTROLLER_BUTTON_RIGHTSTICK),
                     key(SDL_CONTROLLER_BUTTON_GUIDE)};
        return true;
    }
    bool rumble(quint16 low, quint16 high) override {
        // Renewed while the active window holds exclusive input. Expire
        // automatically if the program exits or its GUI thread gets stuck.
        return pad && SDL_GameControllerGetAttached(pad) &&
               SDL_GameControllerRumble(pad, low, high, (low || high) ? 1000 : 0) == 0;
    }
};
#elif defined(ECC_HAS_GAMEPAD)
class Device final : public Gamepad {
    std::unique_ptr<QGamepad> pad;

public:
    void close() override { pad.reset(); }
    bool poll(PadState &s) override {
        if (pad && !pad->isConnected()) {
            close();
            return false;
        }
        if (!pad) {
            const auto ids = QGamepadManager::instance()->connectedGamepads();
            if (ids.isEmpty())
                return false;
            pad = std::make_unique<QGamepad>(ids.first());
        }
        s.name = pad->name();
        s.stick = {pad->axisLeftX(), pad->axisLeftY()};
        s.dpad = {pad->buttonRight() - pad->buttonLeft(), pad->buttonDown() - pad->buttonUp()};
        s.buttons = {pad->buttonA(),      pad->buttonB(),     pad->buttonX(),       pad->buttonY(),
                     pad->buttonL1(),     pad->buttonR1(),    pad->buttonL2() > .5, pad->buttonR2() > .5,
                     pad->buttonSelect(), pad->buttonStart(), pad->buttonL3(),      pad->buttonR3(),
                     pad->buttonCenter()};
        return true;
    }
    bool rumble(quint16, quint16) override { return false; }
};
#endif
} // namespace

std::unique_ptr<Gamepad> systemGamepad() {
#if defined(Q_OS_WIN) || defined(ECC_SDL_GAMEPAD) || defined(ECC_HAS_GAMEPAD)
    if (!qEnvironmentVariableIsSet("ECC_DISABLE_GAMEPAD"))
        return std::make_unique<Device>();
#endif
    return {};
}
} // namespace e::rt
