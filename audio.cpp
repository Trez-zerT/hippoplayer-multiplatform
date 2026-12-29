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
#include "audio.h"
#include "projectm_debug.h"
#include <QFileInfo>
#include <QMediaMetaData>
#include <QMediaDevices>
#include <QAudioBuffer>
#include <QMimeDatabase>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QStandardPaths>
#include <QDebug>
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <gme/gme.h>
#include <zlib.h>
#include "mus_backend.h"
#ifdef WITH_LIBKSS
#include "msx_backend.h"
#endif
#ifdef WITH_SID
#include <sidplayfp/sidplayfp.h>
#include <sidplayfp/SidTune.h>
#include <sidplayfp/SidInfo.h>
#include <sidplayfp/SidTuneInfo.h>
#include <sidplayfp/SidConfig.h>
#include <sidplayfp/builders/residfp.h>
#if LIBSIDPLAYFP_VERSION_MAJ < 3
#include <sidplayfp/builders/resid.h>
#endif
struct Sid {
    std::unique_ptr<sidbuilder> builder;
    std::unique_ptr<SidTune> tune;
    sidplayfp engine;
    std::vector<short> samples;
    size_t sampleOffset = 0;
    static std::unique_ptr<sidbuilder> makeBuilder(bool fast) {
#if LIBSIDPLAYFP_VERSION_MAJ < 3
        if (fast)
            return std::make_unique<ReSIDBuilder>("reSID");
#else
        Q_UNUSED(fast);
#endif
        return std::make_unique<ReSIDfpBuilder>("reSIDfp");
    }
    explicit Sid(const QByteArray &bytes, bool fast = false)
        : builder(makeBuilder(fast)),
          tune(std::make_unique<SidTune>(reinterpret_cast<const uint8_t *>(bytes.constData()),
                                         bytes.size())) {}
    explicit Sid(const QString &path, bool fast = false)
        : builder(makeBuilder(fast)),
          tune(std::make_unique<SidTune>(QFile::encodeName(path).constData())) {}
};

static QString sidModelName(SidTuneInfo::model_t model) {
    switch (model) {
    case SidTuneInfo::SIDMODEL_6581:
        return "6581";
    case SidTuneInfo::SIDMODEL_8580:
        return "8580";
    case SidTuneInfo::SIDMODEL_ANY:
        return "any";
    default:
        return "unknown";
    }
}

static QString sidClockName(SidTuneInfo::clock_t clock) {
    switch (clock) {
    case SidTuneInfo::CLOCK_PAL:
        return "PAL";
    case SidTuneInfo::CLOCK_NTSC:
        return "NTSC";
    case SidTuneInfo::CLOCK_ANY:
        return "any";
    default:
        return "unknown";
    }
}

static QString sidSelectedModelName(int model) {
    return model == 1 ? "6581" : model == 2 ? "8580" : "6581";
}

static QString sidSelectedClockName(int model) {
    switch (model) {
    case 1:
        return "PAL";
    case 2:
        return "NTSC";
    case 3:
        return "Old NTSC";
    case 4:
        return "Drean";
    case 5:
        return "PAL-M";
    default:
        return "PAL";
    }
}

#endif

bool Audio::sidFastSupported() {
#ifdef WITH_SID
#if LIBSIDPLAYFP_VERSION_MAJ < 3
    return true;
#else
    return false;
#endif
#else
    return false;
#endif
}
static bool isOktalyzerFile(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) && file.read(8) == QByteArrayLiteral("OKTASONG");
}

bool isModule(const QFileInfo &file, bool probeContent) {
    static const auto extensions = openmpt::get_supported_extensions();
    // libopenmpt loads these by content, but its extension list only advertises
    // one extension per format ("med" for OctaMED and "okt" for Oktalyzer).
    static const QStringList aliases{"okta", "mmd0", "mmd1", "mmd2", "mmd3"};
    auto has = [](QString ext) {
        return std::find(extensions.begin(), extensions.end(), ext.toLower().toStdString()) !=
               extensions.end();
    };
    const auto suffix = file.suffix().toLower();
    if (has(suffix) || aliases.contains(suffix))
        return true;
    // Oktalyzer's OKTASONG signature identifies the format regardless of the
    // filename extension, including files with no extension or a misleading one.
    if (probeContent && file.isFile() && isOktalyzerFile(file.absoluteFilePath()))
        return true;
    // Amiga files may use mod.title instead of title.mod. Don't mistake
    // cover art or an ordinary audio file named e.g. "it.mp3" for a module.
    if (!has(file.fileName().section('.', 0, 0)))
        return false;
    const auto mime = QMimeDatabase().mimeTypeForFile(file, QMimeDatabase::MatchExtension).name();
    return !mime.startsWith("image/") && !mime.startsWith("text/") && !mime.startsWith("audio/");
}

// DefleMask .dmf is unrelated to X-Tracker DMF (DDMF), which libopenmpt plays.
// Match the actual DefleMask magic, including zlib-wrapped files, not just the
// extension: Modland and music folders contain both formats under .dmf.
static bool isDefleMaskFile(const QString &path) {
    static constexpr char magic[] = ".DelekDefleMask.";
    QFile file(path);
    if (!file.open(QFile::ReadOnly))
        return false;
    // DEFLATE may need more than one short block before emitting its first
    // bytes, so give the probe a head start while keeping memory bounded.
    const auto head = file.read(64 * 1024);
    if (head.startsWith(magic))
        return true;
    if (head.startsWith("DDMF"))
        return false;
    z_stream stream{};
    unsigned char output[16];
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(head.constData()));
    stream.avail_in = head.size();
    stream.next_out = output;
    stream.avail_out = sizeof output;
    if (inflateInit(&stream) != Z_OK)
        return false;
    const int result = inflate(&stream, Z_SYNC_FLUSH);
    const auto count = stream.total_out;
    inflateEnd(&stream);
    return count == sizeof output &&
           (result == Z_OK || result == Z_STREAM_END || result == Z_BUF_ERROR) &&
           std::memcmp(output, magic, sizeof output) == 0;
}

static bool inflateModule(const QByteArray &input, int windowBits, QByteArray &output) {
    const bool raw = windowBits < 0; // Damaged DefleMask: skip the two-byte zlib header.
    constexpr qsizetype maxSize = 32 * 1024 * 1024;
    if (raw && input.size() < 6)
        return false;
    z_stream stream{};
    if (inflateInit2(&stream, windowBits) != Z_OK)
        return false;
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData() + (raw ? 2 : 0)));
    stream.avail_in = input.size() - (raw ? 2 : 0);
    output.clear();
    output.reserve(qMin(input.size() * 4, maxSize));
    char buffer[65536];
    int result = Z_OK;
    while (result == Z_OK) {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof buffer;
        result = inflate(&stream, Z_NO_FLUSH);
        output.append(buffer, sizeof buffer - stream.avail_out);
        if (output.size() > maxSize) {
            result = Z_MEM_ERROR;
            break;
        }
        if (stream.avail_in == 0 && stream.avail_out != 0)
            break;
    }
    inflateEnd(&stream);
    if (result != Z_STREAM_END || output.size() > maxSize) {
        output.clear();
        return false;
    }
    return true;
}

// Validate a sample header in a modern DefleMask file (v0.23-v0.26 layout).
// Some archived copies have one byte missing inside a sample or header;
// realign only when a complete sample table can be recovered to the file end.
static bool dmfSampleHeader(const QByteArray &data, qsizetype pos, qsizetype &next,
                            qsizetype *dataStart = nullptr, qsizetype *dataBytes = nullptr) {
    if (pos < 0 || pos + 9 > data.size())
        return false;
    const auto *bytes = reinterpret_cast<const unsigned char *>(data.constData());
    const quint32 length = bytes[pos] | (bytes[pos + 1] << 8) | (bytes[pos + 2] << 16) |
                           (quint32(bytes[pos + 3]) << 24);
    const int nameLength = bytes[pos + 4];
    if (nameLength > 64 || quint64(length) * 2 > quint64(data.size() - pos))
        return false;
    const qsizetype header = pos + 5 + nameLength + 4;
    if (header > data.size())
        return false;
    for (int i = 0; i < nameLength; ++i) {
        const auto c = bytes[pos + 5 + i];
        if (c != 0 && (c < 32 || c > 126))
            return false;
    }
    const qint64 end = qint64(header) + qint64(length) * 2;
    if (end > data.size())
        return false;
    next = end;
    if (dataStart)
        *dataStart = header;
    if (dataBytes)
        *dataBytes = qsizetype(length) * 2;
    return true;
}

