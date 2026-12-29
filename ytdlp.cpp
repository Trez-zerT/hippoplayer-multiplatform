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
#include "ytdlp.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <algorithm>
#include <memory>
#ifdef Q_OS_MACOS
#include <sys/xattr.h>
#endif

#ifndef HIPPO_VERSION
#define HIPPO_VERSION "1.1.8"
#endif

static bool systemJsRuntimeAvailable() {
    return !QStandardPaths::findExecutable("deno").isEmpty() ||
           !QStandardPaths::findExecutable("node").isEmpty();
}

static void hardenManagedPath(const QString &path) {
#ifndef Q_OS_WIN
    if (path.isEmpty() || !QFileInfo::exists(path))
        return;
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                    QFileDevice::ExeOwner);
#else
    Q_UNUSED(path);
#endif
}

static void stripMacQuarantine(const QString &path) {
#ifdef Q_OS_MACOS
    if (path.isEmpty())
        return;
    const QByteArray encoded = QFile::encodeName(path);
    removexattr(encoded.constData(), "com.apple.quarantine", 0);
#else
    Q_UNUSED(path);
#endif
}

YtDlp::YtDlp(QObject *parent) : QObject(parent) {}
YtDlp::~YtDlp() { cancel(); }

bool YtDlp::isYoutubeUrl(const QString &url) {
    const QUrl q(url);
    if (!q.isValid() || (q.scheme() != "http" && q.scheme() != "https"))
        return false;
    const QString host = q.host().toLower();
    if (host == "youtu.be")
        return !q.path().isEmpty() && q.path().length() > 1;
    if (host == "youtube.com" || host == "www.youtube.com" || host == "m.youtube.com" ||
        host == "music.youtube.com" || host == "www.music.youtube.com")
        return true;
    return false;
}

bool YtDlp::isYoutubeListUrl(const QString &url) {
    if (!isYoutubeUrl(url))
        return false;
    const QUrl q(url);
    if (q.host().compare("youtu.be", Qt::CaseInsensitive) == 0)
        return false;
    if (!QUrlQuery(q.query()).queryItemValue("list").isEmpty())
        return true;
    return q.path().startsWith("/playlist") || q.path().startsWith("/browse/");
}

QString YtDlp::videoId(const QString &url) {
    const QUrl q(url);
    const QString host = q.host().toLower();
    if (host == "youtu.be") {
        const QString id = q.path().section('/', 1, 1);
        return id.length() == 11 ? id : QString();
    }
    if (host == "youtube.com" || host == "www.youtube.com" || host == "m.youtube.com" ||
        host == "music.youtube.com" || host == "www.music.youtube.com") {
        const QString path = q.path();
        if (path == "/watch")
            return QUrlQuery(q.query()).queryItemValue("v", QUrl::FullyDecoded);
        for (const QString &prefix : {"/shorts/", "/live/", "/embed/", "/v/"})
            if (path.startsWith(prefix))
                return path.mid(prefix.size()).section('/', 0, 0);
    }
    return QString();
}

QString YtDlp::cachedAudioPath(const QString &url, const QString &cacheDir) {
    const QString id = videoId(url);
    if (id.isEmpty() || cacheDir.isEmpty())
        return {};
    const QDir dir(cacheDir);
    const QStringList cached = dir.entryList({id + ".*"}, QDir::Files, QDir::Time);
    for (const QString &name : cached) {
        if (name.endsWith(".part") || name.endsWith(".ytdl") || name.endsWith(".temp") ||
            name.endsWith(".path") || name.endsWith(".info.json") ||
            name.endsWith(".meta.json"))
            continue;
        return dir.absoluteFilePath(name);
    }
    return {};
}

QStringList YtDlp::detectedBrowsers() {
    const QString home = QDir::homePath();
    struct Candidate {
        const char *name;
        const char *path;
    };
    static const QList<Candidate> candidates = {
#ifdef Q_OS_WIN
        {"chrome", "/AppData/Local/Google/Chrome/User Data"},
        {"chromium", "/AppData/Local/Chromium/User Data"},
        {"firefox", "/AppData/Roaming/Mozilla/Firefox/Profiles"},
        {"brave", "/AppData/Local/BraveSoftware/Brave-Browser/User Data"},
        {"edge", "/AppData/Local/Microsoft/Edge/User Data"},
        {"opera", "/AppData/Roaming/Opera Software/Opera Stable"},
#elif defined(Q_OS_MACOS)
        {"chrome", "/Library/Application Support/Google/Chrome"},
        {"firefox", "/Library/Application Support/Firefox/Profiles"},
        {"brave", "/Library/Application Support/BraveSoftware/Brave-Browser"},
        {"edge", "/Library/Application Support/Microsoft Edge"},
        {"opera", "/Library/Application Support/com.operasoftware.Opera"},
        {"safari", "/Library/Cookies/Cookies.binarycookies"},
#else
        {"chrome", "/.config/google-chrome"},
        {"chromium", "/.config/chromium"},
        {"firefox", "/.mozilla/firefox"},
        {"brave", "/.config/BraveSoftware/Brave-Browser"},
        {"edge", "/.config/microsoft-edge"},
        {"opera", "/.config/opera"},
        {"vivaldi", "/.config/vivaldi"},
#endif
    };
    QStringList found;
    for (const auto &c : candidates)
        if (QFileInfo::exists(home + c.path))
            found << c.name;
    return found;
}

