#pragma once
#include "../rt.hpp"
#include <cmath>
#include <memory>

namespace e::rt::mixer {
constexpr i32 maximum = 65535;
struct Levels {
    i32 left = 0, right = 0;
    bool valid() const { return left >= 0 && right >= 0 && left <= maximum && right <= maximum; }
    bool operator!=(const Levels &other) const { return left != other.left || right != other.right; }
};

// Raw channel updates are not atomic on all three platforms. Read both
// first so that a failed second write can restore the first channel.
template <class Value, class Read, class Write>
bool setPair(bool stereo, Value left, Value right, Read read, Write write) {
    if (!stereo && left != right)
        return false;
    Value a{}, b{};
    if (!read(0, a) || (stereo && !read(1, b)))
        return false;
    if (a != left && !write(0, left))
        return false;
    if (stereo && b != right && !write(1, right)) {
        if (a != left)
            write(0, a);
        return false;
    }
    return true;
}

inline i32 fromScalar(double volume) {
    if (!std::isfinite(volume) || volume < 0 || volume > 1)
        return -1;
    return qRound(volume * maximum);
}
inline float toScalar(i32 volume) {
    return float(volume) / maximum;
}

struct Device {
    QString name;
    virtual ~Device() = default;
    virtual bool read(Levels &levels) = 0;
    virtual bool write(Levels levels) = 0;
    virtual bool muted(bool &value) = 0;
    virtual bool mute(bool value) = 0;
};

class Controller final : public NativeObject {
    enum { Volume = 1, Mute = 2 };
    std::shared_ptr<Device> device;
    QTimer watch;
    int active = 0;
    Levels last;
    bool silent = false, dispatching = false;

    bool local() const { return watch.thread() == QThread::currentThread(); }
    bool observed() const {
        return ((active & Volume) && handlers.contains("音量改变")) ||
               ((active & Mute) && handlers.contains("静音改变"));
    }

public:
    Controller() {
        QObject::connect(&watch, &QTimer::timeout, &watch, [this] { poll(); });
    }
    Controller *clone() const override {
        auto copy = new Controller;
        if (local()) {
            copy->device = device;
            copy->active = active;
            copy->last = last;
            copy->silent = silent;
        }
        return copy;
    }
    int state() const { return local() ? active : 0; }
    QString name() const { return state() ? device->name : QString{}; }
    bool close(bool volume, bool mute) {
        int release = (volume ? Volume : 0) | (mute ? Mute : 0);
        if (!(state() & release))
            return false;
        active &= ~release;
        if (!observed())
            watch.stop();
        if (!active)
            device.reset();
        return true;
    }
    int open(std::shared_ptr<Device> output) {
        if (!local())
            return 0;
        close(true, true);
        if (!output)
            return 0;
        if (output->read(last) && last.valid())
            active |= Volume;
        if (output->muted(silent))
            active |= Mute;
        if (active)
            device = std::move(output);
        // Only a component with an explicitly opened controller and registered
        // events observes changes made outside the application.
        if (observed() && QCoreApplication::instance())
            watch.start(250);
        return active;
    }
    bool levels(i32 *left, i32 *right) {
        if (!left || !right || !(state() & Volume))
            return false;
        Levels current;
        if (!device->read(current) || !current.valid()) {
            close(true, false);
            return false;
        }
        *left = current.left;
        *right = current.right;
        return true;
    }
    bool muted() {
        if (!(state() & Mute))
            return false;
        bool value = false;
        if (device->muted(value))
            return value;
        close(false, true);
        return false;
    }
    bool setLevels(Levels values) {
        if (!values.valid() || !(state() & Volume) || !device->write(values))
            return false;
        poll();
        return true;
    }
    bool mute(bool value) {
        if (!(state() & Mute) || !device->mute(value))
            return false;
        poll();
        return true;
    }
    void poll() {
        if (!local() || dispatching || !observed())
            return;
        // A user handler can close or replace the component during notification.
        retain(this);
        dispatching = true;
        Levels current;
        if (handlers.contains("音量改变") && levels(&current.left, &current.right) && current != last) {
            last = current;
            notify("音量改变", {});
        }
        if (handlers.contains("静音改变")) {
            auto value = muted();
            if ((active & Mute) && value != silent) {
                silent = value;
                notify("静音改变", {});
            }
        }
        dispatching = false;
        release(this);
    }
};
} // namespace e::rt::mixer