// When a byte is missing from a 16-bit PCM sample, all following bytes are
// misaligned and sound like white noise. Try each insertion point and pick
// the waveform with the lowest high-frequency-to-RMS ratio. Only used for a
// damaged DefleMask sample that the table parser already found short.
static qsizetype bestSampleRepairPosition(const QByteArray &work, qsizetype dataStart,
                                          qsizetype availableEnd, qsizetype missingBytes) {
    const qsizetype available = availableEnd - dataStart;
    const qsizetype declared = available + missingBytes;
    if (missingBytes != 1 || declared < 8 || declared % 2 != 0 || declared > 40000 ||
        available <= 0 || dataStart < 0 || availableEnd > work.size())
        return availableEnd;
    const auto *raw = reinterpret_cast<const unsigned char *>(work.constData()) + dataStart;
    const qsizetype frames = declared / 2;
    qsizetype bestPos = available - 1;
    double bestScore = std::numeric_limits<double>::max();
    for (qsizetype k = 0; k <= available; ++k) {
        double sumSquares = 0.0;
        double difference = 0.0;
        int previous = 0;
        for (qsizetype p = 0; p < declared; p += 2) {
            auto byteAt = [&](qsizetype index) -> unsigned char {
                if (index < k)
                    return raw[index];
                if (index == k)
                    return 0;
                return raw[index - 1];
            };
            const int lo = byteAt(p), hi = byteAt(p + 1);
            const int sample = static_cast<short>(lo | (hi << 8));
            sumSquares += double(sample) * sample;
            if (p > 0)
                difference += std::abs(sample - previous);
            previous = sample;
        }
        const double rms = std::sqrt(sumSquares / frames);
        const double score = difference / double(frames - 1) / (rms + 1e-9);
        if (score < bestScore) {
            bestScore = score;
            bestPos = k;
        }
    }
    return dataStart + bestPos;
}

static QByteArray repairDefleSamples(const QByteArray &input) {
    if (input.size() < 32 || !input.startsWith(".DelekDefleMask."))
        return {};
    const int version = static_cast<unsigned char>(input[16]);
    if (version < 0x17 || version > 0x1a)
        return {};
    for (qsizetype start = input.size() - 1; start >= 32; --start) {
        const int count = static_cast<unsigned char>(input[start]);
        if (count < 1 || count > 64)
            continue;
        qsizetype pos = start + 1;
        int leading = 0;
        for (; leading < count && leading < 3; ++leading) {
            qsizetype next = 0;
            if (!dmfSampleHeader(input, pos, next))
                break;
            pos = next;
        }
        if (leading < std::min(count, 3))
            continue;
        QByteArray work = input;
        int repairs = 0;
        bool impossible = false;
        while (repairs < 12 && !impossible) {
            pos = start + 1;
            int sample = 0;
            qsizetype previousDataStart = 0, previousDataBytes = 0;
            for (; sample < count; ++sample) {
                qsizetype next = 0, dataStart = 0, dataBytes = 0;
                if (!dmfSampleHeader(work, pos, next, &dataStart, &dataBytes))
                    break;
                previousDataStart = dataStart;
                previousDataBytes = dataBytes;
                pos = next;
            }
            if (sample == count) {
                // One or two trailing padding bytes are harmless to Furnace.
                if (repairs > 0 && work.size() - pos >= 0 && work.size() - pos <= 4)
                    return work;
                impossible = true;
                break;
            }
            bool fixed = false;
            for (int shift : {-1, 1, -2, 2, -3, 3, -4, 4}) {
                const qsizetype candidate = pos + shift;
                qsizetype next = 0;
                if (candidate <= start || !dmfSampleHeader(work, candidate, next))
                    continue;
                if (shift < 0) {
                    // The previous sample is short of its declared length.
                    // Restore the missing byte(s) inside its PCM data, not
                    // merely before the next header, so the waveform stays
                    // aligned instead of becoming white noise.
                    if (sample == 0 || previousDataBytes <= 0 || candidate < previousDataStart)
                        continue;
                    const qsizetype insertAt =
                        bestSampleRepairPosition(work, previousDataStart, candidate, -shift);
                    work.insert(insertAt, -shift, '\0');
                } else {
                    work.remove(pos, shift);
                }
                ++repairs;
                fixed = true;
                break;
            }
            if (!fixed)
                impossible = true;
        }
    }
    return {};
}

// Some archived zlib-wrapped DMFs have an intact deflate stream but a stale
// Adler-32 trailer or damaged sample boundaries, so Furnace rejects them.
// Recover the stream without trusting the checksum, but only after validating
// the DefleMask signature. Valid files return empty and are untouched.
static QByteArray recoverDefleMask(const QString &path) {
    QFile file(path);
    if (!file.open(QFile::ReadOnly) || file.size() <= 0 || file.size() > 8 * 1024 * 1024)
        return {};
    const auto input = file.readAll();
    if (input.startsWith(".DelekDefleMask."))
        return {};
    QByteArray decoded;
    if (inflateModule(input, MAX_WBITS, decoded) && decoded.startsWith(".DelekDefleMask."))
        return {};
    if (!inflateModule(input, -MAX_WBITS, decoded) || !decoded.startsWith(".DelekDefleMask."))
        return {};
    const auto repaired = repairDefleSamples(decoded);
    return repaired.isEmpty() ? decoded : repaired;
}

static QByteArray musCandidate(const QString &path) {
    QFile file(path);
    if (!file.open(QFile::ReadOnly) || file.size() > 131072)
        return {};
    return file.read(131072);
}

bool isAlternateMus(const QString &path) {
#if defined(WITH_ADLMIDI) || defined(HIPPO_FST_DRIVER)
    const auto data = musCandidate(path);
#ifdef WITH_ADLMIDI
    if (DmxRenderer::matches(data))
        return true;
#endif
#ifdef HIPPO_FST_DRIVER
    if (facImage(data))
        return true;
#endif
#else
    Q_UNUSED(path);
#endif
    return false;
}

// C64 Sidplayer and Stereo Sidplayer modules share the .mus extension with
// unrelated formats. Recognize the three HLT-terminated voice streams that
// libsidplayfp's MUS loader expects.
bool isC64SidplayerMus(const QString &path) {
    QFile file(path);
    if (!file.open(QFile::ReadOnly) || file.size() < 8 || file.size() > 16 * 1024 * 1024)
        return false;
    const auto data = file.readAll();
    const auto *p = reinterpret_cast<const unsigned char *>(data.constData());
    auto le16 = [&](int offset) {
        return quint32(p[offset]) | (quint32(p[offset + 1]) << 8);
    };
    const quint64 voice1 = 8u + le16(2);
    const quint64 voice2 = voice1 + le16(4);
    const quint64 voice3 = voice2 + le16(6);
    if (voice3 > quint64(data.size()))
        return false;
    auto hlt = [&](quint64 end) {
        return end >= 2 && ((quint32(p[end - 2]) << 8) | p[end - 1]) == 0x14F;
    };
    return hlt(voice1) && hlt(voice2) && hlt(voice3);
}

