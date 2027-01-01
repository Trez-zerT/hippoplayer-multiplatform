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

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <functional>
#include <memory>

class QNetworkReply;
class QSaveFile;
class QCryptographicHash;

struct UpdateAsset {
    QString asset;
    QString url;
    QString sha256;
    qint64 size = 0;
    bool isValid() const {
        return !asset.isEmpty() && !url.isEmpty() && sha256.size() == 64;
    }
};

struct UpdateInfo {
    QString version;
    QString tag;
    QString releaseUrl;
    QString notes;
    QHash<QString, UpdateAsset> assets;
};

struct InstallInfo {
    bool installed = false;
    bool allUsers = false;
    QString location;
};

// Checks GitHub release manifests and downloads verified update assets. All
// operations are asynchronous and report progress through callbacks on the
// thread that owns this object.
class Updater : public QObject {
  public:
    explicit Updater(QObject *parent = nullptr);
    ~Updater() override;

    void check(const QString &manifestUrl,
               std::function<void(bool, const UpdateInfo &, const QString &)> done);
    void download(const UpdateAsset &asset, const QString &destination,
                  std::function<void(qint64, qint64)> progress,
                  std::function<void(bool, const QString &, const QString &)> done);
    void cancel();

    static bool versionNewer(const QString &candidate, const QString &current);
    static bool verifyFile(const QString &path, const UpdateAsset &asset, QString *error = nullptr);
    static QString platformKey(bool windowsInstalled);
    static QString releasePageUrl();
    static InstallInfo detectInstall();
    static QString macBundlePath();
    static bool isMacInApplications();

  private:
    void cancelCheck();
    void cancelDownload();

    QNetworkAccessManager net;
    QPointer<QNetworkReply> checkReply;
    QPointer<QNetworkReply> downloadReply;
    quint64 checkGeneration = 0;
    quint64 downloadGeneration = 0;
    QString downloadDestination;
    QString downloadError;
    qint64 downloadReceived = 0;
    qint64 downloadExpected = 0;
    std::unique_ptr<QSaveFile> downloadFile;
    std::unique_ptr<QCryptographicHash> downloadHash;
};
