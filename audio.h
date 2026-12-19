/*
 * HippoPlayer for Linux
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
#include <QTimer>
#include <QFileInfo>
#include "furnace_backend.h"
#include "streaminfo.h"
#include <vector>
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
    std::vector<short> samples;
    size_t sampleOffset = 0;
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
    StreamInfo streamInfo;
    void feed();
    void samples(const short *pcm, int count);
    void fail(QString why);
    void playMediaFile(const QString &path);

  public:
    std::unique_ptr<openmpt::module> mod;
    std::function<void()> finished;
    QString file, description, title, error, streamSubtitle;
    int song = 0, songs = 1, volume = 80;
    qint64 position = 0, duration = 0;
    bool paused = false, amiga = true, streaming = false;
    std::array<short, 2048> pcm{};
    Audio();
    void play(QString path, int sub = 0);
    void stop();
    void pause();
    void seek(qint64 ms);
    void setVolume(int n);
    void filter(bool on);
};
