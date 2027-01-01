// Included by midi.cpp after WinMM and SetupAPI.
bool physicalPort(const wchar_t *path) {
    const auto set = SetupDiCreateDeviceInfoList(nullptr, nullptr);
    if (set == INVALID_HANDLE_VALUE)
        return false;
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    SP_DEVINFO_DATA device{};
    device.cbSize = sizeof(device);
    DWORD size = 0, type = 0;
    bool local = false;
    if (SetupDiOpenDeviceInterfaceW(set, path, 0, &iface)) {
        // A size query also returns the owning device. The interface name
        // is opaque; do not infer a bus from its user-facing description.
        SetupDiGetDeviceInterfaceDetailW(set, &iface, nullptr, 0, &size, &device);
        wchar_t bus[64]{};
        if (size &&
            SetupDiGetDeviceRegistryPropertyW(set, &device, SPDRP_ENUMERATOR_NAME, &type,
                                              reinterpret_cast<BYTE *>(bus), sizeof(bus) - sizeof(wchar_t),
                                              nullptr) &&
            type == REG_SZ) {
            const auto name = QString::fromWCharArray(bus).toUpper();
            local = name == "USB" || name == "PCI" || name == "HDAUDIO";
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return local;
}
Device localDestination(UINT index) {
    MIDIOUTCAPSW caps{};
    if (midiOutGetDevCapsW(index, &caps, sizeof(caps)) != MMSYSERR_NOERROR ||
        caps.wTechnology != MOD_MIDIPORT || !caps.szPname[0])
        return {};
    caps.szPname[MAXPNAMELEN - 1] = 0;
    DWORD size = 0;
    auto id = reinterpret_cast<HMIDIOUT>(UINT_PTR(index));
    if (midiOutMessage(id, DRV_QUERYDEVICEINTERFACESIZE, reinterpret_cast<DWORD_PTR>(&size), 0) !=
            MMSYSERR_NOERROR ||
        !size || size > 65536 || size % sizeof(wchar_t))
        return {};
    QVector<wchar_t> path(int(size / sizeof(wchar_t)) + 1, 0);
    if (midiOutMessage(id, DRV_QUERYDEVICEINTERFACE, reinterpret_cast<DWORD_PTR>(path.data()), size) !=
            MMSYSERR_NOERROR ||
        !physicalPort(path.constData()))
        return {};
    return {QString::fromWCharArray(caps.szPname), QString::fromWCharArray(path.constData()), index, 0};
}
QVector<Device> listDevices() {
    QVector<Device> result;
    auto count = midiOutGetNumDevs();
    for (UINT i = 0; i < count; ++i) {
        auto device = localDestination(i);
        if (!device.name.isEmpty())
            result.append(device);
    }
    return result;
}
struct SystemPort final : Port {
    HMIDIOUT output = nullptr;
    Device device;
    explicit SystemPort(const Device &entry) : device(entry) {
        if (!(device == localDestination(device.id)))
            return;
        if (midiOutOpen(&output, device.id, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
            output = nullptr;
        if (output && !(device == localDestination(device.id)))
            close();
    }
    ~SystemPort() override { close(); }
    bool connected() const override {
        UINT id = 0;
        return output && midiOutGetID(output, &id) == MMSYSERR_NOERROR && id == device.id;
    }
    bool send(Event e) override {
        DWORD packet = DWORD(e.status()) | (DWORD(e.value) << 8) | (DWORD(e.velocity()) << 16);
        return midiOutShortMsg(output, packet) == MMSYSERR_NOERROR;
    }
    bool close() override {
        auto handle = output;
        output = nullptr;
        return handle && midiOutClose(handle) == MMSYSERR_NOERROR;
    }
};
