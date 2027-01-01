// ALSA sequencer only. Never open a raw device path or subscribe to input.
struct Sequencer {
    snd_seq_t *handle = nullptr;
    Sequencer() {
        if (snd_seq_open(&handle, "hw", SND_SEQ_OPEN_OUTPUT, SND_SEQ_NONBLOCK) < 0)
            handle = nullptr;
    }
    ~Sequencer() { close(); }
    Sequencer(const Sequencer &) = delete;
    Sequencer &operator=(const Sequencer &) = delete;
    bool close() {
        auto seq = handle;
        handle = nullptr;
        return seq && snd_seq_close(seq) >= 0;
    }
};
bool localClient(const snd_seq_client_info_t *client) {
    return snd_seq_client_info_get_type(client) == SND_SEQ_KERNEL_CLIENT &&
           snd_seq_client_info_get_card(client) >= 0;
}
Device localDestination(snd_seq_client_info_t *client, const snd_seq_port_info_t *port) {
    auto type = snd_seq_port_info_get_type(port);
    auto caps = snd_seq_port_info_get_capability(port);
    if (!localClient(client) || !(type & SND_SEQ_PORT_TYPE_HARDWARE) ||
        !(type & SND_SEQ_PORT_TYPE_MIDI_GENERIC) ||
        (type & (SND_SEQ_PORT_TYPE_SOFTWARE | SND_SEQ_PORT_TYPE_APPLICATION)) ||
        !(caps & SND_SEQ_PORT_CAP_WRITE) || (caps & SND_SEQ_PORT_CAP_NO_EXPORT))
        return {};
    auto name = QString::fromLocal8Bit(snd_seq_port_info_get_name(port));
    auto key = QString::number(snd_seq_client_info_get_card(client)) + "/" +
               QString::fromLocal8Bit(snd_seq_client_info_get_name(client));
    return {name, key, quint32(snd_seq_client_info_get_client(client)),
            quint32(snd_seq_port_info_get_port(port))};
}
QVector<Device> listDevices() {
    QVector<Device> result;
    Sequencer seq;
    if (!seq.handle)
        return result;
    snd_seq_client_info_t *client;
    snd_seq_port_info_t *port;
    snd_seq_client_info_alloca(&client);
    snd_seq_port_info_alloca(&port);
    snd_seq_client_info_set_client(client, -1);
    while (snd_seq_query_next_client(seq.handle, client) >= 0) {
        if (!localClient(client))
            continue;
        snd_seq_port_info_set_client(port, snd_seq_client_info_get_client(client));
        snd_seq_port_info_set_port(port, -1);
        while (snd_seq_query_next_port(seq.handle, port) >= 0) {
            auto device = localDestination(client, port);
            if (!device.name.isEmpty())
                result.append(device);
        }
    }
    return result;
}
struct SystemPort final : Port {
    Sequencer seq;
    Device device;
    int source = -1;
    explicit SystemPort(const Device &entry) : device(entry) {
        if (!seq.handle)
            return;
        source = snd_seq_create_simple_port(seq.handle, "ECC Output",
                                            SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_NO_EXPORT,
                                            SND_SEQ_PORT_TYPE_APPLICATION | SND_SEQ_PORT_TYPE_MIDI_GENERIC);
    }
    bool connected() const override {
        if (!seq.handle || source < 0)
            return false;
        snd_seq_client_info_t *client;
        snd_seq_port_info_t *port;
        snd_seq_client_info_alloca(&client);
        snd_seq_port_info_alloca(&port);
        return snd_seq_get_any_client_info(seq.handle, int(device.id), client) >= 0 &&
               snd_seq_get_any_port_info(seq.handle, int(device.id), int(device.port), port) >= 0 &&
               device == localDestination(client, port);
    }
    bool send(Event e) override {
        snd_seq_event_t event;
        snd_seq_ev_clear(&event);
        snd_seq_ev_set_source(&event, source);
        snd_seq_ev_set_dest(&event, device.id, device.port);
        snd_seq_ev_set_direct(&event);
        switch (e.kind) {
            case Event::Program:
                snd_seq_ev_set_pgmchange(&event, e.channel, e.value);
                break;
            case Event::On:
                snd_seq_ev_set_noteon(&event, e.channel, e.value, e.velocity());
                break;
            case Event::Off:
                snd_seq_ev_set_noteoff(&event, e.channel, e.value, 0);
                break;
        }
        return snd_seq_event_output_direct(seq.handle, &event) >= 0;
    }
    bool close() override { return seq.close(); }
};