bool isFamiTrackerFile(const QString &path) {
    static constexpr char ftmMagic[] = "FamiTracker Module";
    static constexpr char dnmMagic[] = "Dn-FamiTracker Module";
    QFile file(path);
    if (!file.open(QFile::ReadOnly))
        return false;
    const auto head = file.read(64 * 1024);
    auto matches = [&](const QByteArray &data) {
        return data.startsWith(ftmMagic) || data.startsWith(dnmMagic);
    };
    if (matches(head))
        return true;
    if (head.size() < 2 || static_cast<unsigned char>(head[0]) != 0x78)
        return false;
    z_stream stream{};
    unsigned char output[24];
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(head.constData()));
    stream.avail_in = head.size();
    stream.next_out = output;
    stream.avail_out = sizeof output;
    if (inflateInit(&stream) != Z_OK)
        return false;
    const int result = inflate(&stream, Z_SYNC_FLUSH);
    const auto count = stream.total_out;
    inflateEnd(&stream);
    return (result == Z_OK || result == Z_STREAM_END || result == Z_BUF_ERROR) &&
           matches(QByteArray(reinterpret_cast<char *>(output), count));
}

// The engine runs on its own high-priority thread. QAudioSink and all
// tracker/chiptune engines live here; the GUI thread only sends commands and
// reads thread-safe snapshots for the timer and visualisers.
class PlaybackWorker : public QObject {
    friend class Audio;
    Audio *owner;
    QAudioFormat format;
    QAudioSink *sink = nullptr;
    QIODevice *device = nullptr;
    QTimer *pump = nullptr;
    std::unique_ptr<StereoRenderer> renderer;
#ifdef WITH_SID
    std::unique_ptr<Sid> sid;
#endif
    std::unique_ptr<Music_Emu, decltype(&gme_delete)> game{nullptr, gme_delete};
    openmpt::module *mod = nullptr;
    bool paused = false;
    bool draining = false;
    bool finishedReported = false;
    bool errorReported = false;
    quint64 serial = 0;
    QString startError;
    // 64 KiB is about 341 ms of 48 kHz stereo Int16 audio. Tracker and
    // chiptune engines are fed from a timer, so a generous cushion is needed
    // on slow machines where the worker event loop can be delayed.
    static constexpr qint64 kSinkBufferBytes = 65536;
    static constexpr int kBlockFrames = 1024;
    static constexpr int kMaxFeedFrames = 4096;
    static constexpr int kPrefillFrames = 8192;
    std::array<char, kBlockFrames * 4> pending{};
    int pendingPos = 0;
    int pendingLen = 0;
    bool debugAudio = false;
    bool underrunLogged = false;
    bool firstFeed = true;
    QElapsedTimer peakTimer;
    QElapsedTimer feedTimer;

    void clearEngines() {
        renderer.reset();
#ifdef WITH_SID
        sid.reset();
#endif
        game.reset();
        mod = nullptr;
    }

    void clearPending() {
        pendingPos = pendingLen = 0;
    }

    void publishPcm(const short *pcm, int count) {
        owner->appendVisualizerPcm(pcm, count);
        if (!owner->scopePcmNeeded.load(std::memory_order_relaxed))
            return;
        std::lock_guard<std::mutex> lock(owner->pcmMutex);
        auto &dst = owner->workerPcm;
        const int len = std::min(count, int(dst.size()));
        std::move(dst.begin() + len, dst.end(), dst.begin());
        std::copy_n(pcm + count - len, len, dst.end() - len);
    }

    // Called with owner->modMutex held. libopenmpt is not thread-safe, so
    // Publish a snapshot without making the GUI touch the live module.
    void publishModuleStatus() {
        if (!mod)
            return;
        ModuleStatus s;
        s.available = true;
        s.order = mod->get_current_order();
        s.orders = mod->get_num_orders();
        s.pattern = mod->get_current_pattern();
        s.row = mod->get_current_row();
        s.rows = mod->get_pattern_num_rows(s.pattern);
        s.channels = mod->get_num_channels();
        std::lock_guard<std::mutex> snapshotLock(owner->moduleSnapshotMutex);
        owner->sharedModuleStatus = s;
        if (owner->peaksNeeded.load(std::memory_order_relaxed) &&
            (!peakTimer.isValid() || peakTimer.elapsed() >= 30)) {
            const int n = std::min(s.channels, Audio::kMaxPeaks);
            for (int i = 0; i < Audio::kMaxPeaks; ++i)
                owner->sharedPeaks[size_t(i)] =
                    i < n ? mod->get_current_channel_vu_mono(i) : 0.f;
            peakTimer.restart();
        }
    }

    void setFilter(bool on) {
        std::lock_guard<std::recursive_mutex> lock(owner->modMutex);
        if (mod)
            mod->ctl_set_boolean("render.resampler.emulate_amiga", on);
    }

    void reportError(const QString &why) {
        if (errorReported)
            return;
        errorReported = true;
        if (pump)
            pump->stop();
        const quint64 s = serial;
        if (s)
            QMetaObject::invokeMethod(owner, [o = owner, s, why] { o->workerError(s, why); },
                                      Qt::QueuedConnection);
    }

    void reportFinished() {
        if (finishedReported)
            return;
        finishedReported = true;
        if (pump)
            pump->stop();
        const quint64 s = serial;
        if (s)
            QMetaObject::invokeMethod(owner, [o = owner, s] { o->workerFinished(s); },
                                      Qt::QueuedConnection);
    }

