/*
 * HippoPlayer
 * Copyright (C) 2026 HippoPlayer contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */
#include "metadata.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <memory>
#include <libopenmpt/libopenmpt.hpp>
#include <gme/gme.h>

static QString cleanText(QString value) {
    value.replace(QChar('\0'), QChar(' '));
    value = value.simplified();
    if (value.size() > 512)
        value = value.left(512);
    return value;
}

static void assignIfEmpty(QString &target, const QString &value) {
    const QString cleaned = cleanText(value);
    if (target.isEmpty() && !cleaned.isEmpty())
        target = cleaned;
}

static int parsePositiveNumber(const QString &value) {
    const QString cleaned = value.trimmed();
    qsizetype i = 0;
    while (i < cleaned.size() && cleaned.at(i).isSpace())
        ++i;
    qsizetype j = i;
    while (j < cleaned.size() && cleaned.at(j).isDigit())
        ++j;
    if (j == i)
        return 0;
    bool ok = false;
    const int number = cleaned.mid(i, j - i).toInt(&ok);
    return ok && number > 0 ? number : 0;
}

static int parseYear(const QString &value) {
    const QString cleaned = value.trimmed();
    for (qsizetype i = 0; i + 3 < cleaned.size(); ++i) {
        if (!cleaned.at(i).isDigit())
            continue;
        bool ok = false;
        const int number = cleaned.mid(i, 4).toInt(&ok);
        if (ok && number >= 1000 && number <= 2999)
            return number;
    }
    return 0;
}

static void assignIfZero(int &target, int value) {
    if (target == 0 && value > 0)
        target = value;
}

static QString decodeId3Text(const QByteArray &frame, int version) {
    if (frame.isEmpty())
        return {};
    const auto encoding = static_cast<unsigned char>(frame.at(0));
    const QByteArray payload = frame.mid(1);
    if (encoding == 0)
        return cleanText(QString::fromLatin1(payload));
    if (encoding == 3)
        return cleanText(QString::fromUtf8(payload));
    if (encoding == 1) {
        const auto *raw = reinterpret_cast<const uchar *>(payload.constData());
        const qsizetype n = payload.size();
        if (n >= 2) {
            const bool little = raw[0] == 0xff && raw[1] == 0xfe;
            const bool big = raw[0] == 0xfe && raw[1] == 0xff;
            if (!little && !big && version < 4)
                return cleanText(QString::fromLatin1(payload));
            QString value;
            value.reserve((n - 2) / 2);
            for (qsizetype i = 2; i + 1 < n; i += 2) {
                const ushort ch = little ? ushort(raw[i] | (raw[i + 1] << 8))
                                         : ushort((raw[i] << 8) | raw[i + 1]);
                value.append(QChar(ch));
            }
            return cleanText(value);
        }
        return {};
    }
    if (encoding == 2) {
        const auto *raw = reinterpret_cast<const uchar *>(payload.constData());
        const qsizetype n = payload.size();
        QString value;
        value.reserve(n / 2);
        for (qsizetype i = 0; i + 1 < n; i += 2)
            value.append(QChar(ushort((raw[i] << 8) | raw[i + 1])));
        return cleanText(value);
    }
    return {};
}

