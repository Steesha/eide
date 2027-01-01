#pragma once
#include <QtCore>
#include <memory>

namespace e::rt::speech {
constexpr int maxSamples = 64 * 1024 * 1024;
struct Mono {
    int rate = 0;
    QByteArray samples; // signed 16-bit little-endian PCM
};
enum class State { Idle, Speaking, Paused, Error };
struct Engine {
    int volume = 100, rate = 0;
    virtual ~Engine() = default;
    virtual QStringList voices() const = 0;
    virtual bool select(const QString &name) = 0;
    virtual bool say(const QString &text) = 0;
    virtual bool option(int kind, int value) {
        (kind ? rate : volume) = value;
        return true;
    }
    virtual State state() const = 0;
    virtual bool control(int op) = 0;
    virtual Mono render(const QString &text) = 0;
};
std::unique_ptr<Engine> localEngine();
} // namespace e::rt::speech
