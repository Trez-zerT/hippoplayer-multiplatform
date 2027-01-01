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
#include "updater.h"
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSettings>
#include <QSysInfo>
#include <QUrl>

#ifndef HIPPO_VERSION
#define HIPPO_VERSION "1.2.0"
#endif

Updater::Updater(QObject *parent) : QObject(parent) {}
Updater::~Updater() { cancel(); }

QString Updater::releasePageUrl() {
    return "https://github.com/Trez-zerT/hippoplayer-multiplatform/releases/latest";
}

QString Updater::platformKey(bool windowsInstalled) {
#if defined(Q_OS_WIN)
    return windowsInstalled ? "windows-x64-installed" : "windows-x64-portable";
#elif defined(Q_OS_MACOS)
    const QString arch = QSysInfo::currentCpuArchitecture();
    return (arch == "arm64" || arch == "aarch64") ? "macos-arm64" : "macos-x86_64";
#else
    const QString arch = QSysInfo::currentCpuArchitecture();
    return (arch == "arm64" || arch == "aarch64") ? "linux-aarch64" : "linux-x86_64";
#endif
}

static QList<int> parseVersion(QString value) {
    value = value.trimmed();
    if (value.startsWith('v', Qt::CaseInsensitive))
        value.remove(0, 1);
    QList<int> parts;
    int number = 0;
    bool haveNumber = false;
    for (const QChar ch : value) {
        if (ch.isDigit()) {
            number = number * 10 + ch.digitValue();
            haveNumber = true;
        } else if (haveNumber) {
            parts << number;
            number = 0;
            haveNumber = false;
            if (parts.size() == 4)
                break;
        }
    }
    if (haveNumber && parts.size() < 4)
        parts << number;
    while (parts.size() < 4)
        parts << 0;
    return parts;
}

bool Updater::versionNewer(const QString &candidate, const QString &current) {
    const auto a = parseVersion(candidate);
    const auto b = parseVersion(current);
    for (int i = 0; i < 4; ++i) {
        if (a.at(i) != b.at(i))
            return a.at(i) > b.at(i);
    }
    return false;
}

bool Updater::verifyFile(const QString &path, const UpdateAsset &asset, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = "Cannot open downloaded file";
        return false;
    }
    if (asset.size > 0 && file.size() != asset.size) {
        if (error)
            *error = "Downloaded file has the wrong size";
        return false;
    }
    if (!asset.sha256.isEmpty()) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        while (!file.atEnd()) {
            const QByteArray chunk = file.read(256 * 1024);
            if (chunk.isEmpty() && file.error() != QFileDevice::NoError) {
                if (error)
                    *error = "Cannot read downloaded file";
                return false;
            }
            hash.addData(chunk);
        }
        if (hash.result().toHex().compare(asset.sha256.trimmed().toLatin1(),
                                         Qt::CaseInsensitive) != 0) {
            if (error)
                *error = "Downloaded file failed its SHA-256 check";
            return false;
        }
    }
    return true;
}

InstallInfo Updater::detectInstall() {
    InstallInfo info;
#if defined(Q_OS_WIN)
    struct Candidate {
        const char *path;
        bool allUsers;
    };
    const Candidate candidates[] = {
        {"HKEY_LOCAL_MACHINE\\Software\\HippoPlayer\\Install", true},
        {"HKEY_CURRENT_USER\\Software\\HippoPlayer\\Install", false},
    };
    const QString appDir = QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath();
    for (const auto &candidate : candidates) {
        QSettings registry(QString::fromLatin1(candidate.path), QSettings::NativeFormat);
        const QString location = registry.value("Location").toString();
        if (location.isEmpty())
            continue;
        const QString installedApp = QFileInfo(QDir(location).absoluteFilePath("app")).canonicalFilePath();
        if (!installedApp.isEmpty() && !appDir.isEmpty() &&
            installedApp.compare(appDir, Qt::CaseInsensitive) == 0) {
            info.installed = true;
            info.allUsers = candidate.allUsers;
            info.location = location;
            return info;
        }
    }
#else
    Q_UNUSED(info);
#endif
    return info;
}

QString Updater::macBundlePath() {
#if defined(Q_OS_MACOS)
    QDir dir(QCoreApplication::applicationDirPath());
    if (dir.dirName() != "MacOS")
        return {};
    if (!dir.cdUp() || dir.dirName() != "Contents")
        return {};
    if (!dir.cdUp())
        return {};
    const QString path = QDir::cleanPath(dir.absolutePath());
    if (path.endsWith(".app", Qt::CaseInsensitive))
        return path;
#endif
    return {};
}

bool Updater::isMacInApplications() {
#if defined(Q_OS_MACOS)
    const QString bundle = macBundlePath();
    if (bundle.isEmpty())
        return false;
    return QDir(QFileInfo(bundle).absolutePath())
               .dirName()
               .compare("Applications", Qt::CaseInsensitive) == 0;
#else
    return false;
#endif
}