QString YtDlp::cookiesLabel(const QString &value) {
    if (value == "off" || value.isEmpty())
        return "Off";
    if (value == "auto")
        return "Auto";
    QString label = value;
    label[0] = label.at(0).toUpper();
    return label;
}

void YtDlp::configure(const Config &config) { cfg = config; }

YtDlp::ReleaseAsset YtDlp::ytDlpAsset() {
#if defined(Q_OS_WIN)
    return {"yt-dlp/yt-dlp-nightly-builds", "yt-dlp.exe", "yt-dlp.exe"};
#elif defined(Q_OS_MACOS)
    return {"yt-dlp/yt-dlp-nightly-builds", "yt-dlp_macos", "yt-dlp_macos"};
#elif defined(__aarch64__)
    return {"yt-dlp/yt-dlp-nightly-builds", "yt-dlp_linux_aarch64", "yt-dlp_linux_aarch64"};
#else
    return {"yt-dlp/yt-dlp-nightly-builds", "yt-dlp_linux", "yt-dlp_linux"};
#endif
}

YtDlp::ReleaseAsset YtDlp::qjsAsset() {
#if defined(Q_OS_WIN)
    return {"quickjs-ng/quickjs", "qjs-windows-x86_64.exe", "qjs.exe"};
#elif defined(Q_OS_MACOS)
#if defined(__arm64__) || defined(__aarch64__)
    return {"quickjs-ng/quickjs", "qjs-darwin-arm64", "qjs"};
#else
    return {"quickjs-ng/quickjs", "qjs-darwin-x86_64", "qjs"};
#endif
#elif defined(__aarch64__)
    return {"quickjs-ng/quickjs", "qjs-linux-aarch64", "qjs"};
#else
    return {"quickjs-ng/quickjs", "qjs-linux-x86_64", "qjs"};
#endif
}

QString YtDlp::managedDir() const {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/ytdlp";
}
QString YtDlp::managedBinary() const {
    return managedDir() + "/" + ytDlpAsset().localName;
}
QString YtDlp::managedRuntime() const {
    return managedDir() + "/" + qjsAsset().localName;
}
QString YtDlp::pathBinary() const {
    return QStandardPaths::findExecutable("yt-dlp");
}
QString YtDlp::binaryPath() const {
    const QString managed = managedBinary();
    if (QFileInfo::exists(managed))
        return managed;
    const QString onPath = pathBinary();
    return onPath.isEmpty() ? managed : onPath;
}
QString YtDlp::runtimePath() const {
    const QString managed = managedRuntime();
    return QFileInfo::exists(managed) ? managed : QString();
}

void YtDlp::setStatus(const QString &status) {
    if (statusText == status)
        return;
    statusText = status;
    emit statusChanged(status);
}

void YtDlp::cancel() {
    ++generation;
    cancelled = true;
    activeCancel = nullptr;
    if (activeReply) {
        auto *reply = activeReply.data();
        activeReply.clear();
        reply->abort();
    }
    if (activeProcess) {
        auto *process = activeProcess.data();
        activeProcess.clear();
        if (process->state() != QProcess::NotRunning)
            process->kill();
    }
    setStatus(QString());
}

void YtDlp::beginOperation() {
    ++generation;
    cancelled = false;
    activeCancel = nullptr;
    if (activeReply) {
        auto *reply = activeReply.data();
        activeReply.clear();
        reply->abort();
    }
    if (activeProcess) {
        auto *process = activeProcess.data();
        activeProcess.clear();
        if (process->state() != QProcess::NotRunning)
            process->kill();
    }
}

void YtDlp::fetchBytes(const QUrl &url, std::function<void(bool, QByteArray, QString)> done) {
    const quint64 gen = generation;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QString("HippoPlayer/") + HIPPO_VERSION);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(60000);
    QNetworkReply *reply = net.get(request);
    activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen, done] {
        if (activeReply == reply)
            activeReply.clear();
        if (gen != generation || cancelled) {
            reply->deleteLater();
            return;
        }
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QByteArray data = ok ? reply->readAll() : QByteArray();
        const QString error = ok ? QString() : reply->errorString();
        reply->deleteLater();
        done(ok, data, error);
    });
}

static QString checksumForAsset(const QByteArray &sums, const QString &asset) {
    for (const QByteArray &line : sums.split('\n')) {
        const QString text = QString::fromUtf8(line).trimmed();
        const QRegularExpression re(R"(^([0-9a-fA-F]{64})\s+\*?(.+)$)");
        const auto match = re.match(text);
        if (match.hasMatch() && match.captured(2).trimmed() == asset)
            return match.captured(1).toLower();
    }
    return {};
}

