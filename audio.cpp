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
#include <QFileInfo>
#include <QMediaMetaData>
#include <QMediaDevices>
#include <QAudioBuffer>
#include <QMimeDatabase>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QStandardPaths>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <zlib.h>
#ifdef WITH_SID
#include <sidplayfp/sidplayfp.h>
#include <sidplayfp/SidTune.h>
#include <sidplayfp/SidInfo.h>
#include <sidplayfp/SidTuneInfo.h>
#include <sidplayfp/SidConfig.h>
#include <sidplayfp/builders/residfp.h>
struct Sid {
    ReSIDfpBuilder builder{"reSIDfp"};
    std::unique_ptr<SidTune> tune;
    sidplayfp engine;
    std::vector<short> samples;
    size_t sampleOffset = 0;
    explicit Sid(const QByteArray &bytes)
        : tune(std::make_unique<SidTune>(reinterpret_cast<const uint8_t *>(bytes.constData()),
                                         bytes.size())) {}
    explicit Sid(const QString &path)
        : tune(std::make_unique<SidTune>(QFile::encodeName(path).constData())) {}
};
#endif
static bool isOktalyzerFile(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) && file.read(8) == QByteArrayLiteral("OKTASONG");
}

bool isModule(const QFileInfo &file) {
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
    if (file.exists() && file.isFile() && isOktalyzerFile(file.absoluteFilePath()))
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

static bool inflateDefle(const QByteArray &input, bool raw, QByteArray &output) {
    constexpr qsizetype maxSize = 32 * 1024 * 1024;
    if (raw && input.size() < 6)
        return false;
    z_stream stream{};
    if (inflateInit2(&stream, raw ? -MAX_WBITS : MAX_WBITS) != Z_OK)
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
    if (inflateDefle(input, false, decoded) && decoded.startsWith(".DelekDefleMask."))
        return {};
    if (!inflateDefle(input, true, decoded) || !decoded.startsWith(".DelekDefleMask."))
        return {};
    const auto repaired = repairDefleSamples(decoded);
    return repaired.isEmpty() ? decoded : repaired;
}

// C64 Sidplayer and Stereo Sidplayer modules share the .mus extension with
// unrelated formats. Recognize the three HLT-terminated voice streams that
// libsidplayfp's MUS loader expects.
static bool isC64SidplayerMus(const QString &path) {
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
    Audio *owner;
    QAudioFormat format;
    QAudioSink *sink = nullptr;
    QIODevice *device = nullptr;
    QTimer *pump = nullptr;
    std::unique_ptr<FurnaceBackend> furnace;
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

    void clearEngines() {
        furnace.reset();
#ifdef WITH_SID
        sid.reset();
#endif
        game.reset();
        mod = nullptr;
    }

    void publishPcm(const short *pcm, int count) {
        std::lock_guard<std::mutex> lock(owner->pcmMutex);
        auto &dst = owner->workerPcm;
        const int len = std::min(count, int(dst.size()));
        std::move(dst.begin() + len, dst.end(), dst.begin());
        std::copy_n(pcm + count - len, len, dst.end() - len);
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

    void feed() {
        if (!sink || !pump || paused || serial == 0)
            return;
        if (draining) {
            if (sink->state() == QAudio::IdleState)
                reportFinished();
            return;
        }
        short block[4096];
        int frames = int(std::min<qint64>(sink->bytesFree() / 4, 2048));
        if (frames <= 0)
            return;
        if (furnace) {
            frames = furnace->process(block, frames);
            owner->sharedPosition.store(qRound64(furnace->position() * 1000));
            draining = !frames || !furnace->playing();
        }
#ifdef WITH_SID
        else if (sid) {
            // libsidplayfp 2.15+ and 3.x share play(cycles)/mix(), unlike the
            // deprecated play(buffer, samples) call removed in 3.0. Each call
            // produces an arbitrary number of samples, so retain leftovers
            // rather than discarding part of every batch between callbacks.
            int have = 0;
            while (have < frames) {
                const size_t available = (sid->samples.size() - sid->sampleOffset) / 2;
                if (available > 0) {
                    const int take = std::min<int>(available, frames - have);
                    std::copy_n(sid->samples.data() + sid->sampleOffset, take * 2, block + have * 2);
                    sid->sampleOffset += size_t(take) * 2;
                    have += take;
                    if (sid->sampleOffset == sid->samples.size()) {
                        sid->samples.clear();
                        sid->sampleOffset = 0;
                    }
                    continue;
                }
                const int produced = sid->engine.play(5000);
                if (produced < 0)
                    return reportError(sid->engine.error());
                if (produced == 0)
                    break;
                sid->samples.resize(size_t(produced) * 2);
                const int count = int(sid->engine.mix(sid->samples.data(), produced)) / 2;
                sid->samples.resize(size_t(count) * 2);
                sid->sampleOffset = 0;
                if (count == 0)
                    break;
            }
            frames = have;
            owner->sharedPosition.store(sid->engine.timeMs());
            draining = !frames;
        }
#endif
        else if (mod) {
            qint64 ms = 0;
            {
                std::lock_guard<std::recursive_mutex> lock(owner->modMutex);
                frames = mod->read_interleaved_stereo(48000, frames, block);
                ms = qRound64(mod->get_position_seconds() * 1000);
            }
            owner->sharedPosition.store(ms);
            draining = !frames;
        } else if (game) {
            if (auto e = gme_play(game.get(), frames * 2, block))
                return reportError(e);
            owner->sharedPosition.store(gme_tell(game.get()));
            draining = gme_track_ended(game.get());
        } else {
            draining = true;
            return;
        }
        if (frames > 0) {
            publishPcm(block, frames * 2);
            if (!device || device->write(reinterpret_cast<char *>(block), frames * 4) < 0)
                reportError("Audio output failed");
        }
    }

  public:
    explicit PlaybackWorker(Audio *o) : owner(o) {}
    ~PlaybackWorker() override { stop(); }
    void initialize() {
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
        clearEngines();
        paused = draining = finishedReported = errorReported = false;
        serial = 0;
    }
    bool start(const QAudioFormat &fmt, quint64 s, FurnaceBackend *f, void *sidPtr,
               Music_Emu *g, openmpt::module *m, int initialVolume) {
        stop();
        format = fmt;
        serial = s;
        furnace.reset(f);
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
            std::lock_guard<std::mutex> lock(owner->pcmMutex);
            owner->workerPcm.fill(0);
        }
        sink = new QAudioSink(format, this);
        sink->setBufferSize(16384);
        sink->setVolume(qBound(0, initialVolume, 100) / 100.f);
        device = sink->start();
        if (!device) {
            startError = "Audio output unavailable";
            stop();
            return false;
        }
        pump->start(5);
        feed();
        return true;
    }
    void setPaused(bool p) {
        if (!sink)
            return;
        paused = p;
        if (paused)
            sink->suspend();
        else {
            sink->resume();
            feed();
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
        if (furnace) {
            const double actual = furnace->seek(ms / 1000.);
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
        if (!pump->isActive())
            pump->start(5);
        if (!paused)
            feed();
        return result;
    }
};

Audio::Audio() {
    format.setSampleRate(48000);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Int16);

    audioThread.setObjectName("HippoPlayerAudio");
    worker = new PlaybackWorker(this);
    worker->moveToThread(&audioThread);
    connect(&audioThread, &QThread::finished, worker, &QObject::deleteLater);
    audioThread.start(QThread::HighPriority);
    QMetaObject::invokeMethod(worker, [this] { worker->initialize(); }, Qt::BlockingQueuedConnection);

    auto tap = new QAudioBufferOutput(format, this);
    player.setAudioOutput(&output);
    player.setAudioBufferOutput(tap);
    connect(tap, &QAudioBufferOutput::audioBufferReceived, this, [this](const QAudioBuffer &buf) {
        if (!custom && buf.isValid())
            samples(buf.constData<short>(), buf.sampleCount());
    });
    connect(&player, &QMediaPlayer::positionChanged, this, [this](qint64 p) {
        if (!custom)
            position = p;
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
        description = lines.join('\n');
        title = md.stringValue(QMediaMetaData::Title);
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
        std::lock_guard<std::mutex> lock(pcmMutex);
        pcm = workerPcm;
    });
    visualRefresh.start(16);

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

bool Audio::startTracker(const QAudioFormat &fmt, FurnaceBackend *furnace, void *sid,
                         Music_Emu *game, openmpt::module *module) {
    custom = true;
    paused = false;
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
                      [this, serial, fmt, furnace, sid, game, module, initialVolume, &started, &why] {
                          started = worker->start(fmt, serial, furnace, sid, game, module, initialVolume);
                          if (!started)
                              why = worker->lastError();
                      },
                      Qt::BlockingQueuedConnection);
    if (!invoked) {
        why = "Playback thread unavailable";
        delete furnace;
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

void Audio::samples(const short *p, int n) {
    if (n <= 0)
        return;
    int len = std::min(n, int(pcm.size()));
    std::move(pcm.begin() + len, pcm.end(), pcm.begin());
    std::copy_n(p + n - len, len, pcm.end() - len);
}

void Audio::stop() {
    ++playbackSerial;
    stopWorker();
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
    sharedPosition.store(0);
    position = duration = song = 0;
    songs = 1;
    paused = false;
    description.clear();
    title.clear();
    error.clear();
}

void Audio::fail(QString why) {
    error = why.isEmpty() ? "Cannot play this file" : why;
    ++playbackSerial;
    stopWorker();
    custom = false;
    paused = false;
    streamInfo.stop();
    streaming = false;
    streamSubtitle.clear();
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
    std::lock_guard<std::recursive_mutex> lock(modMutex);
    if (mod)
        mod->ctl_set_boolean("render.resampler.emulate_amiga", on);
}

void Audio::play(QString path, int sub) {
    stop();
    file = path;
    QFileInfo fi(path);
    QString ext = fi.suffix().toLower();
    bool remote = path.startsWith("http://") || path.startsWith("https://");
    const bool oktalyzer = !remote && isOktalyzerFile(path);
    bool chip = !oktalyzer &&
                QString("ay gbs gym hes kss nsf nsfe sap spc vgm vgz").split(' ').contains(ext);
    bool tracker = oktalyzer || isModule(fi);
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
            streaming = true;
            title = url.host().isEmpty() ? path : url.host();
            streamSubtitle = "Live stream";
            description = "Live stream\nConnecting...\nURL: " + path;
            playMediaFile(path);
            streamInfo.open(path);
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
            auto sidEngine = c64mus ? std::make_unique<Sid>(path) : std::make_unique<Sid>(data);
            if (!sidEngine->tune->getStatus() && c64mus)
                sidEngine = std::make_unique<Sid>(data);
            if (!sidEngine->tune->getStatus())
                return fail(sidEngine->tune->statusString());
            auto &engine = sidEngine->engine;
#if LIBSIDPLAYFP_VERSION_MAJ < 3
            // libsidplayfp 2.x needs the emulation pool pre-created. Version 3
            // creates SID instances lazily when the engine is configured.
            sidEngine->builder.create(engine.info().maxsids());
#endif
            auto config = engine.config();
            config.frequency = 48000;
#if LIBSIDPLAYFP_VERSION_MAJ < 3
            config.playback = SidConfig::STEREO;
#endif
            config.sidEmulation = &sidEngine->builder;
            if (!engine.config(config))
                return fail(engine.error());
            songs = sidEngine->tune->getInfo()->songs();
            song = sidEngine->tune->selectSong(sub + 1) - 1;
            if (!engine.load(sidEngine->tune.get()))
                return fail(engine.error());
            engine.initMixer(true);
            auto info = sidEngine->tune->getInfo();
            title = QString::fromLatin1(info->infoString(0));
            description = c64mus
                              ? "Commodore 64 / Sidplayer / reSIDfp\n" +
                                    QString::fromLatin1(info->infoString(1)) + "\n" +
                                    QString::fromLatin1(info->infoString(2))
                              : "Commodore 64 / reSIDfp\n" +
                                    QString::fromLatin1(info->infoString(1)) + "\n" +
                                    QString::fromLatin1(info->infoString(2));
            startTracker(format, nullptr, sidEngine.release(), nullptr, nullptr);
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
            description = QString("%1\n%2\n%3").arg(info->system, info->game, info->author);
            if (info->play_length > 0)
                duration = info->play_length;
            gme_free_info(info);
        }
        gme_set_fade(raw, std::max(0, int(duration) - 8000));
        startTracker(format, nullptr, nullptr, game.release(), nullptr);
        return;
    } catch (const std::exception &e) {
        fail(e.what());
    }
}

ModuleStatus Audio::moduleStatus() const {
    std::lock_guard<std::recursive_mutex> lock(modMutex);
    ModuleStatus s;
    if (!mod)
        return s;
    s.available = true;
    s.order = mod->get_current_order();
    s.orders = mod->get_num_orders();
    s.pattern = mod->get_current_pattern();
    s.row = mod->get_current_row();
    s.speed = mod->get_current_speed();
    s.tempo = mod->get_current_tempo();
    s.rows = mod->get_pattern_num_rows(s.pattern);
    s.channels = mod->get_num_channels();
    return s;
}

QString Audio::patternLine(int pattern, int row, int channels, int length) const {
    std::lock_guard<std::recursive_mutex> lock(modMutex);
    if (!mod)
        return {};
    QString line = QString("%1 ").arg(row, 2, 16, QChar('0'));
    for (int ch = 0; ch < channels; ++ch)
        line += QString::fromStdString(
                    mod->format_pattern_row_channel(pattern, row, ch, length - 1, true)) +
                " ";
    return line;
}

float Audio::channelPeak(int channel) const {
    std::lock_guard<std::recursive_mutex> lock(modMutex);
    return mod ? mod->get_current_channel_vu_mono(channel) : 0.f;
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
        if (actual >= 0)
            position = actual;
        return;
    }
    player.setPosition(ms);
    position = ms;
}

void Audio::pause() {
    if (file.isEmpty())
        return;
    paused = !paused;
    if (custom) {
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
