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
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>

struct YouTubeResult {
    QString id, url, title, channel;
    QString artist, album, uploader, uploadDate;
    QStringList tracks;
    int duration = 0;
    int totalDuration = 0;
    bool playlist = false;
    int count = 0;
};

// Manages an auto-installed, self-updating nightly yt-dlp binary plus a small
// QuickJS-NG runtime so YouTube's JavaScript challenges work without the user
// having to install Deno or Node. All operations are asynchronous and run via
// QProcess argument lists (never a shell); network downloads verify SHA-256
// sums from the same GitHub release before replacing a binary.
class YtDlp : public QObject {
    Q_OBJECT
  public:
    struct Config {
        QString extraArgs;
        QString cookiesBrowser = "off";
        bool autoUpdate = true;
    };

    explicit YtDlp(QObject *parent = nullptr);
    ~YtDlp() override;

    enum class SearchCategory { Songs, Albums, Playlists };

    static bool isYoutubeUrl(const QString &url);
    static QString videoId(const QString &url);
    static bool isYoutubeListUrl(const QString &url);
    static QString cachedAudioPath(const QString &url, const QString &cacheDir);
    static QStringList detectedBrowsers();
    static QString cookiesLabel(const QString &value);

    void configure(const Config &config);
    Config config() const { return cfg; }
    // Optional confirmation hook invoked before the first automatic download
    // of yt-dlp / the JS runtime. Unset in non-interactive use means proceed.
    std::function<bool(const QString &message)> confirmDownload;
    QString binaryPath() const;
    QString runtimePath() const;
    QString status() const { return statusText; }

    void ensureReady(std::function<void(bool, const QString &)> done);
    void update(std::function<void(bool, const QString &)> done);
    bool removeManaged(QString *error = nullptr);
    void cancel();

    void search(const QString &query, SearchCategory category, int limit,
                std::function<void(const QList<YouTubeResult> &, const QString &)> done);
    void playlist(const QString &url, int limit,
                  std::function<void(const QList<YouTubeResult> &, const QString &,
                                     const QString &)> done);
    void info(const QString &url, std::function<void(const YouTubeResult &, const QString &)> done);
    void preparePlayback(const QString &url, const QString &cacheDir,
                         std::function<void(const QString &, const QString &)> done);
    void download(const QString &url, const QString &destDir,
                  std::function<void(bool, const QString &)> done,
                  std::function<void(const QString &)> progress = {});

  signals:
    void statusChanged(const QString &status);

  private:
    struct ReleaseAsset {
        QString repo, asset, localName;
    };
    static ReleaseAsset ytDlpAsset();
    static ReleaseAsset qjsAsset();
    QString managedDir() const;
    QString managedBinary() const;
    QString managedRuntime() const;
    QString pathBinary() const;
    void setStatus(const QString &status);
    void beginOperation();
    void ensureReadyInternal(std::function<void(bool, const QString &)> done);
    void playlistInternal(const QString &url, int limit,
                          std::function<void(const QList<YouTubeResult> &, const QString &,
                                             const QString &)> done);
    void fetchBytes(const QUrl &url, std::function<void(bool, QByteArray, QString)> done);
    void installAsset(const ReleaseAsset &release, std::function<void(bool, QString)> done);
    void runProcess(const QString &program, const QStringList &args, int timeoutMs,
                    std::function<void(int, const QString &, const QString &)> done,
                    std::function<void(const QString &)> onStdoutLine = {});
    void runYoutube(const QStringList &args, const QString &url, int timeoutMs,
                    std::function<void(int, const QString &, const QString &)> done,
                    std::function<void(const QString &)> onStdoutLine = {}, int retryStage = 0,
                    bool updated = false);
    QStringList commonArgs() const;
    static bool looksLikeBotIssue(const QString &text);
    static bool looksStale(const QString &text);
    static QString cleanError(const QString &stderrText, int exitCode);

    Config cfg;
    QString statusText;
    quint64 generation = 0;
    bool cancelled = false;
    QNetworkAccessManager net;
    QPointer<QNetworkReply> activeReply;
    QPointer<QProcess> activeProcess;
    std::function<void()> activeCancel;
};