void YtDlp::installAsset(const ReleaseAsset &release, std::function<void(bool, QString)> done) {
    const quint64 gen = generation;
    const QString dir = managedDir();
    if (!QDir().mkpath(dir)) {
        done(false, "Cannot create application data directory");
        return;
    }
    hardenManagedPath(dir);
    const QString target = dir + "/" + release.localName;
    auto downloadVerified = [this, gen, target, release, done](const QUrl &url,
                                                               const QString &expected) {
        fetchBytes(url, [this, gen, expected, target, release, done](bool got, QByteArray data,
                                                                    QString err) {
            if (gen != generation || cancelled)
                return;
            if (!got) {
                done(false, "Cannot download " + release.asset + ": " + err);
                return;
            }
            const QByteArray actual =
                QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
            if (expected.isEmpty() || actual != expected.toUtf8()) {
                done(false, "Checksum mismatch for " + release.asset);
                return;
            }
            QSaveFile out(target);
#ifndef Q_OS_WIN
            out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                               QFileDevice::ExeOwner);
#endif
            if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() ||
                !out.commit()) {
                done(false, "Cannot install " + release.localName + ": " + out.errorString());
                return;
            }
            hardenManagedPath(target);
            stripMacQuarantine(target);
            done(true, {});
        });
    };
    if (release.repo.startsWith("quickjs-ng/")) {
        // quickjs-ng publishes no checksum file; GitHub's release API exposes
        // a sha256 digest for each uploaded asset instead.
        const QUrl api(QString("https://api.github.com/repos/%1/releases/latest").arg(release.repo));
        fetchBytes(api, [this, gen, release, downloadVerified, done](bool ok, QByteArray body,
                                                                     QString error) {
            if (gen != generation || cancelled)
                return;
            if (!ok) {
                done(false, "Cannot query QuickJS release: " + error);
                return;
            }
            const auto assets = QJsonDocument::fromJson(body).object().value("assets").toArray();
            for (const auto &value : assets) {
                const auto obj = value.toObject();
                if (obj.value("name").toString() != release.asset)
                    continue;
                const QString digest = obj.value("digest").toString();
                const QString url = obj.value("browser_download_url").toString();
                if (url.isEmpty() || !digest.startsWith("sha256:")) {
                    done(false, "QuickJS release has no digest for " + release.asset);
                    return;
                }
                downloadVerified(QUrl(url), digest.mid(7));
                return;
            }
            done(false, "QuickJS release does not contain " + release.asset);
        });
        return;
    }
    const QString base = QString("https://github.com/%1/releases/latest/download/").arg(release.repo);
    fetchBytes(QUrl(base + "SHA2-256SUMS"),
               [this, gen, base, release, downloadVerified, done](bool ok, QByteArray sums,
                                                                  QString error) {
                   if (gen != generation || cancelled)
                       return;
                   if (!ok || sums.isEmpty()) {
                       done(false, "Cannot fetch checksums: " + error);
                       return;
                   }
                   const QString expected = checksumForAsset(sums, release.asset);
                   if (expected.isEmpty()) {
                       done(false, "Checksum list does not contain " + release.asset);
                       return;
                   }
                   downloadVerified(QUrl(base + release.asset), expected);
               });
}

void YtDlp::runProcess(const QString &program, const QStringList &args, int timeoutMs,
                       std::function<void(int, const QString &, const QString &)> done,
                       std::function<void(const QString &)> onStdoutLine) {
    const quint64 gen = generation;
    auto *process = new QProcess(this);
    activeProcess = process;
    activeCancel = [process] {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    };
    struct ProcessState {
        QString stdoutText, stderrText, stdoutPartial, stderrPartial;
        bool timedOut = false;
    };
    auto state = std::make_shared<ProcessState>();
    connect(process, &QProcess::readyReadStandardOutput, this,
            [process, state, onStdoutLine] {
                state->stdoutPartial += QString::fromUtf8(process->readAllStandardOutput());
                int cut;
                while ((cut = state->stdoutPartial.indexOf('\n')) >= 0) {
                    const QString line = state->stdoutPartial.left(cut).trimmed();
                    state->stdoutPartial.remove(0, cut + 1);
                    state->stdoutText += line + '\n';
                    if (onStdoutLine)
                        onStdoutLine(line);
                }
            });
    connect(process, &QProcess::readyReadStandardError, this, [process, state] {
        state->stderrPartial += QString::fromUtf8(process->readAllStandardError());
        int cut;
        while ((cut = state->stderrPartial.indexOf('\n')) >= 0) {
            state->stderrText += state->stderrPartial.left(cut).trimmed() + '\n';
            state->stderrPartial.remove(0, cut + 1);
        }
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, process, gen, done, state](int code, QProcess::ExitStatus) {
                state->stdoutText += state->stdoutPartial.trimmed();
                state->stderrText += state->stderrPartial.trimmed();
                if (activeProcess == process) {
                    activeProcess.clear();
                    activeCancel = nullptr;
                }
                process->deleteLater();
                if (gen != generation || cancelled)
                    return;
                if (state->timedOut) {
                    done(-1, state->stdoutText, "yt-dlp timed out");
                    return;
                }
                done(code, state->stdoutText, state->stderrText);
            });
    connect(process, &QProcess::errorOccurred, this,
            [this, process, gen, done](QProcess::ProcessError error) {
                if (activeProcess == process) {
                    activeProcess.clear();
                    activeCancel = nullptr;
                }
                process->deleteLater();
                if (gen != generation || cancelled)
                    return;
                done(-1, {}, error == QProcess::FailedToStart
                                ? QString("Cannot start yt-dlp")
                                : QString("yt-dlp process error"));
            });
    QTimer::singleShot(timeoutMs, this, [this, guard = QPointer<QProcess>(process), gen, state] {
        if (!guard || gen != generation || cancelled)
            return;
        if (guard->state() != QProcess::NotRunning) {
            state->timedOut = true;
            guard->kill();
        }
    });
    process->start(program, args);
}

