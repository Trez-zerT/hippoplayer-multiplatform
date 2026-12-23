#pragma once

#include "furnace_backend.h"
#include <QFile>
#include <QtEndian>

#ifdef WITH_ADLMIDI
#include <adlmidi.h>

class DmxRenderer final : public StereoRenderer {
    std::unique_ptr<ADL_MIDIPlayer, decltype(&adl_close)> synth{adl_init(48000), adl_close};

  public:
    static bool matches(const QByteArray &data) {
        if (data.size() < 16 || !data.startsWith("MUS\x1a"))
            return false;
        auto word = [&](int pos) { return qFromLittleEndian<quint16>(data.constData() + pos); };
        const int start = word(6), length = word(4);
        return start >= 16 + 2 * word(12) && length > 0 && start + length <= data.size() &&
               word(8) <= 15;
    }
    bool open(const QByteArray &data) {
        return synth && adl_openData(synth.get(), data.constData(), data.size()) == 0;
    }
    double duration() const { return adl_totalTimeLength(synth.get()); }
    double position() const override { return adl_positionTell(synth.get()); }
    double seek(double seconds) override {
        adl_positionSeek(synth.get(), seconds);
        return position();
    }
    bool playing() const override { return !adl_atEnd(synth.get()); }
    int process(short *out, int frames) override {
        return std::max(0, adl_play(synth.get(), frames * 2, out)) / 2;
    }
};
#endif

#ifdef HIPPO_FST_DRIVER
// FAC SoundTracker 2 BLOAD image, sometimes padded to the next disk sector.
// See FST-Web's FAC_Soundtracker_file-formats.txt and mus2kss's KSS creation guide.
static bool facImage(const QByteArray &data) {
    if (data.size() < 16391 || data.size() > 16513 ||
        !data.startsWith(QByteArrayLiteral("\xfe\x00\x80\xff\xbf")))
        return false;
    const auto *fields = reinterpret_cast<const uchar *>(data.constData() + 7 + 0x3f00);
    return fields[0x8c] == 2 && fields[0x82] >= 1 && fields[0x82] <= 25 &&
           fields[0xf8] < 84;
}

static QByteArray facKss(const QByteArray &data) {
    QFile driver(QString::fromUtf8(HIPPO_FST_DRIVER));
    if (!driver.open(QFile::ReadOnly) || driver.size() != 2304)
        return {};
    const QByteArray code = driver.readAll();
    if (code.size() != 2304)
        return {};
    // Load the song directly at $4000, the original replay routine at $D000.
    // Supply the BIOS register comparison at RST $20 and skip slot switching:
    // the emulated address space already contains both images.
    const bool fmPac = data[7 + 0x3ff7] != 0;
    QByteArray image(16 + 0xd900, 0);
    image.replace(0, 16, QByteArray::fromHex("4b534343000000d906d076d100000008"));
    image[15] = fmPac ? 1 : 8;
    image.replace(16 + 0x20, 6, QByteArray::fromHex("7c92c07d93c9"));
    image.replace(16 + 0x4000, 16384, data.constData() + 7, 16384);
    image.replace(16 + 0xd000, code.size() - 7, code.constData() + 7, code.size() - 7);
    image[16 + 0xd00c] = fmPac;
    image[16 + 0xd08e] = image[16 + 0xd097] = char(0xc9);
    return image;
}
#endif