static void readId3v2(QFile &file, TrackMeta &meta) {
    if (!file.seek(0))
        return;
    QByteArray header = file.read(10);
    if (header.size() < 10 || !header.startsWith("ID3"))
        return;
    const int version = static_cast<unsigned char>(header.at(3));
    const auto synchsafe = [](const char *p) {
        return (quint32(static_cast<unsigned char>(p[0])) << 21) |
               (quint32(static_cast<unsigned char>(p[1])) << 14) |
               (quint32(static_cast<unsigned char>(p[2])) << 7) |
               quint32(static_cast<unsigned char>(p[3]));
    };
    const quint32 size = synchsafe(header.constData() + 6);
    const quint32 tagSize = std::min<quint32>(size, 4 * 1024 * 1024);
    QByteArray tag = file.read(tagSize);
    qsizetype pos = 0;
    if (version == 3 || version == 4) {
        if (header.at(5) & 0x40) {
            if (tag.size() < 4)
                return;
            const quint32 ext = version == 4 ? synchsafe(tag.constData())
                                             : qFromBigEndian<quint32>(tag.constData());
            pos = qMin<qsizetype>(tag.size(), qsizetype(ext));
        }
        while (pos + 10 <= tag.size()) {
            if (tag.at(pos) == 0)
                break;
            const QByteArray id = tag.mid(pos, 4);
            const quint32 rawSize = version == 4
                                        ? synchsafe(tag.constData() + pos + 4)
                                        : qFromBigEndian<quint32>(tag.constData() + pos + 4);
            const qsizetype frameSize = qMin<qsizetype>(rawSize, tag.size() - pos - 10);
            const QByteArray payload = tag.mid(pos + 10, frameSize);
            if (id == "TIT2")
                assignIfEmpty(meta.title, decodeId3Text(payload, version));
            else if (id == "TPE1")
                assignIfEmpty(meta.artist, decodeId3Text(payload, version));
            else if (id == "TALB")
                assignIfEmpty(meta.album, decodeId3Text(payload, version));
            else if (id == "TRCK")
                assignIfZero(meta.track, parsePositiveNumber(decodeId3Text(payload, version)));
            else if (id == "TPOS")
                assignIfZero(meta.disc, parsePositiveNumber(decodeId3Text(payload, version)));
            else if (id == "TYER" || id == "TDRC")
                assignIfZero(meta.year, parseYear(decodeId3Text(payload, version)));
            pos += 10 + frameSize;
        }
    } else if (version == 2) {
        while (pos + 6 <= tag.size()) {
            if (tag.at(pos) == 0)
                break;
            const QByteArray id = tag.mid(pos, 3);
            const qsizetype frameSize = (qsizetype(static_cast<unsigned char>(tag.at(pos + 3))) << 16) |
                                        (qsizetype(static_cast<unsigned char>(tag.at(pos + 4))) << 8) |
                                        qsizetype(static_cast<unsigned char>(tag.at(pos + 5)));
            const QByteArray payload = tag.mid(pos + 6, qMin<qsizetype>(frameSize, tag.size() - pos - 6));
            if (id == "TT2")
                assignIfEmpty(meta.title, decodeId3Text(payload, version));
            else if (id == "TP1")
                assignIfEmpty(meta.artist, decodeId3Text(payload, version));
            else if (id == "TAL")
                assignIfEmpty(meta.album, decodeId3Text(payload, version));
            else if (id == "TRK")
                assignIfZero(meta.track, parsePositiveNumber(decodeId3Text(payload, version)));
            else if (id == "TPA")
                assignIfZero(meta.disc, parsePositiveNumber(decodeId3Text(payload, version)));
            else if (id == "TYE")
                assignIfZero(meta.year, parseYear(decodeId3Text(payload, version)));
            pos += 6 + frameSize;
        }
    }
}

static void readId3v1(QFile &file, TrackMeta &meta) {
    if (!file.seek(std::max<qint64>(0, file.size() - 128)))
        return;
    const QByteArray tag = file.read(128);
    if (tag.size() < 128 || !tag.startsWith("TAG"))
        return;
    const auto field = [&](int offset, int length) {
        QByteArray value = tag.mid(offset, length);
        const int nul = value.indexOf('\0');
        if (nul >= 0)
            value.truncate(nul);
        return cleanText(QString::fromLatin1(value).trimmed());
    };
    assignIfEmpty(meta.title, field(3, 30));
    assignIfEmpty(meta.artist, field(33, 30));
    assignIfEmpty(meta.album, field(63, 30));
    assignIfZero(meta.year, parseYear(field(93, 4)));
    if (tag.at(125) == '\0' && static_cast<unsigned char>(tag.at(126)) > 0)
        assignIfZero(meta.track, static_cast<unsigned char>(tag.at(126)));
}

