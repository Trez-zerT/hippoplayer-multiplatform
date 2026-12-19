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
 */
#pragma once
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <functional>

struct StreamMetadata {
    QString title, station, genre, description, url, codec;
    int bitrate = 0;
};

// Reads SHOUTcast/ICEcast in-stream metadata (Icy-MetaData) without playing
// audio. The player itself streams the audio; this only keeps station and
// now-playing information up to date.
class StreamInfo : public QObject {
    QNetworkAccessManager network;
    QPointer<QNetworkReply> reply;
    QByteArray pending;
    int metaInterval = 0;
    int audioRemaining = 0;
    int generation = 0;
    bool headersParsed = false;
    StreamMetadata current, lastPublished;
    bool publishedOnce = false;
    void readHeaders();
    void parseBlock(const QByteArray &block);
    void consume();
    void publish(bool force = false);

  public:
    std::function<void(const StreamMetadata &)> updated;
    explicit StreamInfo(QObject *parent = nullptr);
    void open(const QString &url);
    void stop();
};
