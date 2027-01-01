// Open only the default ALSA playback mixer. A shared playback/capture
// control is deliberately not treated as an independent output control.
class SystemOutput final : public Device {
    using Channel = snd_mixer_selem_channel_id_t;
    static constexpr Channel left = SND_MIXER_SCHN_FRONT_LEFT, right = SND_MIXER_SCHN_FRONT_RIGHT;
    snd_mixer_t *mixer = nullptr;
    snd_mixer_elem_t *master() {
        if (!mixer || snd_mixer_handle_events(mixer) < 0)
            return nullptr;
        snd_mixer_selem_id_t *id;
        snd_mixer_selem_id_alloca(&id);
        snd_mixer_selem_id_set_index(id, 0);
        snd_mixer_selem_id_set_name(id, "Master");
        auto element = snd_mixer_find_selem(mixer, id);
        return element && snd_mixer_selem_is_active(element) > 0 &&
                       snd_mixer_selem_has_playback_channel(element, left) > 0
                   ? element
                   : nullptr;
    }
    static bool scale(snd_mixer_elem_t *e, long &lo, long &hi) {
        if (!e || !snd_mixer_selem_has_playback_volume(e) || snd_mixer_selem_has_common_volume(e))
            return false;
        snd_mixer_selem_get_playback_volume_range(e, &lo, &hi);
        return hi > lo && lo >= INT32_MIN && hi <= INT32_MAX;
    }
    static bool stereo(snd_mixer_elem_t *e) {
        return snd_mixer_selem_has_playback_channel(e, right) &&
               !snd_mixer_selem_has_playback_volume_joined(e);
    }
    static bool canMute(snd_mixer_elem_t *e) {
        return e && snd_mixer_selem_has_playback_switch(e) && !snd_mixer_selem_has_common_switch(e);
    }

public:
    ~SystemOutput() override {
        if (mixer)
            snd_mixer_close(mixer);
    }
    bool connect() {
        if (snd_mixer_open(&mixer, 0) < 0 || snd_mixer_attach(mixer, "default") < 0 ||
            snd_mixer_selem_register(mixer, nullptr, nullptr) < 0 || snd_mixer_load(mixer) < 0)
            return false;
        auto e = master();
        if (!e)
            return false;
        name = QString::fromLocal8Bit(snd_mixer_selem_get_name(e));
        return true;
    }
    bool read(Levels &levels) override {
        auto e = master();
        long lo = 0, hi = 0, a = 0, b = 0;
        if (!scale(e, lo, hi) || snd_mixer_selem_get_playback_volume(e, left, &a) < 0)
            return false;
        b = a;
        if (stereo(e) && snd_mixer_selem_get_playback_volume(e, right, &b) < 0)
            return false;
        auto convert = [&](long v) {
            return fromScalar((double(v) - lo) / (double(hi) - lo));
        };
        levels = {convert(a), convert(b)};
        return levels.valid();
    }
    bool write(Levels levels) override {
        auto e = master();
        long lo = 0, hi = 0;
        if (!scale(e, lo, hi))
            return false;
        const bool independent = stereo(e);
        if (!independent && levels.left != levels.right)
            return false;
        auto convert = [&](i32 v) {
            return long(qRound64(lo + (double(hi) - lo) * v / maximum));
        };
        return setPair(
            independent, convert(levels.left), convert(levels.right),
            [&](int n, long &value) {
                return snd_mixer_selem_get_playback_volume(e, n ? right : left, &value) >= 0;
            },
            [&](int n, long value) {
                return snd_mixer_selem_set_playback_volume(e, n ? right : left, value) >= 0;
            });
    }
    bool muted(bool &value) override {
        auto e = master();
        if (!canMute(e))
            return false;
        value = true;
        for (int n = 0; n <= SND_MIXER_SCHN_LAST; ++n) {
            if (!snd_mixer_selem_has_playback_channel(e, Channel(n)))
                continue;
            int enabled = 0;
            if (snd_mixer_selem_get_playback_switch(e, Channel(n), &enabled) < 0)
                return false;
            if (enabled)
                value = false;
        }
        return true;
    }
    bool mute(bool value) override {
        auto e = master();
        return canMute(e) && snd_mixer_selem_set_playback_switch_all(e, value ? 0 : 1) >= 0;
    }
};