static void parseVorbisComments(const QByteArray &data, TrackMeta &meta) {
    qsizetype pos = 0;
    if (data.size() < 8)
        return;
    const quint32 vendorLen = qFromLittleEndian<quint32>(data.constData());
    pos += 4;
    if (vendorLen > quint32(data.size() - pos))
        return;
    pos += vendorLen;
    if (pos + 4 > data.size())
        return;
    const quint32 count = qFromLittleEndian<quint32>(data.constData() + pos);
    pos += 4;
    const quint32 limit = std::min<quint32>(count, 512);
    for (quint32 i = 0; i < limit; ++i) {
        if (pos + 4 > data.size())
            break;
        const quint32 len = qFromLittleEndian<quint32>(data.constData() + pos);
        pos += 4;
        if (len > quint32(data.size() - pos))
            break;
        const QString line = QString::fromUtf8(data.constData() + pos, int(len));
        pos += len;
        const qsizetype eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).toUpper();
        const QString value = cleanText(line.mid(eq + 1));
        if (key == "TITLE")
            assignIfEmpty(meta.title, value);
        else if (key == "ARTIST")
            assignIfEmpty(meta.artist, value);
        else if (key == "ALBUM")
            assignIfEmpty(meta.album, value);
        else if (key == "TRACKNUMBER" || key == "TRACK")
            assignIfZero(meta.track, parsePositiveNumber(value));
        else if (key == "DISCNUMBER" || key == "DISC")
            assignIfZero(meta.disc, parsePositiveNumber(value));
        else if (key == "DATE" || key == "YEAR")
            assignIfZero(meta.year, parseYear(value));
    }
}

static void readFlac(QFile &file, TrackMeta &meta) {
    if (!file.seek(4))
        return;
    for (int block = 0; block < 64; ++block) {
        const QByteArray header = file.read(4);
        if (header.size() < 4)
            return;
        const bool last = static_cast<unsigned char>(header.at(0)) & 0x80;
        const int type = static_cast<unsigned char>(header.at(0)) & 0x7f;
        const quint32 length = (quint32(static_cast<unsigned char>(header.at(1))) << 16) |
                               (quint32(static_cast<unsigned char>(header.at(2))) << 8) |
                               quint32(static_cast<unsigned char>(header.at(3)));
        if (length > 16 * 1024 * 1024)
            return;
        if (type == 4) {
            parseVorbisComments(file.read(length), meta);
            return;
        }
        file.seek(file.pos() + length);
        if (last)
            return;
    }
}

static void readOgg(QFile &file, TrackMeta &meta) {
    if (!file.seek(0))
        return;
    QByteArray packet;
    int packetIndex = 0;
    for (int page = 0; page < 8; ++page) {
        const QByteArray header = file.read(27);
        if (header.size() < 27 || !header.startsWith("OggS"))
            return;
        const int segments = static_cast<unsigned char>(header.at(26));
        const QByteArray lacing = file.read(segments);
        if (lacing.size() < segments)
            return;
        qint64 bodySize = 0;
        for (char c : lacing)
            bodySize += static_cast<unsigned char>(c);
        const QByteArray body = file.read(bodySize);
        if (body.size() < bodySize)
            return;
        qsizetype offset = 0;
        for (char c : lacing) {
            const int len = static_cast<unsigned char>(c);
            if (packet.size() + len <= 2 * 1024 * 1024)
                packet.append(body.constData() + offset, len);
            offset += len;
            if (len < 255) {
                if (packetIndex > 0) {
                    if (packet.startsWith("OpusTags"))
                        parseVorbisComments(packet.mid(8), meta);
                    else if (packet.startsWith("\x03vorbis"))
                        parseVorbisComments(packet.mid(7), meta);
                    if (!meta.isEmpty())
                        return;
                }
                packet.clear();
                ++packetIndex;
                if (packetIndex > 3)
                    return;
            }
        }
    }
}

static void parseIlst(QFile &file, qint64 start, qint64 end, TrackMeta &meta);

static void readDataAtom(QFile &file, qint64 start, qint64 end, QString &target) {
    file.seek(start);
    while (file.pos() + 8 <= end) {
        const qint64 pos = file.pos();
        const QByteArray h = file.read(8);
        if (h.size() < 8)
            return;
        quint64 size = qFromBigEndian<quint32>(h.constData());
        const QByteArray type = h.mid(4, 4);
        if (size == 1) {
            const QByteArray ext = file.read(8);
            if (ext.size() < 8)
                return;
            size = qFromBigEndian<quint64>(ext.constData());
        } else if (size == 0) {
            size = quint64(end - pos);
        }
        if (size < 8)
            return;
        const qint64 body = pos + qint64(size);
        if (type == "data" && file.pos() + 8 <= end) {
            const QByteArray d = file.read(8);
            if (d.size() >= 8) {
                const quint32 kind = qFromBigEndian<quint32>(d.constData());
                QByteArray value = file.read(std::max<qint64>(0, body - file.pos()));
                if (kind == 2)
                    target = cleanText(QString::fromUtf16(
                        reinterpret_cast<const char16_t *>(value.constData()),
                        value.size() / 2));
                else
                    target = cleanText(QString::fromUtf8(value));
                return;
            }
        }
        file.seek(body);
        if (body <= pos)
            return;
    }
}

