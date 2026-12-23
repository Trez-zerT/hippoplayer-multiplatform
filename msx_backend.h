#pragma once
#include "furnace_backend.h"
#include <kssplay.h>
#include <QStringDecoder>
#include <QtEndian>
#include <emu2149/emu2149.h>

// GME reads GD3 metadata but doesn't synthesize AY-only MSX VGM logs.
// Only take over complete, single-chip, non-looping streams we understand.
class AyVgmBackend final : public StereoRenderer {
    struct Write { int frame; uchar reg, value; };
    std::vector<Write> writes;
    std::unique_ptr<PSG, decltype(&PSG_delete)> chip{nullptr, PSG_delete};
    size_t next = 0;
    int frame = 0, end = 0;

  public:
    bool open(const QByteArray &vgm) {
        if (vgm.size() < 128 || !vgm.startsWith("Vgm "))
            return false;
        const auto *p = reinterpret_cast<const uchar *>(vgm.constData());
        const auto clock = qFromLittleEndian<quint32>(p + 0x74);
        qsizetype i = 0x34 + qsizetype(qFromLittleEndian<quint32>(p + 0x34));
        if (clock < 100000 || clock > 8000000 || i < 128 || p[0x78] != 0 ||
            qFromLittleEndian<quint32>(p + 0x1c) != 0)
            return false;
        // VGM waits are measured at 44100 Hz. Convert absolute times so
        // short waits between register writes don't accumulate rounding drift.
        qint64 ticks = 0;
        while (i < vgm.size() && ticks < 44100 * 3600 && writes.size() < 1000000) {
            const uchar op = p[i++];
            if (op == 0x66 && !writes.empty() && ticks > 0) {
                end = int(ticks * 160 / 147);
                chip.reset(PSG_new(clock, 48000));
                if (!chip)
                    return false;
                PSG_setVolumeMode(chip.get(), 2);
                PSG_reset(chip.get());
                return true;
            }
            if (op == 0xa0 && i + 2 <= vgm.size() && p[i] < 16) {
                writes.push_back({int(ticks * 160 / 147), p[i], p[i + 1]});
                i += 2;
            } else if (op == 0x61 && i + 2 <= vgm.size()) {
                ticks += qFromLittleEndian<quint16>(p + i);
                i += 2;
            } else if (op == 0x62 || op == 0x63) {
                ticks += op == 0x62 ? 735 : 882;
            } else if (op >= 0x70 && op <= 0x7f) {
                ticks += op - 0x6f;
            } else {
                return false;
            }
        }
        return false;
    }
    int process(short *out, int frames) override {
        const int count = std::min(frames, end - frame);
        for (int i = 0; i < count; ++i, ++frame) {
            while (next < writes.size() && writes[next].frame <= frame) {
                const auto &w = writes[next++];
                PSG_writeReg(chip.get(), w.reg, w.value);
            }
            out[i * 2] = out[i * 2 + 1] = PSG_calc(chip.get());
        }
        return count;
    }
    int durationMs() const { return end / 48; }
    bool playing() const override { return frame < end; }
    double position() const override { return frame / 48000.; }
    double seek(double) override { return -1; }
};

class MsxBackend final : public StereoRenderer {
    static constexpr int rate = 48000;
    std::unique_ptr<KSS, decltype(&KSS_delete)> tune{nullptr, KSS_delete};
    std::unique_ptr<KSSPLAY, decltype(&KSSPLAY_delete)> player{nullptr, KSSPLAY_delete};
    int rendered = 0;
    bool fading = false;

  public:
    static constexpr int limitSeconds = 300;
    QString title;

    int songs = 1, song = 0;
    bool open(QByteArray data, const QString &ext, int sub) {
        const bool kss = ext == "kss";
        if (data.size() < 128 || data.size() > (kss ? 4194304 : 65536))
            return false;
        auto *bytes = reinterpret_cast<uint8_t *>(data.data());
        const auto name = ("track." + ext).toLatin1();
        const int expected = kss ? KSSDATA : ext == "mbm" ? MBMDATA : ext == "mgs" ? MGSDATA : BGMDATA;
        if (KSS_check_type(bytes, data.size(), name.constData()) != expected)
            return false;
        tune.reset(KSS_bin2kss(bytes, data.size(), name.constData()));
        if (!tune)
            return false;
        player.reset(KSSPLAY_new(rate, 2, 16));
        if (!player || KSSPLAY_set_data(player.get(), tune.get()) != 0)
            return false;
        if (kss)
            songs = qMax(1, tune->trk_max - tune->trk_min + 1);
        song = qBound(0, sub, songs - 1);
        KSSPLAY_reset(player.get(), song + (kss ? tune->trk_min : 0), 0);
        const QByteArray raw(KSS_get_title(tune.get()));
        QStringDecoder decoder("Shift_JIS");
        if (raw.isValidUtf8())
            title = QString::fromUtf8(raw);
        else if (decoder.isValid())
            title = decoder.decode(raw);
        title = title.trimmed();
        return true;
    }
    int process(short *out, int frames) override {
        if (!fading && (rendered >= (limitSeconds - 5) * rate ||
                        KSSPLAY_get_loop_count(player.get()) >= 2)) {
            KSSPLAY_fade_start(player.get(), 5000);
            fading = true;
        }
        KSSPLAY_calc(player.get(), out, frames);
        rendered += frames;
        return frames;
    }
    bool playing() const override {
        return rendered < limitSeconds * rate && !KSSPLAY_get_stop_flag(player.get()) &&
               KSSPLAY_get_fade_flag(player.get()) != KSSPLAY_FADE_END;
    }
    double position() const override { return double(rendered) / rate; }
    double seek(double) override { return -1; }
};