void Updater::cancelCheck() {
    ++checkGeneration;
    if (checkReply) {
        auto *reply = checkReply.data();
        checkReply.clear();
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
}

void Updater::cancelDownload() {
    ++downloadGeneration;
    if (downloadReply) {
        auto *reply = downloadReply.data();
        downloadReply.clear();
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    if (downloadFile) {
        downloadFile->cancelWriting();
        downloadFile.reset();
    }
    downloadHash.reset();
}

void Updater::cancel() {
    cancelCheck();
    cancelDownload();
}

void Updater::check(const QString &manifestUrl,
                    std::function<void(bool, const UpdateInfo &, const QString &)> done) {
    cancelCheck();
    const quint64 generation = ++checkGeneration;
    QNetworkRequest request{QUrl(manifestUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QString("HippoPlayer/") + HIPPO_VERSION);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(20000);
    auto *reply = net.get(request);
    checkReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation, done] {
        reply->deleteLater();
        if (generation != checkGeneration)
            return;
        if (checkReply == reply)
            checkReply.clear();
        if (reply->error() != QNetworkReply::NoError) {
            const int status =
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 404 || reply->error() == QNetworkReply::ContentNotFoundError) {
                // The latest release may predate update-manifest.json, or no
                // release may be published yet. That is not a failed update check.
                done(true, {}, {});
                return;
            }
            const QString error = status >= 400
                                      ? QStringLiteral("GitHub returned HTTP %1").arg(status)
                                      : reply->errorString();
            done(false, {}, error);
            return;
        }
        QJsonParseError parseError{};
        const auto document = QJsonDocument::fromJson(reply->readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            done(false, {}, QStringLiteral("Invalid update manifest"));
            return;
        }
        const auto root = document.object();
        UpdateInfo info;
        info.version = root.value("version").toString().trimmed();
        info.tag = root.value("tag").toString().trimmed();
        info.releaseUrl = root.value("release_url").toString().trimmed();
        info.notes = root.value("notes").toString();
        if (info.version.isEmpty()) {
            done(false, {}, QStringLiteral("Update manifest has no version"));
            return;
        }
        const auto assets = root.value("assets").toObject();
        for (auto it = assets.begin(); it != assets.end(); ++it) {
            const auto obj = it.value().toObject();
            UpdateAsset asset;
            asset.asset = obj.value("asset").toString().trimmed();
            asset.url = obj.value("url").toString().trimmed();
            asset.sha256 = obj.value("sha256").toString().trimmed().toLower();
            asset.size = qint64(obj.value("size").toDouble());
            if (asset.isValid())
                info.assets.insert(it.key(), asset);
        }
        done(true, info, {});
    });
}

void Updater::download(const UpdateAsset &asset, const QString &destination,
                       std::function<void(qint64, qint64)> progress,
                       std::function<void(bool, const QString &, const QString &)> done) {
    cancelDownload();
    const quint64 generation = ++downloadGeneration;
    downloadDestination = destination;
    downloadError.clear();
    downloadReceived = 0;
    downloadExpected = asset.size;
    if (!asset.isValid() || !asset.url.startsWith("https://", Qt::CaseInsensitive)) {
        done(false, {}, QStringLiteral("Invalid update download URL"));
        return;
    }
    if (!QDir().mkpath(QFileInfo(destination).absolutePath())) {
        done(false, {}, QStringLiteral("Cannot create the update download folder"));
        return;
    }
    downloadFile = std::make_unique<QSaveFile>(destination);
    if (!downloadFile->open(QIODevice::WriteOnly)) {
        const QString error = downloadFile->errorString();
        downloadFile.reset();
        done(false, {}, error);
        return;
    }
    downloadHash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    QNetworkRequest request{QUrl(asset.url)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QString("HippoPlayer/") + HIPPO_VERSION);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(30000);
    auto *reply = net.get(request);
    downloadReply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, generation, progress] {
        if (generation != downloadGeneration)
            return;
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty())
            return;
        if (!downloadFile || downloadFile->write(chunk) != chunk.size()) {
            downloadError = downloadFile ? downloadFile->errorString()
                                         : QStringLiteral("Cannot write update file");
            reply->abort();
            return;
        }
        downloadHash->addData(chunk);
        downloadReceived += chunk.size();
        if (progress)
            progress(downloadReceived, downloadExpected);
    });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, asset, generation, destination, done] {
        if (generation != downloadGeneration)
            return;
        reply->deleteLater();
        if (downloadReply == reply)
            downloadReply.clear();
        QString error = downloadError;
        if (error.isEmpty() && reply->error() != QNetworkReply::NoError)
            error = reply->errorString();
        if (error.isEmpty() && asset.size > 0 && downloadReceived != asset.size)
            error = QStringLiteral("Downloaded file has the wrong size");
        if (error.isEmpty() && downloadHash &&
            downloadHash->result().toHex().compare(asset.sha256.toLatin1(),
                                                  Qt::CaseInsensitive) != 0)
            error = QStringLiteral("Downloaded file failed its SHA-256 check");
        if (error.isEmpty() && (!downloadFile || !downloadFile->commit()))
            error = downloadFile ? downloadFile->errorString()
                                 : QStringLiteral("Cannot save update file");
        downloadFile.reset();
        downloadHash.reset();
        downloadReply.clear();
        done(error.isEmpty(), error.isEmpty() ? destination : QString(), error);
    });
}