static int readDataNumber(QFile &file, qint64 start, qint64 end) {
    file.seek(start);
    while (file.pos() + 8 <= end) {
        const qint64 pos = file.pos();
        const QByteArray h = file.read(8);
        if (h.size() < 8)
            return 0;
        quint64 size = qFromBigEndian<quint32>(h.constData());
        const QByteArray type = h.mid(4, 4);
        if (size == 1) {
            const QByteArray ext = file.read(8);
            if (ext.size() < 8)
                return 0;
            size = qFromBigEndian<quint64>(ext.constData());
        } else if (size == 0) {
            size = quint64(end - pos);
        }
        if (size < 8)
            return 0;
        const qint64 body = pos + qint64(size);
        if (type == "data" && file.pos() + 8 <= end) {
            const QByteArray header = file.read(8);
            if (header.size() >= 8) {
                // The iTunes pair layout is: 2 reserved bytes, number, total.
                const QByteArray value =
                    file.read(std::max<qint64>(0, body - file.pos()));
                if (value.size() >= 4)
                    return int(qFromBigEndian<quint16>(value.constData() + 2));
            }
            return 0;
        }
        file.seek(body);
        if (body <= pos)
            return 0;
    }
    return 0;
}

static void parseIlst(QFile &file, qint64 start, qint64 end, TrackMeta &meta) {
    file.seek(start);
    while (file.pos() + 8 <= end) {
        const qint64 pos = file.pos();
        const QByteArray h = file.read(8);
        if (h.size() < 8)
            return;
        quint64 size = qFromBigEndian<quint32>(h.constData());
        const QByteArray type = h.mid(4, 4);
        if (size == 1) {
            const QByteArray ext = file.read(8);
            if (ext.size() < 8)
                return;
            size = qFromBigEndian<quint64>(ext.constData());
        } else if (size == 0) {
            size = quint64(end - pos);
        }
        if (size < 8)
            return;
        const qint64 bodyStart = file.pos();
        const qint64 bodyEnd = std::min(end, pos + qint64(size));
        if (type == QByteArray("\xA9" "nam"))
            readDataAtom(file, bodyStart, bodyEnd, meta.title);
        else if (type == QByteArray("\xA9" "ART"))
            readDataAtom(file, bodyStart, bodyEnd, meta.artist);
        else if (type == QByteArray("\xA9" "alb"))
            readDataAtom(file, bodyStart, bodyEnd, meta.album);
        else if (type == QByteArray("\xA9" "day")) {
            QString date;
            readDataAtom(file, bodyStart, bodyEnd, date);
            assignIfZero(meta.year, parseYear(date));
        } else if (type == "trkn")
            assignIfZero(meta.track, readDataNumber(file, bodyStart, bodyEnd));
        else if (type == "disk")
            assignIfZero(meta.disc, readDataNumber(file, bodyStart, bodyEnd));
        file.seek(bodyEnd);
    }
}

static void scanMp4Atoms(QFile &file, qint64 start, qint64 end, TrackMeta &meta, int depth) {
    if (depth > 8)
        return;
    file.seek(start);
    while (file.pos() + 8 <= end) {
        const qint64 pos = file.pos();
        const QByteArray h = file.read(8);
        if (h.size() < 8)
            return;
        quint64 size = qFromBigEndian<quint32>(h.constData());
        const QByteArray type = h.mid(4, 4);
        qint64 header = 8;
        if (size == 1) {
            const QByteArray ext = file.read(8);
            if (ext.size() < 8)
                return;
            size = qFromBigEndian<quint64>(ext.constData());
            header = 16;
        } else if (size == 0) {
            size = quint64(end - pos);
        }
        if (size < quint64(header))
            return;
        const qint64 bodyStart = pos + header;
        const qint64 bodyEnd = std::min(end, pos + qint64(size));
        if (type == "moov" || type == "udta" || type == "trak" || type == "mdia")
            scanMp4Atoms(file, bodyStart, bodyEnd, meta, depth + 1);
        else if (type == "meta") {
            if (bodyStart + 4 <= bodyEnd)
                scanMp4Atoms(file, bodyStart + 4, bodyEnd, meta, depth + 1);
        } else if (type == "ilst")
            parseIlst(file, bodyStart, bodyEnd, meta);
        file.seek(bodyEnd);
    }
}

