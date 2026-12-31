#pragma once
#include <QString>
#include <optional>

struct TrackMeta {
    QString title, artist, album;
    int track = 0, disc = 0, year = 0;

    bool isEmpty() const {
        return title.isEmpty() && artist.isEmpty() && album.isEmpty() && track == 0 && disc == 0 &&
               year == 0;
    }
    bool operator==(const TrackMeta &other) const {
        return title == other.title && artist == other.artist && album == other.album &&
               track == other.track && disc == other.disc && year == other.year;
    }
};

// No value means the file could not be opened; an empty tag set is a valid result.
std::optional<TrackMeta> readTrackMetadata(const QString &path);
