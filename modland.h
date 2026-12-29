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
#pragma once
#include <QNetworkAccessManager>
#include <QPointer>
#include <QNetworkReply>

class Modland : public QObject {
    QNetworkAccessManager network;
    QPointer<QNetworkReply> reply;
    int generation = 0;
    void request(QString url, QString destination, std::function<void(QString)> done,
                 std::function<void(QString)> fail = {});

  public:
    static inline const QString base = "https://modland.com/pub/modules/";
    static bool stereoPair(const QString &url) {
        return QUrl(url).path().startsWith("/pub/modules/Stereo Sidplayer/") &&
               url.endsWith(".mus", Qt::CaseInsensitive);
    }
    enum FormatFlag {
        Trackers = 1,
        Sid = 2,
        Chiptunes = 4,
        Furnace = 8,
        AllFormats = Trackers | Sid | Chiptunes | Furnace
    };
    QString status;
    void cancel();
    void search(QString query, int formats, std::function<void(QStringList)> done);
    void fetch(QString url, std::function<void(QString)> done);
};
