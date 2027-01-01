// The selected AudioDeviceID is checked before every operation. A change
// of default output must not redirect a pending adjustment to a new device.
class SystemOutput final : public Device {
    using Address = AudioObjectPropertyAddress;
    static constexpr auto output = kAudioObjectPropertyScopeOutput;
    static constexpr auto global = kAudioObjectPropertyScopeGlobal;
    AudioDeviceID id = kAudioObjectUnknown;
    struct Control {
        Address address[2]{};
        bool stereo = false, available = false;
    } volume, muteControl;
    template <typename T> static bool get(AudioObjectID object, Address address, T &data) {
        UInt32 size = sizeof(data);
        return AudioObjectGetPropertyData(object, &address, 0, nullptr, &size, &data) == noErr &&
               size == sizeof(data);
    }
    static AudioDeviceID selected() {
        AudioDeviceID device = kAudioObjectUnknown;
        get(kAudioObjectSystemObject, {kAudioHardwarePropertyDefaultOutputDevice, global, 0}, device);
        return device;
    }
    bool writable(Address address) const {
        Boolean ok = false;
        return AudioObjectHasProperty(id, &address) &&
               AudioObjectIsPropertySettable(id, &address, &ok) == noErr && ok;
    }
    Control find(AudioObjectPropertySelector selector, bool preferStereo) const {
        Address main{selector, output, 0};
        const bool master = writable(main);
        if (preferStereo || !master) {
            UInt32 pair[2]{};
            if (!get(id, {kAudioDevicePropertyPreferredChannelsForStereo, output, 0}, pair)) {
                pair[0] = 1;
                pair[1] = 2;
            }
            Address a{selector, output, pair[0]}, b{selector, output, pair[1]};
            if (pair[0] && pair[1] && pair[0] != pair[1] && writable(a) && writable(b))
                return {{a, b}, true, true};
            if (!master && pair[0] && writable(a) && !AudioObjectHasProperty(id, &b))
                return {{a, a}, false, true};
        }
        return {{main, main}, false, master};
    }
    template <class T> bool pair(const Control &control, T &a, T &b) const {
        if (!control.available || id != selected() || !get(id, control.address[0], a))
            return false;
        b = a;
        return !control.stereo || get(id, control.address[1], b);
    }
    template <class T> bool adjust(const Control &control, T a, T b) {
        if (!control.available || id != selected())
            return false;
        return setPair(
            control.stereo, a, b, [&](int n, T &value) { return get(id, control.address[n], value); },
            [&](int n, T value) {
                return AudioObjectSetPropertyData(id, &control.address[n], 0, nullptr, sizeof(value),
                                                  &value) == noErr;
            });
    }

public:
    bool connect() {
        id = selected();
        UInt32 type = 0;
        if (id == kAudioObjectUnknown || !get(id, {kAudioDevicePropertyTransportType, global, 0}, type))
            return false;
        if (type == kAudioDeviceTransportTypeAirPlay || type == kAudioDeviceTransportTypeAVB ||
            type == kAudioDeviceTransportTypeRemoteScreen ||
            type == kAudioDeviceTransportTypeRemoteStreaming)
            return false;
        CFStringRef label = nullptr;
        if (get(id, {kAudioObjectPropertyName, global, 0}, label) && label) {
            name = QString::fromCFString(label);
            CFRelease(label);
        }
        volume = find(kAudioDevicePropertyVolumeScalar, true);
        muteControl = find(kAudioDevicePropertyMute, false);
        return volume.available || muteControl.available;
    }
    bool read(Levels &levels) override {
        Float32 left = 0, right = 0;
        if (!pair(volume, left, right))
            return false;
        levels = {fromScalar(left), fromScalar(right)};
        return levels.valid();
    }
    bool write(Levels levels) override {
        return adjust(volume, toScalar(levels.left), toScalar(levels.right));
    }
    bool muted(bool &value) override {
        UInt32 left = 0, right = 0;
        if (!pair(muteControl, left, right))
            return false;
        value = left && right;
        return true;
    }
    bool mute(bool value) override { return adjust(muteControl, UInt32(value), UInt32(value)); }
};
