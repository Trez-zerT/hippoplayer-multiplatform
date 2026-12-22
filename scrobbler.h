#pragma once

#include "metadata.h"
#include <QNetworkAccessManager>
#include <QSettings>
#include <QUrl>

class Scrobbler : public QObject {
    QNetworkAccessManager network;
    QUrl server{"https://api.listenbrainz.org"};
    QString token;
    bool enabled = false;
    bool remember = false;
    QString connection, submission, userName;
    quint64 accepted = 0;
    quint64 configSerial = 0, requestSerial = 0, testSerial = 0;
    quint64 playback = 0;
    qint64 started = 0, listened = 0;
    bool announced = false, submitted = false;
    void resetConnection();
    void send(const QByteArray &body = {});

  public:
    void load(QSettings &settings);
    void save(QSettings &settings) const;
    QString serverUrl() const { return server.toString(); }
    bool hasToken() const { return !token.isEmpty(); }
    bool isEnabled() const { return enabled; }
    bool remembersToken() const { return remember; }
    QString connectionStatus() const { return connection; }
    QString submissionStatus() const { return submission; }
    bool setServer(const QString &url);
    bool setToken(const QString &value);
    void setRemember(bool value) { remember = value; }
    void setEnabled(bool value);
    void testConnection();
    void progress(quint64 serial, qint64 deltaMs, qint64 durationMs, const TrackMeta &meta);
};
