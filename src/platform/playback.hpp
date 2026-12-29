#pragma once
#include <QImage>
#include <functional>
#include <memory>

namespace e::rt::playback {
// Opening a file never starts an output stream. The image control requests
// silent video and paints the frames it receives in its own widget.
class Player final {
    struct State;
    std::unique_ptr<State> state;
public:
    Player();
    ~Player();
    Player(const Player &)=delete;
    Player &operator=(const Player &)=delete;
    bool open(const QString &file,bool videoOnly=false);
    bool close();
    bool video() const;
    int mode() const;
    int length() const;
    int position() const;
    int rate() const;
    int frames() const;
    int currentFrame() const;
    bool seekFrame(int index);
    bool play(int position=-1);
    bool pause();
    bool stop();
    void repeat(bool loop);
    bool speed(double factor);
    bool setVolume(int left,int right);
    int volume(bool right) const;
    void setFrameHandler(std::function<void(const QImage &)> receiver);
};
} // namespace e::rt::playback
