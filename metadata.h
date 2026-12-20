#pragma once
#include <QString>

struct TrackMeta {
    QString title, artist, album;

    bool isEmpty() const { return title.isEmpty() && artist.isEmpty() && album.isEmpty(); }
    bool operator==(const TrackMeta &other) const {
        return title == other.title && artist == other.artist && album == other.album;
    }
};

TrackMeta readTrackMetadata(const QString &path);
