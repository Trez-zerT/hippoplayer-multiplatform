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
#include <sidplayfp/SidInfo.h>
#include <sidplayfp/SidTuneInfo.h>
#include <sidplayfp/SidConfig.h>
#endif
bool isModule(const QFileInfo &file) {
    static const auto extensions = openmpt::get_supported_extensions();
    auto has = [](QString ext) {
        return std::find(extensions.begin(), extensions.end(), ext.toLower().toStdString()) !=
               extensions.end();
    };
    if (has(file.suffix()))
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

Audio::Audio() {
    format.setSampleRate(48000);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Int16);
    auto tap = new QAudioBufferOutput(format, this);
    player.setAudioOutput(&output);
    player.setAudioBufferOutput(tap);
    connect(tap, &QAudioBufferOutput::audioBufferReceived, this, [this](const QAudioBuffer &buf) {
        if (!sink && buf.isValid())
            samples(buf.constData<short>(), buf.sampleCount());
    });
    connect(&player, &QMediaPlayer::positionChanged, this, [this](qint64 p) {
        if (!sink)
            position = p;
    });
    connect(&player, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        if (!sink)
            duration = d;
    });
    connect(&player, &QMediaPlayer::metaDataChanged, this, [this] {
        if (sink || file.isEmpty() || streaming)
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
        if (!file.isEmpty() && !sink)
            fail(message);
    });
    connect(&player, &QMediaPlayer::mediaStatusChanged, this, [this](auto s) {
        if (file.isEmpty() || sink)
            return;
        if (s == QMediaPlayer::InvalidMedia)
            return fail(player.errorString());
        if (s == QMediaPlayer::LoadedMedia && !player.hasAudio())
            return fail("No audio track");
        if (s == QMediaPlayer::EndOfMedia && finished)
            finished();
    });
    pump.setTimerType(Qt::PreciseTimer);
    connect(&pump, &QTimer::timeout, this, &Audio::feed);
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

void Audio::samples(const short *p, int n) {
    if (n <= 0)
        return;
    int len = std::min(n, int(pcm.size()));
    std::move(pcm.begin() + len, pcm.end(), pcm.begin());
    std::copy_n(p + n - len, len, pcm.end() - len);
}
void Audio::stop() {
    streamInfo.stop();
    streaming = false;
    streamSubtitle.clear();
    pump.stop();
    file.clear();
    player.stop();
    player.setSource({});
    if (sink)
        sink->reset();
    sink.reset();
    furnace.reset();
    format.setSampleRate(48000);
    mod.reset();
    game.reset();
    pcm.fill(0);
#ifdef WITH_SID
    sid.reset();
#endif
    position = duration = song = 0;
    songs = 1;
    paused = draining = false;
    description.clear();
    title.clear();
    error.clear();
}
void Audio::fail(QString why) {
    error = why.isEmpty() ? "Cannot play this file" : why;
    streamInfo.stop();
    streaming = false;
    streamSubtitle.clear();
    pump.stop();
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
    if (mod)
        mod->ctl_set_boolean("render.resampler.emulate_amiga", on);
}
void Audio::play(QString path, int sub) {
    stop();
    file = path;
    QFileInfo fi(path);
    QString ext = fi.suffix().toLower();
    bool remote = path.startsWith("http://") || path.startsWith("https://");
    bool chip = QString("ay gbs gym hes kss nsf nsfe sap spc vgm vgz").split(' ').contains(ext);
    bool tracker = isModule(fi);
    const bool defle = ext == "dmf" && !remote && isDefleMaskFile(path);
    const bool fami = ext == "ftm" && !remote && isFamiTrackerFile(path);
    if (defle || fami) {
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
            furnace.reset();
            format.setSampleRate(48000);
            return fail(why.isEmpty() ? "Furnace could not load this module" : why);
        }
        const QString formatName = defle ? "DefleMask DMF" : "FamiTracker FTM";
        format.setSampleRate(engine->rate());
        title = engine->title.isEmpty() ? fi.fileName() : engine->title;
        description = formatName + "\nFurnace engine";
        if (!engine->system.isEmpty())
            description += "\nSystem: " + engine->system;
        if (!engine->author.isEmpty())
            description += "\nAuthor: " + engine->author;
        duration = qRound64(engine->duration() * 1000);
        songs = 1;
        song = 0;
        furnace = std::move(engine);
        sink = std::make_unique<QAudioSink>(format);
        sink->setBufferSize(16384);
        setVolume(volume);
        device = sink->start();
        if (!device) {
            furnace.reset();
            format.setSampleRate(48000);
            return fail("Audio output unavailable");
        }
        pump.start(10);
        feed();
        return;
    }
    if (ext == "ftm" && !remote)
        return fail("Not a valid FamiTracker module");
