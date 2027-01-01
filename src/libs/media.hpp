#pragma once
#include <QtCore>
#include <functional>

namespace e::rt {
struct Track {
    QString file;
    QByteArray data;
};
bool playTracks(int group, QVector<Track> tracks, int times, int pause = 0, int percent = 0,
                std::function<void(int)> progress = {});
void playEffect(const QByteArray &wave);
int mediaControl(int op);
} // namespace e::rt