    void feed(bool prefill = false) {
        if (!sink || !pump || paused || serial == 0)
            return;
        if (draining && pendingPos == pendingLen) {
            if (sink->state() == QAudio::IdleState)
                reportFinished();
            return;
        }
        if (!device)
            return;
        if (debugAudio) {
            if (feedTimer.isValid()) {
                const qint64 gap = feedTimer.elapsed();
                if (gap >= 25)
                    qWarning().nospace() << "[hippo-audio] feed gap " << gap
                                         << " ms (free " << sink->bytesFree() << " bytes)";
            }
            feedTimer.restart();
            const bool starved = sink->state() == QAudio::IdleState &&
                                 sink->bytesFree() >= sink->bufferSize() - 4096;
            if (starved && !firstFeed && !underrunLogged) {
                underrunLogged = true;
                qWarning().nospace() << "[hippo-audio] output underrun (buffer "
                                     << sink->bufferSize() << " bytes)";
            } else if (sink->state() == QAudio::ActiveState) {
                underrunLogged = false;
            }
        }
        firstFeed = false;

        // Flush a partially written block from a previous tick first.
        if (pendingPos < pendingLen) {
            const qint64 free = sink->bytesFree();
            if (free <= 0)
                return;
            const int chunk = int(std::min<qint64>(free, pendingLen - pendingPos));
            const qint64 written = device->write(pending.data() + pendingPos, chunk);
            if (written < 0)
                return reportError("Audio output failed");
            pendingPos += int(written);
            if (pendingPos < pendingLen)
                return;
            clearPending();
            if (draining)
                return; // Finish only after the sink consumes the last partial block.
        }

        short block[kBlockFrames * 2];
        const int bufferFrames = std::max<int>(kBlockFrames, int(sink->bufferSize() / 4));
        const int budget = prefill ? std::min(kPrefillFrames, bufferFrames) : kMaxFeedFrames;
        int total = 0;
        while (total < budget) {
            const qint64 freeBefore = sink->bytesFree();
            int frames = int(std::min<qint64>(freeBefore / 4, kBlockFrames));
            frames = std::min(frames, budget - total);
            if (frames <= 0)
                break;

            QElapsedTimer renderTimer;
            if (debugAudio)
                renderTimer.start();
            int produced = frames;
            if (renderer) {
                produced = renderer->process(block, frames);
                owner->sharedPosition.store(qRound64(renderer->position() * 1000));
                draining = !produced || !renderer->playing();
            }
#ifdef WITH_SID
            else if (sid) {
                // libsidplayfp 2.15+ and 3.x share play(cycles)/mix(), unlike the
                // deprecated play(buffer, samples) call removed in 3.0. Each
                // call produces an arbitrary number of samples, so retain
                // leftovers rather than discarding part of every batch.
                int have = 0;
                while (have < frames) {
                    const size_t available = (sid->samples.size() - sid->sampleOffset) / 2;
                    if (available > 0) {
                        const int take = std::min<int>(available, frames - have);
                        std::copy_n(sid->samples.data() + sid->sampleOffset, take * 2,
                                    block + have * 2);
                        sid->sampleOffset += size_t(take) * 2;
                        have += take;
                        if (sid->sampleOffset == sid->samples.size()) {
                            sid->samples.clear();
                            sid->sampleOffset = 0;
                        }
                        continue;
                    }
                    const int steps = sid->engine.play(5000);
                    if (steps < 0)
                        return reportError(sid->engine.error());
                    if (steps == 0)
                        break;
                    sid->samples.resize(size_t(steps) * 2);
                    const int count = int(sid->engine.mix(sid->samples.data(), steps)) / 2;
                    sid->samples.resize(size_t(count) * 2);
                    sid->sampleOffset = 0;
                    if (count == 0)
                        break;
                }
                produced = have;
                owner->sharedPosition.store(sid->engine.timeMs());
                draining = !produced;
            }
#endif
            else if (mod) {
                qint64 ms = 0;
                {
                    std::lock_guard<std::recursive_mutex> lock(owner->modMutex);
                    produced = mod->read_interleaved_stereo(48000, frames, block);
                    ms = qRound64(mod->get_position_seconds() * 1000);
                    if (produced > 0)
                        publishModuleStatus();
                }
                owner->sharedPosition.store(ms);
                draining = !produced;
            } else if (game) {
                if (auto e = gme_play(game.get(), frames * 2, block))
                    return reportError(e);
                produced = frames;
                owner->sharedPosition.store(gme_tell(game.get()));
                draining = gme_track_ended(game.get());
            } else {
                draining = true;
                break;
            }
            if (debugAudio) {
                const qint64 renderMs = renderTimer.elapsed();
                if (renderMs >= 25)
                    qWarning().nospace()
                        << "[hippo-audio] slow render " << renderMs << " ms for "
                        << produced << " frames (free before " << freeBefore << ")";
            }
            if (produced > 0) {
                publishPcm(block, produced * 2);
                const int bytes = produced * 4;
                const qint64 written = device ? device->write(reinterpret_cast<char *>(block), bytes)
                                              : -1;
                if (written < 0)
                    return reportError("Audio output failed");
                total += produced;
                if (written < bytes) {
                    const int remaining = bytes - int(written);
                    std::memcpy(pending.data(), reinterpret_cast<char *>(block) + written,
                                size_t(remaining));
                    pendingPos = 0;
                    pendingLen = remaining;
                    break;
                }
            }
            if (draining || produced <= 0)
                break;
        }
    }

  public:
    explicit PlaybackWorker(Audio *o) : owner(o) {}
    ~PlaybackWorker() override { stop(); }
    void initialize() {
        debugAudio = qEnvironmentVariableIsSet("HIPPO_AUDIO_DEBUG");
        pump = new QTimer(this);
        pump->setTimerType(Qt::PreciseTimer);
        connect(pump, &QTimer::timeout, this, [this] { feed(); });
    }
    QString lastError() const {
        return startError.isEmpty() ? QString("Audio output unavailable") : startError;
    }
    void stop() {
        if (pump)
            pump->stop();
        if (sink) {
            sink->stop();
            sink->reset();
            delete sink;
            sink = nullptr;
        }
        device = nullptr;
        clearPending();
        clearEngines();
        paused = draining = finishedReported = errorReported = false;
        firstFeed = true;
        underrunLogged = false;
        peakTimer.invalidate();
        feedTimer.invalidate();
        serial = 0;
    }
    bool start(const QAudioFormat &fmt, quint64 s, StereoRenderer *f, void *sidPtr,
               Music_Emu *g, openmpt::module *m, int initialVolume) {
        stop();
        format = fmt;
        serial = s;
        renderer.reset(f);
#ifdef WITH_SID
        sid.reset(static_cast<Sid *>(sidPtr));
#else
        Q_UNUSED(sidPtr);
#endif
        game.reset(g);
        mod = m;
        startError.clear();
        owner->sharedPosition.store(0);
        {
            std::lock_guard<std::mutex> snapshotLock(owner->moduleSnapshotMutex);
            owner->sharedModuleStatus = ModuleStatus{};
            owner->sharedPeaks.fill(0.f);
        }
        {
            std::lock_guard<std::mutex> lock(owner->pcmMutex);
            owner->workerPcm.fill(0);
        }
        sink = new QAudioSink(format, this);
        sink->setBufferSize(kSinkBufferBytes);
        sink->setVolume(qBound(0, initialVolume, 100) / 100.f);
        device = sink->start();
        if (!device) {
            startError = "Audio output unavailable";
            stop();
            return false;
        }
        if (debugAudio)
            qInfo().nospace() << "[hippo-audio] sink buffer " << sink->bufferSize()
                              << " bytes";
        firstFeed = true;
        underrunLogged = false;
        feedTimer.invalidate();
        pump->start(5);
        feed(true);
        return true;
    }
    void setPaused(bool p) {
        if (!sink)
            return;
        if (paused == p)
            return;
        paused = p;
        if (paused) {
            pump->stop();
            sink->suspend();
            feedTimer.invalidate();
        } else {
            sink->resume();
            if (!pump->isActive())
                pump->start(5);
            feedTimer.invalidate();
            feed(true);
        }
    }
    void setVolume(int v) {
        if (sink)
            sink->setVolume(qBound(0, v, 100) / 100.f);
    }
    qint64 seek(qint64 ms) {
        if (!pump)
            return -1;
        qint64 result = -1;
        if (renderer) {
            const double actual = renderer->seek(ms / 1000.);
            if (actual < 0)
                return -1;
            result = qRound64(actual * 1000);
        } else if (mod) {
            std::lock_guard<std::recursive_mutex> lock(owner->modMutex);
            mod->set_position_seconds(ms / 1000.);
            result = ms;
        } else if (game) {
            if (gme_seek(game.get(), int(ms)) != 0)
                return -1;
            result = ms;
        } else {
            return -1;
        }
        owner->sharedPosition.store(result);
        draining = false;
        finishedReported = false;
        errorReported = false;
        underrunLogged = false;
        clearPending();
        // Drop any pre-seek audio already queued in the sink, then refill from
        // the new position. With the larger cushion this matters more.
        if (sink) {
            sink->stop();
            sink->reset();
            sink->setBufferSize(kSinkBufferBytes);
            device = sink->start();
            if (!device) {
                reportError("Audio output failed");
                return -1;
            }
            if (paused)
                sink->suspend();
        }
        firstFeed = true;
        feedTimer.invalidate();
        if (!paused) {
            if (!pump->isActive())
                pump->start(5);
            feed(true);
        }
        return result;
    }
};

void Audio::clearModuleSnapshot() {
    {
        std::lock_guard<std::mutex> lock(moduleSnapshotMutex);
        sharedModuleStatus = ModuleStatus{};
        sharedPeaks.fill(0.f);
    }
    patternLineCache.clear();
}