QStringList YtDlp::commonArgs() const {
    QStringList args{"--no-warnings"};
    const QString qjs = runtimePath();
    if (!qjs.isEmpty() && !systemJsRuntimeAvailable())
        args << "--js-runtimes" << ("quickjs:" + qjs);
    QString browser = cfg.cookiesBrowser;
    if (browser == "auto") {
        const QStringList found = detectedBrowsers();
        browser = found.isEmpty() ? QString() : found.first();
    }
    if (!browser.isEmpty() && browser != "off")
        args << "--cookies-from-browser" << browser;
    // yt-dlp retries HTTP 403/5xx responses immediately by default; spacing
    // retries out lets transient YouTube CDN/rate-limit blocks clear.
    args << "--retries" << "3" << "--retry-sleep" << "linear=1:3:1";
    return args + QProcess::splitCommand(cfg.extraArgs);
}

bool YtDlp::looksLikeBotIssue(const QString &text) {
    const QString s = text.toLower();
    return s.contains("sign in to confirm") || s.contains("not a bot") ||
           s.contains("login_required") || s.contains("login required") ||
           s.contains("http error 403") || s.contains("http error 429") ||
           s.contains("too many requests") || s.contains("bot") || s.contains("po token") ||
           s.contains("sabr") || s.contains("age-restricted") || s.contains("age restricted") ||
           s.contains("requested format is not available") ||
           s.contains("no video formats found") || s.contains("failed to extract");
}

bool YtDlp::looksStale(const QString &text) {
    const QString s = text.toLower();
    return s.contains("update your yt-dlp") || s.contains("outdated") ||
           s.contains("is no longer supported") || s.contains("no longer working") ||
           s.contains("broken extractor");
}

static bool looksLikeDrmIssue(const QString &text) {
    return text.toLower().contains("drm protected");
}

static QStringList stripYoutubeClientArgs(const QStringList &args) {
    QStringList out;
    for (int i = 0; i < args.size(); ++i) {
        if (args.at(i) == "--extractor-args" && i + 1 < args.size() &&
            args.at(i + 1).startsWith("youtube:"))
            continue;
        if (i > 0 && args.at(i - 1) == "--extractor-args" &&
            args.at(i).startsWith("youtube:"))
            continue;
        out << args.at(i);
    }
    return out;
}

QString YtDlp::cleanError(const QString &stderrText, int exitCode) {
    QStringList lines;
    for (const QString &line : stderrText.split('\n', Qt::SkipEmptyParts)) {
        if (line.startsWith("ERROR:", Qt::CaseInsensitive))
            lines << line.mid(7).trimmed();
        else if (!line.startsWith("[debug]", Qt::CaseInsensitive))
            lines << line.trimmed();
    }
    QString message = lines.isEmpty() ? QString() : lines.last();
    if (message.isEmpty())
        message = QString("yt-dlp failed (exit %1)").arg(exitCode);
    if (looksLikeDrmIssue(message))
        message = "DRM-protected; try another result";
    else if (message.size() > 260)
        message = message.left(257) + "...";
    return message;
}

void YtDlp::ensureReady(std::function<void(bool, const QString &)> done) {
    beginOperation();
    ensureReadyInternal(std::move(done));
}