static void readMp4(QFile &file, TrackMeta &meta) {
    scanMp4Atoms(file, 0, file.size(), meta, 0);
}

static void readRiffWav(QFile &file, TrackMeta &meta) {
    if (!file.seek(12))
        return;
    auto readChunkString = [&](qint64 len) {
        const QByteArray value = file.read(qMin<qint64>(len, 4096));
        return cleanText(QString::fromLatin1(value.constData(), int(value.indexOf('\0') >= 0
                                                                         ? value.indexOf('\0')
                                                                         : value.size()))
                             .trimmed());
    };
    while (file.pos() + 8 <= file.size()) {
        const QByteArray h = file.read(8);
        if (h.size() < 8)
            return;
        const QByteArray id = h.left(4);
        const quint32 len = qFromLittleEndian<quint32>(h.constData() + 4);
        const qint64 next = file.pos() + len + (len & 1);
        if (id == "LIST" && len >= 4) {
            const QByteArray listType = file.read(4);
            if (listType == "INFO") {
                const qint64 listEnd = file.pos() + len - 4;
                while (file.pos() + 8 <= listEnd) {
                    const QByteArray ch = file.read(8);
                    if (ch.size() < 8)
                        break;
                    const QByteArray subId = ch.left(4);
                    const quint32 subLen = qFromLittleEndian<quint32>(ch.constData() + 4);
                    const qint64 subNext = file.pos() + subLen + (subLen & 1);
                    if (subId == "INAM")
                        assignIfEmpty(meta.title, readChunkString(subLen));
                    else if (subId == "IART")
                        assignIfEmpty(meta.artist, readChunkString(subLen));
                    else if (subId == "IPRD")
                        assignIfEmpty(meta.album, readChunkString(subLen));
                    else if (subId == "ITRK")
                        assignIfZero(meta.track, parsePositiveNumber(readChunkString(subLen)));
                    else if (subId == "ICRD")
                        assignIfZero(meta.year, parseYear(readChunkString(subLen)));
                    else if (subId == "IPRT")
                        assignIfZero(meta.track, parsePositiveNumber(readChunkString(subLen)));
                    file.seek(subNext);
                }
            }
        }
        file.seek(next);
    }
}

static void readAiff(QFile &file, TrackMeta &meta) {
    if (!file.seek(12))
        return;
    while (file.pos() + 8 <= file.size()) {
        const QByteArray h = file.read(8);
        if (h.size() < 8)
            return;
        const QByteArray id = h.left(4);
        const quint32 len = qFromBigEndian<quint32>(h.constData() + 4);
        if ((id == "NAME" || id == "AUTH") && len <= 4096) {
            const QByteArray value = file.read(len);
            const QString text = cleanText(QString::fromLatin1(value.constData(), int(value.size())));
            if (id == "NAME")
                assignIfEmpty(meta.title, text);
            else
                assignIfEmpty(meta.artist, text);
        }
        file.seek(file.pos() + len + (len & 1));
    }
}

static QString fixedField(const QByteArray &data, int offset, int length) {
    QByteArray value = data.mid(offset, length);
    const int nul = value.indexOf('\0');
    if (nul >= 0)
        value.truncate(nul);
    return cleanText(QString::fromLatin1(value).trimmed());
}

static void readSidHeader(QFile &file, TrackMeta &meta) {
    const QByteArray head = file.read(0x80);
    if (head.size() < 0x76 || (!head.startsWith("PSID") && !head.startsWith("RSID")))
        return;
    meta.title = fixedField(head, 0x16, 32);
    meta.artist = fixedField(head, 0x36, 32);
    meta.album = fixedField(head, 0x56, 32);
}