Audio::Audio() {
    format.setSampleRate(48000);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Int16);
    clearModuleSnapshot();

    audioThread.setObjectName("HippoPlayerAudio");
    worker = new PlaybackWorker(this);
    worker->moveToThread(&audioThread);
    connect(&audioThread, &QThread::finished, worker, &QObject::deleteLater);
    audioThread.start(QThread::HighPriority);
    QMetaObject::invokeMethod(worker, [this] { worker->initialize(); }, Qt::BlockingQueuedConnection);

    auto tap = new QAudioBufferOutput(format, this);
    player.setAudioOutput(&output);
    player.setAudioBufferOutput(tap);
    connect(tap, &QAudioBufferOutput::audioBufferReceived, this,
            [this, lastFormat = QAudioFormat()](const QAudioBuffer &buf) mutable {
        if (custom || !buf.isValid())
            return;
        const auto actual = buf.format();
        if (projectMDebug() && actual != lastFormat) {
            lastFormat = actual;
            projectMLog(QString("Qt media: %1 Hz, channels=%2, sampleFormat=%3")
                        .arg(actual.sampleRate()).arg(actual.channelCount()).arg(int(actual.sampleFormat())));
        }
        if (actual.channelCount() != 2 || actual.sampleFormat() != QAudioFormat::Int16 ||
            actual.sampleRate() <= 0)
            return;
        samples(buf.constData<short>(), buf.sampleCount());
    });
    connect(&player, &QMediaPlayer::positionChanged, this, [this](qint64 p) {
        if (custom)
            return;
        const qint64 delta = p - position;
        position = p;
        if (mediaProgress && delta > 0 && !paused && !streaming && !file.isEmpty() &&
            player.playbackState() == QMediaPlayer::PlayingState)
            mediaProgress(playbackSerial, delta);
    });
    connect(&player, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        if (!custom)
            duration = d;
    });
    connect(&player, &QMediaPlayer::metaDataChanged, this, [this] {
        if (custom || file.isEmpty() || streaming)
            return;
        auto md = player.metaData();
        QStringList lines;
        for (auto k : md.keys()) {
            auto value = md.stringValue(k);
            if (!value.isEmpty())
                lines << md.metaDataKeyToString(k) + ": " + value;
        }
        const QString fileTitle = md.stringValue(QMediaMetaData::Title);
        const QString fileArtist = md.stringValue(QMediaMetaData::ContributingArtist);
        const QString fileAuthor = md.stringValue(QMediaMetaData::Author);
        const QString fileAlbum = md.stringValue(QMediaMetaData::AlbumTitle);
        const QString details = lines.join('\n');
        title = fileTitle.isEmpty() ? activeTitle : fileTitle;
        artist = !fileArtist.isEmpty() ? fileArtist : !fileAuthor.isEmpty() ? fileAuthor : activeArtist;
        album = fileAlbum.isEmpty() ? activeAlbum : fileAlbum;
        description = activeDescription.isEmpty()
                          ? details
                          : details.isEmpty() ? activeDescription
                                              : activeDescription + "\n" + details;
    });
    connect(&player, &QMediaPlayer::errorOccurred, this, [this](auto, QString message) {
        if (!file.isEmpty() && !custom)
            fail(message);
    });
    connect(&player, &QMediaPlayer::mediaStatusChanged, this, [this](auto s) {
        if (file.isEmpty() || custom)
            return;
        if (s == QMediaPlayer::InvalidMedia)
            return fail(player.errorString());
        if (s == QMediaPlayer::LoadedMedia && !player.hasAudio())
            return fail("No audio track");
        if (s == QMediaPlayer::EndOfMedia && finished)
            finished();
    });

    // Poll the audio thread's latest PCM snapshot on the GUI thread. If a
    // resize or paint blocks the GUI, only the visualisers pause updating;
    // the playback thread keeps feeding QAudioSink and advancing playback.
    visualRefresh.setTimerType(Qt::PreciseTimer);
    connect(&visualRefresh, &QTimer::timeout, this, [this] {
        if (!custom)
            return;
        if (!paused)
            position = sharedPosition.load();
        if (scopePcmNeeded.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(pcmMutex);
            pcm = workerPcm;
        }
    });
    visualRefresh.setInterval(16);

    streamInfo.updated = [this](const StreamMetadata &m) {
        if (!streaming)
            return;
        if (!m.title.isEmpty())
            title = m.title;
        else if (!m.station.isEmpty())
            title = m.station;
        QStringList parts;
        // If there is no now-playing title, the station is already on the
        // first line; avoid repeating it on the second line.
        if (!m.title.isEmpty() && !m.station.isEmpty())
            parts << m.station;
        QString tech;
        if (m.bitrate > 0)
            tech = QString("%1 kbps").arg(m.bitrate);
        if (!m.codec.isEmpty())
            tech += (tech.isEmpty() ? "" : " ") + m.codec;
        if (!tech.isEmpty())
            parts << tech;
        streamSubtitle = parts.join(" | ");
        if (streamSubtitle.isEmpty())
            streamSubtitle = m.genre;
        if (streamSubtitle.isEmpty())
            streamSubtitle = "Live stream";

        QStringList lines;
        if (!m.title.isEmpty())
            lines << "Now playing: " + m.title;
        else
            lines << "Live stream";
        if (!m.station.isEmpty())
            lines << "Station: " + m.station;
        if (!m.genre.isEmpty())
            lines << "Genre: " + m.genre;
        if (!m.description.isEmpty())
            lines << "About: " + m.description;
        if (!tech.isEmpty())
            lines << "Format: " + tech;
        lines << "URL: " + file;
        description = lines.join("\n");
    };
    setVolume(volume);
}

Audio::~Audio() {
    ++playbackSerial;
    visualRefresh.stop();
    stopWorker();
    if (audioThread.isRunning()) {
        audioThread.quit();
        audioThread.wait();
    }
    worker = nullptr;
}

void Audio::stopWorker() {
    if (!worker || !audioThread.isRunning())
        return;
    QMetaObject::invokeMethod(worker, [w = worker] { w->stop(); }, Qt::BlockingQueuedConnection);
}

bool Audio::startTracker(const QAudioFormat &fmt, StereoRenderer *renderer, void *sid,
                         Music_Emu *game, openmpt::module *module) {
    custom = true;
    paused = false;
    clearModuleSnapshot();
    pcm.fill(0);
    {
        std::lock_guard<std::mutex> lock(pcmMutex);
        workerPcm.fill(0);
    }
    sharedPosition.store(0);
    bool started = false;
    QString why;
    const quint64 serial = playbackSerial;
    const int initialVolume = volume;
    const bool invoked =
        worker && QMetaObject::invokeMethod(
                      worker,
                      [this, serial, fmt, renderer, sid, game, module, initialVolume, &started, &why] {
                          started = worker->start(fmt, serial, renderer, sid, game, module, initialVolume);
                          if (!started)
                              why = worker->lastError();
                      },
                      Qt::BlockingQueuedConnection);
    if (!invoked) {
        why = "Playback thread unavailable";
        delete renderer;
#ifdef WITH_SID
        delete static_cast<Sid *>(sid);
#else
        Q_UNUSED(sid);
#endif
        if (game)
            gme_delete(game);
    }
    if (!started) {
        fail(why);
        return false;
    }
    visualRefresh.start();
    return true;
}

void Audio::workerFinished(quint64 s) {
    if (s != playbackSerial || !custom)
        return;
    if (finished)
        finished();
}

void Audio::workerError(quint64 s, const QString &why) {
    if (s != playbackSerial || !custom)
        return;
    fail(why);
}

void Audio::appendVisualizerPcm(const short *samples, int count) {
    if (!samples || count <= 0 || !visualizerPcmNeeded.load(std::memory_order_relaxed))
        return;
    std::lock_guard<std::mutex> lock(visualizerMutex);
    if (!visualizerPcmNeeded.load(std::memory_order_relaxed))
        return;
    const int maxBytes = 8192 * 4; // recent stereo frames for the full-screen visualizer
    if (count > maxBytes / 2) {
        samples += count - maxBytes / 2;
        count = maxBytes / 2;
    }
    visualizerPcm.append(reinterpret_cast<const char *>(samples),
                         count * int(sizeof(short)));
    if (visualizerPcm.size() > maxBytes)
        visualizerPcm.remove(0, visualizerPcm.size() - maxBytes);
}

QByteArray Audio::takeVisualizerPcm() {
    std::lock_guard<std::mutex> lock(visualizerMutex);
    QByteArray result;
    result.swap(visualizerPcm);
    return result;
}

