#pragma once
#include <QString>
#include <optional>

struct TrackMeta {
    QString title, artist, album;

    bool isEmpty() const { return title.isEmpty() && artist.isEmpty() && album.isEmpty(); }
    bool operator==(const TrackMeta &other) const {
        return title == other.title && artist == other.artist && album == other.album;
    }
};

// No value means the file could not be opened; an empty tag set is a valid result.
std::optional<TrackMeta> readTrackMetadata(const QString &path);
