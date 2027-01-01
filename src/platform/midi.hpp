#pragma once
#include <QtCore/QString>
#include <QtCore/QVector>
#include <array>
#include <bitset>
#include <functional>
#include <memory>
#include <mutex>

namespace e::rt::midi {
struct Device {
    QString name, key;
    quint32 id = 0, port = 0;
    bool operator==(const Device &other) const {
        return id == other.id && port == other.port && key == other.key && name == other.name;
    }
};
// Only these three channel events cross the platform API. No arbitrary
// packet, file, sequencer playback, input endpoint or volume controls.
struct Event {
    enum Kind { Off = 0x80, On = 0x90, Program = 0xc0 };
    Kind kind;
    int channel, value;
    quint8 status() const { return quint8(int(kind) | channel); }
    quint8 velocity() const { return kind == On ? 64 : 0; }
};
struct Port {
    virtual ~Port() = default;
    virtual bool connected() const = 0;
    virtual bool send(Event message) = 0;
    virtual bool close() = 0;
};
struct Backend {
    std::function<QVector<Device>()> list;
    std::function<std::unique_ptr<Port>(const Device &)> open;
};
class Session final {
    std::mutex mutex;
    Backend backend;
    QVector<Device> devices;
    bool discovered = false;
    std::unique_ptr<Port> port;
    Device selected;
    std::array<int, 16> programs{};
    std::array<std::bitset<128>, 16> notes{};

    const Device *find(int index) {
        if (index < 0)
            return nullptr;
        if (!discovered)
            refresh();
        return index < devices.size() ? &devices.at(index) : nullptr;
    }
    void refresh() {
        devices = backend.list ? backend.list() : QVector<Device>{};
        discovered = true;
    }
    bool active() const { return port && port->connected(); }
    bool release() {
        if (!port)
            return true;
        // Release only notes started through this session. Resetting an
        // entire device could also silence an unrelated application.
        bool ok = port->connected();
        for (int channel = 0; channel < 16; ++channel) {
            auto &pending = notes[channel];
            if (pending.none())
                continue;
            for (int key = 0; key < 128; ++key) {
                if (pending.test(key) && (!active() || !port->send({Event::Off, channel, key})))
                    ok = false;
            }
            pending.reset();
        }
        if (!port->close())
            ok = false;
        port.reset();
        selected = {};
        programs.fill(0);
        return ok;
    }

public:
    explicit Session(Backend api) : backend(std::move(api)) {}
    ~Session() { release(); }
    int count() {
        std::lock_guard guard(mutex);
        refresh();
        return devices.size();
    }
    QString name(int index) {
        std::lock_guard guard(mutex);
        auto entry = find(index);
        return entry ? entry->name : QString{};
    }
    bool select(int index) {
        std::lock_guard guard(mutex);
        auto entry = find(index);
        if (!entry || !backend.open)
            return false;
        if (*entry == selected && active())
            return true;
        // The backend rechecks the snapshot's identity before opening.
        // A hot-plug must never retarget the index to a different device.
        auto candidate = backend.open(*entry);
        if (!candidate || !candidate->connected())
            return false;
        release();
        selected = *entry;
        port = std::move(candidate);
        return true;
    }
    bool connected() {
        std::lock_guard guard(mutex);
        return active();
    }
    bool close() {
        std::lock_guard guard(mutex);
        return release();
    }
    int program(int channel) {
        std::lock_guard guard(mutex);
        return channel >= 0 && channel < 16 ? programs[channel] : -1;
    }
    bool send(Event event) {
        std::lock_guard guard(mutex);
        if (event.channel < 0 || event.channel >= 16 || event.value < 0 || event.value >= 128 ||
            (event.kind != Event::Program && event.kind != Event::On && event.kind != Event::Off) ||
            !active() || !port->send(event))
            return false;
        if (event.kind == Event::Program)
            programs[event.channel] = event.value;
        else
            notes[event.channel].set(event.value, event.kind == Event::On);
        return true;
    }
};
} // namespace e::rt::midi
