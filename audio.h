/*
 * HippoPlayer
 * Copyright (C) 2026 HippoPlayer contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 *
 * Portions adapted from HippoPlayer by Kari-Pekka Koljonen remain under
 * the MIT notice in assets/LICENSE.md.
 */
#pragma once
#include <QtMultimedia/QAudioBufferOutput>
#include <QtMultimedia/QAudioSink>
#include <QtMultimedia/QAudioOutput>
#include <QtMultimedia/QMediaPlayer>
#include <QThread>
#include <QTimer>
#include <QFileInfo>
#include <QHash>
#include "furnace_backend.h"
#include "streaminfo.h"
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include <libopenmpt/libopenmpt.hpp>

bool isModule(const QFileInfo &file, bool probeContent = true);
bool isC64SidplayerMus(const QString &path);
bool isAlternateMus(const QString &path);
bool isFamiTrackerFile(const QString &path);

struct ModuleStatus {
    bool available = false;
    int order = 0, orders = 0, pattern = 0, row = 0;
    int rows = 0, channels = 0;
};

struct SidSettings {
    // 0 = automatic, 1 = 6581, 2 = 8580
    int model = 0;
    // 0 = automatic, 1 = PAL, 2 = NTSC, 3 = Old NTSC, 4 = Drean, 5 = PAL-M
    int c64Model = 0;
    // 0 = automatic (with CPU fallback), 1 = reSIDfp, 2 = reSID fast
    int engine = 0;
    bool digiBoost = false;
    bool filter = true;
};

class PlaybackWorker;
struct Music_Emu;

class Audio : public QObject {
    friend class PlaybackWorker;
    QAudioFormat format;
    QAudioOutput output;
    QMediaPlayer player;
    QTimer visualRefresh;
    StreamInfo streamInfo;
    QThread audioThread;
    PlaybackWorker *worker = nullptr;
    // libopenmpt playback runs on the audio thread. The GUI reads published
    // snapshots instead of taking this lock on every paint.
    mutable std::recursive_mutex modMutex;
    static constexpr int kMaxPeaks = 128;
    mutable std::mutex moduleSnapshotMutex;
    ModuleStatus sharedModuleStatus{};
    std::array<float, kMaxPeaks> sharedPeaks{};
    mutable QHash<quint64, QString> patternLineCache;
    // Audio-thread PCM is published to the GUI-side snapshot by visualRefresh.
    std::mutex pcmMutex;
    std::array<short, 4096> workerPcm{};
    std::mutex visualizerMutex;
    QByteArray visualizerPcm;
    std::atomic_bool scopePcmNeeded{false}, peaksNeeded{false}, visualizerPcmNeeded{false};
    std::atomic<qint64> sharedPosition{0};
    void clearModuleSnapshot();
    bool custom = false;
    quint64 playbackSerial = 0;
    void samples(const short *pcm, int count);
    void fail(QString why);
    void playMediaFile(const QString &path);
    QString pendingTitle, pendingArtist, pendingAlbum, pendingDescription;
    QString activeTitle, activeArtist, activeAlbum, activeDescription;
    void stopWorker();
    bool startTracker(const QAudioFormat &fmt, StereoRenderer *renderer, void *sid,
                      Music_Emu *game, openmpt::module *module);
    void workerFinished(quint64 serial);
    void workerError(quint64 serial, const QString &why);

  public:
    std::unique_ptr<openmpt::module> mod;
    std::function<void()> finished;
    std::function<void(quint64, qint64)> mediaProgress;
    QString file, description, title, artist, album, error, streamSubtitle, displayName;
    SidSettings sidSettings;
    QString sidHeader, sidUsing, sidEngine;
    int song = 0, songs = 1, volume = 80;
    qint64 position = 0, duration = 0;
    bool paused = false, amiga = true, streaming = false;
    std::array<short, 4096> pcm{};
    void appendVisualizerPcm(const short *samples, int count);
    QByteArray takeVisualizerPcm();
    void setScopeDemand(bool samples, bool peaks);
    void setVisualizerDemand(bool needed);
    static bool sidFastSupported();
    Audio();
    ~Audio() override;
    void setMetadataOverride(const QString &title, const QString &artist, const QString &album,
                             const QString &description);
    void play(QString path, int sub = 0);
    void stop();
    void pause();
    void seek(qint64 ms);
    void setVolume(int n);
    void filter(bool on);
    ModuleStatus moduleStatus() const;
    QString patternLine(int pattern, int row, int channels, int length) const;
    std::array<float, kMaxPeaks> channelPeaks() const;
    // Rendered position updated directly by the audio thread. Used by tests
    // to verify playback continues while the GUI thread is blocked.
    qint64 renderedPosition() const { return sharedPosition.load(); }
};
