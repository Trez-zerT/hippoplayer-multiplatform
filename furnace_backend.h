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
#include <QByteArray>
#include <QString>
#include <memory>

class StereoRenderer {
  public:
    virtual ~StereoRenderer() = default;
    virtual int process(short *interleaved, int frames) = 0;
    virtual bool playing() const = 0;
    virtual double seek(double seconds) = 0;
    virtual double position() const = 0;
};

// Thin, private wrapper around Furnace's headless DivEngine. Used for
// DefleMask DMF and FamiTracker FTM so they stream in real time instead of
// being rendered to temporary WAV files.
class FurnaceBackend : public StereoRenderer {
    struct Impl;
    std::unique_ptr<Impl> d;

  public:
    FurnaceBackend();
    ~FurnaceBackend() override;
    bool open(const QByteArray &data, const QString &nameHint, int sampleRate = 48000);
    int rate() const;
    int channels() const;
    double duration() const;
    QString title, author, system, error;
    // Interleaved stereo signed 16-bit. Returns 0 once the song has ended.
    int process(short *interleaved, int frames) override;
    bool playing() const override;
    // Returns the actual new position in seconds, or a negative value.
    double seek(double seconds) override;
    double position() const override;
};
