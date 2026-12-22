#include "scrobbler.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>

void Scrobbler::load(QSettings &settings) {
    if (!setServer(settings.value("scrobble/server", serverUrl()).toString()))
        return;
    remember = settings.value("scrobble/remember", false).toBool();
    if (remember)
        setToken(settings.value("scrobble/token").toString());
    setEnabled(settings.value("scrobble/enabled", false).toBool());
}

void Scrobbler::save(QSettings &settings) const {
    settings.setValue("scrobble/server", serverUrl());
    settings.setValue("scrobble/enabled", enabled);
    settings.setValue("scrobble/remember", remember);
    if (remember && hasToken())
        settings.setValue("scrobble/token", token);
    else
        settings.remove("scrobble/token");
}

void Scrobbler::resetConnection() {
    ++configSerial;
    userName.clear();
    connection = hasToken() ? "Token set" : "Token required";
    submission.clear();
    listened = started = 0;
    announced = false;
    if (enabled && hasToken())
        testConnection();
}

bool Scrobbler::setServer(const QString &url) {
    QUrl next(url.trimmed(), QUrl::StrictMode);
    if (!next.isValid() || next.host().isEmpty() || !next.userInfo().isEmpty() ||
        next.hasQuery() || next.hasFragment() ||
        (next.scheme() != "https" && next.scheme() != "http"))
        return false;
    next = next.adjusted(QUrl::StripTrailingSlash);
    if (next != server) {
        server = next;
        // A token belongs to exactly one server, including its path prefix.
        token.clear();
        resetConnection();
    }
    return true;
}

bool Scrobbler::setToken(const QString &value) {
    const QString next = value.trimmed();
    for (QChar c : next)
        if (c.unicode() < 33 || c.unicode() > 126)
            return false;
    if (next != token) {
        token = next;
        resetConnection();
    }
    return true;
}

void Scrobbler::setEnabled(bool value) {
    enabled = value;
    if (!enabled) {
        submission.clear();
        ++requestSerial;
    }
    if (!hasToken())
        connection = "Token required";
    else if (enabled)
        testConnection();
}

void Scrobbler::testConnection() {
    if (!hasToken()) {
        connection = "Token required";
        return;
    }
    connection = "Checking token...";
    send();
}

void Scrobbler::send(const QByteArray &body) {
    const bool test = body.isEmpty();
    const auto id = test ? ++testSerial : ++requestSerial;
    QUrl url = server;
    url.setPath(server.path() + (test ? "/1/validate-token" : "/1/submit-listens"));
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    request.setRawHeader("Authorization", "Token " + token.toLatin1());
    request.setRawHeader("User-Agent", "HippoPlayer/" + QCoreApplication::applicationVersion().toLatin1());
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    auto *reply = test ? network.get(request) : network.post(request, body);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, test, id, config = configSerial, acceptedBefore = accepted] {
        reply->deleteLater();
        if (config != configSerial || id != (test ? testSerial : requestSerial))
            return;
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto json = QJsonDocument::fromJson(reply->readAll()).object();
        QString error;
        if (code == 401 || code == 403)
            error = "Token rejected";
        else if (test && (code == 404 || code == 405))
            error = "Token check unsupported";
        else if (reply->error() != QNetworkReply::NoError || code < 200 || code >= 300)
            error = code ? QString("Server error: HTTP %1").arg(code) : "Connection failed";
        else if (test && !json.value("valid").isBool())
            error = "Invalid server response";
        else if (test && !json.value("valid").toBool())
            error = "Token rejected";
        else if (!test && json.value("status").toString() != "ok")
            error = "Submission not confirmed";
        if (!error.isEmpty()) {
            // A successful submission is stronger evidence than a slow or
            // unsupported token check on a compatible server.
            if (test && accepted != acceptedBefore)
                return;
            (test ? connection : submission) = error;
            if (code == 401 || code == 403)
                connection = error;
        } else if (test) {
            userName = json.value("user_name").toString().simplified();
            connection = userName.isEmpty() ? "Connected" : "Connected: " + userName;
        } else {
            ++accepted;
            connection = userName.isEmpty() ? "Connected" : "Connected: " + userName;
            submission = submitted ? "Listen submitted" : "Now playing sent";
        }
    });
}

void Scrobbler::progress(quint64 serial, qint64 deltaMs, qint64 durationMs, const TrackMeta &meta) {
    if (!enabled || !hasToken() || deltaMs <= 0)
        return;
    if (serial != playback) {
        playback = serial;
        listened = started = 0;
        announced = submitted = false;
        ++requestSerial;
        submission.clear();
    }
    if (submitted)
        return;
    if (!started)
        started = (QDateTime::currentMSecsSinceEpoch() - deltaMs) / 1000;
    listened += deltaMs;
    if (durationMs <= 30000 || meta.title.trimmed().isEmpty() || meta.artist.trimmed().isEmpty()) {
        submission = durationMs <= 0 ? "Waiting for duration" :
                     durationMs <= 30000 ? "Track too short" : "Need artist and title";
        return;
    }
    const bool due = listened >= qMin<qint64>((durationMs + 1) / 2, 240000);
    if (announced && !due)
        return;
    QJsonObject info{{"media_player", "HippoPlayer"}, {"submission_client", "HippoPlayer"},
                     {"submission_client_version", QCoreApplication::applicationVersion()},
                     {"duration_ms", durationMs}};
    QJsonObject track{{"artist_name", meta.artist.trimmed()}, {"track_name", meta.title.trimmed()},
                      {"additional_info", info}};
    if (!meta.album.trimmed().isEmpty())
        track.insert("release_name", meta.album.trimmed());
    QJsonObject listen{{"track_metadata", track}};
    if (due)
        listen.insert("listened_at", started);
    QJsonObject payload{{"listen_type", due ? "single" : "playing_now"},
                        {"payload", QJsonArray{listen}}};
    announced = true;
    submitted = due;
    submission = due ? "Submitting listen..." : "Sending now playing...";
    send(QJsonDocument(payload).toJson(QJsonDocument::Compact));
}