void Audio::samples(const short *p, int n) {
    if (n <= 0)
        return;
    appendVisualizerPcm(p, n);
    if (!scopePcmNeeded.load(std::memory_order_relaxed))
        return;
    int len = std::min(n, int(pcm.size()));
    std::move(pcm.begin() + len, pcm.end(), pcm.begin());
    std::copy_n(p + n - len, len, pcm.end() - len);
}

void Audio::setScopeDemand(bool samples, bool peaks) {
    scopePcmNeeded.store(samples, std::memory_order_relaxed);
    peaksNeeded.store(peaks, std::memory_order_relaxed);
}

void Audio::setVisualizerDemand(bool needed) {
    if (visualizerPcmNeeded.exchange(needed, std::memory_order_relaxed) && !needed)
        takeVisualizerPcm();
}

void Audio::stop() {
    visualRefresh.stop();
    ++playbackSerial;
    stopWorker();
    clearModuleSnapshot();
    custom = false;
    streamInfo.stop();
    streaming = false;
    streamSubtitle.clear();
    file.clear();
    player.stop();
    player.setSource({});
    {
        std::lock_guard<std::recursive_mutex> lock(modMutex);
        mod.reset();
    }
    {
        std::lock_guard<std::mutex> lock(pcmMutex);
        workerPcm.fill(0);
    }
    format.setSampleRate(48000);
    pcm.fill(0);
    {
        std::lock_guard<std::mutex> lock(visualizerMutex);
        visualizerPcm.clear();
    }
    sharedPosition.store(0);
    position = duration = song = 0;
    songs = 1;
    paused = false;
    description.clear();
    title.clear();
    artist.clear();
    album.clear();
    pendingTitle.clear();
    pendingArtist.clear();
    pendingAlbum.clear();
    pendingDescription.clear();
    activeTitle.clear();
    activeArtist.clear();
    activeAlbum.clear();
    activeDescription.clear();
    error.clear();
    sidHeader.clear();
    sidUsing.clear();
    sidEngine.clear();
}

void Audio::fail(QString why) {
    visualRefresh.stop();
    error = why.isEmpty() ? "Cannot play this file" : why;
    ++playbackSerial;
    stopWorker();
    clearModuleSnapshot();
    custom = false;
    paused = false;
    streamInfo.stop();
    streaming = false;
    streamSubtitle.clear();
    sidHeader.clear();
    sidUsing.clear();
    sidEngine.clear();
    format.setSampleRate(48000);
    {
        std::lock_guard<std::recursive_mutex> lock(modMutex);
        mod.reset();
    }
    file.clear();
    if (finished)
        finished();
}

void Audio::playMediaFile(const QString &path) {
    file = path;
    const bool remote = path.startsWith("http://") || path.startsWith("https://");
    player.setSource(remote ? QUrl(path) : QUrl::fromLocalFile(path));
    if (!file.isEmpty())
        player.play();
}

