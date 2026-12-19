#pragma once
#include <QByteArray>
#include <QString>
#include <memory>

// Thin, private wrapper around Furnace's headless DivEngine. Used for
// DefleMask DMF and FamiTracker FTM so they stream in real time instead of
// being rendered to temporary WAV files.
class FurnaceBackend {
    struct Impl;
    std::unique_ptr<Impl> d;

  public:
    FurnaceBackend();
    ~FurnaceBackend();
    bool open(const QByteArray &data, const QString &nameHint, int sampleRate = 48000);
    int rate() const;
    int channels() const;
    double duration() const;
    QString title, author, system, error;
    // Interleaved stereo signed 16-bit. Returns 0 once the song has ended.
    int process(short *interleaved, int frames);
    bool playing() const;
    // Returns the actual new position in seconds, or a negative value.
    double seek(double seconds);
    double position() const;
};
