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
#include "audio.h"
#include <QApplication>
#include <QWidget>
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QFileInfo>

class MediaRoot : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktop)
    Q_PROPERTY(bool CanRaise READ yes)
    Q_PROPERTY(bool CanQuit READ yes)
    Q_PROPERTY(bool HasTrackList READ no)
    Q_PROPERTY(QStringList SupportedUriSchemes READ schemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ types)
    QWidget *window;

  public:
    MediaRoot(QWidget *w) : QDBusAbstractAdaptor(w), window(w) {}
    QString identity() const { return "HippoPlayer"; }
    QString desktop() const { return "hippoplayer"; }
    bool yes() const { return true; }
    bool no() const { return false; }
    QStringList schemes() const { return {"file", "https", "http"}; }
    QStringList types() const {
        return {"audio/mpeg", "audio/ogg", "audio/flac", "audio/x-mod", "audio/mp4", "audio/aac"};
    }
  public slots:
    void Raise() {
        window->showNormal();
        window->raise();
        window->activateWindow();
    }
    void Quit() { window->close(); }
};

class MediaKeys : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ status)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(double Rate READ rate)
    Q_PROPERTY(double MinimumRate READ rate)
    Q_PROPERTY(double MaximumRate READ rate)
    Q_PROPERTY(bool CanGoNext READ yes)
    Q_PROPERTY(bool CanGoPrevious READ yes)
    Q_PROPERTY(bool CanPlay READ yes)
    Q_PROPERTY(bool CanPause READ yes)
    Q_PROPERTY(bool CanSeek READ seekable)
    Q_PROPERTY(bool CanControl READ yes)
    Audio &a;
    QVariantMap last;
    static inline const QString path = "/org/mpris/MediaPlayer2";
    QDBusObjectPath id() const {
        return QDBusObjectPath("/hippo/track/" + QString::number(qHash(a.file)));
    }

  public:
    std::function<void(int)> action;
    std::function<void(QString)> open;
    MediaKeys(QWidget *window, Audio &audio) : QDBusAbstractAdaptor(window), a(audio) {
        new MediaRoot(window);
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerService("org.mpris.MediaPlayer2.hippoplayer"))
            return;
        bus.registerObject(path, window, QDBusConnection::ExportAdaptors);
        auto timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this, bus] {
            QVariantMap values{{"PlaybackStatus", status()},
                               {"Volume", volume()},
                               {"Metadata", metadata()},
                               {"CanSeek", seekable()}};
            if (values == last)
                return;
            last = values;
            auto msg = QDBusMessage::createSignal(path, "org.freedesktop.DBus.Properties",
                                                  "PropertiesChanged");
            msg << QString("org.mpris.MediaPlayer2.Player") << values << QStringList{};
            bus.send(msg);
        });
        timer->start(250);
    }
    QString status() const {
        return a.file.isEmpty() ? "Stopped" : a.paused ? "Paused" : "Playing";
    }
    QVariantMap metadata() const {
        if (a.file.isEmpty())
            return {};
        return {{"mpris:trackid", QVariant::fromValue(id())},
                {"mpris:length", a.duration * 1000},
                {"xesam:title", !a.title.isEmpty()
                                    ? a.title
                                    : (!a.displayName.isEmpty() ? a.displayName
                                                               : QFileInfo(a.file).fileName())}};
    }
    bool yes() const { return true; }
    bool seekable() const { return a.duration > 0; }
    double rate() const { return 1.; }
    double volume() const { return a.volume / 100.; }
    void setVolume(double v) { a.setVolume(qRound(qBound(0., v, 1.) * 100)); }
    qlonglong position() const { return a.position * 1000; }
  public slots:
    void Play() {
        if (a.file.isEmpty())
            action(3);
        else if (a.paused)
            a.pause();
    }
    void Pause() {
        if (!a.paused)
            a.pause();
    }
    void PlayPause() {
        if (a.file.isEmpty())
            Play();
        else
            a.pause();
    }
    void Next() { action(6); }
    void Previous() { action(0); }
    void Stop() { action(8); }
    void Seek(qlonglong offset) {
        a.seek(a.position + offset / 1000);
        emit Seeked(position());
    }
    void SetPosition(QDBusObjectPath track, qlonglong us) {
        if (track == id()) {
            a.seek(us / 1000);
            emit Seeked(position());
        }
    }
    void OpenUri(QString uri) {
        QUrl url(uri);
        if (url.isLocalFile())
            open(url.toLocalFile());
        else if (url.scheme() == "https" || url.scheme() == "http")
            open(uri);
    }
  signals:
    void Seeked(qlonglong position);
};
