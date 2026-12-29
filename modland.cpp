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
#include "modland.h"
#include "audio.h"
#include <QStandardPaths>
#include <QSaveFile>
#include <QSet>
#include <QDir>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QCryptographicHash>
#include <archive.h>
#include <archive_entry.h>

static QString cache() {
    auto dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/modland/";
    QDir().mkpath(dir);
    return dir;
}
void Modland::cancel() {
    ++generation;
    status.clear();
    if (reply)
        reply->abort();
    reply.clear();
}
void Modland::request(QString url, QString destination, std::function<void(QString)> done,
                      std::function<void(QString)> fail) {
    QNetworkRequest req{QUrl(url)};
    req.setTransferTimeout(30000);
    auto r = network.get(req);
    reply = r;
    auto serial = generation;
    status = "Connecting to Modland...";
    connect(r, &QNetworkReply::downloadProgress, this, [this, r, serial](qint64 n, qint64 total) {
        if (serial != generation)
            return;
        status = QString("Modland: %1 KiB").arg(n / 1024);
        if (n > 64 * 1024 * 1024 || total > 64 * 1024 * 1024)
            r->abort();
    });
    connect(r, &QNetworkReply::finished, this, [=, this] {
        r->deleteLater();
        if (serial != generation)
            return;
        if (r->error() != QNetworkReply::NoError) {
            status = r->errorString();
            if (fail)
                fail(status);
            return;
        }
        QSaveFile file(destination);
        auto data = r->readAll();
        if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            status = file.errorString();
            if (fail)
                fail(status);
            return;
        }
        status.clear();
        done(destination);
    });
}