static void readGme(const QString &path, const QString &ext, TrackMeta &meta) {
    static const QStringList exts =
        QString("ay gbs gym hes kss nsf nsfe sap spc vgm vgz gb gbc").split(' ');
    if (!exts.contains(ext))
        return;
    Music_Emu *emu = nullptr;
    const QByteArray native = QFile::encodeName(path);
    if (gme_open_file(native.constData(), &emu, 48000) != 0 || !emu)
        return;
    gme_info_t *info = nullptr;
    if (gme_track_info(emu, &info, 0) == 0 && info) {
        meta.title = cleanText(QString::fromUtf8(info->song));
        meta.artist = cleanText(QString::fromUtf8(info->author));
        meta.album = cleanText(QString::fromUtf8(info->game));
        gme_free_info(info);
    }
    gme_delete(emu);
}

static void readOpenMpt(const QString &path, TrackMeta &meta) {
    QFile file(path);
    if (!file.open(QFile::ReadOnly) || file.size() <= 0 || file.size() > 256 * 1024 * 1024)
        return;
    const QByteArray data = file.readAll();
    try {
        openmpt::module mod(data.constData(), size_t(data.size()));
        auto field = [&](const char *key) -> QString {
            try {
                return cleanText(QString::fromStdString(mod.get_metadata(key)));
            } catch (const std::exception &) {
                return {};
            }
        };
        meta.title = field("title");
        meta.artist = field("artist");
        meta.album = field("album");
    } catch (const std::exception &) {
        meta = {};
    }
}

std::optional<TrackMeta> readTrackMetadata(const QString &path) {
    TrackMeta meta;
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QFile::ReadOnly))
        return std::nullopt;
    const QString ext = QFileInfo(path).suffix().toLower();
    const QByteArray magic = file.peek(12);
    file.seek(0);

    if (ext == "sid" || ext == "rsid") {
        readSidHeader(file, meta);
        return meta;
    }
    if (ext == "mod" || ext == "xm" || ext == "s3m" || ext == "it" || ext == "med" ||
        ext == "okt" || ext == "okta" || ext == "mmd0" || ext == "mmd1" || ext == "mmd2" ||
        ext == "mmd3" || ext == "dmf" || ext == "far" || ext == "stm" || ext == "mtm" ||
        ext == "669" || ext == "amf" || ext == "imf" || ext == "m15" || ext == "st26" ||
        ext == "ult" || ext == "pt3" || ext == "pt2" || ext == "sndh") {
        readOpenMpt(path, meta);
        return meta;
    }
    if (ext == "ftm" || ext == "fur")
        return meta;
    readGme(path, ext, meta);
    if (!meta.isEmpty())
        return meta;

    if (magic.startsWith("fLaC")) {
        readFlac(file, meta);
        return meta;
    }
    if (magic.startsWith("OggS")) {
        readOgg(file, meta);
        return meta;
    }
    if (magic.startsWith("ID3")) {
        readId3v2(file, meta);
        if (ext == "mp3")
            readId3v1(file, meta);
        return meta;
    }
    if (magic.startsWith("RIFF") && magic.mid(8, 4) == "WAVE") {
        readRiffWav(file, meta);
        return meta;
    }
    if (magic.startsWith("FORM") && (magic.mid(8, 4) == "AIFF" || magic.mid(8, 4) == "AIFC")) {
        readAiff(file, meta);
        return meta;
    }
    if (ext == "m4a" || ext == "mp4" || ext == "aac") {
        readMp4(file, meta);
        return meta;
    }
    if (ext == "mp3") {
        readId3v2(file, meta);
        if (meta.title.isEmpty() || meta.artist.isEmpty() || meta.album.isEmpty())
            readId3v1(file, meta);
        return meta;
    }
    // MP4 files can also be recognised by an early ftyp atom.
    if (magic.size() >= 8 && magic.mid(4, 4) == "ftyp") {
        readMp4(file, meta);
        return meta;
    }
    // Some Ogg/FLAC files have unusual or missing extensions.
    if (magic.startsWith("fLaC"))
        readFlac(file, meta);
    else if (magic.startsWith("OggS"))
        readOgg(file, meta);
    return meta;
}