void YtDlp::ensureReadyInternal(std::function<void(bool, const QString &)> done) {
    const quint64 gen = generation;
    hardenManagedPath(managedDir());
    if (QFileInfo::exists(managedBinary())) {
        hardenManagedPath(managedBinary());
        stripMacQuarantine(managedBinary());
    }
    if (QFileInfo::exists(managedRuntime())) {
        hardenManagedPath(managedRuntime());
        stripMacQuarantine(managedRuntime());
    }
    const bool needYtDlp = !QFileInfo::exists(managedBinary());
    const bool needQjs = !QFileInfo::exists(managedRuntime()) && !systemJsRuntimeAvailable();
    if ((needYtDlp || needQjs) && confirmDownload) {
        const QString what =
            needYtDlp && needQjs
                ? QString("the official yt-dlp nightly binary and the QuickJS JavaScript runtime")
            : needYtDlp ? QString("the official yt-dlp nightly binary")
                        : QString("the QuickJS JavaScript runtime");
        const int sizeMb = (needYtDlp ? 44 : 0) + (needQjs ? 3 : 0);
        const QString message =
            QString("YouTube search, playback and downloads need %1.\n\n"
                    "HippoPlayer will download %2 now (about %3 MB) into its application data "
                    "folder, verify checksums, and keep yt-dlp updated automatically. yt-dlp is "
                    "not bundled with the HippoPlayer package.\n\nContinue?")
                .arg(what,
                     needYtDlp && needQjs ? QString("them") : QString("it"))
                .arg(QString::number(sizeMb));
        if (!confirmDownload(message)) {
            setStatus(QString());
            done(false, "Download cancelled: yt-dlp was not installed");
            return;
        }
    }
    setStatus("Checking yt-dlp...");
    auto afterBinaries = [this, gen, done]() {
        if (gen != generation || cancelled)
            return;
        if (!cfg.autoUpdate || !QFileInfo::exists(managedBinary())) {
            setStatus("yt-dlp ready");
            done(true, {});
            return;
        }
        QSettings s;
        const QDateTime last = s.value("ytdlpLastUpdateCheck").toDateTime();
        if (last.isValid() && last.daysTo(QDateTime::currentDateTime()) < 7) {
            setStatus("yt-dlp ready");
            done(true, {});
            return;
        }
        setStatus("Updating yt-dlp...");
        runProcess(managedBinary(), {"-U"}, 45000,
                   [this, gen, done](int code, const QString &, const QString &err) {
                       if (gen != generation || cancelled)
                           return;
                       hardenManagedPath(managedBinary());
                       stripMacQuarantine(managedBinary());
                       QSettings settings;
                       settings.setValue("ytdlpLastUpdateCheck", QDateTime::currentDateTime());
                       if (code != 0)
                           setStatus("yt-dlp update skipped: " + cleanError(err, code));
                       else
                           setStatus("yt-dlp ready");
                       done(true, {});
                   });
    };
    auto ensureQjs = [this, gen, afterBinaries]() {
        if (gen != generation || cancelled)
            return;
        if (QFileInfo::exists(managedRuntime()) || systemJsRuntimeAvailable()) {
            afterBinaries();
            return;
        }
        setStatus("Installing JS runtime...");
        installAsset(qjsAsset(), [this, gen, afterBinaries](bool, const QString &) {
            // Non-fatal: an existing system Deno/Node runtime may still work.
            afterBinaries();
        });
    };
    if (QFileInfo::exists(managedBinary())) {
        ensureQjs();
        return;
    }
    setStatus("Installing yt-dlp...");
    installAsset(ytDlpAsset(), [this, gen, ensureQjs, done](bool ok, const QString &err) {
        if (gen != generation || cancelled)
            return;
        if (!ok) {
            if (!pathBinary().isEmpty()) {
                ensureQjs();
                return;
            }
            setStatus(QString());
            done(false, err);
            return;
        }
        ensureQjs();
    });
}

void YtDlp::update(std::function<void(bool, const QString &)> done) {
    beginOperation();
    const quint64 gen = generation;
    setStatus("Updating yt-dlp...");
    auto directInstall = [this, gen, done]() {
        installAsset(ytDlpAsset(), [this, gen, done](bool ok, const QString &err) {
            if (gen != generation || cancelled)
                return;
            if (ok)
                QSettings().setValue("ytdlpLastUpdateCheck", QDateTime::currentDateTime());
            setStatus(ok ? "yt-dlp ready" : "yt-dlp update failed");
            done(ok, ok ? QString() : err);
        });
    };
    auto runUpdate = [this, gen, directInstall, done]() {
        if (!QFileInfo::exists(managedBinary())) {
            directInstall();
            return;
        }
        runProcess(managedBinary(), {"-U"}, 60000,
                   [this, gen, directInstall, done](int code, const QString &, const QString &err) {
                       if (gen != generation || cancelled)
                           return;
                       if (code != 0) {
                           directInstall();
                           return;
                       }
                       hardenManagedPath(managedBinary());
                       stripMacQuarantine(managedBinary());
                       QSettings().setValue("ytdlpLastUpdateCheck", QDateTime::currentDateTime());
                       setStatus("yt-dlp ready");
                       done(true, {});
                   });
    };
    if (!QFileInfo::exists(managedRuntime()) && !systemJsRuntimeAvailable()) {
        installAsset(qjsAsset(), [this, gen, runUpdate](bool, const QString &) {
            if (gen != generation || cancelled)
                return;
            runUpdate();
        });
        return;
    }
    runUpdate();
}

bool YtDlp::removeManaged(QString *error) {
    cancel();
    const QString dir = managedDir();
    if (QDir(dir).exists() && !QDir(dir).removeRecursively()) {
        if (error)
            *error = dir;
        return false;
    }
    QSettings().remove("ytdlpLastUpdateCheck");
    return true;
}