void Audio::filter(bool on) {
    amiga = on;
    if (custom && worker && audioThread.isRunning()) {
        QMetaObject::invokeMethod(worker, [this, on] { worker->setFilter(on); },
                                  Qt::QueuedConnection);
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(modMutex);
    if (mod)
        mod->ctl_set_boolean("render.resampler.emulate_amiga", on);
}

void Audio::setMetadataOverride(const QString &title, const QString &artist,
                                const QString &album, const QString &description) {
    pendingTitle = title;
    pendingArtist = artist;
    pendingAlbum = album;
    pendingDescription = description;
}

void Audio::play(QString path, int sub) {
    const QString pTitle = pendingTitle;
    const QString pArtist = pendingArtist;
    const QString pAlbum = pendingAlbum;
    const QString pDescription = pendingDescription;
    stop();
    activeTitle = pTitle;
    activeArtist = pArtist;
    activeAlbum = pAlbum;
    activeDescription = pDescription;
    title = activeTitle;
    artist = activeArtist;
    album = activeAlbum;
    if (!activeDescription.isEmpty())
        description = activeDescription;
    file = path;
    QFileInfo fi(path);
    QString ext = fi.suffix().toLower();
    bool remote = path.startsWith("http://") || path.startsWith("https://");
    const bool oktalyzer = !remote && isOktalyzerFile(path);
    bool chip = !oktalyzer &&
                QString("ay gbs gym hes kss nsf nsfe sap spc vgm vgz").split(' ').contains(ext);
    bool tracker = oktalyzer || isModule(fi, false);
#if defined(WITH_ADLMIDI) || defined(HIPPO_FST_DRIVER)
    if (!remote && !oktalyzer && ext == "mus") {
        const auto data = musCandidate(path);
#ifdef WITH_ADLMIDI
        if (DmxRenderer::matches(data)) {
            auto synth = std::make_unique<DmxRenderer>();
            if (!synth->open(data))
                return fail("Invalid DMX score");
            duration = qRound64(synth->duration() * 1000);
            description = "Doom / DMX MUS\nlibADLMIDI";
            startTracker(format, synth.release(), nullptr, nullptr, nullptr);
            return;
        }
#endif
#ifdef HIPPO_FST_DRIVER
        if (facImage(data)) {
            auto engine = std::make_unique<MsxBackend>();
            if (!engine->open(facKss(data), "kss", 0))
                return fail("FAC SoundTracker requires FST2.BIN");
            title = QString::fromLatin1(data.mid(7 + 0x3fa6, 40)).trimmed();
            artist = QString::fromLatin1(data.mid(7 + 0x3fcf, 40)).trimmed();
            description = "FAC SoundTracker 2\nMSX / libkss";
            duration = MsxBackend::limitSeconds * 1000;
            startTracker(format, engine.release(), nullptr, nullptr, nullptr);
            return;
        }
#endif
    }
#endif
#ifdef WITH_LIBKSS
    if (!remote && !oktalyzer && (ext == "mgs" || ext == "mbm" || ext == "bgm" || ext == "kss")) {
        QFile input(path);
        if (!input.open(QFile::ReadOnly))
            return fail(input.errorString());
        // GME can open MSX FM files but may only produce silence. Keep
        // Sega and PSG-only KSS on their existing playback path.
        const auto header = input.peek(16);
        const int flags = header.size() == 16 ? uchar(header[15]) : 0;
        if (ext != "kss" || (!(flags & 2) && (flags & 9) &&
                             (header.startsWith("KSSX") || header.startsWith("KSCC")))) {
            auto engine = std::make_unique<MsxBackend>();
            if (!engine->open(input.read(ext == "kss" ? 4194305 : 65537), ext, sub))
                return fail("Unsupported MSX module");
            format.setSampleRate(48000);
            title = engine->title;
            description = "MSX " + ext.toUpper() + "\nlibkss";
            duration = MsxBackend::limitSeconds * 1000;
            songs = engine->songs;
            song = engine->song;
            startTracker(format, engine.release(), nullptr, nullptr, nullptr);
            return;
        }
    }
#endif
    const bool defle = ext == "dmf" && !remote && isDefleMaskFile(path);
    const bool fami = ext == "ftm" && !remote && isFamiTrackerFile(path);
    const bool furn = ext == "fur" && !remote && !oktalyzer;
    if (defle || fami || furn) {
        QByteArray data;
        if (defle) {
            // Recover archived DMFs whose compressed stream or sample data is damaged.
            data = recoverDefleMask(path);
        }
        if (data.isEmpty()) {
            QFile module(path);
            if (!module.open(QFile::ReadOnly))
                return fail(module.errorString());
            data = module.readAll();
        }
        auto engine = std::make_unique<FurnaceBackend>();
        if (!engine->open(data, fi.fileName(), 48000)) {
            const auto why = engine->error;
            format.setSampleRate(48000);
            return fail(why.isEmpty() ? "Furnace could not load this module" : why);
        }
        const QString formatName = defle ? "DefleMask DMF" : fami ? "FamiTracker FTM" : "Furnace module";
        format.setSampleRate(engine->rate());
        // Leave title empty when the module has none; the UI falls back to the
        // original filename, which is important for hash-named Modland cache files.
        title = engine->title;
        artist = engine->author;
        album.clear();
        description = formatName + "\nFurnace engine";
        if (!engine->system.isEmpty())
            description += "\nSystem: " + engine->system;
        if (!engine->author.isEmpty())
            description += "\nAuthor: " + engine->author;
        duration = qRound64(engine->duration() * 1000);
        songs = 1;
        song = 0;
        startTracker(format, engine.release(), nullptr, nullptr, nullptr);
        return;
    }
    if (ext == "ftm" && !remote && !oktalyzer)
        return fail("Not a valid FamiTracker module");
#ifdef WITH_SID
    const bool c64mus = !oktalyzer && ext == "mus" && !remote && isC64SidplayerMus(path);
    if (!oktalyzer && (ext == "sid" || ext == "rsid" || c64mus))
        chip = true;
#endif
    if (remote || (!chip && !tracker)) {
        if (remote) {
            const QUrl url(path);
            const auto parts = url.path(QUrl::FullyEncoded).split('/', Qt::SkipEmptyParts);
            const bool archiveFile =
                url.host().endsWith("archive.org", Qt::CaseInsensitive) && parts.size() >= 3 &&
                parts.first().compare("download", Qt::CaseInsensitive) == 0;
            if (archiveFile) {
                streaming = false;
                playMediaFile(path);
            } else {
                streaming = true;
                title = url.host().isEmpty() ? path : url.host();
                streamSubtitle = "Live stream";
                description = "Live stream\nConnecting...\nURL: " + path;
                playMediaFile(path);
                streamInfo.open(path);
            }
        } else {
            file = path;
            player.setSource(QUrl::fromLocalFile(path));
            if (!file.isEmpty())
                player.play();
        }
        return;
    }
    QFile f(path);
    if (!f.open(QFile::ReadOnly))
        return fail(f.errorString());
    if (f.size() > 256 * 1024 * 1024)
        return fail("Module exceeds 256 MiB");
    auto data = f.readAll();
    try {
#ifdef WITH_SID
        if (!oktalyzer && (ext == "sid" || ext == "rsid" || c64mus)) {
            // File-based loading lets Stereo Sidplayer pair a .mus with its
            // companion .str file. Fall back to the in-memory single file if
            // the native path cannot be opened.
            QString sidError;
            auto buildSid = [&](bool fast) -> std::unique_ptr<Sid> {
                auto sidAudio = c64mus ? std::make_unique<Sid>(path, fast)
                                       : std::make_unique<Sid>(data, fast);
                if (!sidAudio->tune->getStatus() && c64mus)
                    sidAudio = std::make_unique<Sid>(data, fast);
                if (!sidAudio->tune->getStatus()) {
                    sidError = sidAudio->tune->statusString();
                    return nullptr;
                }
                auto &engine = sidAudio->engine;
#if LIBSIDPLAYFP_VERSION_MAJ < 3
                // libsidplayfp 2.x needs the emulation pool pre-created.
                // Version 3 creates SID instances lazily on configuration.
                sidAudio->builder->create(engine.info().maxsids());
#endif
                auto config = engine.config();
                config.frequency = 48000;
                config.samplingMethod = fast ? SidConfig::INTERPOLATE
                                             : SidConfig::RESAMPLE_INTERPOLATE;
#if LIBSIDPLAYFP_VERSION_MAJ < 3
                config.fastSampling = fast;
                config.playback = SidConfig::STEREO;
#endif
                config.digiBoost = sidSettings.digiBoost;
                config.defaultSidModel = SidConfig::MOS6581;
                config.forceSidModel = false;
                if (sidSettings.model == 1) {
                    config.defaultSidModel = SidConfig::MOS6581;
                    config.forceSidModel = true;
                } else if (sidSettings.model == 2) {
                    config.defaultSidModel = SidConfig::MOS8580;
                    config.forceSidModel = true;
                }
                config.defaultC64Model = SidConfig::PAL;
                config.forceC64Model = false;
                switch (sidSettings.c64Model) {
                case 1:
                    config.defaultC64Model = SidConfig::PAL;
                    config.forceC64Model = true;
                    break;
                case 2:
                    config.defaultC64Model = SidConfig::NTSC;
                    config.forceC64Model = true;
                    break;
                case 3:
                    config.defaultC64Model = SidConfig::OLD_NTSC;
                    config.forceC64Model = true;
                    break;
                case 4:
                    config.defaultC64Model = SidConfig::DREAN;
                    config.forceC64Model = true;
                    break;
                case 5:
                    config.defaultC64Model = SidConfig::PAL_M;
                    config.forceC64Model = true;
                    break;
                default:
                    break;
                }
                config.sidEmulation = sidAudio->builder.get();
                if (!engine.config(config)) {
                    sidError = engine.error();
                    return nullptr;
                }
                for (unsigned i = 0; i < engine.info().maxsids(); ++i)
                    engine.filter(i, sidSettings.filter);
                songs = sidAudio->tune->getInfo()->songs();
                song = sidAudio->tune->selectSong(sub + 1) - 1;
                if (!engine.load(sidAudio->tune.get())) {
                    sidError = engine.error();
                    return nullptr;
                }
                engine.initMixer(true);
                title = QString::fromLatin1(sidAudio->tune->getInfo()->infoString(0));
                artist = QString::fromLatin1(sidAudio->tune->getInfo()->infoString(1));
                album = QString::fromLatin1(sidAudio->tune->getInfo()->infoString(2));
                return sidAudio;
            };
            const int requestedEngine = qBound(0, sidSettings.engine, 2);
            bool usedFast = requestedEngine == 2;
            auto sidAudio = buildSid(usedFast);
            if (!sidAudio)
                return fail(sidError);
            if (requestedEngine == 0) {
                // reSIDfp is the highest-quality SID emulation but relatively
                // expensive. Time a short render: on a slow CPU (or a machine
                // under heavy contention) the wall time for 150 ms of audio is
                // well above normal, so fall back to the much cheaper reSID
                // fast path rather than starving the output buffer.
                QElapsedTimer calibration;
                calibration.start();
                int calibrated = 0;
                std::vector<short> calibrationPcm;
                while (calibrated < 7200) {
                    const int n = sidAudio->engine.play(5000);
                    if (n <= 0)
                        break;
                    if (calibrationPcm.size() < size_t(n) * 2)
                        calibrationPcm.resize(size_t(n) * 2);
                    const int got = int(sidAudio->engine.mix(calibrationPcm.data(), n)) / 2;
                    if (got <= 0)
                        break;
                    calibrated += got;
                }
                const qint64 calibrationMs = calibration.elapsed();
                if (calibrated > 0 && calibrationMs > 75) {
                    auto fastEngine = buildSid(true);
                    if (fastEngine) {
                        sidAudio = std::move(fastEngine);
                        usedFast = true;
                        if (qEnvironmentVariableIsSet("HIPPO_AUDIO_DEBUG"))
                            qInfo().nospace() << "[hippo-audio] SID fast fallback after "
                                              << calibrationMs << " ms calibration";
                    }
                }
            }
            // Reset the selected engine to the beginning after calibration.
            if (!sidAudio->engine.load(sidAudio->tune.get()))
                return fail(sidAudio->engine.error());
            sidAudio->engine.initMixer(true);

            const SidTuneInfo *info = sidAudio->tune->getInfo();
            const int chipCount = std::max(1, info->sidChips());
            QStringList headerModels, usingModels;
            bool allModelsKnown = true;
            for (int i = 0; i < chipCount; ++i) {
                const auto model = info->sidModel(unsigned(i));
                headerModels << sidModelName(model);
                if (model == SidTuneInfo::SIDMODEL_6581 ||
                    model == SidTuneInfo::SIDMODEL_8580)
                    usingModels << sidModelName(model);
                else {
                    usingModels << sidSelectedModelName(sidSettings.model);
                    allModelsKnown = false;
                }
            }
            auto collapseModels = [](const QStringList &models) {
                if (models.size() > 1 &&
                    std::all_of(models.begin(), models.end(),
                                [&](const QString &m) { return m == models.first(); }))
                    return models.first();
                return models.join("+");
            };
            QString headerModel = collapseModels(headerModels);
            const QString headerClock = sidClockName(info->clockSpeed());
            QString usingModel;
            if (sidSettings.model == 1 || sidSettings.model == 2)
                usingModel = sidSelectedModelName(sidSettings.model);
            else
                usingModel = collapseModels(usingModels);
            const bool headerClockKnown = info->clockSpeed() == SidTuneInfo::CLOCK_PAL ||
                                          info->clockSpeed() == SidTuneInfo::CLOCK_NTSC;
            const QString usingClock =
                sidSettings.c64Model != 0 ? sidSelectedClockName(sidSettings.c64Model)
                                          : headerClockKnown ? headerClock : "PAL";
            const bool overridden = sidSettings.model != 0 || sidSettings.c64Model != 0;
            const QString basis = overridden ? "override"
                                   : (allModelsKnown && headerClockKnown) ? "header"
                                                                         : "default";
            sidHeader = "Header: " + headerModel + " / " + headerClock;
            sidUsing = "Using: " + usingModel + " / " + usingClock + " (" + basis + ")";
            const bool fastSupported = sidFastSupported();
            const QString engineName =
                usedFast && fastSupported ? "reSID fast" : "reSIDfp";
            const QString engineBasis = requestedEngine == 0 ? "auto" : "forced";
            sidEngine = "Engine: " + engineName + " (" + engineBasis + ")";

            const QString systemName = c64mus ? "Commodore 64 / Sidplayer" : "Commodore 64";
            description = systemName + "\n" + QString::fromLatin1(info->infoString(1)) + "\n" +
                          QString::fromLatin1(info->infoString(2)) + "\n" + sidHeader + "\n" +
                          sidUsing + "\n" + sidEngine;
            if (qEnvironmentVariableIsSet("HIPPO_AUDIO_DEBUG"))
                qInfo().nospace() << "[hippo-audio] " << sidHeader << " | " << sidUsing << " | "
                                  << sidEngine;
            startTracker(format, nullptr, sidAudio.release(), nullptr, nullptr);
            return;
        }
#endif
        if (tracker && !chip) {
            mod = std::make_unique<openmpt::module>(data.constData(), size_t(data.size()));
            filter(amiga);
            songs = std::max(1, mod->get_num_subsongs());
            song = qBound(0, sub, songs - 1);
            mod->select_subsong(song);
            duration = qRound64(mod->get_duration_seconds() * 1000);
            title = QString::fromStdString(mod->get_metadata("title"));
            artist = QString::fromStdString(mod->get_metadata("artist"));
            album = QString::fromStdString(mod->get_metadata("album"));
            description = QString::fromStdString(mod->get_metadata("type_long")) +
                          QString("\n%1 channels, %2 patterns\n")
                              .arg(mod->get_num_channels())
                              .arg(mod->get_num_patterns());
            for (auto &s : mod->get_sample_names())
                if (!s.empty())
                    description += QString::fromStdString(s) + "\n";
            for (auto &s : mod->get_instrument_names())
                if (!s.empty())
                    description += QString::fromStdString(s) + "\n";
            startTracker(format, nullptr, nullptr, nullptr, mod.get());
            return;
        }
        Music_Emu *raw = nullptr;
        if (auto e = gme_open_data(data.data(), data.size(), &raw, 48000))
            return fail(e);
        std::unique_ptr<Music_Emu, decltype(&gme_delete)> game{raw, gme_delete};
        songs = gme_track_count(raw);
        song = qBound(0, sub, songs - 1);
        if (auto e = gme_start_track(raw, song))
            return fail(e);
        gme_info_t *info = nullptr;
        duration = 150000;
        if (!gme_track_info(raw, &info, song)) {
            title = QString::fromUtf8(info->song);
            artist = QString::fromUtf8(info->author);
            album = QString::fromUtf8(info->game);
            description = QString("%1\n%2\n%3").arg(info->system, info->game, info->author);
            if (info->play_length > 0)
                duration = info->play_length;
            gme_free_info(info);
        }
#ifdef WITH_LIBKSS
        if (ext == "vgm" || ext == "vgz") {
            QByteArray vgm;
            if (data.startsWith("Vgm "))
                vgm = data;
            else if (data.startsWith("\x1f\x8b"))
                inflateModule(data, MAX_WBITS + 16, vgm);
            auto ay = std::make_unique<AyVgmBackend>();
            if (ay->open(vgm)) {
                duration = ay->durationMs();
                description += "\nAY-3-8910 / emu2149";
                startTracker(format, ay.release(), nullptr, nullptr, nullptr);
                return;
            }
        }
#endif
        gme_set_fade(raw, std::max(0, int(duration) - 8000));
        startTracker(format, nullptr, nullptr, game.release(), nullptr);
        return;
    } catch (const std::exception &e) {
        fail(e.what());
    }
}

ModuleStatus Audio::moduleStatus() const {
    std::lock_guard<std::mutex> lock(moduleSnapshotMutex);
    return sharedModuleStatus;
}

QString Audio::patternLine(int pattern, int row, int channels, int length) const {
    const quint64 key = (quint64(pattern) << 48) | (quint64(row) << 32) |
                        (quint64(channels) << 16) | quint64(length);
    if (const auto cached = patternLineCache.constFind(key); cached != patternLineCache.constEnd())
        return *cached;
    {
        std::unique_lock<std::recursive_mutex> lock(modMutex, std::try_to_lock);
        if (lock.owns_lock()) {
            if (!mod)
                return {};
            QString line = QString("%1 ").arg(row, 2, 16, QChar('0'));
            for (int ch = 0; ch < channels; ++ch)
                line += QString::fromStdString(
                            mod->format_pattern_row_channel(pattern, row, ch, length - 1, true)) +
                        " ";
            if (patternLineCache.size() > 1024)
                patternLineCache.clear();
            patternLineCache.insert(key, line);
            return line;
        }
    }
    // Retry an uncached row later rather than waiting on the audio thread.
    return {};
}

auto Audio::channelPeaks() const -> std::array<float, kMaxPeaks> {
    std::lock_guard<std::mutex> lock(moduleSnapshotMutex);
    return sharedPeaks;
}

void Audio::seek(qint64 ms) {
    if (file.isEmpty() || duration <= 0)
        return;
    ms = qBound<qint64>(0, ms, duration);
    if (custom) {
        qint64 actual = -1;
        if (worker && audioThread.isRunning())
            QMetaObject::invokeMethod(worker, [this, ms, &actual] { actual = worker->seek(ms); },
                                      Qt::BlockingQueuedConnection);
        if (actual >= 0) {
            position = actual;
            takeVisualizerPcm();
        }
        return;
    }
    // setPosition can synchronously emit positionChanged. Rebase first so
    // skipped time is never treated as playback progress.
    position = ms;
    player.setPosition(ms);
    takeVisualizerPcm();
}

void Audio::pause() {
    if (file.isEmpty())
        return;
    paused = !paused;
    if (custom) {
        if (paused)
            visualRefresh.stop();
        else
            visualRefresh.start();
        if (worker && audioThread.isRunning()) {
            const bool p = paused;
            QMetaObject::invokeMethod(worker, [this, p] { worker->setPaused(p); },
                                      Qt::BlockingQueuedConnection);
        }
    } else if (paused) {
        player.pause();
    } else {
        player.play();
    }
}

void Audio::setVolume(int n) {
    volume = qBound(0, n, 100);
    output.setVolume(volume / 100.f);
    if (custom && worker && audioThread.isRunning()) {
        const int v = volume;
        QMetaObject::invokeMethod(worker, [this, v] { worker->setVolume(v); }, Qt::QueuedConnection);
    }
}
