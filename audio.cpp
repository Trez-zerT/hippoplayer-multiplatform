#include "audio.h"
#include <QFileInfo>
#include <QMediaMetaData>
#include <QMediaDevices>
#include <QAudioBuffer>
#include <QMimeDatabase>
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
        if (sink || file.isEmpty())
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
    pump.stop();
    file.clear();
    player.stop();
    player.setSource({});
    if (sink)
        sink->reset();
    sink.reset();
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
    pump.stop();
    file.clear();
    if (finished)
        finished();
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
#ifdef WITH_SID
    if (ext == "sid")
        chip = true;
#endif
    if (remote || (!chip && !tracker)) {
        player.setSource(remote ? QUrl(path) : QUrl::fromLocalFile(path));
        if (!file.isEmpty())
            player.play();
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
            sid->builder.create(engine.info().maxsids());
            auto config = engine.config();
            config.frequency = 48000;
            config.playback = SidConfig::STEREO;
            config.sidEmulation = &sid->builder;
            if (!engine.config(config))
                return fail(engine.error());
            songs = sid->tune.getInfo()->songs();
            song = sid->tune.selectSong(sub + 1) - 1;
            if (!engine.load(&sid->tune))
                return fail(engine.error());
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
#ifdef WITH_SID
    if (sid) {
        frames = sid->engine.play(block, frames * 2) / 2;
        position = sid->engine.timeMs();
        draining = !frames;
    } else
#endif
        if (mod) {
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
    if (mod)
        mod->set_position_seconds(ms / 1000.);
    else if (game)
        gme_seek(game.get(), ms);
    else
        player.setPosition(ms);
    draining = false;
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
