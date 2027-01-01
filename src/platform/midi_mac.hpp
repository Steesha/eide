// Included by midi.cpp after CoreMIDI's public headers.
QString midiProperty(MIDIObjectRef object, CFStringRef property) {
    CFStringRef value = nullptr;
    if (MIDIObjectGetStringProperty(object, property, &value) != noErr || !value)
        return {};
    const auto result = QString::fromCFString(value);
    CFRelease(value);
    return result;
}
Device localDestination(MIDIEndpointRef endpoint) {
    MIDIEntityRef entity = 0;
    MIDIDeviceRef device = 0;
    SInt32 offline = 0, hidden = 0, uid = 0;
    if (!endpoint || MIDIEndpointGetEntity(endpoint, &entity) != noErr || !entity ||
        MIDIEntityGetDevice(entity, &device) != noErr || !device ||
        MIDIObjectGetIntegerProperty(endpoint, kMIDIPropertyUniqueID, &uid) != noErr || !uid)
        return {};
    MIDIObjectGetIntegerProperty(device, kMIDIPropertyOffline, &offline);
    MIDIObjectGetIntegerProperty(endpoint, kMIDIPropertyPrivate, &hidden);
    if (offline || hidden)
        return {};
    // Virtual application destinations have no entity. A network or IAC
    // destination *can* have one, so also require a physical bus driver.
    const auto driver = midiProperty(device, kMIDIPropertyDriverOwner);
    const auto kind = driver.toLower();
    if (!kind.startsWith("com.apple.") || !kind.contains("midi") ||
        (!kind.contains("usb") && !kind.contains("firewire") && !kind.endsWith("midifwdriver")))
        return {};
    auto name = midiProperty(endpoint, kMIDIPropertyDisplayName);
    if (name.isEmpty())
        name = midiProperty(endpoint, kMIDIPropertyName);
    return {name, driver, quint32(endpoint), quint32(uid)};
}
struct CoreClient {
    MIDIClientRef ref = 0;
    CoreClient() {
        if (MIDIClientCreate(CFSTR("ECC MIDI Output"), nullptr, nullptr, &ref) != noErr)
            ref = 0;
    }
    ~CoreClient() {
        if (ref)
            MIDIClientDispose(ref);
    }
    CoreClient(const CoreClient &) = delete;
    CoreClient &operator=(const CoreClient &) = delete;
};
std::shared_ptr<CoreClient> systemClient() {
    // CoreMIDI warns that disposing the process's last client can prevent
    // subsequent connections. Keep one lazy client, but dispose each output
    // port on close. An uninitialized or disabled session owns neither.
    static std::mutex mutex;
    static std::shared_ptr<CoreClient> instance;
    std::lock_guard guard(mutex);
    if (!instance || !instance->ref)
        instance = std::make_shared<CoreClient>();
    return instance;
}
QVector<Device> listDevices() {
    QVector<Device> result;
    auto client = systemClient();
    if (!client->ref)
        return result;
    auto count = MIDIGetNumberOfDestinations();
    for (ItemCount i = 0; i < count; ++i) {
        auto device = localDestination(MIDIGetDestination(i));
        if (!device.name.isEmpty())
            result.append(device);
    }
    return result;
}
struct SystemPort final : Port {
    std::shared_ptr<CoreClient> client = systemClient();
    MIDIPortRef port = 0;
    Device device;
    explicit SystemPort(const Device &entry) : device(entry) {
        if (!client->ref || !(device == localDestination(device.id)))
            return;
        if (MIDIOutputPortCreate(client->ref, CFSTR("ECC Output"), &port) != noErr)
            port = 0;
    }
    ~SystemPort() override { close(); }
    bool connected() const override { return port && device == localDestination(device.id); }
    bool send(Event e) override {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 110000
        if (__builtin_available(macOS 11.0, *)) {
            MIDIEventList list{};
            auto packet = MIDIEventListInit(&list, kMIDIProtocol_1_0);
            const UInt32 word =
                0x20000000u | (UInt32(e.status()) << 16) | (UInt32(e.value) << 8) | e.velocity();
            return MIDIEventListAdd(&list, sizeof(list), packet, 0, 1, &word) &&
                   MIDISendEventList(port, device.id, &list) == noErr;
        }
#endif
#if __MAC_OS_X_VERSION_MIN_REQUIRED < 110000
        MIDIPacketList list{};
        auto packet = MIDIPacketListInit(&list);
        const Byte bytes[]{e.status(), Byte(e.value), e.velocity()};
        return MIDIPacketListAdd(&list, sizeof(list), packet, 0, e.kind == Event::Program ? 2 : 3, bytes) &&
               MIDISend(port, device.id, &list) == noErr;
#else
        return false;
#endif
    }
    bool close() override {
        auto handle = port;
        port = 0;
        return handle && MIDIPortDispose(handle) == noErr;
    }
};