void YtDlp::runYoutube(const QStringList &args, const QString &url, int timeoutMs,
                       std::function<void(int, const QString &, const QString &)> done,
                       std::function<void(const QString &)> onStdoutLine, int retryStage,
                       bool updated) {
    const quint64 gen = generation;
    auto finished = [this, gen, args, url, timeoutMs, done, onStdoutLine, retryStage, updated](
                        int code, const QString &out, const QString &err) {
        if (gen != generation || cancelled)
            return;
        const QString combined = out + '\n' + err;
        if (code != 0 && looksStale(combined) && !updated) {
            setStatus("Updating yt-dlp...");
            runProcess(binaryPath(), {"-U"}, 60000,
                       [this, gen, args, url, timeoutMs, done, onStdoutLine, retryStage](
                           int, const QString &, const QString &) {
                           if (gen != generation || cancelled)
                               return;
                           hardenManagedPath(managedBinary());
                           stripMacQuarantine(managedBinary());
                           QSettings().setValue("ytdlpLastUpdateCheck",
                                                QDateTime::currentDateTime());
                           runYoutube(args, url, timeoutMs, done, onStdoutLine, retryStage,
                                      true);
                       });
            return;
        }
        const bool drm = looksLikeDrmIssue(combined);
        const bool retryable = code != 0 && (drm || looksLikeBotIssue(combined)) &&
                               retryStage < (drm ? 2 : 3);
        if (retryable) {
            // YouTube intermittently applies bot checks, transient HTTP 403s,
            // or a tv-client DRM experiment. Wait, then retry with clients
            // that expose progressive non-DRM audio before falling back to a
            // fresh default extraction.
            if (drm)
                setStatus("Retrying YouTube without DRM client...");
            else
                setStatus("Retrying with alternate YouTube client...");
            QStringList retry = stripYoutubeClientArgs(args);
            QString clients;
            if (retryStage == 0)
                clients = drm ? "android_vr,mweb,web_safari" : "mweb,web_safari,android_vr";
            else if (retryStage == 1)
                clients = "web_embedded,mweb,android_vr";
            if (!clients.isEmpty())
                retry << "--extractor-args" << ("youtube:player_client=" + clients);
            const int delayMs = retryStage == 0 ? 2000 : retryStage == 1 ? 4000 : 6000;
            QTimer::singleShot(delayMs, this,
                               [this, gen, retry, url, timeoutMs, done, onStdoutLine, retryStage,
                                updated]() {
                                   if (gen != generation || cancelled)
                                       return;
                                   runYoutube(retry, url, timeoutMs, done, onStdoutLine,
                                              retryStage + 1, updated);
                               });
            return;
        }
        done(code, out, err);
    };
    ensureReadyInternal([this, gen, args, url, timeoutMs, finished, onStdoutLine](bool ok,
                                                                                  const QString &err) {
        if (gen != generation || cancelled)
            return;
        if (!ok) {
            finished(-1, {}, err);
            return;
        }
        QStringList full = commonArgs() + args;
        if (!url.isEmpty())
            full << "--" << url;
        runProcess(binaryPath(), full, timeoutMs, finished, onStdoutLine);
    });
}

static YouTubeResult resultFromJson(const QJsonObject &obj) {
    YouTubeResult r;
    r.id = obj.value("id").toString();
    r.url = obj.value("webpage_url").toString();
    if (r.url.isEmpty())
        r.url = obj.value("url").toString();
    if (r.url.isEmpty() && !r.id.isEmpty())
        r.url = "https://www.youtube.com/watch?v=" + r.id;
    r.title = obj.value("title").toString();
    r.channel = obj.value("channel").toString();
    r.uploader = obj.value("uploader").toString();
    if (r.channel.isEmpty())
        r.channel = r.uploader;
    r.artist = obj.value("artist").toString();
    if (r.artist.isEmpty())
        r.artist = obj.value("creator").toString();
    r.album = obj.value("album").toString();
    r.uploadDate = obj.value("upload_date").toString();
    r.duration = obj.value("duration").toInt();
    r.playlist = obj.value("_type").toString() == "playlist" || r.url.contains("/playlist?") ||
                 r.url.contains("/browse/");
    r.count = obj.value("playlist_count").toInt();
    return r;
}

static QList<YouTubeResult> parseResults(const QString &out) {
    QList<YouTubeResult> results;
    for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
        const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed().toUtf8());
        if (!doc.isObject())
            continue;
        const YouTubeResult r = resultFromJson(doc.object());
        if (!r.url.isEmpty())
            results << r;
    }
    return results;
}