static QStringList matches(QString path, QString query, int formats) {
    std::unique_ptr<archive, decltype(&archive_read_free)> zip(archive_read_new(),
                                                               archive_read_free);
    archive_read_support_format_zip(zip.get());
    archive_entry *entry = nullptr;
#ifdef Q_OS_WIN
    // libarchive's narrow Windows entry point uses the ANSI code page; the wide
    // variant handles user profiles and cache paths containing non-ASCII text.
    const auto nativePath = QDir::toNativeSeparators(path).toStdWString();
    const int opened = archive_read_open_filename_w(zip.get(), nativePath.c_str(), 16384);
#else
    const auto nativePath = QFile::encodeName(path);
    const int opened = archive_read_open_filename(zip.get(), nativePath.constData(), 16384);
#endif
    if (opened != ARCHIVE_OK || archive_read_next_header(zip.get(), &entry) != ARCHIVE_OK)
        return {};
    // Only read the catalogue in memory. Never extract archive paths.
    QByteArray data;
    char block[65536];
    while (data.size() < 80 * 1024 * 1024) {
        auto count = archive_read_data(zip.get(), block, sizeof block);
        if (count < 0)
            return {};
        if (!count)
            break;
        data.append(block, count);
    }
    static const QStringList chiptuneExts =
        QString("ay gbs gym hes kss nsf nsfe sap spc vgm vgz").split(' ');
    QStringList result;
    QSet<QByteArrayView> stereoFiles;
    auto terms = query.split(' ', Qt::SkipEmptyParts);
    qsizetype offset = 0;
    while (offset < data.size() && result.size() < 2000) {
        auto end = data.indexOf('\n', offset);
        if (end < 0)
            end = data.size();
        auto line = QByteArrayView(data).sliced(offset, end - offset);
        offset = end + 1;
        auto tab = line.indexOf('\t');
        if (tab < 0)
            continue;
        const auto relative = line.sliced(tab + 1).trimmed();
        QString name = QString::fromUtf8(relative);
        if (!std::all_of(terms.begin(), terms.end(),
                         [&](const QString &t) { return name.contains(t, Qt::CaseInsensitive); }))
            continue;
        if ((formats & Modland::Sid) && relative.startsWith("Stereo Sidplayer/") &&
            relative.endsWith(".mus")) {
            if (stereoFiles.isEmpty()) {
                // Index only the companion names, without copying the catalogue.
                qsizetype pos = 0;
                while ((pos = data.indexOf("\tStereo Sidplayer/", pos)) >= 0) {
                    ++pos;
                    const auto end = data.indexOf('\n', pos);
                    auto path = QByteArrayView(data).sliced(pos, (end < 0 ? data.size() : end) - pos).trimmed();
                    if (path.endsWith(".str"))
                        stereoFiles.insert(path.chopped(4));
                }
            }
            if (!stereoFiles.contains(relative.chopped(4)))
                continue;
        }
        const QFileInfo info(name);
        const QString ext = info.suffix().toLower();
        bool accepted = false;
        if ((formats & Modland::Trackers) && isModule(info, false))
            accepted = true;
        if (!accepted && (formats & Modland::Sid) &&
            (ext == "sid" || ext == "rsid" ||
             (ext == "mus" && (name.startsWith("Sidplayer/") ||
                               name.startsWith("Stereo Sidplayer/")))))
            accepted = true;
#ifdef WITH_LIBKSS
#ifdef HIPPO_FST_DRIVER
        if ((formats & Modland::Chiptunes) && ext == "mus" && name.startsWith("FAC SoundTracker/"))
            accepted = true;
#endif
        if (formats & Modland::Chiptunes)
            accepted |= (ext == "mgs" && name.startsWith("MGSDRV/")) ||
                        (ext == "mbm" && name.startsWith("MoonBlaster/")) ||
                        (ext == "bgm" && name.startsWith("MuSICA/"));
#endif
        if (!accepted && (formats & Modland::Chiptunes) && chiptuneExts.contains(ext))
            accepted = true;
        if (!accepted && (formats & Modland::Furnace) &&
            (ext == "dmf" || ext == "ftm" || ext == "fur"))
            accepted = true;
        if (!accepted)
            continue;
        result << Modland::base + QString::fromLatin1(QUrl::toPercentEncoding(name, "/"));
    }
    return result;
}
void Modland::search(QString query, int formats, std::function<void(QStringList)> done) {
    cancel();
    auto serial = generation;
    auto run = [=, this](QString path) {
        status = "Searching Modland...";
        auto watcher = new QFutureWatcher<QStringList>(this);
        connect(watcher, &QFutureWatcher<QStringList>::finished, this, [=, this] {
            watcher->deleteLater();
            if (serial != generation)
                return;
            auto result = watcher->result();
            status =
                result.isEmpty() ? "No matches" : QString("Modland: %1 matches").arg(result.size());
            done(result);
        });
        watcher->setFuture(QtConcurrent::run(matches, path, query, formats));
    };
    auto path = cache() + "allmods.zip";
    if (QFileInfo(path).exists() &&
        QFileInfo(path).lastModified().daysTo(QDateTime::currentDateTime()) < 7)
        run(path);
    else
        request("https://modland.com/allmods.zip", path, run,
                [done](QString) { done({}); });
}
void Modland::fetch(QString url, std::function<void(QString)> done) {
    cancel();
    QString hash = QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha256).toHex();
    QString ext = QFileInfo(QUrl(url).fileName()).suffix().toLower();
    if (ext.size() > 12 || ext.contains('/') || ext.contains('\\')) {
        status = "Invalid module name";
        return;
    }
    auto path = cache() + hash + "." + ext;
    // An incomplete or non-module file must not poison the download cache.
    if (ext == "ftm" && QFileInfo(path).size() > 0 && !isFamiTrackerFile(path))
        QFile::remove(path);
    auto ready = [this, url, done](QString local) {
        // libsidplayfp discovers the second voice file by basename, so use
        // the MUS cache key for both files rather than hashing the STR URL.
        if (stereoPair(url)) {
            const auto companion = local.chopped(3) + "str";
            if (QFileInfo(companion).size() <= 0) {
                request(url.chopped(3) + "str", companion,
                        [local, done](QString) { done(local); });
                return;
            }
        }
        done(local);
    };
    if (QFileInfo(path).size() > 0)
        ready(path);
    else
        request(url, path, ready);
}
