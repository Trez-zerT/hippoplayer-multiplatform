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
#include "streaminfo.h"
#include <QRegularExpression>
#include <QUrl>

static QString cleanIcyText(QByteArray raw) {
    while (!raw.isEmpty() && (raw.endsWith('\0') || raw.endsWith('\r') || raw.endsWith('\n') ||
                              raw.endsWith(' ') || raw.endsWith('\t')))
        raw.chop(1);
    while (!raw.isEmpty() && (raw.startsWith('\0') || raw.startsWith('\r') || raw.startsWith('\n') ||
                              raw.startsWith(' ') || raw.startsWith('\t')))
        raw.remove(0, 1);
    if (raw.isEmpty())
        return {};
    QString text = QString::fromUtf8(raw);
    if (text.toUtf8() != raw)
        text = QString::fromLatin1(raw);
    text.remove(QRegularExpression("<[^>]*>"));
    text.replace(QRegularExpression("\\s+"), " ");
    return text.trimmed();
}

static bool sameMetadata(const StreamMetadata &a, const StreamMetadata &b) {
    return a.title == b.title && a.station == b.station && a.genre == b.genre &&
           a.description == b.description && a.url == b.url && a.codec == b.codec &&
           a.bitrate == b.bitrate;
}

StreamInfo::StreamInfo(QObject *parent) : QObject(parent) {}

void StreamInfo::stop() {
    ++generation;
    if (reply) {
        auto *r = reply.data();
        reply.clear();
        disconnect(r, nullptr, this, nullptr);
        r->abort();
        r->deleteLater();
    }
    pending.clear();
    metaInterval = 0;
    audioRemaining = 0;
    headersParsed = false;
}

void StreamInfo::publish(bool force) {
    if (!force && publishedOnce && sameMetadata(current, lastPublished))
        return;
    publishedOnce = true;
    lastPublished = current;
    if (updated)
        updated(current);
}

void StreamInfo::open(const QString &url) {
    stop();
    const QUrl target(url);
    if (!target.isValid() || (target.scheme() != "http" && target.scheme() != "https"))
        return;
    current = StreamMetadata();
    lastPublished = StreamMetadata();
    publishedOnce = false;
    const int serial = ++generation;
    QNetworkRequest request(target);
    request.setRawHeader("Icy-MetaData", "1");
    request.setRawHeader("User-Agent", "HippoPlayer/1.1.1");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setTransferTimeout(30000);
    auto *r = network.get(request);
    reply = r;
    connect(r, &QNetworkReply::metaDataChanged, this, [this, r, serial] {
        if (serial == generation && reply == r)
            readHeaders();
    });
    connect(r, &QNetworkReply::readyRead, this, [this, r, serial] {
        if (serial != generation || reply != r)
            return;
        readHeaders();
        if (metaInterval > 0)
            consume();
    });
    connect(r, &QNetworkReply::finished, this, [this, r, serial] {
        if (serial != generation || reply != r)
            return;
        readHeaders();
        reply.clear();
        r->deleteLater();
    });
}

void StreamInfo::readHeaders() {
    if (headersParsed || !reply)
        return;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 0 || (status >= 300 && status < 400))
        return;
    headersParsed = true;
    if (status >= 400) {
        reply->abort();
        return;
    }

    current.station = cleanIcyText(reply->rawHeader("icy-name"));
    current.genre = cleanIcyText(reply->rawHeader("icy-genre"));
    current.description = cleanIcyText(reply->rawHeader("icy-description"));
    current.url = cleanIcyText(reply->rawHeader("icy-url"));
    bool ok = false;
    const int bitrate = reply->rawHeader("icy-br").trimmed().toInt(&ok);
    if (ok && bitrate > 0 && bitrate < 10000)
        current.bitrate = bitrate;

    const auto contentType = reply->rawHeader("content-type").toLower();
    if (contentType.contains("mpeg") || contentType.contains("mp3"))
        current.codec = "MP3";
    else if (contentType.contains("aac"))
        current.codec = "AAC";
    else if (contentType.contains("ogg"))
        current.codec = "Ogg";
    else if (contentType.contains("opus"))
        current.codec = "Opus";
    else if (contentType.contains("flac"))
        current.codec = "FLAC";
    else if (contentType.contains("wav"))
        current.codec = "WAV";
    else if (contentType.contains("aiff"))
        current.codec = "AIFF";

    const int interval = reply->rawHeader("icy-metaint").trimmed().toInt(&ok);
    metaInterval = ok && interval > 0 && interval <= 4 * 1024 * 1024 ? interval : 0;
    audioRemaining = metaInterval;
    publish(true);
    // Without an ICY interval there will be no in-stream titles; stop the
    // side connection instead of downloading the audio stream twice.
    if (metaInterval == 0)
        reply->abort();
}

void StreamInfo::parseBlock(const QByteArray &block) {
    const QString text = cleanIcyText(block);
    const QString marker = "StreamTitle='";
    const int startAt = text.indexOf(marker);
    if (startAt < 0)
        return;
    const int start = startAt + marker.size();
    int end = text.indexOf("';", start);
    if (end < 0)
        end = text.size();
    const QString title = text.mid(start, end - start).trimmed();
    if (title != current.title) {
        current.title = title;
        publish();
    }
}

void StreamInfo::consume() {
    if (!reply)
        return;
    pending.append(reply->readAll());
    while (!pending.isEmpty()) {
        if (audioRemaining > 0) {
            const qsizetype take = std::min<qsizetype>(audioRemaining, pending.size());
            pending.remove(0, take);
            audioRemaining -= int(take);
            continue;
        }
        const int lengthByte = static_cast<unsigned char>(pending.at(0));
        const qsizetype blockSize = 1 + lengthByte * 16;
        if (pending.size() < blockSize)
            break;
        if (lengthByte > 0)
            parseBlock(pending.mid(1, lengthByte * 16));
        pending.remove(0, blockSize);
        audioRemaining = metaInterval;
    }
}