void YtDlp::search(const QString &query, SearchCategory category, int limit,
                   std::function<void(const QList<YouTubeResult> &, const QString &)> done) {
    beginOperation();
    const quint64 gen = generation;
    setStatus("Searching YouTube...");
    const int count = qBound(1, limit, 50);
    // Filters are YouTube's own search sp protobuf values; yt-dlp's
    // YoutubeSearchURLIE / YoutubeMusicSearchURLIE pass them through.
    QString url;
    int maxResults = count;
    switch (category) {
    case SearchCategory::Songs:
        url = QString("ytsearch%1:%2").arg(count).arg(query);
        break;
    case SearchCategory::Albums:
        // YouTube Music returns album search entries as bare browse IDs, so
        // resolve metadata for the first few albums below.
        maxResults = qMin(count, 8);
        url = "https://music.youtube.com/search?q=" +
              QString::fromUtf8(QUrl::toPercentEncoding(query)) +
              "&sp=EgWKAQIYAWoKEAoQAxAEEAkQBQ%3D%3D";
        break;
    case SearchCategory::Playlists:
        url = "https://www.youtube.com/results?search_query=" +
              QString::fromUtf8(QUrl::toPercentEncoding(query)) + "&sp=EgIQAw%3D%3D";
        break;
    }
    QStringList args{"--flat-playlist", "--dump-json"};
    if (category != SearchCategory::Songs)
        args << "--playlist-end" << QString::number(maxResults);
    runYoutube(args, url, 90000,
               [this, gen, category, done](int code, const QString &out, const QString &err) {
                   if (gen != generation || cancelled)
                       return;
                   setStatus("yt-dlp ready");
                   if (code != 0) {
                       done({}, cleanError(err, code));
                       return;
                   }
                   auto results = parseResults(out);
                   if (category == SearchCategory::Songs) {
                       results.erase(std::remove_if(results.begin(), results.end(),
                                                    [](const YouTubeResult &r) {
                                                        return YtDlp::videoId(r.url).isEmpty();
                                                    }),
                                     results.end());
                   }
                   if (results.isEmpty()) {
                       done(results, "No results");
                       return;
                   }
                   if (category != SearchCategory::Albums) {
                       done(results, {});
                       return;
                   }
                   auto pending = std::make_shared<QList<YouTubeResult>>(results);
                   auto index = std::make_shared<int>(0);
                   auto step = std::make_shared<std::function<void()>>();
                   *step = [this, gen, pending, index, step, done]() {
                       if (gen != generation || cancelled)
                           return;
                       if (*index >= pending->size()) {
                           setStatus("yt-dlp ready");
                           done(*pending, {});
                           return;
                       }
                       const int i = (*index)++;
                       if (!pending->at(i).title.isEmpty()) {
                           (*step)();
                           return;
                       }
                       setStatus(QString("Loading YouTube albums %1/%2...")
                                     .arg(*index)
                                     .arg(pending->size()));
                       playlistInternal(pending->at(i).url, 100,
                                [this, gen, pending, i, step](
                                    const QList<YouTubeResult> &items, const QString &title,
                                    const QString &error) {
                                    if (gen != generation)
                                        return;
                                    if (error.isEmpty()) {
                                        if (!title.isEmpty()) {
                                            QString clean = title;
                                            if (clean.startsWith("Album - ", Qt::CaseInsensitive))
                                                clean = clean.mid(8);
                                            (*pending)[i].title = clean;
                                        }
                                        if (!items.isEmpty()) {
                                            if (!items.first().channel.isEmpty())
                                                (*pending)[i].channel = items.first().channel;
                                            QStringList tracks;
                                            int totalDuration = 0;
                                            for (const auto &item : items) {
                                                if (!item.title.isEmpty())
                                                    tracks << item.title;
                                                if (item.duration > 0)
                                                    totalDuration += item.duration;
                                            }
                                            (*pending)[i].tracks = tracks;
                                            (*pending)[i].totalDuration = totalDuration;
                                            const int count = items.first().count > 0
                                                                  ? items.first().count
                                                                  : int(items.size());
                                            (*pending)[i].count = count;
                                        }
                                    }
                                    (*step)();
                                });
                   };
                   (*step)();
               });
}

void YtDlp::playlist(const QString &url, int limit,
                     std::function<void(const QList<YouTubeResult> &, const QString &,
                                        const QString &)> done) {
    beginOperation();
    playlistInternal(url, limit, std::move(done));
}

void YtDlp::playlistInternal(const QString &url, int limit,
                             std::function<void(const QList<YouTubeResult> &, const QString &,
                                                const QString &)> done) {
    const quint64 gen = generation;
    setStatus("Loading YouTube playlist...");
    runYoutube({"--flat-playlist", "--dump-json", "--playlist-end",
                QString::number(qBound(1, limit, 100))},
               url, 90000,
               [this, gen, url, done](int code, const QString &out, const QString &err) {
                   if (gen != generation || cancelled)
                       return;
                   setStatus("yt-dlp ready");
                   if (code != 0) {
                       done({}, {}, cleanError(err, code));
                       return;
                   }
                   auto items = parseResults(out);
                   items.erase(std::remove_if(items.begin(), items.end(),
                                              [](const YouTubeResult &r) {
                                                  return YtDlp::videoId(r.url).isEmpty();
                                              }),
                               items.end());
                   QString title;
                   for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
                       const auto obj = QJsonDocument::fromJson(line.trimmed().toUtf8()).object();
                       if (!obj.value("playlist_title").toString().isEmpty()) {
                           title = obj.value("playlist_title").toString();
                           break;
                       }
                   }
                   done(items, title, items.isEmpty() ? QString("Playlist is empty") : QString());
               });
}

