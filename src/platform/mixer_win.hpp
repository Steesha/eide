// Keep each COM apartment and all references in the same call. In
// particular, no endpoint interface is shared by copied runtime objects.
struct ComScope {
    HRESULT status = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool available() const { return SUCCEEDED(status) || status == RPC_E_CHANGED_MODE; }
    ~ComScope() {
        if (SUCCEEDED(status))
            CoUninitialize();
    }
};
template <class T> struct Interface {
    T *p = nullptr;
    ~Interface() {
        if (p)
            p->Release();
    }
    T *operator->() const { return p; }
    void **out() { return reinterpret_cast<void **>(&p); }
};
class SystemOutput final : public Device {
    QString endpoint;
    template <class Action> bool access(Action action) {
        ComScope com;
        Interface<IMMDeviceEnumerator> devices;
        Interface<IMMDevice> device;
        if (!com.available() ||
            FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                    __uuidof(IMMDeviceEnumerator), devices.out())) ||
            FAILED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &device.p)))
            return false;
        LPWSTR id = nullptr;
        if (FAILED(device->GetId(&id)) || !id)
            return false;
        QString selected = QString::fromWCharArray(id);
        CoTaskMemFree(id);
        if (selected.isEmpty() || (!endpoint.isEmpty() && endpoint != selected))
            return false;
        Interface<IAudioEndpointVolume> volume;
        if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, volume.out())))
            return false;
        if (endpoint.isEmpty()) {
            endpoint = selected;
            Interface<IPropertyStore> properties;
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties.p))) {
                PROPVARIANT value{};
                if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) &&
                    value.vt == VT_LPWSTR && value.pwszVal)
                    name = QString::fromWCharArray(value.pwszVal);
                PropVariantClear(&value);
            }
        }
        return action(*volume.p);
    }

public:
    bool connect() {
        return access([](IAudioEndpointVolume &) { return true; });
    }
    bool read(Levels &levels) override {
        return access([&](IAudioEndpointVolume &v) {
            UINT count = 0;
            float a = 0, b = 0;
            if (FAILED(v.GetChannelCount(&count)) || !count)
                return false;
            if (count == 1) {
                if (FAILED(v.GetMasterVolumeLevelScalar(&a)))
                    return false;
                b = a;
            } else if (FAILED(v.GetChannelVolumeLevelScalar(0, &a)) ||
                       FAILED(v.GetChannelVolumeLevelScalar(1, &b)))
                return false;
            levels = {fromScalar(a), fromScalar(b)};
            return levels.valid();
        });
    }
    bool write(Levels levels) override {
        return access([&](IAudioEndpointVolume &v) {
            UINT count = 0;
            if (FAILED(v.GetChannelCount(&count)) || !count)
                return false;
            if (count == 1)
                return levels.left == levels.right &&
                       SUCCEEDED(v.SetMasterVolumeLevelScalar(toScalar(levels.left), nullptr));
            return setPair(
                true, toScalar(levels.left), toScalar(levels.right),
                [&](int n, float &value) { return SUCCEEDED(v.GetChannelVolumeLevelScalar(n, &value)); },
                [&](int n, float value) {
                    return SUCCEEDED(v.SetChannelVolumeLevelScalar(n, value, nullptr));
                });
        });
    }
    bool muted(bool &value) override {
        return access([&](IAudioEndpointVolume &v) {
            BOOL muted = FALSE;
            if (FAILED(v.GetMute(&muted)))
                return false;
            value = muted;
            return true;
        });
    }
    bool mute(bool value) override {
        return access([&](IAudioEndpointVolume &v) { return SUCCEEDED(v.SetMute(value, nullptr)); });
    }
};