#ifdef WITH_SID
    if (ext == "sid")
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
        if (ext == "sid") {
            sid = std::make_unique<Sid>(data);
            if (!sid->tune.getStatus())
                return fail(sid->tune.statusString());
            auto &engine = sid->engine;
#if LIBSIDPLAYFP_VERSION_MAJ < 3
            // libsidplayfp 2.x needs the emulation pool pre-created. Version 3
            // creates SID instances lazily when the engine is configured.
            sid->builder.create(engine.info().maxsids());
#endif
            auto config = engine.config();
            config.frequency = 48000;
#if LIBSIDPLAYFP_VERSION_MAJ < 3
            config.playback = SidConfig::STEREO;
#endif
            config.sidEmulation = &sid->builder;
            if (!engine.config(config))
                return fail(engine.error());
            songs = sid->tune.getInfo()->songs();
            song = sid->tune.selectSong(sub + 1) - 1;
            if (!engine.load(&sid->tune))
                return fail(engine.error());
            engine.initMixer(true);
            auto info = sid->tune.getInfo();
            title = QString::fromLatin1(info->infoString(0));
            description = "Commodore 64 / reSIDfp\n" + QString::fromLatin1(info->infoString(1)) +
                          "\n" + QString::fromLatin1(info->infoString(2));
        } else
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
        } else {
            Music_Emu *raw = nullptr;
            if (auto e = gme_open_data(data.data(), data.size(), &raw, 48000))
                return fail(e);
            game.reset(raw);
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
        }
        sink = std::make_unique<QAudioSink>(format);
        sink->setBufferSize(16384);
        setVolume(volume);
        device = sink->start();
        if (!device)
            return fail("Audio output unavailable");
        pump.start(10);
        feed();
    } catch (const std::exception &e) {
        fail(e.what());
    }
}

void Audio::feed() {
    if (paused || !sink)
        return;
    if (draining) {
        if (sink->state() == QAudio::IdleState) {
            pump.stop();
            if (finished)
                finished();
        }
        return;
    }
    short block[2048];
    int frames = std::min<qint64>(sink->bytesFree() / 4, 1024);
    if (frames <= 0)
        return;
    if (furnace) {
        frames = furnace->process(block, frames);
        position = qRound64(furnace->position() * 1000);
        draining = !frames || !furnace->playing();
    }
#ifdef WITH_SID
    else if (sid) {
        // libsidplayfp 2.15+ and 3.x share play(cycles)/mix(), unlike the
        // deprecated play(buffer, samples) call removed in 3.0. Each call
        // produces an arbitrary number of samples, so retain leftovers rather
        // than discarding part of every batch between audio callbacks.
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
                return fail(sid->engine.error());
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
        position = sid->engine.timeMs();
        draining = !frames;
    }
#endif
    else if (mod) {
        frames = mod->read_interleaved_stereo(48000, frames, block);
        position = qRound64(mod->get_position_seconds() * 1000);
        draining = !frames;
    } else {
        if (auto e = gme_play(game.get(), frames * 2, block))
            return fail(e);
        position = gme_tell(game.get());
        draining = gme_track_ended(game.get());
    }
    if (frames) {
        samples(block, frames * 2);
        if (device->write(reinterpret_cast<char *>(block), frames * 4) < 0)
            fail("Audio output failed");
    }
}
void Audio::seek(qint64 ms) {
    if (file.isEmpty() || duration <= 0)
        return;
    ms = qBound<qint64>(0, ms, duration);
    if (furnace) {
        const double actual = furnace->seek(ms / 1000.);
        if (actual < 0)
            return;
        position = qRound64(actual * 1000);
    } else if (mod)
        mod->set_position_seconds(ms / 1000.);
    else if (game)
        gme_seek(game.get(), ms);
    else
        player.setPosition(ms);
    draining = false;
    if (!furnace)
        position = ms;
}
void Audio::pause() {
    if (file.isEmpty())
        return;
    paused = !paused;
    if (sink) {
        if (paused)
            sink->suspend();
        else
            sink->resume();
    } else if (paused)
        player.pause();
    else
        player.play();
}
void Audio::setVolume(int n) {
    volume = qBound(0, n, 100);
    output.setVolume(volume / 100.f);
    if (sink)
        sink->setVolume(volume / 100.f);
}
