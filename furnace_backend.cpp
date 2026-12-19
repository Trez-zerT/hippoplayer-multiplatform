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
#include "furnace_backend.h"
#include "engine/engine.h"
#include "ta-log.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <vector>

// Furnace's engine expects this hook from the application entry point.
void reportError(String what) {
    (void)what;
}

struct FurnaceBackend::Impl {
    DivEngine *engine = nullptr;
    std::vector<float> left, right;
    int rate = 48000;
    int channels = 10;
    double baseSeconds = 0.0;
    double durationValue = 0.0;
    qint64 framesPlayed = 0;

    void close() {
        if (!engine)
            return;
        try {
            engine->quit(false);
        } catch (...) {
        }
        delete engine;
        engine = nullptr;
        try {
            finishLogFile();
        } catch (...) {
        }
        left.clear();
        right.clear();
    }
    ~Impl() { close(); }
};

FurnaceBackend::FurnaceBackend() : d(std::make_unique<Impl>()) {}
FurnaceBackend::~FurnaceBackend() = default;

bool FurnaceBackend::open(const QByteArray &data, const QString &nameHint, int sampleRate) {
    d->close();
    d->baseSeconds = 0.0;
    d->durationValue = 0.0;
    d->framesPlayed = 0;
    d->rate = 48000;
    d->channels = 10;
    title.clear();
    author.clear();
    system.clear();
    error.clear();
    if (data.isEmpty() || sampleRate < 8000 || sampleRate > 192000) {
        error = "Empty module or unsupported sample rate";
        return false;
    }
    try {
        logLevel = LOGLEVEL_ERROR;
        initLog(nullptr);
        auto *engine = new DivEngine();
        d->engine = engine;
        engine->prePreInit();
        engine->setConf("audioRate", sampleRate);
        engine->setConf("audioChans", 2);
        engine->setConf("audioBufSize", 1024);
        engine->setAudio(DIV_AUDIO_DUMMY);
        engine->setConsoleMode(true, false);
        engine->preInit(true);

        // DivEngine::load always owns and delete[]s this buffer, even on failure.
        auto *owned = new unsigned char[size_t(data.size())];
        std::memcpy(owned, data.constData(), size_t(data.size()));
        const auto hint = nameHint.toUtf8();
        const bool loaded = engine->load(owned, size_t(data.size()), hint.constData());
        if (!loaded) {
            error = QString::fromStdString(engine->getLastError()).trimmed();
            if (error.isEmpty())
                error = "Furnace could not load this module";
            d->close();
            return false;
        }
        if (!engine->init()) {
            error = QString::fromStdString(engine->getLastError()).trimmed();
            if (error.isEmpty())
                error = "Furnace could not initialize audio";
            d->close();
            return false;
        }
        const auto &got = engine->getAudioDescGot();
        if (got.rate >= 8000 && got.rate <= 192000)
            d->rate = qRound(got.rate);
        d->channels = engine->song.chans > 0 ? engine->song.chans : 10;

        engine->calcSongTimestamps();
        if (engine->curSubSong) {
            auto time = engine->curSubSong->ts.totalTime;
            const double total = time.toDouble();
            if (time.seconds >= 0 && total <= 86400)
                d->durationValue = total;
        }

        title = QString::fromStdString(std::string(engine->song.name));
        author = QString::fromStdString(std::string(engine->song.author));
        system = QString::fromStdString(std::string(engine->song.systemName));
        engine->setRepeatPattern(false);
        engine->setLoops(1);
        if (!engine->play()) {
            error = "Furnace could not start playback";
            d->close();
            return false;
        }
        return true;
    } catch (const std::exception &ex) {
        error = QString::fromLocal8Bit(ex.what());
        d->close();
        return false;
    } catch (...) {
        error = "Furnace encountered an unknown error";
        d->close();
        return false;
    }
}

int FurnaceBackend::rate() const {
    return d->rate;
}
int FurnaceBackend::channels() const {
    return d->channels;
}
double FurnaceBackend::duration() const {
    return d->durationValue;
}
bool FurnaceBackend::playing() const {
    return d->engine && d->engine->isPlaying();
}
double FurnaceBackend::position() const {
    return d->baseSeconds + double(d->framesPlayed) / double(d->rate);
}
int FurnaceBackend::process(short *interleaved, int frames) {
    if (!d->engine || !interleaved || frames <= 0 || !d->engine->isPlaying())
        return 0;
    if (int(d->left.size()) < frames) {
        d->left.resize(size_t(frames));
        d->right.resize(size_t(frames));
    }
    std::fill_n(d->left.data(), frames, 0.0f);
    std::fill_n(d->right.data(), frames, 0.0f);
    float *outputs[2] = {d->left.data(), d->right.data()};
    d->engine->nextBuf(nullptr, outputs, 0, 2, unsigned(frames));
    for (int i = 0; i < frames; ++i) {
        const float left = std::clamp(d->left[size_t(i)], -1.0f, 1.0f);
        const float right = std::clamp(d->right[size_t(i)], -1.0f, 1.0f);
        interleaved[2 * i] = short(std::lrint(left * 32767.0f));
        interleaved[2 * i + 1] = short(std::lrint(right * 32767.0f));
    }
    d->framesPlayed += frames;
    return frames;
}
double FurnaceBackend::seek(double seconds) {
    if (!d->engine)
        return -1.0;
    auto *engine = d->engine;
    if (seconds <= 0.001) {
        engine->stop();
        engine->setOrder(0);
        if (!engine->play())
            return -1.0;
        d->baseSeconds = 0.0;
        d->framesPlayed = 0;
        return 0.0;
    }
    if (!engine->curSubSong)
        return -1.0;
    const int orders = engine->curSubSong->ordersLen;
    const int patLen = engine->curSubSong->patLen;
    if (orders < 1 || patLen < 1)
        return -1.0;
    const int orderLimit = std::min(orders, 256);
    const int rowLimit = std::min(patLen, 256);
    engine->calcSongTimestamps();
    double best = -1.0;
    int bestOrder = 0, bestRow = 0;
    for (int o = 0; o < orderLimit; ++o) {
        int last = rowLimit - 1;
        const int maxRow = int(engine->curSubSong->ts.maxRow[o]);
        if (maxRow > 0 && maxRow < last)
            last = maxRow;
        for (int r = 0; r <= last; ++r) {
            auto time = engine->curSubSong->ts.getTimes(o, r);
            if (time.seconds < 0)
                continue;
            const double t = time.toDouble();
            if (t <= seconds + 0.0005 && t >= best) {
                best = t;
                bestOrder = o;
                bestRow = r;
            }
        }
    }
    if (best < 0)
        return -1.0;
    engine->stop();
    engine->setOrder(static_cast<unsigned char>(bestOrder));
    const bool ok = bestRow <= 0 ? engine->play() : engine->playToRow(bestRow);
    if (!ok)
        return -1.0;
    d->baseSeconds = best;
    d->framesPlayed = 0;
    return best;
}
