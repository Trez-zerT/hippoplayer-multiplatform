#pragma once
#include <QtMultimedia/QAudioBufferOutput>
#include <QtMultimedia/QAudioSink>
#include <QtMultimedia/QAudioOutput>
#include <QtMultimedia/QMediaPlayer>
#include <QTimer>
#include <QFileInfo>
#include "furnace_backend.h"
#include <libopenmpt/libopenmpt.hpp>
#include <gme/gme.h>
#ifdef WITH_SID
#include <sidplayfp/sidplayfp.h>
#include <sidplayfp/SidTune.h>
#include <sidplayfp/builders/residfp.h>
struct Sid {
    ReSIDfpBuilder builder{"reSIDfp"};
    SidTune tune;
    sidplayfp engine;
    explicit Sid(const QByteArray &bytes)
        : tune(reinterpret_cast<const uint8_t *>(bytes.constData()), bytes.size()) {}
};
#endif
bool isModule(const QFileInfo &file);
bool isFamiTrackerFile(const QString &path);

class Audio : public QObject {
#ifdef WITH_SID
    std::unique_ptr<Sid> sid;
#endif
    QAudioFormat format;
    QAudioOutput output;
    QMediaPlayer player;
    QTimer pump;
    std::unique_ptr<QAudioSink> sink;
    std::unique_ptr<Music_Emu, decltype(&gme_delete)> game{nullptr, gme_delete};
    QIODevice *device = nullptr;
    bool draining = false;
    std::unique_ptr<FurnaceBackend> furnace;
    void feed();
    void samples(const short *pcm, int count);
    void fail(QString why);
    void playMediaFile(const QString &path);

  public:
    std::unique_ptr<openmpt::module> mod;
    std::function<void()> finished;
    QString file, description, title, error;
    int song = 0, songs = 1, volume = 80;
    qint64 position = 0, duration = 0;
    bool paused = false, amiga = true;
    std::array<short, 2048> pcm{};
    Audio();
    void play(QString path, int sub = 0);
    void stop();
    void pause();
    void seek(qint64 ms);
    void setVolume(int n);
    void filter(bool on);
};