void YtDlp::info(const QString &url,
                 std::function<void(const YouTubeResult &, const QString &)> done) {
    beginOperation();
    const quint64 gen = generation;
    runYoutube({"--dump-single-json", "--skip-download", "--no-playlist"}, url, 60000,
               [this, gen, url, done](int code, const QString &out, const QString &err) {
                   if (gen != generation || cancelled)
                       return;
                   if (code != 0) {
                       done({}, cleanError(err, code));
                       return;
                   }
                   const QJsonDocument doc = QJsonDocument::fromJson(out.toUtf8());
                   if (!doc.isObject()) {
                       done({}, "Could not read YouTube metadata");
                       return;
                   }
                   YouTubeResult r = resultFromJson(doc.object());
                   if (r.url.isEmpty())
                       r.url = url;
                   done(r, {});
               });
}

void YtDlp::preparePlayback(const QString &url, const QString &cacheDir,
                            std::function<void(const QString &, const QString &)> done) {
    beginOperation();
    const quint64 gen = generation;
    const QString id = videoId(url);
    if (id.isEmpty()) {
        done({}, "Unsupported YouTube URL");
        return;
    }
    if (!QDir().mkpath(cacheDir)) {
        done({}, "Cannot create YouTube cache directory");
        return;
    }
    const QDir dir(cacheDir);
    if (const QString cached = cachedAudioPath(url, cacheDir); !cached.isEmpty()) {
        done(cached, {});
        return;
    }
    const QString mark = dir.filePath(id + ".path");
    const QString meta = dir.filePath(id + ".meta.json");
    QFile::remove(mark);
    QFile::remove(meta);
    const QStringList args{"--no-playlist",
                           "--newline",
                           "--progress-template",
                           "HP_PROGRESS:%(progress._percent_str)s",
                           "--print-to-file",
                           "after_move:filepath",
                           mark,
                           "--print-to-file",
                           "after_move:%(.{id,title,channel,artist,album,uploader,duration,"
                           "upload_date,webpage_url})#j",
                           meta,
                           "-f",
                           "bestaudio[ext=m4a]/bestaudio/best",
                           "-o",
                           dir.filePath("%(id)s.%(ext)s")};
    setStatus("Fetching YouTube audio...");
    runYoutube(args, url, 240000,
               [this, gen, done, mark](int code, const QString &, const QString &err) {
                   if (gen != generation || cancelled)
                       return;
                   QString path;
                   QFile f(mark);
                   if (f.open(QIODevice::ReadOnly))
                       path = QString::fromUtf8(f.readAll()).trimmed();
                   QFile::remove(mark);
                   setStatus("yt-dlp ready");
                   if (code != 0) {
                       done({}, cleanError(err, code));
                       return;
                   }
                   if (!QFileInfo::exists(path)) {
                       done({}, "yt-dlp did not produce an audio file");
                       return;
                   }
                   done(path, {});
               },
               [this, gen](const QString &line) {
                   if (gen == generation && !cancelled && line.startsWith("HP_PROGRESS:"))
                       setStatus("Fetching YouTube audio " + line.mid(12).trimmed());
               });
}

void YtDlp::download(const QString &url, const QString &destDir,
                     std::function<void(bool, const QString &)> done,
                     std::function<void(const QString &)> progress) {
    beginOperation();
    const quint64 gen = generation;
    const QDir dir(destDir);
    if (!dir.mkpath(destDir)) {
        done(false, "Cannot create destination directory");
        return;
    }
    const QString mark = dir.filePath(QString(".hippo-ytdlp-%1.path")
                                          .arg(QString::number(quintptr(this), 16)));
    QFile::remove(mark);
    const bool ffmpeg = !QStandardPaths::findExecutable("ffmpeg").isEmpty();
    QStringList args{"--no-playlist",
                     "--newline",
                     "--progress-template",
                     "HP_PROGRESS:%(progress._percent_str)s",
                     "--print-to-file",
                     "after_move:filepath",
                     mark};
    args << "-f" << "bestaudio[ext=m4a]/bestaudio/best";
    if (ffmpeg)
        args << "--embed-metadata";
    args << "-P" << dir.absolutePath() << "-o"
         << "%(album|YouTube-downloads)s/"
            "%(artist,creator,channel,uploader|Unknown Artist)s - "
            "%(title|Unknown Track)s.%(ext)s";
    setStatus("Downloading YouTube audio...");
    runYoutube(args, url, 600000,
               [this, gen, done, mark, dir](int code, const QString &, const QString &err) {
                   if (gen != generation || cancelled)
                       return;
                   QString path;
                   QFile f(mark);
                   if (f.open(QIODevice::ReadOnly))
                       path = QString::fromUtf8(f.readAll()).trimmed();
                   QFile::remove(mark);
                   setStatus("yt-dlp ready");
                   if (code != 0) {
                       done(false, cleanError(err, code));
                       return;
                   }
                   if (!QFileInfo::exists(path)) {
                       done(false, "yt-dlp did not produce an audio file");
                       return;
                   }
                   done(true, dir.relativeFilePath(path));
               },
               [this, gen, progress](const QString &line) {
                   if (gen != generation || cancelled)
                       return;
                   if (line.startsWith("HP_PROGRESS:")) {
                       const QString status =
                           "Downloading YouTube audio " + line.mid(12).trimmed();
                       setStatus(status);
                       if (progress)
                           progress(status);
                   }
               });
}
