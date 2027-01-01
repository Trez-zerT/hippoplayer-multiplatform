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
#include "audio.h"
#include "metadata.h"
#include "list_format.h"
#include <QPushButton>
#include "scrobbler.h"
#include "modland.h"
#include "ytdlp.h"
#include "updater.h"
#ifdef Q_OS_MACOS
#include "macos_window.h"
#endif
#ifdef WITH_MPRIS
#include "media.h"
#endif
#include "assets/buttons.h"
#include <QFile>
#include <QElapsedTimer>
#include <QApplication>
#include <QDir>
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QDirIterator>
#include <QProcess>
#include <QPointer>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QCheckBox>
#include <QComboBox>
#include <QCollator>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLineEdit>
#include <QLabel>
#include <QFontMetrics>
#include <QCursor>
#include <QLockFile>
#include <QLocalServer>
#include <QLocalSocket>
#include <QVBoxLayout>
#include <QJsonParseError>
#include <QUrlQuery>
#include <QMimeData>
#include <QPainter>
#include <QRegion>
#include <QRandomGenerator>
#include "snowscape.h"
#include <QSaveFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QScreen>
#include <QClipboard>
#include <QSysInfo>
#include <QSet>
#include <QWindow>
#include <QMouseEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QMenu>
#include <numbers>
#include <array>
#include <random>
#include <tuple>
#include <complex>
#include <cstdio>
#include <cstring>
#include <string>
#include <memory>
#include <atomic>
#ifdef Q_OS_LINUX
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

#ifndef HIPPO_VERSION
#define HIPPO_VERSION "1.2.0"
#endif

const QColor grey("#aaaaaa"), blue("#6688bb"), black("#000000"), white("#ffffff");

// Linux and Windows keep data files next to the executable. A macOS app bundle
// keeps them in Contents/Resources.
QString assetPath(const QString &name) {
#ifdef HIPPO_BUNDLE_RESOURCES
    const auto bundled = QDir(QCoreApplication::applicationDirPath() + "/../Resources").absoluteFilePath(name);
    if (QFileInfo::exists(bundled))
        return bundled;
#endif
    const QString resource =
        QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../resources/" + name);
    if (QFileInfo::exists(resource))
        return QDir::cleanPath(resource);
    return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(name);
}
QString clockText(qint64 ms) {
    return QString("%1:%2")
        .arg(ms / 60000, 2, 10, QChar('0'))
        .arg(ms / 1000 % 60, 2, 10, QChar('0'));
}
const QString searchParentEntry = QStringLiteral("#HIPPO-SEARCH-PARENT");
QString nameOf(const QString &file) {
    if (file.startsWith(Modland::base))
        return QUrl(file).fileName();
    return file.startsWith("http") ? file : QFileInfo(file).fileName();
}
void text(QPainter &p, int x, int y, QString s, QColor ink = black) {
    // The A1200 raw font stores topaz.font/8 in an 8x16 cell, with each
    // scanline repeated. Recover the eight logical rows before display scaling.
    static const auto topaz = [] {
        std::array<QList<QPoint>, 256> glyphs;
        QFile file(assetPath("Topaz_a1200_v1.0.raw"));
        if (file.open(QFile::ReadOnly)) {
            const auto bytes = file.read(256 * 16);
            if (bytes.size() == 256 * 16) {
                for (int c = 0; c < 256; ++c)
                    for (int j = 0; j < 8; ++j)
                        for (int i = 0; i < 8; ++i)
                            if (bytes[16 * c + 2 * j] & (0x80 >> i))
                                glyphs[c].append(QPoint(i, j));
            }
        }
        return glyphs;
    }();
    p.setPen(ink);
    std::array<QPoint, 512> points;
    int count = 0;
    auto flush = [&] {
        if (count)
            p.drawPoints(points.data(), count);
        count = 0;
    };
    for (QChar ch : s) {
        const auto code = ch.unicode();
        if (!topaz['A'].isEmpty() && ((code >= 32 && code < 127) || (code > 160 && code < 256))) {
            if (count + topaz[code].size() > qsizetype(points.size()))
                flush();
            for (const QPoint &dot : topaz[code])
                points[count++] = dot + QPoint(x, y);
        } else {
            flush();
            QFont f("monospace");
            f.setPixelSize(8);
            p.setFont(f);
            p.drawText(x, y + 7, QString(ch));
        }
        x += 8;
    }
    flush();
}
template <size_t H>
void blit(QPainter &p, int x, int y, int width, const unsigned char (&planes)[2][H]) {
    const QColor palette[] = {grey, black, white, blue};
    for (size_t j = 0; j < H; ++j)
        for (int i = 0; i < width; ++i) {
            int bit = 7 - i;
            int color = ((planes[0][j] >> bit) & 1) | (((planes[1][j] >> bit) & 1) << 1);
            p.fillRect(x + i, y + j, 1, 1, palette[color]);
        }
}

// Workbench frames have two-pixel sides and one-pixel caps. Opposite
// corners retain a single pixel of the adjoining edge (laatikko0).
void bevel(QPainter &p, QRect r, bool pressed = false, QColor fill = grey) {
    p.fillRect(r, fill);
    const auto &light = pressed ? black : white;
    const auto &dark = pressed ? white : black;
    p.fillRect(r.x(), r.y(), r.width() - 1, 1, light);
    p.fillRect(r.x(), r.y(), 2, r.height(), light);
    p.fillRect(r.x() + 1, r.bottom(), r.width() - 1, 1, dark);
    p.fillRect(r.right(), r.y(), 1, r.height(), dark);
    p.fillRect(r.right() - 1, r.y() + 1, 1, r.height() - 1, dark);
}

void sliderFrame(QPainter &p, QRect r) {
    p.fillRect(r, white);
    p.fillRect(r.x() + 1, r.y() + 1, r.width() - 2, r.height() - 2, black);
    p.fillRect(r.right(), r.y() + 1, 1, r.height() - 1, black);
    p.fillRect(r.x() + 1, r.bottom(), r.width() - 1, 1, black);
    p.fillRect(r.x() + 2, r.y() + 2, r.width() - 3, r.height() - 3, white);
    p.fillRect(r.adjusted(2, 2, -2, -2), grey);
}

struct DropSource {
    QString source;
    QString origin;
};
struct FolderImport {
    QList<DropSource> sources;
    QStringList directories; // Paths relative to the current source, next directory last.
    int insertAt = -1;
    bool replace = false, start = false, preserveView = true;
    bool paused = false, resolveSource = false;
};
struct DropStageResult {
    QStringList files;
    QStringList directories;
    QString error;
    bool folder = false;
};

enum class SearchMode {
    Modland,
    RadioRoot,
    RadioThemes,
    RadioStations,
    ArchiveItems,
    ArchiveTracks,
    Hvsc,
    YouTubeRoot,
    YouTubeSongs,
    YouTubeAlbums,
    YouTubePlaylists,
    YouTubePlaylistTracks
};
enum class SortKey {
    None,
    Filename,
    Folder,
    FolderDate,
    Album,
    AlbumYear,
    Artist,
    Modified,
    FolderTrack
};
struct RadioTheme {
    QString key, type, id, name, path, url;
    int stations = 0;
};
struct ArchiveItem {
    QString key, identifier, title, creator, date;
};
struct SearchSnapshot {
    SearchMode mode = SearchMode::Modland;
    QStringList results;
    QHash<QString, RadioTheme> themes;
    QHash<QString, ArchiveItem> archiveItems;
};
struct OriginGroup {
    QString root;
    QList<QPair<QString, QString>> items;
};

static int unquotedComma(const QString &text) {
    bool quoted = false;
    for (int i = 0; i < text.size(); ++i) {
        if (text.at(i) == '"' && (i == 0 || text.at(i - 1) != '\\'))
            quoted = !quoted;
        else if (text.at(i) == ',' && !quoted)
            return i;
    }
    return -1;
}

static QHash<QString, QString> parseMetaAttributes(const QString &text) {
    QHash<QString, QString> fields;
    int i = 0;
    while (i < text.size()) {
        while (i < text.size() && text.at(i).isSpace())
            ++i;
        const int keyStart = i;
        while (i < text.size() && text.at(i) != '=' && !text.at(i).isSpace())
            ++i;
        if (i >= text.size() || text.at(i) != '=') {
            while (i < text.size() && !text.at(i).isSpace())
                ++i;
            continue;
        }
        const QString key = text.mid(keyStart, i - keyStart).toLower();
        ++i;
        QString value;
        if (i < text.size() && text.at(i) == '"') {
            ++i;
            while (i < text.size() && text.at(i) != '"') {
                if (text.at(i) == '\\' && i + 1 < text.size())
                    ++i;
                value += text.at(i++);
            }
            if (i < text.size())
                ++i;
        } else {
            const int valueStart = i;
            while (i < text.size() && !text.at(i).isSpace())
                ++i;
            value = text.mid(valueStart, i - valueStart);
        }
        if (!key.isEmpty())
            fields.insert(key, value.trimmed());
    }
    return fields;
}

static TrackMeta parseExtInf(const QString &payload) {
    const int comma = unquotedComma(payload);
    const QString attrsText = comma < 0 ? payload : payload.left(comma);
    const QString display = comma < 0 ? QString() : payload.mid(comma + 1).trimmed();
    QHash<QString, QString> attrs;
    int firstSpace = 0;
    while (firstSpace < attrsText.size() && !attrsText.at(firstSpace).isSpace())
        ++firstSpace;
    if (firstSpace < attrsText.size())
        attrs = parseMetaAttributes(attrsText.mid(firstSpace + 1));
    TrackMeta meta;
    meta.title = attrs.value("title");
    if (meta.title.isEmpty())
        meta.title = attrs.value("tvg-name");
    meta.artist = attrs.value("artist");
    meta.album = attrs.value("album");
    if (meta.album.isEmpty())
        meta.album = attrs.value("group-title");
    if (!display.isEmpty()) {
        const int sep = display.indexOf(" - ");
        if (meta.title.isEmpty() && meta.artist.isEmpty() && sep > 0) {
            meta.artist = display.left(sep).trimmed();
            meta.title = display.mid(sep + 3).trimmed();
        } else if (meta.title.isEmpty()) {
            meta.title = display;
        }
    }
    return meta;
}

static void parseStationPlaylist(const QByteArray &bytes, QStringList &items,
                                 QHash<QString, TrackMeta> &meta) {
    TrackMeta pending;
    bool hasPending = false;
    for (QString line : QString::fromUtf8(bytes).split('\n')) {
        line = line.trimmed();
        if (line.startsWith(QChar(0xFEFF)))
            line.remove(0, 1);
        if (line.isEmpty())
            continue;
        if (line.startsWith('#')) {
            if (line.startsWith("#EXTINF:", Qt::CaseInsensitive)) {
                pending = parseExtInf(line.mid(8));
                hasPending = true;
            } else if (line.startsWith("#EXTART:", Qt::CaseInsensitive)) {
                pending.artist = line.mid(8).trimmed();
                hasPending = true;
            } else if (line.startsWith("#EXTALB:", Qt::CaseInsensitive)) {
                pending.album = line.mid(8).trimmed();
                hasPending = true;
            }
            continue;
        }
        if (!line.startsWith("http://") && !line.startsWith("https://"))
            continue;
        if (!items.contains(line)) {
            items << line;
            if (hasPending && !pending.isEmpty())
                meta.insert(line, pending);
        }
        pending = {};
        hasPending = false;
    }
}

static bool archiveFileParts(const QString &urlString, QString &identifier, QString &fileName) {
    const QUrl url(urlString);
    if (!url.isValid() || !url.host().endsWith("archive.org", Qt::CaseInsensitive))
        return false;
    const auto parts = url.path(QUrl::FullyEncoded).split('/', Qt::SkipEmptyParts);
    if (parts.size() < 3 || parts.first().compare("download", Qt::CaseInsensitive) != 0)
        return false;
    identifier = QUrl::fromPercentEncoding(parts.at(1).toUtf8());
    QStringList names;
    for (int i = 2; i < parts.size(); ++i)
        names << QUrl::fromPercentEncoding(parts.at(i).toUtf8());
    fileName = names.join('/');
    return !identifier.isEmpty() && !fileName.isEmpty();
}

static QString displayRemoteUrl(const QUrl &url) {
    return url.toString(QUrl::RemoveUserInfo);
}

static bool isRemoteFileUrl(const QUrl &url) {
    static const QStringList schemes{"smb", "cifs", "sftp", "ftp", "ftps",
                                     "dav", "davs", "webdav", "nfs", "afp", "fish"};
    return schemes.contains(url.scheme().toLower());
}

static bool isNetworkPath(const QString &path) {
    if (path.isEmpty())
        return false;
#ifdef Q_OS_WIN
    const QString normalized = QDir::fromNativeSeparators(path);
    if (normalized.startsWith("//") && !normalized.startsWith("///"))
        return true;
    if (normalized.size() >= 2 && normalized.at(1) == ':') {
        const wchar_t drive[4] = {wchar_t(normalized.at(0).unicode()), L':', L'\\', 0};
        if (GetDriveTypeW(drive) == DRIVE_REMOTE)
            return true;
    }
#endif
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty()) {
        const QString gvfs = runtime + "/gvfs/";
        const QString kio = runtime + "/kio-fuse";
        if (path.startsWith(gvfs) || path.startsWith(kio))
            return true;
    }
    if (path.startsWith(QDir::homePath() + "/.gvfs/"))
        return true;
    if (!QFileInfo::exists(path))
        return false;
    static const QStringList remoteFs{"cifs",       "smb",       "smbfs",   "afpfs",
                                      "nfs",        "nfs4",      "sshfs",   "rclone",
                                      "davfs",      "davfs2",    "ceph",    "gluster",
                                      "9p",         "afs",       "fuse.ssh", "fuse.smb"};
    const QString fs = QString::fromLatin1(QStorageInfo(path).fileSystemType()).toLower();
    return std::any_of(remoteFs.begin(), remoteFs.end(),
                       [&](const QString &name) { return fs.contains(name); });
}

#ifdef Q_OS_LINUX
static QString gvfsPathForUrl(const QUrl &url) {
    if (url.scheme().compare("smb", Qt::CaseInsensitive) != 0)
        return {};
    const auto encoded = url.path(QUrl::FullyEncoded).split('/', Qt::SkipEmptyParts);
    if (encoded.isEmpty())
        return {};
    const QString share = QUrl::fromPercentEncoding(encoded.first().toUtf8());
    const QStringList rest = encoded.mid(1);
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QStringList roots{runtime + "/gvfs", QDir::homePath() + "/.gvfs"};
    for (const auto &root : roots) {
        const auto entries =
            QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const auto &entry : entries) {
            if (!entry.startsWith("smb-share:", Qt::CaseInsensitive))
                continue;
            QHash<QString, QString> fields;
            for (const auto &part : entry.mid(10).split(',')) {
                const auto eq = part.indexOf('=');
                if (eq > 0)
                    fields.insert(part.left(eq).toLower(),
                                  QUrl::fromPercentEncoding(part.mid(eq + 1).toUtf8()));
            }
            if (fields.value("server").compare(url.host(), Qt::CaseInsensitive) != 0 ||
                fields.value("share").compare(share, Qt::CaseInsensitive) != 0)
                continue;
            QStringList segments;
            for (const auto &segment : rest)
                segments << QUrl::fromPercentEncoding(segment.toUtf8());
            const QString candidate =
                QDir(root + "/" + entry).absoluteFilePath(segments.join('/'));
            if (QFileInfo::exists(candidate))
                return candidate;
        }
    }
    return {};
}
static QString originUrlForNetworkPath(const QString &path) {
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QStringList roots{runtime + "/gvfs/", QDir::homePath() + "/.gvfs/"};
    for (const auto &root : roots) {
        if (!path.startsWith(root))
            continue;
        const QString relative = path.mid(root.size());
        const int slash = relative.indexOf('/');
        const QString entry = slash < 0 ? relative : relative.left(slash);
        if (!entry.startsWith("smb-share:", Qt::CaseInsensitive))
            continue;
        QHash<QString, QString> fields;
        for (const auto &part : entry.mid(10).split(',')) {
            const auto eq = part.indexOf('=');
            if (eq > 0)
                fields.insert(part.left(eq).toLower(),
                              QUrl::fromPercentEncoding(part.mid(eq + 1).toUtf8()));
        }
        const QString server = fields.value("server");
        const QString share = fields.value("share");
        if (server.isEmpty() || share.isEmpty())
            continue;
        QUrl url;
        url.setScheme("smb");
        url.setHost(server);
        QString encodedPath = "/" + QString::fromLatin1(QUrl::toPercentEncoding(share));
        if (slash >= 0) {
            for (const auto &segment : relative.mid(slash + 1).split('/', Qt::SkipEmptyParts))
                encodedPath += "/" + QString::fromLatin1(QUrl::toPercentEncoding(segment));
        }
        url.setPath(encodedPath, QUrl::StrictMode);
        return url.toString(QUrl::FullyEncoded);
    }
    return {};
}
#endif

static QString mountedPathForUrl(const QUrl &url) {
#ifdef Q_OS_LINUX
    if (const QString path = gvfsPathForUrl(url); !path.isEmpty())
        return path;
#elif defined(Q_OS_WIN)
    if (url.scheme().compare("smb", Qt::CaseInsensitive) == 0 ||
        url.scheme().compare("cifs", Qt::CaseInsensitive) == 0) {
        QStringList segments;
        for (const auto &segment : url.path(QUrl::FullyEncoded).split('/', Qt::SkipEmptyParts))
            segments << QUrl::fromPercentEncoding(segment.toUtf8());
        const QString path = "//" + url.host() + "/" + segments.join('/');
        if (QFileInfo::exists(path))
            return path;
    }
#elif defined(Q_OS_MACOS)
    if (url.scheme().compare("smb", Qt::CaseInsensitive) == 0 ||
        url.scheme().compare("afp", Qt::CaseInsensitive) == 0) {
        QStringList encoded = url.path(QUrl::FullyEncoded).split('/', Qt::SkipEmptyParts);
        if (encoded.isEmpty())
            return {};
        const QString share = QUrl::fromPercentEncoding(encoded.takeFirst().toUtf8());
        QStringList relative;
        for (const auto &segment : encoded)
            relative << QUrl::fromPercentEncoding(segment.toUtf8());
        for (const auto &volume : QStorageInfo::mountedVolumes()) {
            if (!volume.isReady() || !isNetworkPath(volume.rootPath()))
                continue;
            const QString device = QString::fromUtf8(volume.device());
            if (!device.contains(url.host(), Qt::CaseInsensitive) ||
                !device.contains(share, Qt::CaseInsensitive))
                continue;
            const QString candidate =
                QDir(volume.rootPath()).absoluteFilePath(relative.join('/'));
            if (QFileInfo::exists(candidate))
                return candidate;
        }
        const QString fallback = "/Volumes/" + share + "/" + relative.join('/');
        if (QFileInfo::exists(fallback) && isNetworkPath(fallback))
            return fallback;
    }
#endif
    return {};
}

static bool widgetIsExposed(const QWidget &widget) {
    return widget.isVisible() && !widget.isMinimized() &&
           widget.windowHandle() && widget.windowHandle()->isExposed();
}

// Coordinates are in original Amiga pixels. Scale only the finished bitmap.
class Window : public QWidget {
  public:
    static constexpr std::array<qreal, 5> scales{1, 1.5, 2, 3, 4};
    static constexpr int titleHeight = 17;
    static constexpr int titleButtonWidth = 23;
    bool hasZoomButton = false;
    qreal scale = 1;
    QString caption;
    QString foldedMeta;
    struct Gadget {
        QRect rect;
        QString hint;
        std::function<void(bool)> click;
    };
    QList<Gadget> gadgets;
    int held = -1;
    bool allowResize = true;
    bool positionRestored = false;
    bool shadeEnabled = true;
    bool folded = false;
    bool foldWasMaximized = false;
    int unfoldedHeight = 0;
    int normalMinHeight = 0;
    int normalMaxHeight = QWIDGETSIZE_MAX;
    bool titleDragCandidate = false;
    QPointF titlePressGlobal;
    std::function<void()> closed;
    std::function<void(QPainter &, int, int)> draw;
    std::function<void(QPainter &, int)> drawPlayback;
    std::function<void(QPoint)> drag;
    std::function<void(int)> scroll;
    Window(QString name) : QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint), caption(name) {
        setWindowTitle(name);
        setObjectName(name);
        setMouseTracking(true);
    }
    int shadeHeight() const { return qCeil(titleHeight * scale); }
    void setNormalHeightRange(int minH, int maxH) {
        normalMinHeight = minH;
        normalMaxHeight = maxH;
        if (folded)
            return;
        setMaximumHeight(normalMaxHeight);
        setMinimumHeight(normalMinHeight);
    }
    void foldWindow() {
        if (folded)
            return;
        foldWasMaximized = isMaximized();
        const QRect normal = normalGeometry();
        if (foldWasMaximized)
            showNormal();
        unfoldedHeight =
            foldWasMaximized && normal.isValid() ? normal.height() : height();
        folded = true;
        const int shaded = shadeHeight();
        setMinimumHeight(shaded);
        setMaximumHeight(shaded);
        resize(width(), shaded);
        update();
    }
    void unfoldWindow() {
        if (!folded)
            return;
        folded = false;
        setMaximumHeight(normalMaxHeight);
        setMinimumHeight(normalMinHeight);
        resize(width(), qBound(normalMinHeight, unfoldedHeight, normalMaxHeight));
        update();
        if (foldWasMaximized) {
            foldWasMaximized = false;
            showMaximized();
        }
    }
    void toggleFolded() {
        if (folded)
            unfoldWindow();
        else
            foldWindow();
    }
    void restoreFoldedState(bool wasFolded, int height) {
        unfoldedHeight = std::max(height, normalMinHeight);
        folded = false;
        if (!shadeEnabled || !wasFolded)
            return;
        folded = true;
        const int shaded = shadeHeight();
        setMinimumHeight(shaded);
        setMaximumHeight(shaded);
        resize(width(), shaded);
    }
    void setShadeEnabled(bool enabled) {
        shadeEnabled = enabled;
        if (!enabled && folded)
            unfoldWindow();
    }
    void saveWindowState() {
        // Never persist a default position for a window that hasn't been shown.
        if (objectName().isEmpty() || !positionRestored)
            return;
        QSettings s;
        const QString prefix = "windows/" + objectName() + "/";
        s.setValue(prefix + "position", pos());
        s.setValue(prefix + "folded", folded);
        if (unfoldedHeight > 0)
            s.setValue(prefix + "unfoldedHeight", unfoldedHeight);
    }
    void saveOpenState(bool open) {
        if (objectName().isEmpty())
            return;
        QSettings s;
        s.setValue("windows/" + objectName() + "/open", open);
    }
    void restoreWindowState() {
        if (objectName().isEmpty())
            return;
        QSettings s;
        const auto value = s.value("windows/" + objectName() + "/position");
        if (!value.isValid())
            return;
        const auto saved = value.toPoint();
        // Ignore positions that no longer have a reachable title bar, e.g.
        // after a monitor was disconnected.
        for (auto *screen : QGuiApplication::screens()) {
            const auto area = screen->availableGeometry();
            const QPoint probe(saved.x() + std::min(60, std::max(0, width() - 1)),
                               saved.y() + std::min(20, std::max(0, height() - 1)));
            if (area.contains(probe)) {
                move(saved);
                break;
            }
        }
    }
    void showEvent(QShowEvent *e) override {
        if (!positionRestored) {
            positionRestored = true;
            restoreWindowState();
        }
        QWidget::showEvent(e);
        // Re-apply after the window is mapped so X11 window managers use the
        // restored position rather than their default placement policy.
        QTimer::singleShot(0, this, [this] {
            restoreWindowState();
#ifdef Q_OS_MACOS
            MacWindow::prepare(this);
            MacWindow::restoreLevel(this);
#endif
        });
    }
    void hideEvent(QHideEvent *e) override {
        saveWindowState();
        QWidget::hideEvent(e);
    }
    void closeEvent(QCloseEvent *e) override {
        saveWindowState();
        if (closed)
            closed();
        QWidget::closeEvent(e);
    }
    bool event(QEvent *e) override {
        const bool handled = QWidget::event(e);
        // Our title bar colours do not depend on Qt's active/inactive palette.
        if (e->type() == QEvent::ActivationChange)
            update();
#ifdef Q_OS_MACOS
        if ((e->type() == QEvent::WindowActivate || e->type() == QEvent::ActivationChange) &&
            isActiveWindow())
            MacWindow::restoreLevel(this);
#endif
        return handled;
    }
    void sendToBack() {
#ifdef Q_OS_MACOS
        MacWindow::sendToBack(this);
#else
        // Wayland has no protocol to lower a top-level window behind other
        // applications; Qt ignores this request there. Never substitute minimize.
        lower();
#endif
    }
    void zoomWindow() {
        if (isMaximized())
            showNormal();
        else
            showMaximized();
        update();
    }
    void dimensions(int x, int y, qreal z) {
        scale = z;
        const int defaultWidth = qCeil(x * z);
        const int defaultHeight = qCeil(y * z);
        setMinimumWidth(defaultWidth);
        normalMinHeight = defaultHeight;
        normalMaxHeight = QWIDGETSIZE_MAX;
        if (folded) {
            unfoldedHeight = defaultHeight;
            const int shaded = shadeHeight();
            setMinimumHeight(shaded);
            setMaximumHeight(shaded);
            resize(defaultWidth, shaded);
        } else {
            setMaximumHeight(QWIDGETSIZE_MAX);
            setMinimumHeight(defaultHeight);
            resize(defaultWidth, defaultHeight);
        }
        update();
    }
    QPoint pixel(QPointF point) const {
        return {qFloor(point.x() / scale), qFloor(point.y() / scale)};
    }
    bool gadget(QPainter &p, QRect r, QString label, QString hint, std::function<void(bool)> action,
                bool active = false, QString alternate = {}, QColor face = {}, QColor ink = black) {
        bool down = held == gadgets.size();
        if (!alternate.isEmpty())
            hint += "\nRight-click: " + alternate;
        // doDrawButtonFrame extends a gadget by one pixel on either side.
        r.adjust(-1, 0, 1, 0);
        gadgets.append({r, hint, action});
        const bool preview = face.isValid();
        bevel(p, r, down || (active && preview), preview ? face : (down || active ? blue : grey));
        text(p, r.x() + (r.width() - 8 * label.size()) / 2, r.y() + (r.height() - 7) / 2, label, ink);
        if (!alternate.isEmpty())
            blit(p, r.right() - 4, r.y(), 5, earPlanes);
        return down;
    }
    // Intuition's window decorations use single-pixel strokes, unlike the
    // wide-sided frames of HippoPlayer's own buttons. Leave the two diagonal
    // corners open where the highlight and shadow meet.
    static void titleOutline(QPainter &p, QRect r, QColor face, bool recessed) {
        const auto &top = recessed ? black : white;
        const auto &bottom = recessed ? white : black;
        p.fillRect(r, face);
        p.fillRect(r.x(), r.y(), r.width() - 1, 1, top);
        p.fillRect(r.x(), r.y(), 1, r.height() - 1, top);
        p.fillRect(r.x() + 1, r.bottom(), r.width() - 1, 1, bottom);
        p.fillRect(r.right(), r.y() + 1, 1, r.height() - 1, bottom);
    }
    void drawTitle(QPainter &p, int w, int h) {
        const QColor face = isActiveWindow() ? blue : grey;
        p.fillRect(0, 0, w, h, face);
        p.fillRect(0, 0, 1, h, white);
        p.fillRect(w - 1, 1, 1, h - 1, black);
        p.fillRect(1, h - 1, w - 1, 1, black);

        auto button = [&](int x, QString hint, auto click) {
            bool down = held == gadgets.size();
            QRect rect(x, 0, titleButtonWidth, titleHeight);
            gadgets.append({rect, hint, click});
            p.fillRect(rect, face);
            p.fillRect(x, 1, 1, titleHeight - 2, down ? black : white);
            p.fillRect(rect.right(), 1, 1, titleHeight - 2, down ? white : black);
            return down;
        };
        bool closing = button(0, "Close", [this](bool) { close(); });
        titleOutline(p, {7, 5, 9, 7}, face, !closing);

        int depthX = w - titleButtonWidth;
        if (hasZoomButton) {
            int x = depthX - titleButtonWidth;
            bool down = button(x, isMaximized() ? "Restore" : "Zoom",
                               [this](bool) { zoomWindow(); });
            titleOutline(p, {x + 5, 3, 13, 11}, face, !down);
            titleOutline(p, {x + 6, 4, 6, 5}, face, down);
        }
        const bool wayland =
            QGuiApplication::platformName().startsWith("wayland", Qt::CaseInsensitive);
        bool lowering = button(
            depthX, wayland ? "Send to back (not supported by Wayland)" : "Send to back",
            [this](bool) { sendToBack(); });
        QRect rear(depthX + 3, 3, 11, 8), front(depthX + 7, 6, 11, 8);
        if (lowering)
            std::swap(front, rear);
        titleOutline(p, rear, face, true);
        titleOutline(p, front, face, false);
        p.fillRect(0, 0, w, 1, white);
        p.fillRect(1, titleHeight - 1, w - 1, 1, black);
        drawTitleCaption(p, w);
    }
    QRect titleCaptionRect(int width) const {
        const int captionEnd = width - titleButtonWidth * (hasZoomButton ? 2 : 1);
        return {titleButtonWidth, 1, captionEnd - titleButtonWidth, titleHeight - 2};
    }
    void drawTitleCaption(QPainter &p, int width) {
        const QRect rect = titleCaptionRect(width);
        const int captionEnd = rect.x() + rect.width();
        p.fillRect(rect, isActiveWindow() ? blue : grey);
        const int totalChars = (captionEnd - 36) / 8;
        if (folded && !foldedMeta.isEmpty() && totalChars > 0) {
            auto fit = [](const QString &value, int chars) {
                if (value.size() <= chars)
                    return value;
                if (chars <= 0)
                    return QString();
                if (chars <= 2)
                    return value.left(chars);
                return value.left(chars - 2) + "..";
            };
            QString counter = caption;
            const QString elapsed = counter.section(" / ", 0, 0);
            int counterChars = counter.size();
            if (foldedMeta.size() > totalChars - counterChars - 1 &&
                elapsed.size() < counterChars && totalChars - elapsed.size() - 1 >= 4) {
                counter = elapsed;
                counterChars = counter.size();
            }
            if (counter.isEmpty()) {
                text(p, 34, 5, fit(foldedMeta, totalChars));
            } else if (totalChars - counterChars - 1 <= 0) {
                text(p, 34, 5, fit(foldedMeta, totalChars));
            } else {
                text(p, 34, 5, fit(foldedMeta, totalChars - counterChars - 1));
                text(p, captionEnd - 2 - counterChars * 8, 5, counter);
            }
        } else {
            text(p, 34, 5, caption.left(totalChars));
        }
    }
    bool exposed() const {
        return widgetIsExposed(*this);
    }
    QImage paintCanvas;
    QRegion playbackDamage, playbackRequest;
    void updatePlayback(const QRegion &damage) {
        QRegion request;
        const QTransform toWidget = QTransform::fromScale(scale, scale);
        for (const QRect &rect : damage)
            request += toWidget.mapRect(QRectF(rect.adjusted(-1, -1, 1, 1))).toAlignedRect();
        request &= this->rect();
        playbackDamage += damage;
        playbackRequest += request;
        update(request);
    }

    // At fractional enlargement, each destination pixel covers at most two
    // source pixels per axis. Use the full window's sampling grid even when
    // only a few pixels around the seek thumb need to be updated.
    static QImage scaledPatch(const QImage &canvas, QSize fullSize, QRect patch) {
        struct Sample { int pixel, next, weight; };
        auto sample = [](int at, int source, int destination) -> Sample {
            const qint64 start = qint64(at) * source;
            const int pixel = int(start / destination);
            const qint64 overlap = qMax<qint64>(0, start % destination + source - destination);
            const int weight = int((overlap * 256 + source / 2) / source);
            return {pixel, qMin(pixel + 1, source - 1), weight};
        };
        auto mix = [](QRgb a, QRgb b, int weight) -> QRgb {
            constexpr uint rb = 0x00ff00ff, g = 0x0000ff00;
            const uint other = 256 - weight;
            const uint redBlue = (((a & rb) * other + (b & rb) * weight) >> 8) & rb;
            const uint green = (((a & g) * other + (b & g) * weight) >> 8) & g;
            return 0xff000000u | redBlue | green;
        };
        QImage result(patch.size(), QImage::Format_RGB32);
        if (result.isNull())
            return {};
        std::vector<Sample> columns;
        columns.reserve(patch.width());
        for (int x = patch.left(); x <= patch.right(); ++x)
            columns.push_back(sample(x, canvas.width(), fullSize.width()));
        for (int y = 0; y < patch.height(); ++y) {
            const auto row = sample(patch.y() + y, canvas.height(), fullSize.height());
            const auto *top = reinterpret_cast<const QRgb *>(canvas.constScanLine(row.pixel));
            const auto *bottom = reinterpret_cast<const QRgb *>(canvas.constScanLine(row.next));
            auto *out = reinterpret_cast<QRgb *>(result.scanLine(y));
            for (int x = 0; x < patch.width(); ++x) {
                const auto col = columns[x];
                const auto upper = mix(top[col.pixel], top[col.next], col.weight);
                const auto lower = mix(bottom[col.pixel], bottom[col.next], col.weight);
                out[x] = mix(upper, lower, row.weight);
            }
        }
        return result;
    }

    void paintEvent(QPaintEvent *event) override {
        int w = qFloor(width() / scale), h = qFloor(height() / scale);
        const bool sameSize = paintCanvas.size() == QSize(w, h);
        const bool playbackOnly = sameSize && drawPlayback && !folded && !playbackRequest.isEmpty() &&
                                  event->region().subtracted(playbackRequest).isEmpty();
        const auto damage = std::exchange(playbackDamage, {});
        playbackRequest = {};
        if (!sameSize)
            paintCanvas = QImage(w, h, QImage::Format_RGB32);
        QPainter p(&paintCanvas);
        if (playbackOnly) {
            p.setClipRegion(damage);
            if (damage.intersects(titleCaptionRect(w)))
                drawTitleCaption(p, w);
            drawPlayback(p, w);
        } else {
            gadgets.clear();
            drawTitle(p, w, h);
            if (!folded) {
                p.fillRect(4, titleHeight, w - 8, h - titleHeight - 3, grey);
                draw(p, w, h);
                if (allowResize)
                    blit(p, w - 6, h - 6, 6, resizePlanes);
            }
        }
        p.end();
        QPainter target(this);
        target.fillRect(rect(), grey);
        QImage canvas = paintCanvas;
        // At e.g. 125% desktop scaling, nearest-neighbour would double arbitrary
        // strokes of the 8px font. Area-average the fractional pixel edges instead.
        const qreal dpr = devicePixelRatioF(), density = dpr * scale;
        if (!qFuzzyCompare(density, qreal(qRound(density)))) {
            const auto physical = canvas.size() * density;
            if (drawPlayback && density > 1.) {
                const QTransform toDevice = QTransform::fromScale(dpr, dpr);
                target.scale(1. / dpr, 1. / dpr);
                for (const QRect &r : event->region()) {
                    const QRect patch = toDevice.mapRect(QRectF(r)).toAlignedRect()
                                            .intersected(QRect(QPoint(), physical));
                    if (!patch.isEmpty())
                        target.drawImage(patch.topLeft(), scaledPatch(canvas, physical, patch));
                }
                return;
            }
            canvas = canvas.scaled(canvas.size() * qCeil(density), Qt::IgnoreAspectRatio,
                                    Qt::FastTransformation)
                         .scaled(physical, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        target.drawImage(QRectF(0, 0, w * scale, h * scale), canvas);
    }
    int hit(QPoint pos) {
        for (int i = gadgets.size() - 1; i >= 0; --i)
            if (gadgets[i].rect.contains(pos))
                return i;
        return -1;
    }
    void mousePressEvent(QMouseEvent *e) override {
        auto pos = pixel(e->position());
#ifdef Q_OS_MACOS
        MacWindow::restoreLevel(this);
#endif
        if (!folded && allowResize && pos.x() >= width() / scale - 9 &&
            pos.y() >= height() / scale - 9) {
            windowHandle()->startSystemResize(Qt::BottomEdge | Qt::RightEdge);
            return;
        }
        held = hit(pos);
        titleDragCandidate = false;
        if (held < 0 && pos.y() < titleHeight && e->button() == Qt::LeftButton) {
            titleDragCandidate = true;
            titlePressGlobal = e->globalPosition();
        }
        if (drag)
            drag(pos);
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        const auto pos = pixel(e->position());
        titleDragCandidate = false;
        if (e->button() == Qt::LeftButton && pos.y() < titleHeight && hit(pos) < 0) {
            if (shadeEnabled) {
                toggleFolded();
                return;
            }
            if (hasZoomButton) {
                zoomWindow();
                return;
            }
        }
        mousePressEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        titleDragCandidate = false;
        int i = held;
        held = -1;
        update();
        if (i >= 0 && i == hit(pixel(e->position()))) {
            auto action = gadgets.at(i).click;
            if (action)
                action(e->button() == Qt::RightButton);
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (titleDragCandidate && (e->buttons() & Qt::LeftButton)) {
            const QPoint delta = (e->globalPosition() - titlePressGlobal).toPoint();
            if (delta.manhattanLength() >= QApplication::startDragDistance()) {
                titleDragCandidate = false;
                windowHandle()->startSystemMove();
                return;
            }
        }
        auto pos = pixel(e->position());
        int i = hit(pos);
        if (held >= 0 && drag)
            drag(pos);
        setToolTip(i < 0 ? QString() : gadgets.at(i).hint);
    }
    void wheelEvent(QWheelEvent *e) override {
        if (scroll)
            scroll(e->angleDelta().y() > 0 ? -1 : 1);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Escape)
            close();
        else
            QWidget::keyPressEvent(e);
    }
};

static std::vector<double> spectrumBandLevels(const std::array<short, 4096> &pcm, int bars);

static int effectCount(QDate date = QDate::currentDate()) {
    return date.month() == 12 ? 7 : 6;
}

static QStringList visualizerEffectNames() {
    QStringList names{"Auto", "Copper bars", "Vertical bars", "Plasma",
                      "Checker floor", "Rotozoomer", "Starfield"};
    if (effectCount() == 7)
        names << "Snowscape";
    return names;
}


struct VisualTheme {
    const char *name;
    std::vector<QRgb> bars[4];
    std::vector<QRgb> plasma;
    std::vector<QRgb> checkerSky;
    std::vector<QRgb> checkerDark;
    std::vector<QRgb> checkerLight;
    std::vector<QRgb> checkerStars;
    std::vector<QRgb> roto;
    std::vector<QRgb> starSky;
    std::vector<QRgb> starSilver;
    std::vector<QRgb> starGold;
    std::vector<QRgb> starGrid;
};

static const std::vector<VisualTheme> &visualThemes() {
    static const std::vector<VisualTheme> themes = {
        VisualTheme{
            "Copper",
            {std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x44, 0, 0), qRgb(0xaa, 0x22, 0),
                               qRgb(0xff, 0x66, 0), qRgb(0xff, 0xdd, 0x55), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0, 0x55), qRgb(0, 0x22, 0xaa),
                               qRgb(0, 0x66, 0xff), qRgb(0x99, 0xdd, 0xff), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x33, 0), qRgb(0, 0xaa, 0x33),
                               qRgb(0x66, 0xff, 0x66), qRgb(0xff, 0xff, 0x99), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x33, 0, 0x55), qRgb(0xaa, 0, 0xaa),
                               qRgb(0xff, 0x66, 0xdd), qRgb(0xff, 0xff, 0xff), qRgb(0xff, 0xff, 0xff)}},
            std::vector<QRgb>{qRgb(0, 0, 0x55), qRgb(0, 0, 0xff), qRgb(0, 0xaa, 0xff),
                              qRgb(0, 0xff, 0xaa), qRgb(0, 0xff, 0), qRgb(0xff, 0xff, 0),
                              qRgb(0xff, 0x88, 0), qRgb(0xff, 0, 0), qRgb(0xff, 0, 0xff),
                              qRgb(0x88, 0, 0xff), qRgb(0, 0, 0x55)},
            std::vector<QRgb>{qRgb(0, 0, 0x10), qRgb(0, 0, 0x44), qRgb(0x22, 0, 0x66),
                              qRgb(0x88, 0, 0x66), qRgb(0xff, 0x33, 0x88), qRgb(0xff, 0xaa, 0x55)},
            std::vector<QRgb>{qRgb(0, 0, 0x10), qRgb(0, 0, 0x33), qRgb(0x11, 0, 0x55),
                              qRgb(0x22, 0, 0x66), qRgb(0x33, 0x11, 0x88), qRgb(0x44, 0x22, 0xaa)},
            std::vector<QRgb>{qRgb(0x22, 0, 0x33), qRgb(0x66, 0x33, 0x88), qRgb(0xaa, 0x66, 0xcc),
                              qRgb(0xff, 0x99, 0xee), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0, 0, 0x22), qRgb(0x33, 0x33, 0x66), qRgb(0x66, 0x66, 0x99),
                              qRgb(0x99, 0x99, 0xcc), qRgb(0xcc, 0xcc, 0xff), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0xff, 0, 0), qRgb(0xff, 0x88, 0), qRgb(0xff, 0xff, 0),
                              qRgb(0, 0xff, 0), qRgb(0, 0xff, 0xff), qRgb(0, 0, 0xff),
                              qRgb(0xff, 0, 0xff), qRgb(0xff, 0, 0)},
            std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0, 0x22), qRgb(0, 0, 0x55),
                              qRgb(0x22, 0, 0x77), qRgb(0x66, 0, 0x88), qRgb(0xcc, 0x33, 0x66),
                              qRgb(0xff, 0x88, 0x44), qRgb(0xff, 0xff, 0xaa)},
            std::vector<QRgb>{qRgb(0x44, 0x44, 0x55), qRgb(0x66, 0x66, 0x88),
                              qRgb(0x99, 0x99, 0xaa), qRgb(0xcc, 0xcc, 0xdd), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x55, 0x44, 0x22), qRgb(0x88, 0x66, 0x33),
                              qRgb(0xbb, 0x88, 0x44), qRgb(0xdd, 0xaa, 0x55), qRgb(0xff, 0xee, 0xaa)},
            std::vector<QRgb>{qRgb(0, 0, 0x11), qRgb(0x11, 0x11, 0x33), qRgb(0x33, 0x33, 0x66),
                              qRgb(0x77, 0x77, 0xaa), qRgb(0xdd, 0xdd, 0xff)}},
        VisualTheme{
            "Ice",
            {std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x22, 0x33), qRgb(0, 0x55, 0x66),
                               qRgb(0, 0xaa, 0xcc), qRgb(0x66, 0xee, 0xff), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x11, 0x44), qRgb(0x11, 0x33, 0xaa),
                               qRgb(0x33, 0x66, 0xee), qRgb(0x99, 0xcc, 0xff), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x33, 0x33), qRgb(0, 0x66, 0x55),
                               qRgb(0x22, 0xcc, 0xaa), qRgb(0x99, 0xff, 0xdd), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x22, 0x11, 0x55), qRgb(0x44, 0x33, 0xaa),
                               qRgb(0x88, 0x66, 0xee), qRgb(0xcc, 0xc0, 0xff), qRgb(0xff, 0xff, 0xff)}},
            std::vector<QRgb>{qRgb(0, 0, 0x22), qRgb(0, 0x11, 0x66), qRgb(0, 0x44, 0xaa),
                              qRgb(0, 0x88, 0xcc), qRgb(0, 0xcc, 0xdd), qRgb(0x66, 0xff, 0xee),
                              qRgb(0xdd, 0xff, 0xff), qRgb(0x99, 0xcc, 0xff), qRgb(0x66, 0x88, 0xee),
                              qRgb(0x55, 0x44, 0xcc), qRgb(0x33, 0x22, 0x88), qRgb(0, 0, 0x22)},
            std::vector<QRgb>{qRgb(0, 0x08, 0x14), qRgb(0, 0x1a, 0x33), qRgb(0, 0x33, 0x55),
                              qRgb(0, 0x66, 0x88), qRgb(0, 0xbb, 0xcc), qRgb(0xaa, 0xee, 0xff)},
            std::vector<QRgb>{qRgb(0, 0x08, 0x14), qRgb(0, 0x1a, 0x33), qRgb(0, 0x33, 0x55),
                              qRgb(0, 0x44, 0x66), qRgb(0, 0x66, 0x88), qRgb(0, 0x88, 0xaa)},
            std::vector<QRgb>{qRgb(0, 0x33, 0x44), qRgb(0, 0x77, 0x88), qRgb(0, 0xaa, 0xcc),
                              qRgb(0x88, 0xee, 0xff), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0, 0x11, 0x33), qRgb(0x11, 0x33, 0x66), qRgb(0x33, 0x66, 0x99),
                              qRgb(0x66, 0x99, 0xcc), qRgb(0x99, 0xcc, 0xff), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0, 0x11, 0x44), qRgb(0, 0x44, 0xcc), qRgb(0, 0xaa, 0xff),
                              qRgb(0, 0xff, 0xdd), qRgb(0xbb, 0xff, 0xdd), qRgb(0x99, 0xbb, 0xff),
                              qRgb(0x88, 0x66, 0xee), qRgb(0x33, 0x22, 0x88), qRgb(0, 0x11, 0x44)},
            std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x11, 0x33), qRgb(0, 0x33, 0x55),
                              qRgb(0, 0x55, 0x77), qRgb(0x22, 0x88, 0xaa), qRgb(0x66, 0xcc, 0xdd),
                              qRgb(0xbb, 0xee, 0xff), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x44, 0x55, 0x66), qRgb(0x66, 0x77, 0x88),
                              qRgb(0x99, 0xaa, 0xbb), qRgb(0xcc, 0xdd, 0xee), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x55, 0x44, 0x33), qRgb(0x88, 0x77, 0x55),
                              qRgb(0xbb, 0xaa, 0x77), qRgb(0xdd, 0xcc, 0x99), qRgb(0xff, 0xee, 0xcc)},
            std::vector<QRgb>{qRgb(0, 0x11, 0x22), qRgb(0x11, 0x33, 0x44), qRgb(0x33, 0x55, 0x77),
                              qRgb(0x77, 0x99, 0xaa), qRgb(0xdd, 0xee, 0xff)}},
        VisualTheme{
            "Sunset",
            {std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x44, 0x11, 0x11), qRgb(0xaa, 0x33, 0x22),
                               qRgb(0xff, 0x66, 0x44), qRgb(0xff, 0xcc, 0x88), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x11, 0, 0x33), qRgb(0x33, 0x22, 0x66),
                               qRgb(0x55, 0x44, 0xaa), qRgb(0x99, 0x88, 0xdd), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x33, 0, 0x22), qRgb(0x88, 0, 0x44),
                               qRgb(0xcc, 0x33, 0x77), qRgb(0xff, 0x99, 0xbb), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x44, 0x22, 0), qRgb(0x88, 0x55, 0),
                               qRgb(0xcc, 0x88, 0), qRgb(0xff, 0xdd, 0x66), qRgb(0xff, 0xff, 0xff)}},
            std::vector<QRgb>{qRgb(0x1a, 0, 0x33), qRgb(0x44, 0, 0x66), qRgb(0x88, 0, 0x88),
                              qRgb(0xcc, 0x33, 0x66), qRgb(0xff, 0x66, 0x44), qRgb(0xff, 0xaa, 0x44),
                              qRgb(0xff, 0xee, 0x88), qRgb(0xff, 0x99, 0xbb), qRgb(0xaa, 0x44, 0xcc),
                              qRgb(0x55, 0x22, 0xaa), qRgb(0x22, 0, 0x55), qRgb(0x1a, 0, 0x33)},
            std::vector<QRgb>{qRgb(0x10, 0, 0x20), qRgb(0x2a, 0, 0x44), qRgb(0x55, 0x11, 0x66),
                              qRgb(0x99, 0x22, 0x55), qRgb(0xdd, 0x44, 0x66), qRgb(0xff, 0xaa, 0x66)},
            std::vector<QRgb>{qRgb(0x10, 0, 0x20), qRgb(0x22, 0, 0x33), qRgb(0x33, 0x11, 0x55),
                              qRgb(0x44, 0x22, 0x66), qRgb(0x55, 0x33, 0x88), qRgb(0x66, 0x44, 0xaa)},
            std::vector<QRgb>{qRgb(0x33, 0x11, 0x44), qRgb(0x66, 0x33, 0x66), qRgb(0xaa, 0x44, 0x88),
                              qRgb(0xff, 0x88, 0xaa), qRgb(0xff, 0xdd, 0xbb), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x22, 0x11, 0x33), qRgb(0x44, 0x33, 0x66), qRgb(0x66, 0x55, 0x99),
                              qRgb(0x99, 0x88, 0xcc), qRgb(0xcc, 0xbb, 0xee), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x33, 0, 0x55), qRgb(0x88, 0x22, 0xaa), qRgb(0xdd, 0x33, 0x66),
                              qRgb(0xff, 0x66, 0x44), qRgb(0xff, 0xaa, 0x44), qRgb(0xff, 0xee, 0x88),
                              qRgb(0xff, 0x99, 0xaa), qRgb(0xaa, 0x44, 0xcc), qRgb(0x33, 0, 0x55)},
            std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x11, 0, 0x22), qRgb(0x33, 0, 0x44),
                              qRgb(0x66, 0, 0x66), qRgb(0xaa, 0x33, 0x66), qRgb(0xee, 0x66, 0x44),
                              qRgb(0xff, 0xaa, 0x55), qRgb(0xff, 0xee, 0xaa)},
            std::vector<QRgb>{qRgb(0x55, 0x44, 0x66), qRgb(0x77, 0x66, 0x88),
                              qRgb(0xaa, 0x99, 0xbb), qRgb(0xdd, 0xcc, 0xdd), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x55, 0x44, 0x22), qRgb(0x88, 0x66, 0x33),
                              qRgb(0xbb, 0x88, 0x44), qRgb(0xdd, 0xaa, 0x55), qRgb(0xff, 0xee, 0xaa)},
            std::vector<QRgb>{qRgb(0x11, 0, 0x22), qRgb(0x22, 0x11, 0x33), qRgb(0x44, 0x33, 0x66),
                              qRgb(0x77, 0x66, 0x88), qRgb(0xcc, 0xbb, 0xdd)}},
        VisualTheme{
            "Emerald",
            {std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x22, 0x11), qRgb(0, 0x55, 0x22),
                               qRgb(0, 0xaa, 0x44), qRgb(0x66, 0xee, 0x88), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x22, 0x22), qRgb(0, 0x44, 0x44),
                               qRgb(0, 0x88, 0x88), qRgb(0x44, 0xcc, 0xcc), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x22, 0x33, 0), qRgb(0x55, 0x66, 0),
                               qRgb(0x99, 0xcc, 0x22), qRgb(0xdd, 0xee, 0x88), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x33, 0x22, 0), qRgb(0x66, 0x44, 0),
                               qRgb(0xaa, 0x77, 0x22), qRgb(0xdd, 0xaa, 0x55), qRgb(0xff, 0xee, 0xdd)}},
            std::vector<QRgb>{qRgb(0, 0x1a, 0x11), qRgb(0, 0x33, 0x22), qRgb(0, 0x66, 0x44),
                              qRgb(0, 0xaa, 0x66), qRgb(0x44, 0xdd, 0x77), qRgb(0xbb, 0xee, 0x66),
                              qRgb(0xff, 0xee, 0x88), qRgb(0xff, 0xcc, 0x44), qRgb(0xaa, 0x77, 0x22),
                              qRgb(0x22, 0x77, 0x55), qRgb(0, 0x33, 0x22), qRgb(0, 0x1a, 0x11)},
            std::vector<QRgb>{qRgb(0, 0x10, 0x10), qRgb(0, 0x22, 0x22), qRgb(0, 0x44, 0x33),
                              qRgb(0x11, 0x66, 0x55), qRgb(0x33, 0xaa, 0x77), qRgb(0xff, 0xee, 0xaa)},
            std::vector<QRgb>{qRgb(0, 0x10, 0x10), qRgb(0, 0x22, 0x22), qRgb(0, 0x33, 0x22),
                              qRgb(0, 0x44, 0x33), qRgb(0, 0x66, 0x44), qRgb(0, 0x88, 0x55)},
            std::vector<QRgb>{qRgb(0x11, 0x33, 0x22), qRgb(0x22, 0x66, 0x44), qRgb(0x44, 0xaa, 0x77),
                              qRgb(0xaa, 0xdd, 0xaa), qRgb(0xff, 0xff, 0xdd)},
            std::vector<QRgb>{qRgb(0x11, 0x22, 0x11), qRgb(0x22, 0x44, 0x33), qRgb(0x44, 0x77, 0x66),
                              qRgb(0x77, 0xbb, 0x99), qRgb(0xbb, 0xee, 0xcc), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0, 0x33, 0x22), qRgb(0, 0x77, 0x44), qRgb(0, 0xbb, 0x66),
                              qRgb(0x66, 0xdd, 0x66), qRgb(0xcc, 0xdd, 0x66), qRgb(0xff, 0xee, 0x88),
                              qRgb(0xff, 0xaa, 0x55), qRgb(0x22, 0x88, 0x66), qRgb(0, 0x33, 0x22)},
            std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0, 0x11, 0x11), qRgb(0, 0x22, 0x22),
                              qRgb(0, 0x44, 0x33), qRgb(0x11, 0x66, 0x55), qRgb(0x44, 0x99, 0x77),
                              qRgb(0xaa, 0xee, 0xaa), qRgb(0xff, 0xff, 0xcc)},
            std::vector<QRgb>{qRgb(0x44, 0x55, 0x55), qRgb(0x66, 0x77, 0x77),
                              qRgb(0x99, 0xaa, 0xaa), qRgb(0xcc, 0xdd, 0xdd), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x55, 0x44, 0x22), qRgb(0x88, 0x66, 0x33),
                              qRgb(0xbb, 0x88, 0x44), qRgb(0xdd, 0xaa, 0x55), qRgb(0xff, 0xee, 0xaa)},
            std::vector<QRgb>{qRgb(0, 0x11, 0x11), qRgb(0x11, 0x22, 0x22), qRgb(0x22, 0x44, 0x44),
                              qRgb(0x55, 0x77, 0x66), qRgb(0xbb, 0xdd, 0xcc)}},
        VisualTheme{
            "Violet Dusk",
            {std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x22, 0, 0x33), qRgb(0x55, 0, 0x66),
                               qRgb(0x99, 0x33, 0xcc), qRgb(0xdd, 0x88, 0xff), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x11, 0, 0x44), qRgb(0x33, 0x22, 0xaa),
                               qRgb(0x66, 0x44, 0xee), qRgb(0xaa, 0x99, 0xff), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x33, 0, 0x22), qRgb(0x66, 0, 0x44),
                               qRgb(0xaa, 0x22, 0x66), qRgb(0xee, 0x66, 0xaa), qRgb(0xff, 0xff, 0xff)},
             std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x33, 0x22, 0), qRgb(0x66, 0x55, 0),
                               qRgb(0xaa, 0x88, 0), qRgb(0xee, 0xcc, 0x55), qRgb(0xff, 0xff, 0xdd)}},
            std::vector<QRgb>{qRgb(0x11, 0, 0x22), qRgb(0x33, 0, 0x55), qRgb(0x66, 0, 0x88),
                              qRgb(0xaa, 0x33, 0xbb), qRgb(0xdd, 0x66, 0x99), qRgb(0xff, 0x99, 0x77),
                              qRgb(0xff, 0xee, 0xaa), qRgb(0xff, 0xcc, 0x66), qRgb(0xaa, 0x55, 0xcc),
                              qRgb(0x55, 0x22, 0xaa), qRgb(0x22, 0, 0x66), qRgb(0x11, 0, 0x22)},
            std::vector<QRgb>{qRgb(0x0a, 0, 0x18), qRgb(0x1a, 0, 0x33), qRgb(0x33, 0, 0x55),
                              qRgb(0x66, 0x11, 0x77), qRgb(0xaa, 0x33, 0x99), qRgb(0xee, 0x88, 0xbb)},
            std::vector<QRgb>{qRgb(0x0a, 0, 0x18), qRgb(0x1a, 0, 0x33), qRgb(0x2a, 0, 0x44),
                              qRgb(0x44, 0, 0x66), qRgb(0x55, 0, 0x88), qRgb(0x66, 0x11, 0xaa)},
            std::vector<QRgb>{qRgb(0x22, 0, 0x33), qRgb(0x44, 0, 0x66), qRgb(0x88, 0x33, 0xaa),
                              qRgb(0xcc, 0x77, 0xdd), qRgb(0xff, 0xbb, 0xee), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x1a, 0x11, 0x22), qRgb(0x33, 0x22, 0x44), qRgb(0x55, 0x44, 0x77),
                              qRgb(0x88, 0x77, 0xaa), qRgb(0xbb, 0xaa, 0xcc), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x22, 0, 0x44), qRgb(0x55, 0, 0xaa), qRgb(0xaa, 0x22, 0xcc),
                              qRgb(0xee, 0x44, 0x88), qRgb(0xff, 0xaa, 0x66), qRgb(0xff, 0xee, 0xaa),
                              qRgb(0xee, 0x88, 0xcc), qRgb(0x88, 0x44, 0xdd), qRgb(0x22, 0, 0x44)},
            std::vector<QRgb>{qRgb(0, 0, 0), qRgb(0x0a, 0, 0x18), qRgb(0x1a, 0, 0x33),
                              qRgb(0x33, 0, 0x55), qRgb(0x66, 0x11, 0x77), qRgb(0xaa, 0x33, 0x99),
                              qRgb(0xdd, 0x77, 0xbb), qRgb(0xff, 0xdd, 0xaa)},
            std::vector<QRgb>{qRgb(0x55, 0x44, 0x66), qRgb(0x77, 0x66, 0x88),
                              qRgb(0xaa, 0x99, 0xbb), qRgb(0xdd, 0xcc, 0xdd), qRgb(0xff, 0xff, 0xff)},
            std::vector<QRgb>{qRgb(0x55, 0x44, 0x22), qRgb(0x88, 0x66, 0x33),
                              qRgb(0xbb, 0x88, 0x44), qRgb(0xdd, 0xaa, 0x55), qRgb(0xff, 0xee, 0xbb)},
            std::vector<QRgb>{qRgb(0x11, 0, 0x22), qRgb(0x22, 0x11, 0x33), qRgb(0x44, 0x33, 0x66),
                              qRgb(0x77, 0x66, 0x99), qRgb(0xcc, 0xbb, 0xee)}},
    };
    return themes;
}

struct VisualizerCursor {
    bool active = false;
    void hide() {
        if (!active) {
            QGuiApplication::setOverrideCursor(Qt::BlankCursor);
            active = true;
        }
    }
    void restore() {
        if (active) {
            QGuiApplication::restoreOverrideCursor();
            active = false;
        }
    }
    ~VisualizerCursor() { restore(); }
};

class TrackOverlay {
    QString text;
    QElapsedTimer clock;
    bool manual = false;

  public:
    void toggle(int mode) {
        if (mode == 1 || text.isEmpty())
            return;
        if (clock.isValid() && clock.elapsed() < (manual ? 5000 : 6400)) {
            clock.invalidate();
            manual = false;
        } else {
            manual = true;
            clock.start();
        }
    }
    void refresh(const QString &label, int mode) {
        if (label == text)
            return;
        text = label;
        manual = manual && !text.isEmpty() && clock.isValid() && clock.elapsed() < 5000;
        if (!text.isEmpty() && (mode == 0 || manual))
            clock.start();
        else
            clock.invalidate();
    }
    bool visible(int mode) const {
        return !text.isEmpty() && (mode == 1 ||
            (clock.isValid() && clock.elapsed() < (manual ? 5000 : 6400)));
    }
    void draw(QPainter &p, int mode, int width, int height) const {
        if (!visible(mode))
            return;
        p.save();
        if (mode != 1)
            p.setOpacity(qBound(0., ((manual ? 5000 : 6400) - clock.elapsed()) / 900., 1.));
        QFont font("monospace");
        font.setPixelSize(qMax(16, height / 26));
        font.setBold(true);
        p.setFont(font);
        const QFontMetrics fm(font);
        const int margin = qMax(16, height / 30);
        const QString shown = fm.elidedText(text, Qt::ElideRight, width - margin * 4);
        const QRect box(margin, height - fm.height() - margin * 3,
                        fm.horizontalAdvance(shown) + margin * 2, fm.height() + margin);
        p.fillRect(box, QColor(0, 0, 0, 180));
        p.setPen(Qt::white);
        p.drawText(box.adjusted(margin, 0, -margin, 0), Qt::AlignVCenter | Qt::AlignLeft, shown);
        p.restore();
    }
};

struct VisualizerSettings {
    int engine = 1;
    int effect = 0;
    int overlay = 0;
    int interval = 15;
    QString preset;
};

static QStringList projectMPresetCandidates() {
    const QString appDir = QCoreApplication::applicationDirPath();
    return {
        QDir(appDir).absoluteFilePath("visualizers/projectm"),
        QDir(appDir).absoluteFilePath("../visualizers/projectm"),
        QDir(appDir).absoluteFilePath("../resources/visualizers/projectm"),
        QDir(appDir).absoluteFilePath("../share/hippoplayer/visualizers/projectm"),
        QDir(appDir).absoluteFilePath("../Resources/visualizers/projectm"),
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
            "/visualizers/projectm",
        QDir::current().absoluteFilePath("build/visualizers/projectm"),
        "/usr/share/projectM"};
}

// Self-contained Amiga-style full-screen demoscene renderer. Effects draw into
// an indexed low-resolution framebuffer whose height follows the display aspect
// ratio, using a small 12-bit RGB palette, stepped colour ramps and palette
// cycling. The frame is scaled nearest-neighbour to the full screen so pixels
// stay chunky and colours stay banded like OCS/ECS/AGA.
class VisualizerWindow : public QWidget {
    int VW = 320;
    int VH = 180;
    struct Star {
        double x = 0, y = 0, z = 1;
        bool gold = false;
    };
    struct SkyStar {
        double x = 0, v = 0, phase = 0, speed = 1, base = 1;
    };

    VisualizerSettings config;
    std::function<QByteArray()> takePcm;
    std::function<QString()> nowPlaying;
    std::function<void()> togglePause;
    std::function<void(int)> effectChanged;
    QTimer timer;
    QImage frame;
    double lowFilter = 0, midFilter = 0;
    double openingTime = 0;
    int availableEffects = effectCount();
    WinterMotion winter;
    QElapsedTimer calendarCheck;
    double bass = 0, mid = 0, high = 0, level = 0;
    double bassSmooth = 0, midSmooth = 0, highSmooth = 0;
    double phase = 0, beatFlash = 0;
    double softEnergy = 0, pulse = 0;
    double colorCycleTime = 0, colorCycleEnvelope = 0, colorCyclePhase = 0;
    double plasmaScroll = 0, checkerScroll = 0, starFloorScroll = 0, rotoColorShift = 0;
    double animSpeed = 1.0, copperSpeed = 1.3, colorCycleStrength = 1.0;
    struct CopperOrbit {
        double phase, speed, offset, width;
    };
    std::array<CopperOrbit, 4> orbits{};
    double innerRotation = 0;
    int paletteTheme = 0;
    VisualTheme randomPalette{};
    int randomPaletteStyle = -1;
    static inline bool randomPaletteHintShown = false;
    double frameDt = 1.0 / 60.0;
    double frameElapsed = frameDt;
    QElapsedTimer frameClock;
    int currentEffect = 0;
    double effectTime = 0;
    TrackOverlay trackOverlay;
    QString noticeText;
    QElapsedTimer noticeClock;
    std::array<Star, 280> stars{};
    std::array<SkyStar, 420> skyStars{};
    std::array<short, 4096> vizPcm{};
    VisualizerCursor cursor;
    std::vector<double> spectrumLevels;
    std::vector<double> spectrumPeaks;
    double spectrumEnergy = 0;
    std::mt19937 rng{0x48495050u};
    bool sceneReady = false;
    QElapsedTimer sceneSeedClock;
    double copperRadius = .36, copperBend = .012, copperCentre = .5;
    double innerRadius = .15, innerSpacing = std::numbers::pi;
    enum class SpectrumStyle { Solid, Segmented, Striped, Gradient, Count };
    SpectrumStyle spectrumStyle = SpectrumStyle::Solid;
    double spectrumFill = .72, spectrumHeight = .94;
    double spectrumPeriod = 30., spectrumPhase = 0., spectrumDriftOffset = 0.;
    struct PlasmaPath {
        double x, y, radius, speed, offset;
    };
    std::array<PlasmaPath, 4> plasmaPaths{};
    double checkerHorizon = .46, checkerCentre = .5, checkerTiles = 1.4, checkerRate = 1.8;
    int checkerStarCount = 0;
    int rotoMotif = 0;
    double rotoRate = 1, rotoZoom = .55;
    double starHorizon = .60, starSunX = .68, starSunRadius = .155;
    double starCentre = .50, starFlightRate = .45, starGridWidth = .055;

    const VisualTheme &activePalette() const {
        const auto &themes = visualThemes();
        return paletteTheme == int(themes.size()) ? randomPalette : themes.at(paletteTheme);
    }

    void generateRandomPalette() {
        auto *source = QRandomGenerator::global();
        struct Hues { int shadow, body, glint; };
        struct PaletteStyle {
            int sky;
            std::array<Hues, 4> accents;
        };
        // Tropical water, foliage, plumage and fish. These are hue regions;
        // each roll varies their placement, saturation and brightness.
        static constexpr std::array styles{
            PaletteStyle{207, {{{224, 189, 170}, {345, 23, 53}, {262, 225, 192}, {152, 120, 78}}}},
            PaletteStyle{278, {{{153, 113, 72}, {340, 16, 43}, {266, 311, 348}, {9, 44, 61}}}},
            PaletteStyle{230, {{{275, 232, 184}, {252, 289, 328}, {350, 29, 59}, {290, 344, 18}}}},
            PaletteStyle{183, {{{202, 169, 139}, {156, 100, 58}, {258, 213, 176}, {325, 10, 47}}}},
        };
        const int previous = randomPaletteStyle;
        randomPaletteStyle = source->bounded(int(styles.size()) - (previous >= 0 ? 1 : 0));
        if (previous >= 0 && randomPaletteStyle >= previous)
            ++randomPaletteStyle;
        const auto &style = styles[randomPaletteStyle];
        const int shift = source->bounded(-9, 10);
        auto ink = [&](int hue, int saturation, int value) {
            return QColor::fromHsv((hue + shift + 360) % 360, saturation, value).rgb();
        };
        auto ramp = [&](int hue, std::initializer_list<int> values) {
            const int saturation = source->bounded(194, 251);
            std::vector<QRgb> colours;
            colours.reserve(values.size());
            for (int value : values)
                colours.push_back(ink(hue, saturation, value));
            return colours;
        };
        auto accents = style.accents;
        for (int i = int(accents.size()) - 1; i > 0; --i)
            std::swap(accents[i], accents[source->bounded(i + 1)]);
        for (auto &hue : accents) {
            hue.shadow += source->bounded(-9, 10);
            hue.body += source->bounded(-12, 13);
            hue.glint += source->bounded(-6, 7);
        }

        auto cycle = [&](int first, int direction) {
            std::vector<QRgb> colours{ink(style.sky, 238, source->bounded(35, 95))};
            for (int i = 0; i < int(accents.size()); ++i) {
                const auto &hue = accents[(first + direction * i + int(accents.size())) % accents.size()];
                colours.push_back(ink(hue.body, source->bounded(215, 256), source->bounded(203, 256)));
                colours.push_back(ink(hue.glint, source->bounded(177, 235), 255));
            }
            colours.push_back(colours[0]);
            return colours;
        };
        randomPalette.name = "Random";
        for (size_t i = 0; i < accents.size(); ++i) {
            const auto &hue = accents[i];
            // Keep the black background and dark rim, but make the body and
            // the broad highlight vivid. Only the specular tip is pale.
            randomPalette.bars[i] = {qRgb(0, 0, 0), ink(hue.shadow, 244, 115),
                                     ink(hue.body, source->bounded(220, 256), 240),
                                     ink(hue.glint, source->bounded(185, 241), 255),
                                     ink(hue.glint, source->bounded(80, 145), 255)};
        }
        randomPalette.plasma = cycle(0, 1);
        randomPalette.roto = cycle(source->bounded(4), -1);
        randomPalette.checkerSky = ramp(style.sky, {10, 24, 46, 74, 113, 161});
        randomPalette.checkerDark = ramp(accents[0].shadow, {14, 26, 48, 71});
        randomPalette.checkerLight = ramp(accents[1].glint, {123, 169, 214, 255});
        randomPalette.checkerStars = ramp(accents[2].glint, {100, 170, 223, 255});
        randomPalette.starSky = ramp(style.sky, {0, 15, 32, 54, 80, 115});
        randomPalette.starSilver = ramp(accents[2].glint, {80, 151, 218, 255});
        randomPalette.starGold = ramp(accents[3].glint, {100, 180, 236, 255});
        randomPalette.starGrid = ramp(accents[0].glint, {34, 85, 147, 205, 255});
    }

    void initializeScene(const QByteArray &pcm) {
        const auto excerpt = QByteArrayView(pcm).last(qMin<qsizetype>(pcm.size(), 2048));
        const quint32 fingerprint = excerpt.isEmpty() ? 0u : qChecksum(excerpt);
        const quint32 seed = QRandomGenerator::global()->generate() ^
                             (fingerprint * 0x9e3779b9u);
        QRandomGenerator scene(seed);
        auto vary = [&scene](double low, double high) {
            return low + (high - low) * scene.generateDouble();
        };
        rng.seed(scene.generate());
        winter.scenerySeed = scene.generate();
        animSpeed = vary(.65, 1.);
        copperSpeed = vary(1.14, 1.58);
        colorCycleStrength = vary(.70, 1.15);
        phase = vary(0., 60.);
        innerRotation = vary(0., 2 * std::numbers::pi);
        copperRadius = vary(.32, .39);
        copperCentre = vary(.46, .54);
        copperBend = vary(.004, .028);
        innerRadius = vary(.10, copperRadius - .18);
        innerSpacing = vary(2.35, 3.93);
        checkerScroll = vary(0., 2.);
        starFloorScroll = vary(0., 2.);
        for (int i = 0; i < 4; ++i) {
            orbits[i] = {i * std::numbers::pi / 2 + vary(-.17, .17),
                         vary(.40, 1.05), vary(0., 2 * std::numbers::pi), vary(.58, 1.3)};
        }
        spectrumStyle = SpectrumStyle(scene.bounded(int(SpectrumStyle::Count)));
        spectrumFill = vary(.65, .82);
        spectrumHeight = vary(.89, .97);
        spectrumPeriod = vary(20., 40.);
        spectrumPhase = vary(.12, .36) * 2 * std::numbers::pi;
        spectrumDriftOffset = vary(0., 2 * std::numbers::pi);
        paletteTheme = scene.bounded(int(visualThemes().size()));
        for (auto &path : plasmaPaths)
            path = {vary(.23, .86), vary(.18, .52), vary(.16, .37), vary(.44, .99), vary(0., 6.28)};
        checkerHorizon = vary(.36, .55);
        checkerCentre = vary(.32, .68);
        checkerTiles = vary(.85, 1.82);
        checkerRate = vary(1.15, 2.35);
        checkerStarCount = scene.bounded(190, int(skyStars.size()) + 1);
        rotoMotif = scene.bounded(3);
        rotoRate = vary(.62, 1.22) * (scene.bounded(2) ? 1 : -1);
        rotoZoom = vary(.14, .8);
        starHorizon = vary(.53, .67);
        starSunX = vary(.16, .84);
        starSunRadius = vary(.096, .20);
        starCentre = vary(.27, .73);
        starFlightRate = vary(.31, .62);
        starGridWidth = vary(.035, .07);
        initStars();
        sceneReady = true;
    }

    static QRgb amigaColour(double r, double g, double b) {
        auto nibble = [](double v) {
            const int n = qBound(0, int(std::lround(qBound(0.0, v, 1.0) * 15.0)), 15);
            return n * 17;
        };
        return qRgb(nibble(r), nibble(g), nibble(b));
    }
    static void buildRamp(std::array<QRgb, 64> &palette, int start, int count,
                          const std::vector<QRgb> &list) {
        if (list.size() < 2 || count < 1)
            return;
        for (int i = 0; i < count && start + i < 64; ++i) {
            const double pos = double(i) * (list.size() - 1) / qMax(1, count - 1);
            const int a = qMin(int(pos), int(list.size()) - 2);
            const double f = pos - a;
            const QRgb ca = list[a], cb = list[a + 1];
            palette[start + i] = amigaColour(
                (qRed(ca) + (qRed(cb) - qRed(ca)) * f) / 255.0,
                (qGreen(ca) + (qGreen(cb) - qGreen(ca)) * f) / 255.0,
                (qBlue(ca) + (qBlue(cb) - qBlue(ca)) * f) / 255.0);
        }
    }
    void applyPalette(const std::array<QRgb, 64> &palette) {
        QList<QRgb> table;
        table.reserve(64);
        const double hueShift =
            colorCycleEnvelope * 52.0 * colorCycleStrength * std::sin(colorCyclePhase);
        for (QRgb c : palette) {
            if (std::abs(hueShift) > 0.01) {
                const QColor source = QColor::fromRgb(c);
                int h = 0, s = 0, v = 0, a = 0;
                source.getHsv(&h, &s, &v, &a);
                if (s > 8 && h >= 0 && v > 0) {
                    const int shiftedHue = (h + int(std::lround(hueShift)) + 360) % 360;
                    const QColor shifted = QColor::fromHsv(shiftedHue, s, v);
                    table.append(amigaColour(shifted.red() / 255.0, shifted.green() / 255.0,
                                             shifted.blue() / 255.0));
                    continue;
                }
            }
            table.append(c);
        }
        frame.setColorTable(table);
    }
    void clearFrame(int index) {
        for (int y = 0; y < VH; ++y)
            std::fill_n(frame.scanLine(y), VW, uchar(index));
    }
    void drawLine(int x0, int y0, int x1, int y1, int index) {
        const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        for (;;) {
            if (unsigned(x0) < unsigned(VW) && unsigned(y0) < unsigned(VH))
                frame.scanLine(y0)[x0] = uchar(index);
            if (x0 == x1 && y0 == y1)
                break;
            const int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
    }
    void initStars() {
        std::uniform_real_distribution<double> xy(-1.7, 1.7), z(0.25, 4.2);
        std::uniform_int_distribution<int> tone(0, 1);
        for (auto &s : stars) {
            s.x = xy(rng);
            s.y = xy(rng);
            s.z = z(rng);
            s.gold = tone(rng) != 0;
        }
        std::uniform_real_distribution<double> sx(0.0, 1.0), sv(0.0, 0.98),
            phase(0.0, 6.2831853), speed(0.6, 1.9), base(0.55, 1.15);
        for (auto &s : skyStars) {
            s.x = sx(rng);
            s.v = sv(rng);
            s.phase = phase(rng);
            s.speed = speed(rng);
            s.base = base(rng);
        }
    }
    void updateSpectrumBands() {
        const int bars = qMax(1, VW / 5);
        if (int(spectrumLevels.size()) != bars) {
            spectrumLevels.assign(bars, 0.0);
            spectrumPeaks.assign(bars, 0.0);
        }
        const std::vector<double> target = spectrumBandLevels(vizPcm, bars);
        const double attack = 1.0 - std::exp(-frameDt / 0.025);
        const double release = 1.0 - std::exp(-frameDt / 0.18);
        double sum = 0;
        for (int i = 0; i < bars; ++i) {
            const double t = target[i];
            double &v = spectrumLevels[i];
            v += (t - v) * (t > v ? attack : release);
            if (v > spectrumPeaks[i])
                spectrumPeaks[i] = v;
            else
                spectrumPeaks[i] = qMax(v, spectrumPeaks[i] - frameDt * 0.45);
            sum += v;
        }
        spectrumEnergy = sum / bars;
    }
    void updateAudio() {
        frameElapsed = frameClock.isValid() ? frameClock.restart() / 1000.0 : 1.0 / 60.0;
        frameDt = qBound(0.001, frameElapsed, 0.05);
        const QByteArray chunk = takePcm ? takePcm() : QByteArray();
        if (!sceneReady && chunk.isEmpty() && sceneSeedClock.isValid() && sceneSeedClock.elapsed() < 125)
            return;
        if (!sceneReady)
            initializeScene(chunk);
        if (!chunk.isEmpty()) {
            const auto *samples = reinterpret_cast<const short *>(chunk.constData());
            const int n = chunk.size() / int(sizeof(short));
            const int keep = qMin(n & ~1, 4096);
            if (keep > 0) {
                std::move(vizPcm.begin() + keep, vizPcm.end(), vizPcm.begin());
                std::copy_n(samples + (n - keep), keep, vizPcm.end() - keep);
            }
            double sumB = 0, sumM = 0, sumH = 0, sumL = 0;
            int blocks = 0;
            for (int i = 0; i + 1 < n; i += 2) {
                const double x = (samples[i] + samples[i + 1]) / 65536.0;
                lowFilter += (x - lowFilter) * 0.025;
                const double residual = x - lowFilter;
                midFilter += (residual - midFilter) * 0.2;
                sumB += lowFilter * lowFilter;
                sumM += midFilter * midFilter;
                sumH += (residual - midFilter) * (residual - midFilter);
                sumL += x * x;
                blocks++;
            }
            if (blocks > 0) {
                bass = std::sqrt(sumB / blocks);
                mid = std::sqrt(sumM / blocks);
                high = std::sqrt(sumH / blocks);
                level = std::sqrt(sumL / blocks);
                if (openingTime < .35 && level > .001) {
                    const double dt = qMin(.35 - openingTime, blocks / 48000.);
                    openingTime += dt;
                    phase += dt * qMin(2., bass + 3 * mid + 5 * high);
                    for (int i = 0; i < 4; ++i) {
                        const double band = i < 2 ? bass : mid;
                        orbits[i].offset += dt * qMin(.5, band);
                        orbits[i].width += dt * qMin(.7, band * 2);
                    }
                }
            }
        } else {
            const int zeros = qMax(2, (int(frameDt * 48000.0) * 2) & ~1);
            const int len = qMin(zeros, 4096);
            std::move(vizPcm.begin() + len, vizPcm.end(), vizPcm.begin());
            std::fill(vizPcm.end() - len, vizPcm.end(), short(0));
            bass *= 0.97;
            mid *= 0.97;
            high *= 0.97;
            level *= 0.97;
        }
        const double oldBass = bassSmooth;
        bassSmooth += (bass - bassSmooth) * 0.3;
        midSmooth += (mid - midSmooth) * 0.3;
        highSmooth += (high - highSmooth) * 0.3;
        if (bassSmooth > oldBass * 1.18 + 0.015)
            beatFlash = 1.0;
        beatFlash *= 0.9;
        phase += frameDt * 1.2 * animSpeed;
        colorCycleTime += frameDt;
        const double cyclePos = std::fmod(colorCycleTime, 18.0);
        const double cycleTarget =
            (cyclePos > 3.0 && cyclePos < 11.0)
                ? std::sin((cyclePos - 3.0) / 8.0 * std::numbers::pi)
                : 0.0;
        colorCycleEnvelope +=
            (cycleTarget - colorCycleEnvelope) * qMin(1.0, frameDt * 1.8);
        colorCyclePhase += frameDt * 1.5 * animSpeed;
        updateSpectrumBands();
        const double bassAmp = qBound(0.0, bassSmooth * 5.0, 1.0);
        const double energyTarget = qBound(0.0, spectrumEnergy * 1.55, 1.0);
        softEnergy +=
            (energyTarget - softEnergy) * (1.0 - std::exp(-frameDt / 0.30));
        const double pulseTarget = qBound(0.0, std::max(beatFlash, bassAmp * 0.55), 1.0);
        const double attack = 1.0 - std::exp(-frameDt / 0.055);
        const double release = 1.0 - std::exp(-frameDt / 0.42);
        pulse += (pulseTarget - pulse) * (pulseTarget > pulse ? attack : release);
        pulse = qBound(0.0, pulse, 1.0);
    }

    void renderCopperBars(std::array<QRgb, 64> &palette) {
        const auto &theme = activePalette();
        const bool random = &theme == &randomPalette;
        for (int i = 0; i < 4; ++i)
            buildRamp(palette, i * 16, 16, theme.bars[i]);
        const double t = phase * copperSpeed;
        const int bars = qMax(1, int(spectrumLevels.size()));
        double bandAmp[5]{};
        for (int b = 0; b < 5; ++b) {
            const int lo = b * bars / 5;
            const int hi = qMax(lo + 1, (b + 1) * bars / 5);
            double peak = 0;
            for (int i = lo; i < hi && i < bars; ++i)
                peak = qMax(peak, spectrumLevels[i]);
            bandAmp[b] = qBound(0.0, peak, 1.0);
        }
        const int ramps[5] = {0, 1, 2, 3, 1};
        struct Bar {
            double centre, depth, radius;
            int ramp;
            double light;
        };
        constexpr int innerCount = 2;
        std::array<Bar, 4 + innerCount> barsByDepth;
        // A shared cylinder in the Y/Z plane. Bound angular variation so
        // neighbours stay on distinct lanes.
        const double rotation = .72 * t + .31 * std::sin(.43 * t) + .18 * std::sin(.79 * t);
        for (int i = 0; i < 4; ++i) {
            const auto &orbit = orbits[i];
            const double a = rotation + orbit.phase + .16 * std::sin(t * orbit.speed + orbit.offset);
            const double z = .5 + .5 * std::cos(a);
            const double e = bandAmp[i];
            const double width = .77 + .23 * std::sin(t * (.69 + .13 * i) + orbit.offset);
            const double radius = VH * qMin(.115, .014 + (.036 + .041 * z) * width * orbit.width + .024 * e);
            const double centre = VH * (copperCentre + copperRadius * std::sin(a));
            const double light = random ? .78 + .22 * z : .46 + .38 * z;
            barsByDepth[i] = {centre, z, radius, ramps[i], light + .22 * e + .08 * beatFlash};
        }
        // Integrate speed so a beat changes velocity without jumping position.
        // The inner rim stays inside the outer bore at every launch.
        innerRotation -= frameDt * animSpeed * (.85 + 1.65 * softEnergy + 1.4 * pulse);
        for (int i = 0; i < innerCount; ++i) {
            const double a = innerRotation + i * innerSpacing;
            const double depth = innerRadius * std::cos(a);
            const double z = .5 + .5 * std::cos(a);
            const double e = bandAmp[2 * i];
            const double radius = VH * (.016 + .021 * z + .020 * e);
            // Sort both pipes in the same depth coordinates.
            const double light = random ? .74 + .20 * z : .44 + .34 * z;
            barsByDepth[4 + i] = {VH * (copperCentre + innerRadius * std::sin(a)),
                                  .5 + depth / (2 * copperRadius), radius,
                                  (i + 2) % 4, light + .20 * e + .08 * beatFlash};
        }
        std::sort(barsByDepth.begin(), barsByDepth.end(),
                  [](const Bar &a, const Bar &b) { return a.depth < b.depth; });
        clearFrame(0);
        // Paint opaque spans back to front. Brightness never decides occlusion.
        const double rim = random ? .09 : 0.;
        const double bodyLight = random ? .90 : .84;
        const double specularLight = random ? .37 : .47;
        for (int x = 0; x < VW; ++x) {
            const double bend = VH * (copperBend + .01 * pulse) * std::sin(x * .018 + t);
            for (const auto &bar : barsByDepth) {
                const double inv = 1. / bar.radius;
                const double centre = bar.centre + bend;
                const int top = qMax(0, int(std::ceil(centre - bar.radius)));
                const int bottom = qMin(VH - 1, int(centre + bar.radius));
                for (int y = top; y <= bottom; ++y) {
                    const double v = (y - centre) * inv;
                    const double glow = 1 - std::abs(v);
                    const double glint = qMax(0., 1 - std::abs(v + .32) * 9);
                    const double level = (rim + bodyLight * glow + specularLight * glint) * bar.light;
                    frame.scanLine(y)[x] = uchar(bar.ramp * 16 + qBound(1, int(level * 15 + .5), 15));
                }
            }
        }
    }
    void renderVerticalBars(std::array<QRgb, 64> &palette) {
        const auto &theme = activePalette();
        for (int i = 0; i < 4; ++i)
            buildRamp(palette, i * 16, 16, theme.bars[i]);
        clearFrame(0);
        const int bars = qMax(1, VW / 5);
        const int bandCount = int(spectrumLevels.size());
        if (bandCount == 0)
            return;

        constexpr double turn = 2 * std::numbers::pi;
        spectrumPhase = std::fmod(spectrumPhase + turn * qMin(frameElapsed, .25) / spectrumPeriod, turn);
        const int span = qBound(qCeil(.60 * VW),
                                qRound(VW * (.80 - .20 * std::cos(spectrumPhase))), VW);
        // The drift is bounded by the space left on either side of the spectrum.
        const int left = qRound((VW - span) * (.5 + .45 * std::sin(spectrumPhase + spectrumDriftOffset)));
        const double maxHeight = VH * spectrumHeight;
        for (int i = 0; i < bars; ++i) {
            const int band = i * (bandCount - 1) / qMax(1, bars - 1);
            const double level = spectrumLevels[band], peak = spectrumPeaks[band];
            const int height = qBound(0, qRound(level * maxHeight), VH);
            const int peakTop = VH - qBound(0, qRound(peak * maxHeight), VH);
            const int ramp = (i / 4) % 4 * 16;
            const int slot = i * span / bars;
            const int slotWidth = (i + 1) * span / bars - slot;
            const int barWidth = qMax(1, qRound(slotWidth * spectrumFill));
            const int x = left + slot + (slotWidth - barWidth) / 2;
            const int gradientHeight = qMax(1, height - 1);
            for (int y = 0; y < height; ++y) {
                if (spectrumStyle == SpectrumStyle::Segmented && y % 6 == 5)
                    continue;
                int shade = 12;
                if (spectrumStyle == SpectrumStyle::Gradient)
                    shade = 5 + 9 * y / gradientHeight;
                else if (spectrumStyle == SpectrumStyle::Striped && (y / 2) % 2)
                    shade = 7;
                std::fill_n(frame.scanLine(VH - 1 - y) + x, barWidth, uchar(ramp + shade));
            }
            if (peak > level + .008 && peakTop < VH)
                for (int y = peakTop; y < qMin(VH, peakTop + 2); ++y)
                    std::fill_n(frame.scanLine(y) + x, barWidth, uchar(ramp + 15));
        }
    }
    void renderPlasma(std::array<QRgb, 64> &palette) {
        buildRamp(palette, 0, 32, activePalette().plasma);
        // Lava-lamp blobs drift slowly; music mostly pulses their colour and
        // brightness rather than making the motion frantic.
        const double lift = 0.10 * pulse;
        if (lift > 0.005) {
            for (int i = 0; i < 32; ++i) {
                const QRgb c = palette[i];
                palette[i] = amigaColour((qRed(c) + (255 - qRed(c)) * lift) / 255.0,
                                         (qGreen(c) + (255 - qGreen(c)) * lift) / 255.0,
                                         (qBlue(c) + (255 - qBlue(c)) * lift) / 255.0);
            }
        }
        const double t = phase * 0.27;
        const double bassAmp = qBound(0.0, bassSmooth * 5.0, 1.0);
        plasmaScroll += frameDt * (0.85 + softEnergy * 0.07) * animSpeed;
        const double scroll = plasmaScroll;
        const double cx = VW * 0.5, cy = VH * 0.5;
        const double invH = 1.0 / double(VH);
        struct Blob {
            double x = 0, y = 0, invR2 = 1;
        };
        Blob blobs[4];
        for (int i = 0; i < 4; ++i) {
            const auto &path = plasmaPaths[i];
            blobs[i].x = std::sin(t * path.speed + path.offset) * path.x;
            blobs[i].y = std::cos(t * path.speed * .84 + path.offset * 1.27) * path.y;
            const double radius =
                (path.radius + 0.035 * std::sin(t * (0.5 + 0.13 * i) + path.offset)) *
                (1.0 + bassAmp * 0.04);
            blobs[i].invR2 = 1.0 / (2.0 * radius * radius);
        }
        const double colourShift = scroll + pulse * 2.0;
        // Gaussian blobs are separable. Evaluate exponentials per column
        // and row instead of four times per pixel.
        std::array<std::array<double, 5>, 320> columns;
        Q_ASSERT(VW <= int(columns.size()));
        for (int x = 0; x < VW; ++x) {
            const double nx = (x - cx) * invH;
            for (int i = 0; i < 4; ++i) {
                const double dx = nx - blobs[i].x;
                columns[x][i] = std::exp(-dx * dx * blobs[i].invR2);
            }
            columns[x][4] = .14 * std::sin(nx * 4.0 + t * .9);
        }
        for (int y = 0; y < VH; ++y) {
            uchar *line = frame.scanLine(y);
            const double ny = (y - cy) * invH;
            double row[5];
            for (int i = 0; i < 4; ++i) {
                const double dy = ny - blobs[i].y;
                row[i] = std::exp(-dy * dy * blobs[i].invR2);
            }
            row[4] = std::cos(ny * 4.4 - t * .7);
            for (int x = 0; x < VW; ++x) {
                double v = 0;
                for (int i = 0; i < 5; ++i)
                    v += columns[x][i] * row[i];
                const double bands = v * (6.8 + softEnergy * 0.2);
                int index = int(std::floor(bands + colourShift));
                index = ((index % 32) + 32) % 32;
                line[x] = uchar(index);
            }
        }
    }
    void renderCheckerFloor(std::array<QRgb, 64> &palette) {
        const auto &theme = activePalette();
        buildRamp(palette, 0, 16, theme.checkerSky);
        buildRamp(palette, 16, 8, theme.checkerDark);
        buildRamp(palette, 24, 8, theme.checkerLight);
        buildRamp(palette, 32, 8, theme.checkerStars);
        const double t = phase;
        const double bassAmp = qBound(0.0, bassSmooth * 5.0, 1.0);
        const int horizon = qBound(int(VH * 0.32),
                                   int(VH * (checkerHorizon + 0.02 * std::sin(t * 0.45))),
                                   int(VH * 0.60));
        checkerScroll += frameDt * (checkerRate + bassAmp * 0.8) * animSpeed;
        const double cx = VW * checkerCentre;
        const double sway = std::sin(t * 0.35) * 0.25;
        for (int y = 0; y < VH; ++y) {
            uchar *line = frame.scanLine(y);
            if (y < horizon) {
                const double f = double(y) / qMax(1, horizon);
                const int sky = qBound(0, int(std::pow(f, 1.7) * 15.0), 15);
                std::fill_n(line, VW, uchar(sky));
                continue;
            }
            const double dy = double(y - horizon) / qMax(1, VH - 1 - horizon);
            const double z = 2.4 / (0.12 + dy * 2.2);
            const double wz = z * 1.1 + checkerScroll;
            const int shade = qBound(0, int((0.15 + dy * 0.85) * 7.0), 7);
            const int cellZ = int(std::floor(wz * checkerTiles));
            const double dx = z * 2.0 * checkerTiles / VH;
            const double start = sway * checkerTiles - cx * dx;
            for (int x = 0; x < VW; ++x) {
                const int cellX = int(std::floor(start + x * dx));
                const bool light = ((cellX + cellZ) & 1) != 0;
                line[x] = uchar((light ? 24 : 16) + shade);
            }
        }
        const double highAmp = qBound(0.0, highSmooth * 8.0, 1.0);
        const double midAmp = qBound(0.0, midSmooth * 6.0, 1.0);
        for (int i = 0; i < checkerStarCount; ++i) {
            const auto &s = skyStars[i];
            const double drift = s.x + t * (0.008 + 0.009 * s.speed);
            const int sx = int((drift - std::floor(drift)) * VW);
            const int sy = qBound(0, int(s.v * qMax(1, horizon - 2)), horizon - 1);
            const double rate = 1.0 + s.speed * (0.7 + highAmp * 2.8) + midAmp * 0.4;
            const double twinkle = 0.5 + 0.5 * std::sin(t * rate + s.phase);
            const double energy = 0.45 + highAmp * 0.85 + midAmp * 0.35 + beatFlash * 0.4;
            const double shine = qBound(0.0, s.base * (0.25 + 0.75 * twinkle) * energy, 1.0);
            const int level = qBound(1, int(std::lround(1.0 + shine * 6.0)), 7);
            const int index = 32 + level;
            frame.scanLine(sy)[sx] = uchar(index);
            if (level >= 5 && sx > 0 && sx + 1 < VW && sy > 0 && sy + 1 < horizon) {
                frame.scanLine(sy)[sx - 1] = frame.scanLine(sy)[sx + 1] = uchar(index - 3);
                frame.scanLine(sy - 1)[sx] = frame.scanLine(sy + 1)[sx] = uchar(index - 3);
            }
        }
    }
    void renderRotozoomer(std::array<QRgb, 64> &palette) {
        std::array<QRgb, 64> base{};
        buildRamp(base, 0, 32, activePalette().roto);
        const double energy = qBound(0.0, (spectrumEnergy - 0.08) / 0.55, 1.0);
        rotoColorShift += frameDt * (8.0 + energy * 24.0 + beatFlash * 6.0) * animSpeed;
        const int shift = ((int(std::floor(rotoColorShift)) % 32) + 32) % 32;
        for (int i = 0; i < 32; ++i)
            palette[i] = base[(i + shift) % 32];
        const double t = phase * rotoRate;
        const double bassAmp = qBound(0.0, bassSmooth * 5.0, 1.0);
        // A periodic relief map, sampled with one affine step per pixel.
        static const auto tiles = [] {
            std::array<std::array<uchar, 128 * 128>, 3> pixels{};
            for (int y = 0; y < 128; ++y) {
                for (int x = 0; x < 128; ++x) {
                    const double u = x * 6.283185307 / 128, v = y * 6.283185307 / 128;
                    const double relief = 9 * std::cos(u) * std::cos(v) +
                                          4 * std::sin(2 * u + std::sin(3 * v)) +
                                          2 * std::cos(4 * v - 2 * u);
                    const int index = y * 128 + x;
                    pixels[0][index] = uchar(16 + relief);
                    pixels[1][index] = uchar(16 + 9 * std::cos(2 * (u + v)) +
                                             6 * std::cos(2 * (u - v)));
                    pixels[2][index] = uchar(16 + 10 * std::cos(3 * u + 2 * std::sin(v)) +
                                             5 * std::sin(3 * v + std::cos(u)));
                }
            }
            return pixels;
        }();
        const auto &tile = tiles[rotoMotif];
        const double angle = 2.7 * std::sin(t * .37) + 1.1 * std::sin(t * .71);
        const double step = 128.0 / VH * std::exp(rotoZoom + 1.05 * std::sin(.58 * t)
                                                 + .25 * std::sin(.23 * t) - .18 * bassAmp);
        const double du = step * std::cos(angle), dv = step * std::sin(angle);
        const double cx = 128 + 70 * std::sin(.49 * t), cy = 128 + 90 * std::cos(.31 * t);
        for (int y = 0; y < VH; ++y) {
            uchar *line = frame.scanLine(y);
            double u = cx - VW * .5 * du - (y - VH * .5) * dv;
            double v = cy - VW * .5 * dv + (y - VH * .5) * du;
            for (int x = 0; x < VW; ++x, u += du, v += dv)
                line[x] = tile[(int(std::floor(v)) & 127) * 128 + (int(std::floor(u)) & 127)];
        }
    }
    void renderStarfield(std::array<QRgb, 64> &palette) {
        const auto &theme = activePalette();
        buildRamp(palette, 0, 16, theme.starSky);
        buildRamp(palette, 16, 8, theme.starSilver);
        buildRamp(palette, 24, 8, theme.starGold);
        buildRamp(palette, 32, 16, theme.starGrid);
        const double t = phase;
        const double bassAmp = qBound(0.0, bassSmooth * 5.0, 1.0);
        const int horizon = qBound(int(VH * 0.52), int(VH * (starHorizon + 0.012 * std::sin(t * 0.4))),
                                   int(VH * 0.68));
        clearFrame(0);
        const double sunR = VH * (starSunRadius + 0.012 * std::sin(t * 0.35) + pulse * 0.012);
        const int sunX = int(VW * starSunX);
        const int sunY = int(horizon - sunR * 0.18);
        const int radius = qMax(4, int(std::lround(sunR)));
        const double glow = qBound(0.0, pulse * 0.70 + softEnergy * 0.20, 1.0);
        const double haloInner = sunR * .72, haloOuter = sunR * 1.9;
        const double haloInner2 = haloInner * haloInner, haloOuter2 = haloOuter * haloOuter;
        const double invHaloWidth = 1.0 / (haloOuter - haloInner);
        const double haloStrength = (0.3 + pulse * 0.7) * 6.0;
        for (int y = 0; y < horizon; ++y) {
            uchar *line = frame.scanLine(y);
            const double f = double(y) / qMax(1, horizon - 1);
            const double baseSky = std::pow(f, 2.1) * 15.0 + glow * std::pow(f, 4.0) * 7.0;
            std::fill_n(line, VW, uchar(qBound(0, int(baseSky), 15)));
            if (glow <= .01 || std::abs(y - sunY) >= haloOuter)
                continue;
            const double dy = y - sunY;
            const double dy2 = dy * dy;
            for (int x = qMax(0, int(sunX - haloOuter)); x < qMin(VW, int(sunX + haloOuter + 1)); ++x) {
                const double dx = x - sunX;
                const double distance2 = dx * dx + dy2;
                if (distance2 <= haloInner2 || distance2 >= haloOuter2)
                    continue;
                const double k = (haloOuter - std::sqrt(distance2)) * invHaloWidth;
                line[x] = uchar(qBound(0, int(baseSky + k * k * haloStrength), 15));
            }
        }
        // Striped horizon sun. Its brightness and halo pulse with the music.
        const int sunTop = sunY - radius;
        const int stripeHeight = qMax(3, radius / 4);
        for (int y = qMax(0, sunTop); y < horizon && y <= sunY + radius; ++y) {
            const int dy = y - sunY;
            const int offset = y - sunTop;
            const double rowF = double(offset) / qMax(1, radius * 2);
            const double cut = rowF > 0.38 ? (rowF - 0.38) * 0.75 : 0.0;
            const double frac = double(offset % stripeHeight) / stripeHeight;
            if (cut > 0.0 && frac < cut)
                continue;
            const double vertical =
                qBound(0.0, 1.0 - double(dy + radius) / (2.0 * radius), 1.0);
            const double shine =
                qBound(0.0, 0.25 + vertical * 0.5 + pulse * 0.45 + softEnergy * 0.2, 1.0);
            const int level = qBound(1, int(std::lround(1.0 + shine * 6.0)), 7);
            const int halfWidth =
                int(std::sqrt(std::max(0.0, double(radius * radius - dy * dy))));
            const int x0 = qMax(0, sunX - halfWidth);
            const int x1 = qMin(VW - 1, sunX + halfWidth);
            if (x0 <= x1)
                std::fill_n(frame.scanLine(y) + x0, x1 - x0 + 1, uchar(24 + level));
        }
        const double speed = frameDt * (starFlightRate + bassAmp * 0.12 + pulse * 1.35) * animSpeed;
        const double focal = VH * 0.85;
        const double cx = VW * starCentre, cy = VH * 0.38;
        std::uniform_real_distribution<double> xy(-1.7, 1.7);
        std::uniform_int_distribution<int> tone(0, 1);
        for (auto &s : stars) {
            const double pz = s.z;
            s.z -= speed;
            if (s.z < 0.12) {
                s.x = xy(rng);
                s.y = xy(rng);
                s.z = 4.2;
                s.gold = tone(rng) != 0;
                continue;
            }
            const int x1 = int(cx + s.x / s.z * focal);
            const int y1 = int(cy + s.y / s.z * focal);
            const int x0 = int(cx + s.x / pz * focal);
            const int y0 = int(cy + s.y / pz * focal);
            if (x1 < -VW || x1 > VW * 2 || y1 < -VH || y1 > VH * 2)
                continue;
            const double bright = qBound(0.0, 1.0 - s.z / 4.3, 1.0);
            const double shine = qBound(0.0, bright * (0.78 + softEnergy * 0.35) +
                                                 pulse * (0.08 + bright * 0.35), 1.0);
            const int level = qBound(1, int(std::lround(1.0 + shine * 6.0)), 7);
            const int index = (s.gold ? 24 : 16) + level;
            if (y1 < horizon) {
                drawLine(x0, y0, x1, y1, index);
                if (level >= 6 && x1 >= 0 && x1 < VW && y1 >= 0 && y1 < horizon) {
                    uchar *line = frame.scanLine(y1);
                    if (x1 + 1 < VW)
                        line[x1 + 1] = uchar(index);
                    if (y1 + 1 < horizon)
                        frame.scanLine(y1 + 1)[x1] = uchar(index);
                    if (pulse > 0.45) {
                        const int flare = (s.gold ? 24 : 16) + qMax(1, level - 2);
                        if (x1 >= 2)
                            line[x1 - 2] = uchar(flare);
                        if (x1 + 2 < VW)
                            line[x1 + 2] = uchar(flare);
                        if (y1 >= 2)
                            frame.scanLine(y1 - 2)[x1] = uchar(flare);
                        if (y1 + 2 < horizon)
                            frame.scanLine(y1 + 2)[x1] = uchar(flare);
                    }
                }
            }
        }
        starFloorScroll += frameDt * (0.9 + bassAmp * 0.5) * animSpeed;
        const double floorCx = VW * starCentre;
        for (int y = horizon; y < VH; ++y) {
            uchar *line = frame.scanLine(y);
            const double dy = double(y - horizon) / qMax(1, VH - 1 - horizon);
            const double z = 2.0 / (0.08 + dy * 1.8);
            const double wz = z * 1.0 + starFloorScroll;
            const bool horizontal = std::abs(wz - std::round(wz)) < starGridWidth;
            const double wave = 0.5 + 0.5 * std::sin(dy * 18.0 - t * 2.6);
            const int shade =
                qBound(2, int(2.0 + dy * 11.0 + softEnergy * 1.5 +
                              pulse * (2.0 + 4.0 * wave * wave)), 14);
            if (horizontal) {
                std::fill_n(line, VW, uchar(32 + shade));
                continue;
            }
            const double dx = z * 2.0 / VH;
            for (int x = 0; x < VW; ++x) {
                const double wx = (x - floorCx) * dx;
                const double fx = std::abs(wx - std::round(wx));
                line[x] = uchar(fx < starGridWidth ? 32 + shade : 1);
            }
        }
    }
    void renderFrame() {
        if (frame.isNull() || !sceneReady)
            return;
        if (!calendarCheck.isValid() || calendarCheck.elapsed() >= 1000) {
            availableEffects = effectCount();
            calendarCheck.start();
            if (currentEffect >= availableEffects) {
                currentEffect = 0;
                config.effect = 0;
                effectTime = 0;
            }
        }
        int fx = currentEffect;
        if (config.effect == 0 || config.effect > availableEffects) {
            effectTime += frameDt;
            if (effectTime >= qMax(1, config.interval)) {
                effectTime = 0;
                currentEffect = (currentEffect + 1) % availableEffects;
                fx = currentEffect;
            }
        } else {
            fx = config.effect - 1;
            currentEffect = fx;
        }
        std::array<QRgb, 64> palette{};
        updateFrameSize(width(), height());
        if (fx == 6) {
            winter.advance(frameDt, pulse, midSmooth, softEnergy,
                           qBound(0.0, highSmooth * 8.0, 1.0));
            drawSnowscape(frame, phase, pulse, highSmooth, winter);
            return;
        }
        if (fx == 0)
            renderCopperBars(palette);
        else if (fx == 1)
            renderVerticalBars(palette);
        else if (fx == 2)
            renderPlasma(palette);
        else if (fx == 3)
            renderCheckerFloor(palette);
        else if (fx == 4)
            renderRotozoomer(palette);
        else
            renderStarfield(palette);
        applyPalette(palette);
    }
    void updateFrameSize(int w, int h) {
        const int newW = currentEffect == 3 || currentEffect == 6 ? 640 : 320;
        const auto format = currentEffect == 6 ? QImage::Format_RGB32 : QImage::Format_Indexed8;
        const int newH = qBound(newW / 4, int(std::lround(newW * double(qMax(1, h)) / qMax(1, w))),
                                newW * 500 / 320);
        if (!frame.isNull() && newW == VW && newH == VH && frame.format() == format)
            return;
        VW = newW;
        VH = newH;
        frame = QImage(VW, VH, format);
        frame.fill(0);
        if (format == QImage::Format_RGB32)
            return;
        std::array<QRgb, 64> black{};
        applyPalette(black);
    }
    void resizeEvent(QResizeEvent *e) override {
        QWidget::resizeEvent(e);
        updateFrameSize(width(), height());
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        if (frame.isNull())
            p.fillRect(rect(), Qt::black);
        else
            // Expand the small palette once, rather than looking up a colour
            // for every destination pixel on high-resolution displays.
            p.drawImage(rect(), frame.convertToFormat(QImage::Format_RGB32));
        if (!noticeText.isEmpty() && noticeClock.isValid() && noticeClock.elapsed() < 2400) {
            const qint64 elapsed = noticeClock.elapsed();
            double alpha = 1.0;
            if (elapsed > 2100)
                alpha = qMax(0.0, 1.0 - (elapsed - 2100) / 300.0);
            if (alpha > 0.01) {
                QFont font("monospace");
                font.setPixelSize(qMax(16, height() / 30));
                font.setBold(true);
                p.setFont(font);
                const QFontMetrics fm(font);
                const int margin = qMax(16, height() / 30);
                const QString shown = fm.elidedText(noticeText, Qt::ElideRight, width() - margin * 4);
                const QRect textRect = fm.boundingRect(shown);
                const QRect box(margin, margin, textRect.width() + margin * 2,
                                textRect.height() + margin);
                p.fillRect(box, QColor(0, 0, 0, int(170 * alpha)));
                p.setPen(QColor(255, 255, 255, int(240 * alpha)));
                p.drawText(box.adjusted(margin, 0, -margin, 0),
                           Qt::AlignVCenter | Qt::AlignLeft, shown);
            }
        }
        trackOverlay.draw(p, config.overlay, width(), height());
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_5) {
            close();
            return;
        }
        const bool next = e->key() == Qt::Key_Right;
        const bool prev = e->key() == Qt::Key_Left;
        if (next || prev) {
            currentEffect = (currentEffect + availableEffects + (next ? 1 : -1)) % availableEffects;
            config.effect = currentEffect + 1;
            effectTime = 0;
            if (effectChanged)
                effectChanged(config.effect);
            update();
            return;
        }
        if (e->key() == Qt::Key_T || e->key() == Qt::Key_A) {
            if (!e->isAutoRepeat())
                trackOverlay.toggle(config.overlay);
            return;
        }
        if (e->key() == Qt::Key_I) {
            noticeText = "Effect: " + visualizerEffectNames().value(currentEffect + 1) +
                         (config.effect == 0 ? " (Auto)" : "") + " - " +
                         (currentEffect == 6 ? QString("Winter") : QString(activePalette().name));
            noticeClock.restart();
            update();
            return;
        }
        if (e->key() == Qt::Key_X) {
            if (e->isAutoRepeat())
                return;
            const bool locking = config.effect == 0;
            config.effect = locking ? currentEffect + 1 : 0;
            effectTime = 0;
            if (effectChanged)
                effectChanged(config.effect);
            noticeText = locking ? "Locked: " + visualizerEffectNames().value(currentEffect + 1)
                                 : QStringLiteral("Unlocked: automatic cycling");
            noticeClock.restart();
            update();
            return;
        }
        if (e->key() == Qt::Key_C) {
            if (e->isAutoRepeat())
                return;
            const int randomIndex = int(visualThemes().size());
            const bool regenerate = e->modifiers() & Qt::ShiftModifier;
            if (currentEffect == 6) {
                noticeText = "Palette: Winter";
            } else if (regenerate) {
                if (paletteTheme != randomIndex)
                    return;
                generateRandomPalette();
                noticeText = "Palette: Random";
            } else {
                paletteTheme = (paletteTheme + 1) % (randomIndex + 1);
                if (paletteTheme == randomIndex && !randomPalette.name)
                    generateRandomPalette();
                if (paletteTheme == randomIndex && !std::exchange(randomPaletteHintShown, true))
                    noticeText = "Random palette - Shift+C to regenerate";
                else
                    noticeText = "Palette: " + QString(activePalette().name);
            }
            noticeClock.restart();
            update();
            return;
        }
        if (e->key() == Qt::Key_Space) {
            if (togglePause)
                togglePause();
            return;
        }
        QWidget::keyPressEvent(e);
    }

  public:
    VisualizerWindow(VisualizerSettings settings, QScreen *screen,
                     std::function<QByteArray()> pcm, std::function<QString()> label,
                     std::function<void()> pause, std::function<void(int)> onEffect,
                     bool waitForPcm = false)
        : config(settings), takePcm(std::move(pcm)), nowPlaying(std::move(label)),
          togglePause(std::move(pause)), effectChanged(std::move(onEffect)) {
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_DeleteOnClose, true);
        setFocusPolicy(Qt::StrongFocus);
        setWindowTitle("HippoPlayer Visualizer");
        setCursor(Qt::BlankCursor);
        if (config.effect > availableEffects)
            config.effect = 0;
        currentEffect = qMax(0, config.effect - 1);
        if (waitForPcm)
            sceneSeedClock.start();
        frameClock.start();
        if (screen)
            setGeometry(screen->geometry());
        updateFrameSize(width() > 1 ? width() : 16, height() > 1 ? height() : 9);
        timer.setTimerType(Qt::PreciseTimer);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!widgetIsExposed(*this)) {
                frameClock.restart();
                return;
            }
            updateAudio();
            const QString text = nowPlaying ? nowPlaying() : QString();
            trackOverlay.refresh(text, config.overlay);
            renderFrame();
            update();
        });
        timer.start(16);
    }
    void showEvent(QShowEvent *e) override {
        QWidget::showEvent(e);
        showFullScreen();
        cursor.hide();
        setFocus();
    }
    void closeEvent(QCloseEvent *e) override {
        cursor.restore();
        QWidget::closeEvent(e);
    }
};

#ifdef WITH_PROJECTM
#include <QOpenGLWindow>
#include <QOpenGLFunctions>
#include <QOpenGLContext>
#include <QOffscreenSurface>
#include <QOpenGLFramebufferObject>
#include <QSurfaceFormat>
#include "projectm_renderer.h"

class ProjectMGlVisualizerWindow : public QOpenGLWindow {
    ProjectMRenderer renderer;
    QSurfaceFormat requested;
    QMetaObject::Connection cleanup;
    std::function<QByteArray()> takePcm;
    std::function<QString()> nowPlaying;
    std::function<void()> togglePause;
    std::function<void(QString)> presetRemembered;
    std::function<void()> unavailable;
    QString preferredPreset;
    int presetInterval = 15;
    int overlayMode = 0;
    bool deleteOnClose = true;
    TrackOverlay trackOverlay;
    QString noticeText;
    QElapsedTimer noticeClock;
    bool failureNotified = false;
    QTimer timer;
    VisualizerCursor cursor;

  public:
    ProjectMGlVisualizerWindow(VisualizerSettings settings, QScreen *screen,
                               std::function<QByteArray()> pcm, std::function<QString()> label,
                               std::function<void()> pause,
                               std::function<void(QString)> remember = {},
                               std::function<void()> fallback = {})
        : QOpenGLWindow(QOpenGLWindow::NoPartialUpdate),
          takePcm(std::move(pcm)), nowPlaying(std::move(label)),
          togglePause(std::move(pause)), presetRemembered(std::move(remember)),
          unavailable(std::move(fallback)), preferredPreset(settings.preset),
          presetInterval(std::max(1, settings.interval)), overlayMode(settings.overlay) {
        QSurfaceFormat fmt;
        fmt.setRenderableType(QSurfaceFormat::OpenGL);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
#ifdef Q_OS_MACOS
        fmt.setVersion(4, 1);
#else
        fmt.setVersion(3, 3);
#endif
        fmt.setDepthBufferSize(24);
        fmt.setStencilBufferSize(8);
        fmt.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
        requested = fmt;
        setFormat(fmt);
        setFlags(Qt::Window | Qt::FramelessWindowHint);
        setTitle("HippoPlayer projectM Visualizer");
        setCursor(Qt::BlankCursor);
        qApp->installEventFilter(this);
        if (screen) {
            setScreen(screen);
            setGeometry(screen->geometry());
        }
        timer.setTimerType(Qt::PreciseTimer);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!isVisible() || (windowStates() & Qt::WindowMinimized) || !isExposed())
                return;
            update();
        });
        timer.start(16);
    }
    ~ProjectMGlVisualizerWindow() override {
        timer.stop();
        qApp->removeEventFilter(this);
        cursor.restore();
        releaseRenderer();
    }
    void releaseRenderer() {
        disconnect(cleanup);
        if (!renderer.active())
            return;
        if (context() && context()->isValid())
            makeCurrent();
        renderer.release();
        if (context() && QOpenGLContext::currentContext() == context())
            doneCurrent();
    }
    void setDeleteOnClose(bool enabled) { deleteOnClose = enabled; }
    bool projectMReady() const { return renderer.ready && !failureNotified; }
    void notifyFailure() {
        if (failureNotified)
            return;
        failureNotified = true;
        projectMLog("Window initialization or rendering failed");
        auto handler = unavailable;
        if (handler)
            QTimer::singleShot(0, this, [this, handler] {
                if (isVisible())
                    handler();
            });
    }
    void showNotice(const QString &text) {
        noticeText = text;
        noticeClock.restart();
    }
    void toggleTrack() { trackOverlay.toggle(overlayMode); }
    void togglePresetLock() {
        renderer.toggleLock(presetRemembered);
        showNotice(renderer.locked ? "Locked: " + presetName()
                                   : QStringLiteral("Unlocked: automatic cycling"));
    }
    bool isPresetLocked() const { return renderer.locked; }
    QString presetName() const { return renderer.name(); }
    void loadPresetIndex(int index) { renderer.select(index); }
    void selectPresetIndex(int i) { renderer.select(i); }
    void nextPreset(int delta) { renderer.next(delta); }
    QImage grabFrame() { return grabFramebuffer(); }
    QImage grabNativeFrame() {
        return screen() ? screen()->grabWindow(winId()).toImage() : QImage();
    }
    void initializeGL() override {
        cleanup = connect(context(), &QOpenGLContext::aboutToBeDestroyed,
                          this, &ProjectMGlVisualizerWindow::releaseRenderer,
                          Qt::DirectConnection);
        if (!renderer.initialize(context(), requested, size() * devicePixelRatio(),
                                 projectMPresetCandidates(), preferredPreset, 60))
            notifyFailure();
    }
    void resizeGL(int, int) override {}
    void paintGL() override {
        if (failureNotified || !renderer.active())
            return;
        // Qt supplies the actual device-pixel viewport, including fractional scaling.
        GLint viewport[4] = {};
        glGetIntegerv(GL_VIEWPORT, viewport);
        const QSize pixels(viewport[2], viewport[3]);
        if (pixels.isEmpty())
            return;
        if (!renderer.render(defaultFramebufferObject(), size(), pixels, presetInterval,
                             presetRemembered, takePcm())) {
            notifyFailure();
            return;
        }
        const QString text = nowPlaying ? nowPlaying() : QString();
        trackOverlay.refresh(text, overlayMode);
        if (trackOverlay.visible(overlayMode)) {
            QPainter painter(this);
            trackOverlay.draw(painter, overlayMode, width(), height());
        }
        if (!noticeText.isEmpty() && noticeClock.isValid() && noticeClock.elapsed() < 2400) {
            const qint64 elapsed = noticeClock.elapsed();
            double alpha = 1.0;
            if (elapsed > 2100)
                alpha = qMax(0.0, 1.0 - (elapsed - 2100) / 300.0);
            if (alpha > 0.01) {
                QPainter painter(this);
                QFont font("monospace");
                font.setPixelSize(qMax(16, height() / 30));
                font.setBold(true);
                painter.setFont(font);
                const QFontMetrics fm(font);
                const int margin = qMax(16, height() / 30);
                const QString shown =
                    fm.elidedText(noticeText, Qt::ElideRight, width() - margin * 4);
                const QRect textRect = fm.boundingRect(shown);
                const QRect box(margin, margin, textRect.width() + margin * 2,
                                textRect.height() + margin);
                painter.fillRect(box, QColor(0, 0, 0, int(170 * alpha)));
                painter.setPen(QColor(255, 255, 255, int(240 * alpha)));
                painter.drawText(box.adjusted(margin, 0, -margin, 0),
                                 Qt::AlignVCenter | Qt::AlignLeft, shown);
            }
        }
    }
    bool handleKey(QKeyEvent *e) {
        auto cyclePreset = [this](int delta) { renderer.next(delta); };
        if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_5) {
            close();
        } else if (e->key() == Qt::Key_Right) {
            cyclePreset(1);
        } else if (e->key() == Qt::Key_Left) {
            cyclePreset(-1);
        } else if (e->key() == Qt::Key_R) {
            cyclePreset(0);
        } else if (e->key() == Qt::Key_T || e->key() == Qt::Key_A) {
            if (!e->isAutoRepeat())
                toggleTrack();
        } else if (e->key() == Qt::Key_I) {
            const QString name = presetName();
            showNotice(name.isEmpty() ? QString("Preset: (none)")
                                      : "Preset: " + name +
                                            (isPresetLocked() ? " (Locked)" : ""));
        } else if (e->key() == Qt::Key_X) {
            if (!e->isAutoRepeat())
                togglePresetLock();
        } else if (e->key() == Qt::Key_Space && togglePause) {
            togglePause();
        } else {
            return false;
        }
        return true;
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (!handleKey(e))
            QOpenGLWindow::keyPressEvent(e);
    }
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::KeyPress && isVisible()) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (handleKey(key))
                return true;
        }
        return QOpenGLWindow::eventFilter(watched, event);
    }
    void showEvent(QShowEvent *e) override {
        QOpenGLWindow::showEvent(e);
        cursor.hide();
        requestActivate();
        QTimer::singleShot(4000, this, [this] {
            if (isVisible() && !projectMReady())
                notifyFailure();
        });
    }
    void closeEvent(QCloseEvent *e) override {
        timer.stop();
        cursor.restore();
        QOpenGLWindow::closeEvent(e);
        if (deleteOnClose)
            deleteLater();
    }
};


// macOS projectM renderer: render into an offscreen QOpenGLContext/FBO,
// read the result back into a QImage, and present it in a raster QWidget.
class ProjectMOffscreenVisualizerWindow : public QWidget {
    VisualizerSettings config;
    std::function<QByteArray()> takePcm;
    std::function<QString()> nowPlaying;
    std::function<void()> togglePause;
    std::function<void(QString)> presetRemembered;
    std::function<void()> unavailable;
    VisualizerCursor cursor;
    QTimer timer;
    QOpenGLContext *glContext = nullptr;
    QOffscreenSurface *glSurface = nullptr;
    QOpenGLFramebufferObject *fbo = nullptr;
    ProjectMRenderer renderer;
    QString preferredPreset;
    int presetInterval = 15;
    int overlayMode = 0;
    TrackOverlay trackOverlay;
    QString noticeText;
    QElapsedTimer noticeClock;
    QImage frame;
    bool failureNotified = false;

    static bool reducedDebugMode() {
        return projectMDebug() && !qEnvironmentVariableIntValue("HIPPO_PROJECTM_FULL_RATE");
    }

    QSize renderSize() const {
        QSize pixels = size() * devicePixelRatio();
        if (reducedDebugMode() && (pixels.width() > 1280 || pixels.height() > 720))
            pixels.scale(1280, 720, Qt::KeepAspectRatio);
        return pixels.expandedTo(QSize(1, 1));
    }

    void notifyFailure() {
        if (failureNotified)
            return;
        failureNotified = true;
        timer.stop();
        projectMLog("Offscreen initialization or rendering failed");
        QTimer::singleShot(0, this, [this] {
            if (isVisible() && unavailable)
                unavailable();
        });
    }
    void showNotice(const QString &text) {
        noticeText = text;
        noticeClock.restart();
        update();
    }
    void togglePresetLock() {
        renderer.toggleLock(presetRemembered);
        showNotice(renderer.locked ? "Locked: " + renderer.name()
                                   : QStringLiteral("Unlocked: automatic cycling"));
    }
    void initialize() {
        glContext = new QOpenGLContext(this);
        QSurfaceFormat fmt;
        fmt.setRenderableType(QSurfaceFormat::OpenGL);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
#ifdef Q_OS_MACOS
        fmt.setVersion(4, 1);
#else
        fmt.setVersion(3, 3);
#endif
        fmt.setDepthBufferSize(24);
        fmt.setStencilBufferSize(8);
        glContext->setFormat(fmt);
        if (!glContext->create()) {
            notifyFailure();
            return;
        }
        glSurface = new QOffscreenSurface(nullptr);
        glSurface->setFormat(glContext->format());
        glSurface->create();
        if (!glSurface->isValid()) {
            notifyFailure();
            return;
        }
        if (!glContext->makeCurrent(glSurface)) {
            notifyFailure();
            return;
        }
        if (!renderer.initialize(glContext, fmt, renderSize(), projectMPresetCandidates(),
                                 preferredPreset, reducedDebugMode() ? 30 : 60))
            notifyFailure();
        glContext->doneCurrent();
    }
    void renderFrame() {
        if (failureNotified || !renderer.active() || !glContext || !glSurface)
            return;
        if (!glContext->makeCurrent(glSurface)) {
            notifyFailure();
            return;
        }
        const QSize pixels = renderSize();
        if (!fbo || fbo->size() != pixels) {
            delete fbo;
            QOpenGLFramebufferObjectFormat fmt;
            fmt.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
            fmt.setInternalTextureFormat(GL_RGBA8);
            fbo = new QOpenGLFramebufferObject(pixels, fmt);
            if (!fbo->isValid()) {
                delete fbo;
                fbo = nullptr;
                glContext->doneCurrent();
                notifyFailure();
                return;
            }
        }
        QImage raw(pixels, QImage::Format_RGBA8888);
        const bool ok = renderer.render(fbo->handle(), size(), pixels, presetInterval,
                                        presetRemembered, takePcm(), &raw);
        fbo->release();
        glContext->doneCurrent();
        if (!ok) {
            notifyFailure();
            return;
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        frame = std::move(raw).flipped(Qt::Vertical).convertToFormat(QImage::Format_RGB32);
#else
        frame = std::move(raw).mirrored(false, true).convertToFormat(QImage::Format_RGB32);
#endif

        const QString text = nowPlaying ? nowPlaying() : QString();
        trackOverlay.refresh(text, overlayMode);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::black);
        if (!frame.isNull())
            painter.drawImage(rect(), frame);
        trackOverlay.draw(painter, overlayMode, width(), height());
        if (!noticeText.isEmpty() && noticeClock.isValid() && noticeClock.elapsed() < 2400) {
            const qint64 elapsed = noticeClock.elapsed();
            double alpha = 1.0;
            if (elapsed > 2100)
                alpha = qMax(0.0, 1.0 - (elapsed - 2100) / 300.0);
            if (alpha > 0.01) {
                QFont font("monospace");
                font.setPixelSize(qMax(16, height() / 30));
                font.setBold(true);
                painter.setFont(font);
                const QFontMetrics fm(font);
                const int margin = qMax(16, height() / 30);
                const QString shown =
                    fm.elidedText(noticeText, Qt::ElideRight, width() - margin * 4);
                const QRect textRect = fm.boundingRect(shown);
                const QRect box(margin, margin, textRect.width() + margin * 2,
                                textRect.height() + margin);
                painter.fillRect(box, QColor(0, 0, 0, int(170 * alpha)));
                painter.setPen(QColor(255, 255, 255, int(240 * alpha)));
                painter.drawText(box.adjusted(margin, 0, -margin, 0),
                                 Qt::AlignVCenter | Qt::AlignLeft, shown);
            }
        }
    }
    bool handleKey(QKeyEvent *e) {
        auto cyclePreset = [this](int delta) { renderer.next(delta); };
        if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_5) {
            close();
        } else if (e->key() == Qt::Key_Right) {
            cyclePreset(1);
        } else if (e->key() == Qt::Key_Left) {
            cyclePreset(-1);
        } else if (e->key() == Qt::Key_R) {
            cyclePreset(0);
        } else if (e->key() == Qt::Key_T || e->key() == Qt::Key_A) {
            if (!e->isAutoRepeat())
                trackOverlay.toggle(overlayMode);
        } else if (e->key() == Qt::Key_I) {
            const QString name = renderer.name();
            showNotice(name.isEmpty() ? QString("Preset: (none)")
                                      : "Preset: " + name +
                                             (renderer.locked ? " (Locked)" : ""));
        } else if (e->key() == Qt::Key_X) {
            if (!e->isAutoRepeat())
                togglePresetLock();
        } else if (e->key() == Qt::Key_Space && togglePause) {
            togglePause();
        } else {
            return false;
        }
        return true;
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (!handleKey(e))
            QWidget::keyPressEvent(e);
    }
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::KeyPress && isVisible()) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (handleKey(key))
                return true;
        }
        return QWidget::eventFilter(watched, event);
    }

  public:
    ProjectMOffscreenVisualizerWindow(VisualizerSettings settings, QScreen *screen,
                                      std::function<QByteArray()> pcm,
                                      std::function<QString()> label,
                                      std::function<void()> pause,
                                      std::function<void(QString)> remember = {},
                                      std::function<void()> fallback = {})
        : config(settings), takePcm(std::move(pcm)), nowPlaying(std::move(label)),
          togglePause(std::move(pause)), presetRemembered(std::move(remember)),
          unavailable(std::move(fallback)), preferredPreset(config.preset),
          presetInterval(std::max(1, config.interval)), overlayMode(config.overlay) {
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_DeleteOnClose, true);
        setFocusPolicy(Qt::StrongFocus);
        setWindowTitle("HippoPlayer projectM Visualizer");
        setCursor(Qt::BlankCursor);
        qApp->installEventFilter(this);
        if (screen)
            setGeometry(screen->geometry());
        initialize();
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!widgetIsExposed(*this))
                return;
            renderFrame();
            update();
        });
        if (!failureNotified)
            timer.start(reducedDebugMode() ? 33 : 16);
    }
    ~ProjectMOffscreenVisualizerWindow() override {
        timer.stop();
        qApp->removeEventFilter(this);
        const bool current = glContext && glSurface && glContext->makeCurrent(glSurface);
        renderer.release();
        // Qt defers FBO resource deletion when its context isn't current.
        delete fbo;
        if (current)
            glContext->doneCurrent();
        delete glSurface;
        delete glContext;
    }
    void setDeleteOnClose(bool enabled) { setAttribute(Qt::WA_DeleteOnClose, enabled); }
    bool projectMReady() const { return renderer.ready && !failureNotified; }
    QString presetName() const { return renderer.name(); }
    QImage grabFrame() { return frame; }
    QImage grabNativeFrame() { return frame; }
    void selectPresetIndex(int i) { renderer.select(i); }
    void showEvent(QShowEvent *e) override {
        QWidget::showEvent(e);
        showFullScreen();
        cursor.hide();
        setFocus();
    }
    void closeEvent(QCloseEvent *e) override {
        timer.stop();
        cursor.restore();
        QWidget::closeEvent(e);
    }
};

#ifdef Q_OS_MACOS
using ProjectMVisualizerWindow = ProjectMOffscreenVisualizerWindow;
#else
using ProjectMVisualizerWindow = ProjectMGlVisualizerWindow;
#endif
#ifdef HIPPO_PROJECTM_SMOKE
#include "packaging/projectm/smoke.h"
#endif
#endif

// A non-native dialog is used so files and folders can be selected together
// on every platform. Native "Open" panels treat a selected folder as a place
// to browse into rather than something that can be accepted. Here, single
// clicking a folder highlights it and Open imports everything inside it;
// double-clicking still enters the folder for browsing.
class HippoOpenDialog : public QFileDialog {
    QStringList acceptedPaths;

  public:
    HippoOpenDialog(QWidget *parent, const QString &caption, const QString &directory)
        : QFileDialog(parent, caption, directory) {
        setOption(QFileDialog::DontUseNativeDialog);
        setAcceptMode(QFileDialog::AcceptOpen);
        setFileMode(QFileDialog::ExistingFiles);
        setViewMode(QFileDialog::Detail);
        setLabelText(QFileDialog::Accept, "Open");
        setLabelText(QFileDialog::FileName, "File or folder:");
        resize(760, 500);
    }
    QStringList paths() const { return acceptedPaths; }
    void accept() override {
        QStringList valid;
        for (const auto &path : selectedFiles()) {
            QFileInfo info(path);
            if (!info.isAbsolute())
                info = QFileInfo(directory().absoluteFilePath(path));
            if (!info.exists())
                return;
            const auto absolute = info.absoluteFilePath();
            if (!valid.contains(absolute))
                valid << absolute;
        }
        if (valid.isEmpty())
            return;
        acceptedPaths = valid;
        QDialog::accept();
    }
};

std::vector<double> spectrumBandLevels(const std::array<short, 4096> &pcm, int bars) {
    constexpr int n = 2048;
    constexpr double sampleRate = 48000.;
    constexpr double referenceHz = 1000.;
    constexpr double lowestHz = 20.;
    constexpr double highestHz = 20000.;
    constexpr double dBFloor = -72.;
    bars = qMax(1, bars);
    constexpr double windowSum = n / 2.;
    struct Transform {
        std::array<double, n> window;
        std::array<int, n> reverse;
        std::array<std::complex<double>, n / 2> rotation;
    };
    static const auto transform = [] {
        Transform result{};
        for (int i = 0, j = 0; i < n; ++i) {
            result.window[i] = .5 - .5 * std::cos(2 * std::numbers::pi * i / n);
            result.reverse[i] = j;
            int bit = n / 2;
            while (bit && (j & bit)) {
                j ^= bit;
                bit >>= 1;
            }
            j |= bit;
        }
        for (int i = 0; i < n / 2; ++i)
            result.rotation[i] = std::polar(1., -2 * std::numbers::pi * i / n);
        return result;
    }();
    std::array<std::complex<double>, n> a;
    double mean = 0;
    for (int i = 0; i < n; i++)
        mean += (pcm[2 * i] + pcm[2 * i + 1]) / 65536.;
    mean /= n;
    for (int i = 0; i < n; i++) {
        const double sample = (pcm[2 * i] + pcm[2 * i + 1]) / 65536. - mean;
        a[transform.reverse[i]] = sample * transform.window[i];
    }
    for (int len = 2; len <= n; len *= 2) {
        const int stride = n / len;
        for (int i = 0; i < n; i += len) {
            for (int j = i, k = 0; j < i + len / 2; j++, k += stride) {
                auto b = a[j + len / 2] * transform.rotation[k];
                a[j + len / 2] = a[j] - b;
                a[j] += b;
            }
        }
    }
    // One-sided power per bin, calibrated so a full-scale sine at the reference
    // frequency is 0 dB. Weight by f^2: brown noise has power spectral density
    // proportional to 1/f^2, so its weighted spectrum is flat.
    constexpr int maxBin = std::min(n / 2 - 1, int(highestHz * n / sampleRate));
    std::array<double, n / 2> weightedPower{};
    for (int k = 1; k <= maxBin; k++) {
        const double f = k * sampleRate / n;
        const double weight = (f / referenceHz) * (f / referenceHz);
        weightedPower[k] = 2. * std::norm(a[k]) / (windowSum * windowSum) * weight;
    }
    struct Sample {
        int k0, k1;
        double fraction;
    };
    constexpr int subSamples = 8;
    // Both the full-screen visualizer and the spectrum window can be open.
    // Retain a few layouts without keeping every width visited on resize.
    using BandSamples = std::vector<std::array<Sample, subSamples>>;
    static thread_local QHash<int, BandSamples> layouts;
    auto layout = layouts.constFind(bars);
    if (layout == layouts.constEnd()) {
        if (layouts.size() >= 4)
            layouts.clear();
        BandSamples samples(bars);
        for (int i = 0; i < bars; ++i) {
            const double lo = lowestHz * std::pow(highestHz / lowestHz, double(i) / bars);
            const double hi = lowestHz * std::pow(highestHz / lowestHz, double(i + 1) / bars);
            for (int j = 0; j < subSamples; ++j) {
                const double f = lo * std::pow(hi / lo, (j + 0.5) / subSamples);
                const double pos = f * n / sampleRate;
                const int k0 = qBound(1, int(std::floor(pos)), maxBin);
                samples[i][j] = {k0, qMin(maxBin, k0 + 1), qBound(0.0, pos - k0, 1.0)};
            }
        }
        layout = layouts.insert(bars, std::move(samples));
    }
    std::vector<double> levels(bars, 0.0);
    for (int i = 0; i < bars; i++) {
        // Sample the interpolated power across the band so sub-bin low bands
        // still move independently rather than sharing one nearest FFT bin.
        double sum = 0;
        for (const auto &sample : (*layout)[i])
            sum += weightedPower[sample.k0] * (1.0 - sample.fraction) +
                   weightedPower[sample.k1] * sample.fraction;
        const double power = sum / subSamples;
        const double db = 10. * log10(std::max(power * 2., 1e-30));
        levels[i] = qBound(0.0, (db - dBFloor) / -dBFloor, 1.0);
    }
    return levels;
}

void spectrum(QPainter &p, const std::array<short, 4096> &pcm, int w, int h) {
    const int bars = std::max(1, w / 5);
    const auto levels = spectrumBandLevels(pcm, bars);
    for (int i = 0; i < bars; i++) {
        const int height = qBound(0, int(std::lround(h * levels[i])), h);
        for (int y = 0; y < height; y += 3)
            p.fillRect(i * 5, h - y - 2, 4, 2, y > h * .8 ? QColor("#ff8844") : QColor("#55ee88"));
    }
}

class Hippo : public Window {
  public:
    Audio audio;
    Modland catalogue, download;
    YtDlp ytdlp, youtubeDownloader, youtubePrefetcher;
    QSettings settings;
    Scrobbler scrobbler;
    QTimer timer;
    QTimer updateCheckTimer;
    Updater updater;
    Window info{"Module Information"}, prefs{"HippoPlayer Preferences"};
    Window updateNotice{"HippoPlayer Update"};
    QPointer<Window> shortcutsWindow;
    std::array<Window, 4> scopes{Window("HippoScope"), Window("Spectrum"), Window("PatternScope"),
                                 Window("Channel meters")};
    QStringList queue, favourites, browser, results;
    QHash<QString, QString> remoteOrigins;
    QList<OriginGroup> pendingOriginGroups;
    QStringList albumMetadataNeeded;
    QSet<QString> albumMetadataInFlight;
    bool albumSortWaiting = false;
    SortKey pendingSortKey = SortKey::Filename;
    bool pendingSortDescending = false;
    SortKey currentSortKey = SortKey::FolderTrack;
    bool currentSortDescending = false;
    bool defaultOrderPending = false;
    QHash<QString, TrackMeta> playlistMetadata;
    QHash<QString, TrackMeta> archiveMetadata;
    QSet<QString> archiveRequests;
    QNetworkAccessManager archiveNetwork;
    QNetworkAccessManager searchNetwork;
    SearchMode searchMode = SearchMode::Modland;
    QHash<QString, RadioTheme> radioThemeByKey;
    QHash<QString, ArchiveItem> archiveItemByKey;
    QList<SearchSnapshot> searchHistory;
    QHash<QString, QString> streamResolveCache;
    QPointer<QNetworkReply> streamWrapperReply;
    QString searchStatus;
    bool searchBusy = false;
    bool searchBusyYouTube = false;
    quint64 searchBusySerial = 0;
    QElapsedTimer searchPulseClock;
    int lastSearchPulseStep = -1;
    bool radioIndexBusy = false;
    bool radioIndexLoaded = false;
    QString hvscRoot;
    QHash<QString, QVector<qint64>> hvscSongLengths;
    QHash<QString, QString> hvscStil;
    bool hvscLengthsLoaded = false;
    bool hvscStilLoaded = false;
    QHash<QString, TrackMeta> metadataCache;
    QSet<QString> metadataRead, metadataUnavailable, metadataResolving;
    QSet<QString> metadataInFlight;
    QHash<QString, quint64> metadataGeneration;
    QString metadataRefreshWhilePlaying;
    QStringList lastMetadataList;
    int lastMetadataTop = -1, lastMetadataRows = -1;
    QStringList metadataQueue;
    qsizetype metadataQueueIndex = 0;
    int source = 0, current = -1;
    QString playing;
    QVariantMap favouriteSongs;
    QString directory, lastFind, scanStatus, lastModlandQuery;
    int scanCount = 0;
    QList<std::shared_ptr<FolderImport>> folderImports;
    std::shared_ptr<FolderImport> activeImport;
    QTimer importCheckpointTimer;
    QStringList archiveSaveQueue;
    QString archiveSaveDir;
    int archiveSaveTotal = 0;
    int archiveSaveDone = 0;
    int archiveSaveFailed = 0;
    bool archiveSaveBusy = false;
    QString lastYouTubeQuery;
    QHash<QString, YouTubeResult> youtubeLists;
    QHash<QString, YouTubeResult> youtubeInfo;
    QStringList youtubeDownloadQueue;
    QStringList youtubeRetryQueue;
    QSet<QString> youtubeRetryUsed;
    QList<QPair<QString, QString>> youtubeDownloadFailureList;
    QString youtubeDownloadDir;
    int youtubeDownloadTotal = 0;
    int youtubeDownloadDone = 0;
    int youtubeDownloadFailed = 0;
    bool youtubeDownloadBusy = false;
    int youtubePlaySerial = 0;
    bool youtubeFetching = false;
    QString youtubePrefetchingUrl;
    quint64 youtubePrefetchSerial = 0;
    int modlandFormats = Modland::AllFormats;
    int folderDividerColor = 0;
    int folderDividerDepth = 2;
    int albumDividerSource = 0;
    bool folderDividersShown = true;
    bool restoredImportDividers = false;
    bool metadataFetching = false;
    QSet<QString> hiddenFolderTracks;
    ListFormat listFormat;
    VisualizerSettings visualizerSettings;
    QPointer<QObject> visualizerWindow;
    int activeVisualEngine = 0;
    enum class UpdatePhase { Idle, Checking, Available, Downloading, Downloaded, Error };
    UpdatePhase updatePhase = UpdatePhase::Idle;
    UpdateInfo updateInfo;
    UpdateAsset updateAsset;
    QString updateStatus;
    QString updateDownloadPath;
    QString updateNoticeDismissedVersion;
    QString updatePlatformKey;
    InstallInfo updateInstall;
    int updateProgress = 0;
    bool updateChecks = true;
    bool safeStartMode = false;
    int prefsTab = 0;
    int view = 0, selected = 0, top = 0, mode = 0, infoTop = 0;
    QSet<int> selection;
    int selectionAnchor = 0;
    QList<int> markedRows;
    int listPressRow = -1;
    Qt::MouseButton listPressButton = Qt::NoButton;
    QPoint listPressPos;
    bool listDragging = false;
    QList<int> dragRows;
    int dragGap = -1;
    QPoint lastDragPoint;
    QElapsedTimer listPressClock;
    bool rightHoldOpened = false;
    QPoint listPressGlobal;
    bool externalDragActive = false;
    int externalDropGap = -1;
    QPoint lastExternalDragPoint;
    bool restore = true, advance = false;
    bool windowshade = true;
    bool quitting = false;
    QSet<QString> failedTracks;
    int direction = 1;
    struct PlaybackDisplay {
        QString file, title, error, subtitle, catalogue, download;
        int order = 0, orders = 0, row = -1;
        int song = 0, songs = 1, volume = 0, mode = 0;
        bool paused = false, seekable = false;
        bool operator==(const PlaybackDisplay &) const = default;
    };
    const QStringList modes{"Once", "Loop", "Song", "Rand"};
    QStringList &items(int n) {
        return n == 1 ? favourites : n == 2 ? browser : n == 3 ? results : queue;
    }
    QStringList &list() { return items(view); }
    const QStringList &list() const {
        return view == 1 ? favourites : view == 2 ? browser : view == 3 ? results : queue;
    }
    int listY() const { return titleHeight + 67; }
    int rows() const { return std::max(1, (qFloor(height() / scale) - listY() - 6) / 9); }
    int expandedHeight = 0;

    QString displayLabel(const QString &file) const {
        if (file == searchParentEntry)
            return "...";
        if (divider(file))
            return nameOf(file);
        if (file.startsWith("radio-cat:")) {
            const QString cat = file.mid(10);
            if (cat == "top")
                return "Top 500";
            if (cat == "genres")
                return "Genres";
            if (cat == "countries")
                return "Countries";
        }
        if (file.startsWith("hvsc-cat:")) {
            const QString cat = file.mid(9);
            if (cat == "composers")
                return "Composers";
            if (cat == "games")
                return "Games";
            if (cat == "demos")
                return "Demos";
        }
        if (file.startsWith("yt-cat:")) {
            const QString cat = file.mid(7);
            if (cat == "songs")
                return "Songs";
            if (cat == "albums")
                return "Albums (YouTube Music)";
            if (cat == "playlists")
                return "Playlists";
        }
        if (file.startsWith("hvsc-dir:"))
            return QFileInfo(file.mid(9)).fileName() + "/";
        if (const auto it = radioThemeByKey.constFind(file); it != radioThemeByKey.constEnd())
            return it->name + " (" + QString::number(it->stations) + ")";
        if (const auto it = archiveItemByKey.constFind(file); it != archiveItemByKey.constEnd()) {
            QString label = it->title.isEmpty() ? it->identifier : it->title;
            QStringList detail;
            if (!it->creator.isEmpty())
                detail << it->creator;
            if (!it->date.isEmpty())
                detail << it->date.left(10);
            if (!detail.isEmpty())
                label += " (" + detail.join(" - ") + ")";
            return label;
        }
        if (youtubeLists.contains(file)) {
            const TrackMeta meta = mergedMetadata(file);
            const YouTubeResult info = youtubeInfo.value(file, youtubeLists.value(file));
            QString title = !meta.title.isEmpty() ? meta.title : info.title;
            if (title.isEmpty())
                title = nameOf(file);
            QString artist = !meta.artist.isEmpty() ? meta.artist : info.artist;
            if (artist.isEmpty())
                artist = !info.channel.isEmpty() ? info.channel : info.uploader;
            QString label = artist.isEmpty() ? title : title + " [" + artist + "]";
            const int count = info.count > 0 ? info.count : int(info.tracks.size());
            QStringList extra;
            if (count > 0)
                extra << QString("%1 track%2").arg(count).arg(count == 1 ? "" : "s");
            if (info.totalDuration >= 60)
                extra << QString("%1 min").arg(qRound(info.totalDuration / 60.0));
            if (!extra.isEmpty())
                label += " (" + extra.join(", ") + ")";
            return label;
        }
        return listFormat.label(mergedMetadata(file), file, nameOf(file));
    }

    static QString formatSample(const ListFormat &format) {
        return format.label({"Starlight", "Echo", "Orbit", 4, 1, 2024}, "/Music/Orbit/01.mod",
                            "01.mod");
    }
    void editListFormat() {
        QDialog dialog(this);
        dialog.setWindowTitle("Playlist row format");
        auto *layout = new QVBoxLayout(&dialog);
        auto *combo = new QComboBox(&dialog);
        combo->setEditable(true);
        combo->addItems({ListFormat::standard(), "{title}", "{artist} - {title}",
                         "{title} [{artist}] ({album})", "{artist} - {title} ({album})",
                         "{track}. {title} [{artist}]", "{filename}"});
        auto *edit = combo->lineEdit();
        edit->setMaxLength(256);
        edit->setText(listFormat.pattern());
        layout->addWidget(combo);
        auto *fields = new QGridLayout;
        int fieldIndex = 0;
        for (const auto &field : ListFormat::fields()) {
            auto *button = new QPushButton(field, &dialog);
            button->setAutoDefault(false);
            fields->addWidget(button, fieldIndex / 4, fieldIndex % 4);
            ++fieldIndex;
            connect(button, &QPushButton::clicked, &dialog, [edit, field] {
                edit->insert(field);
                edit->setFocus();
            });
        }
        layout->addLayout(fields);
        auto *preview = new QLabel(formatSample(listFormat), &dialog);
        preview->setTextFormat(Qt::PlainText);
        preview->setWordWrap(true);
        layout->addWidget(preview);
        connect(edit, &QLineEdit::textChanged, &dialog, [preview](const QString &value) {
            preview->setText(formatSample(ListFormat(value)));
        });
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
                                             QDialogButtonBox::RestoreDefaults, &dialog);
        layout->addWidget(buttons);
        connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked,
                &dialog, [edit] { edit->setText(ListFormat::standard()); });
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() == QDialog::Accepted) {
            listFormat = ListFormat(edit->text());
            update();
        }
    }

    QString playingMetadataLine() const {
        if (audio.file.isEmpty())
            return {};
        const QString key = playing.isEmpty() ? audio.file : playing;
        TrackMeta meta;
        auto fill = [&](const TrackMeta &source) {
            if (meta.title.isEmpty())
                meta.title = source.title;
            if (meta.artist.isEmpty())
                meta.artist = source.artist;
            if (meta.album.isEmpty())
                meta.album = source.album;
            if (meta.track == 0)
                meta.track = source.track;
            if (meta.disc == 0)
                meta.disc = source.disc;
            if (meta.year == 0)
                meta.year = source.year;
        };
        if (const auto it = playlistMetadata.constFind(key);
            it != playlistMetadata.constEnd())
            fill(*it);
        if (const auto it = archiveMetadata.constFind(key);
            it != archiveMetadata.constEnd())
            fill(*it);
        if (const auto it = metadataCache.constFind(key);
            it != metadataCache.constEnd())
            fill(*it);
        if (!audio.streaming) {
            TrackMeta current;
            current.title = audio.title.trimmed();
            current.artist = audio.artist.trimmed();
            current.album = audio.album.trimmed();
            fill(current);
        }
        QStringList parts;
        auto add = [&](QString value) {
            value = value.trimmed();
            if (value.isEmpty() || value.compare("Live stream", Qt::CaseInsensitive) == 0)
                return;
            for (const auto &existing : parts)
                if (existing.compare(value, Qt::CaseInsensitive) == 0)
                    return;
            parts << value;
        };
        if (audio.streaming) {
            const QString host = QUrl(key).host();
            const QString station = meta.title.isEmpty() ? audio.title : meta.title;
            add(station);
            if (!audio.title.isEmpty() && audio.title.compare(station, Qt::CaseInsensitive) != 0 &&
                audio.title.compare(host, Qt::CaseInsensitive) != 0)
                add(audio.title);
            add(audio.streamSubtitle);
            add(meta.artist);
            add(meta.album);
        } else {
            add(meta.title.isEmpty() ? audio.title : meta.title);
            add(meta.artist);
            add(meta.album);
            if (parts.isEmpty())
                add(nameOf(key));
        }
        return parts.join(" - ");
    }

    void syncAudioMetadata() {
        if (audio.file.isEmpty() || audio.file.startsWith(Modland::base) ||
            (audio.file.startsWith("http") && audio.streaming))
            return;
        TrackMeta current;
        current.title = audio.title.trimmed();
        current.artist = audio.artist.trimmed();
        current.album = audio.album.trimmed();
        if (current.isEmpty())
            return;
        const auto key = (playing.startsWith(Modland::base) || ytdlp.isYoutubeUrl(playing))
                             ? playing
                             : audio.file;
        if (key == metadataRefreshWhilePlaying)
            return;
        auto &cached = metadataCache[key];
        bool changed = false;
        if (cached.title.isEmpty() && !current.title.isEmpty()) {
            cached.title = current.title;
            changed = true;
        }
        if (cached.artist.isEmpty() && !current.artist.isEmpty()) {
            cached.artist = current.artist;
            changed = true;
        }
        if (cached.album.isEmpty() && !current.album.isEmpty()) {
            cached.album = current.album;
            changed = true;
        }
        if (changed)
            update();
    }

    bool needsMetadata(const QString &path) const {
        return QDir::isAbsolutePath(path) && !metadataRead.contains(path) &&
               !metadataUnavailable.contains(path) && !metadataResolving.contains(path) &&
               !metadataInFlight.contains(path);
    }

    static QVariantMap metadataFields(const TrackMeta &meta) {
        return {{"title", meta.title},
                {"artist", meta.artist},
                {"album", meta.album},
                {"track", meta.track},
                {"disc", meta.disc},
                {"year", meta.year}};
    }

    static TrackMeta metadataFromFields(const QVariantMap &fields) {
        TrackMeta meta;
        meta.title = fields.value("title").toString();
        meta.artist = fields.value("artist").toString();
        meta.album = fields.value("album").toString();
        meta.track = fields.value("track").toInt();
        meta.disc = fields.value("disc").toInt();
        meta.year = fields.value("year").toInt();
        return meta;
    }

    void invalidateFileMetadata(const QStringList &paths) {
        for (const auto &path : paths) {
            if (!QDir::isAbsolutePath(path))
                continue;
            metadataCache.remove(path);
            metadataRead.remove(path);
            metadataUnavailable.remove(path);
            ++metadataGeneration[path];
            metadataInFlight.remove(path);
            if (albumMetadataInFlight.remove(path) &&
                !albumMetadataNeeded.contains(path))
                albumMetadataNeeded.append(path);
            if (path == audio.file)
                metadataRefreshWhilePlaying = path;
        }
        lastMetadataTop = -1;
        metadataQueueIndex = 0;
    }

    bool visibleMetadataPath(const QString &path) const {
        if (view == 2 || folded || !allowResize || !exposed())
            return false;
        const auto &current = list();
        const auto end = qMin<qsizetype>(current.size(), top + rows());
        for (qsizetype i = qMax(0, top); i < end; ++i)
            if (current.at(i) == path)
                return true;
        return false;
    }

    QString nextVisibleMetadataPath() {
        if (view == 2 || folded || !allowResize || !exposed())
            return {};
        const auto &current = list();
        const int visibleRows = rows();
        if (top == lastMetadataTop && visibleRows == lastMetadataRows && current == lastMetadataList) {
            lastMetadataList = current;
            return {};
        }
        const auto end = qMin<qsizetype>(current.size(), top + visibleRows);
        for (qsizetype i = qMax(0, top); i < end; ++i)
            if (needsMetadata(current.at(i)))
                return current.at(i);
        lastMetadataList = current;
        lastMetadataTop = top;
        lastMetadataRows = visibleRows;
        return {};
    }

    QString nextBackgroundMetadataPath() {
        if (!metadataQueue.isSharedWith(queue)) {
            if (metadataQueue != queue)
                metadataQueueIndex = 0;
            metadataQueue = queue;
        }
        // Bound the GUI work even if a large restored playlist is already cached.
        const auto end = qMin(metadataQueue.size(), metadataQueueIndex + 128);
        while (metadataQueueIndex < end) {
            const auto &path = metadataQueue.at(metadataQueueIndex++);
            if (needsMetadata(path))
                return path;
        }
        return {};
    }

    void requestMetadata() {
        if (quitting)
            return;
        constexpr int kMetadataWorkers = 3;
        bool albumCompleted = false;
        while (metadataInFlight.size() < kMetadataWorkers) {
            QString path = nextVisibleMetadataPath();
            bool albumJob = false;
            if (path.isEmpty()) {
                while (!albumMetadataNeeded.isEmpty() &&
                       !needsMetadata(albumMetadataNeeded.first()))
                    albumMetadataNeeded.removeFirst();
                if (!albumMetadataNeeded.isEmpty()) {
                    path = albumMetadataNeeded.takeFirst();
                    albumJob = true;
                } else if (albumSortWaiting && albumMetadataInFlight.isEmpty()) {
                    albumSortWaiting = false;
                    albumCompleted = true;
                }
            }
            if (path.isEmpty() && !albumSortWaiting)
                path = nextBackgroundMetadataPath();
            if (path.isEmpty()) {
                if (metadataInFlight.isEmpty() && albumMetadataNeeded.isEmpty() &&
                    !albumSortWaiting && metadataQueueIndex >= metadataQueue.size())
                    metadataFetching = false;
                break;
            }

            metadataFetching = true;
            metadataInFlight.insert(path);
            if (albumJob)
                albumMetadataInFlight.insert(path);
            const quint64 generation = metadataGeneration.value(path);
            auto *watcher = new QFutureWatcher<std::optional<TrackMeta>>(this);
            connect(watcher, &QFutureWatcherBase::finished, this,
                    [this, watcher, path, generation] {
                watcher->deleteLater();
                if (quitting || metadataGeneration.value(path) != generation)
                    return;
                const auto tags = watcher->result();
                metadataInFlight.remove(path);
                albumMetadataInFlight.remove(path);
                if (!tags) {
                    metadataUnavailable.insert(path);
                } else {
                    metadataRead.insert(path);
                    const auto previous = metadataCache.value(path);
                    TrackMeta merged = previous;
                    if (!tags->title.isEmpty())
                        merged.title = tags->title;
                    if (!tags->artist.isEmpty())
                        merged.artist = tags->artist;
                    if (!tags->album.isEmpty())
                        merged.album = tags->album;
                    if (tags->track > 0)
                        merged.track = tags->track;
                    if (tags->disc > 0)
                        merged.disc = tags->disc;
                    if (tags->year > 0)
                        merged.year = tags->year;
                    if (!(merged == previous)) {
                        metadataCache.insert(path, merged);
                        if (visibleMetadataPath(path) || (folded && playing == path))
                            update();
                    }
                }
                if (albumSortWaiting && albumMetadataNeeded.isEmpty() &&
                    albumMetadataInFlight.isEmpty()) {
                    albumSortWaiting = false;
                    applySort(pendingSortKey, pendingSortDescending);
                }
                // A worker is free: fill it immediately with the next visible
                // row, album request, or background track.
                requestMetadata();
            });
            watcher->setFuture(QtConcurrent::run([path] { return readTrackMetadata(path); }));
        }
        if (albumCompleted)
            applySort(pendingSortKey, pendingSortDescending);
    }
    void toggleListBox() {
        const int compactHeight = qCeil((listY() + 3) * scale);
        const int baseHeight = qCeil((titleHeight + 126) * scale);
        if (allowResize) {
            expandedHeight = folded ? unfoldedHeight : height();
            allowResize = false;
            setNormalHeightRange(compactHeight, compactHeight);
            if (folded)
                unfoldedHeight = compactHeight;
            else
                resize(width(), compactHeight);
        } else {
            allowResize = true;
            setNormalHeightRange(baseHeight, QWIDGETSIZE_MAX);
            const int target = std::max(baseHeight, expandedHeight);
            if (folded)
                unfoldedHeight = target;
            else
                resize(width(), target);
        }
        update();
    }
    void viewPopup(const QPoint &globalPos = QPoint()) {
        QMenu menu(this);
        auto add = [&](const QString &label, bool enabled, std::function<void()> fn,
                       bool checkable = false, bool checked = false) {
            auto *item = menu.addAction(label);
            item->setEnabled(enabled);
            if (checkable) {
                item->setCheckable(true);
                item->setChecked(checked);
            }
            if (fn)
                connect(item, &QAction::triggered, this, [fn] { fn(); });
            return item;
        };
        const QStringList names{"Main list", "Favorites", "File browser", "Search view"};
        for (int i = 0; i < names.size(); ++i)
            add(names[i], true, [this, i] { setView(i); }, true, view == i);
        menu.addSeparator();
        add("Open files...\tO", true, [this] { choose(true); });
        add("Load playlist...\tP", true, [this] { program(false); });
        if (view == 3 && searchMode == SearchMode::RadioThemes)
            add("Save radio theme M3U...\tW", selected >= 0 && selected < results.size(),
                [this] { if (selected >= 0 && selected < results.size()) saveRadioTheme(results.at(selected)); });
        else
            add("Save playlist...\tW", !list().isEmpty() && view != 2, [this] { program(true); });
        const QStringList allArchive = allArchiveUrls();
        if (!allArchive.isEmpty()) {
            const QStringList selectedArchive = archiveUrlsInRows(actionRows());
            const QString shortcut = list().value(selected).startsWith(Modland::base) ? "" : "\tCtrl+G";
            add("Save Archive.org selected locally..." + shortcut, !selectedArchive.isEmpty(),
                [this, selectedArchive] { saveArchiveUrls(selectedArchive); });
            add("Save all Archive.org tracks locally...", true,
                [this, allArchive] { saveArchiveUrls(allArchive); });
        }
        const QStringList allYoutube = allYoutubeUrls();
        if (!allYoutube.isEmpty()) {
            const QStringList selectedYoutube = youtubeUrlsInRows(actionRows());
            add(QString("Download selected YouTube audio...") + (view == 3 ? "" : "\tCtrl+G"),
                !selectedYoutube.isEmpty(),
                [this, selectedYoutube] { downloadYoutubeUrls(selectedYoutube); });
            add("Download all YouTube audio...", true,
                [this, allYoutube] { downloadYoutubeUrls(allYoutube); });
        }
        menu.addSeparator();
        const bool hasList = !list().isEmpty();
        const bool canSelect = view != 2 && hasList;
        const bool canMove = view != 2 && hasList;
        menu.addSeparator();
        add("Select all\tCtrl+A", canSelect, [this] { selectAllRows(); });
        add("Select none\tCtrl+Shift+A", canSelect, [this] { selectNoneRows(); });
        add("Invert selection\tCtrl+I", canSelect, [this] { invertSelection(); });
        menu.addSeparator();
        add("Move selected up\tAlt+Up", canMove, [this] { nudgeSelection(-1); });
        add("Move selected down\tAlt+Down", canMove, [this] { nudgeSelection(1); });
        menu.addSeparator();
        add("Remove selected\tDel", canMove, [this] { if (view == 0 || view == 1 || view == 3) deleteSelection(); });
        add("Crop to selection\tCtrl+Del", view == 0 && hasList, [this] { cropToSelection(); });
        add("Remove duplicates", canMove, [this] { removeDuplicates(); });
        add("Clear playlist\tCtrl+Shift+Del", view == 0 && !queue.isEmpty(), [this] { clearQueue(); });
        if (view == 0 && !folderImports.isEmpty()) {
            const bool paused = std::any_of(folderImports.cbegin(), folderImports.cend(),
                                            [](const auto &job) { return job->paused; });
            add("Retry paused imports", paused, [this] { retryFolderImports(); });
            add("Cancel remaining imports", true, [this] {
                cancelScans();
                update();
            });
        }
        menu.addSeparator();
        add("Reverse order", canMove && list().size() > 1, [this] { reverseList(); });
        add("Randomize order", canMove && list().size() > 1, [this] { randomizeList(); });
        QMenu *sortMenu = menu.addMenu("Sort by");
        auto addSort = [&](const QString &label, SortKey key, bool descending) {
            auto *item = sortMenu->addAction(label);
            item->setEnabled(canMove);
            item->setCheckable(true);
            item->setChecked(currentSortKey == key && currentSortDescending == descending);
            connect(item, &QAction::triggered, this, [this, key, descending] {
                sortList(key, descending);
            });
        };
        addSort("Folder default (album, disc, track)", SortKey::FolderTrack, false);
        sortMenu->addSeparator();
        addSort("Filename A to Z\tS", SortKey::Filename, false);
        addSort("Filename Z to A", SortKey::Filename, true);
        sortMenu->addSeparator();
        addSort("Folder name A to Z", SortKey::Folder, false);
        addSort("Folder name Z to A", SortKey::Folder, true);
        addSort("Folder newest to oldest", SortKey::FolderDate, true);
        addSort("Folder oldest to newest", SortKey::FolderDate, false);
        sortMenu->addSeparator();
        addSort("Album A to Z (disc and track order)", SortKey::Album, false);
        addSort("Album Z to A (disc and track order)", SortKey::Album, true);
        addSort("Album year newest to oldest", SortKey::AlbumYear, true);
        addSort("Album year oldest to newest", SortKey::AlbumYear, false);
        addSort("Artist A to Z", SortKey::Artist, false);
        addSort("Artist Z to A", SortKey::Artist, true);
        sortMenu->addSeparator();
        addSort("File modified newest to oldest", SortKey::Modified, true);
        addSort("File modified oldest to newest", SortKey::Modified, false);
        if (view == 0)
            add("Refresh playlist metadata", hasList, [this] {
                invalidateFileMetadata(queue);
                update();
            });
        menu.exec(globalPos.isNull() ? mapToGlobal(QPoint(9, listY() + 14) * scale) : globalPos);
    }
    const QString dividerPrefix = "#HIPPO-DIVIDER:";
    static QString folderDividerPrefix() { return QStringLiteral("#HIPPO-DIVIDER:@folder:"); }
    static QString albumDividerPrefix() { return QStringLiteral("#HIPPO-DIVIDER:@album:"); }
    static QString discDividerPrefix() { return QStringLiteral("#HIPPO-DIVIDER:@disc:"); }
    static QString yearDividerPrefix() { return QStringLiteral("#HIPPO-DIVIDER:@year:"); }
    static QString artistDividerPrefix() { return QStringLiteral("#HIPPO-DIVIDER:@artist:"); }
    bool divider(const QString &entry) const { return entry.startsWith(dividerPrefix); }
    static bool folderDivider(const QString &entry) { return entry.startsWith(folderDividerPrefix()); }
    static bool albumDivider(const QString &entry) { return entry.startsWith(albumDividerPrefix()); }
    static bool discDivider(const QString &entry) { return entry.startsWith(discDividerPrefix()); }
    static bool yearDivider(const QString &entry) { return entry.startsWith(yearDividerPrefix()); }
    static bool artistDivider(const QString &entry) { return entry.startsWith(artistDividerPrefix()); }
    static bool automaticDivider(const QString &entry) {
        return folderDivider(entry) || albumDivider(entry) || discDivider(entry) ||
               yearDivider(entry) || artistDivider(entry);
    }
    static QString folderDividerPath(const QString &entry) { return entry.mid(folderDividerPrefix().size()); }
    void pruneRedundantAlbumDividers(QStringList &entries) const {
        if (albumDividerSource != 0)
            return;
        QSet<QString> foldersWithDivider;
        QHash<QString, QSet<QString>> folderAlbums;
        QString folder;
        for (const auto &entry : entries) {
            if (folderDivider(entry)) {
                folder = folderDividerPath(entry);
                foldersWithDivider.insert(folder);
            } else if (!divider(entry)) {
                const QString trackDir = trackFolder(entry);
                const QString album = mergedMetadata(entry).album.trimmed();
                if (!trackDir.isEmpty() && !album.isEmpty())
                    folderAlbums[trackDir.toCaseFolded()].insert(album.toCaseFolded());
            } else if (!automaticDivider(entry)) {
                folder.clear();
            }
        }
        folder.clear();
        for (qsizetype i = 0; i < entries.size(); ++i) {
            const auto &entry = entries.at(i);
            if (folderDivider(entry)) {
                folder = folderDividerPath(entry);
            } else if (albumDivider(entry)) {
                const QString album = entry.mid(albumDividerPrefix().size());
                if (!folder.isEmpty() && foldersWithDivider.contains(folder)) {
                    const auto albums = folderAlbums.value(folder.toCaseFolded());
                    const bool matchesFolder =
                        QFileInfo(folder).fileName().compare(album, Qt::CaseInsensitive) == 0;
                    if (albums.size() <= 1 || matchesFolder) {
                        entries.removeAt(i--);
                        continue;
                    }
                }
            } else if (divider(entry) && !automaticDivider(entry)) {
                folder.clear();
            }
        }
    }
    static QString trackFolder(const QString &entry) {
        return QDir::isAbsolutePath(entry) ? QFileInfo(entry).absolutePath() : QString{};
    }
    static QString folderDividerLabel(const QString &folder, int depth) {
        const QString path = QDir::fromNativeSeparators(folder);
        auto parts = path.split('/', Qt::SkipEmptyParts);
        if (!parts.isEmpty() && parts.first().endsWith(':') && path.size() >= 3 && path[1] == u':')
            parts.removeFirst();
        return parts.isEmpty() ? path : parts.mid(qMax<qsizetype>(0, parts.size() - depth)).join(" / ");
    }
    using PlaylistPart = QPair<QString, QStringList>;
    QSet<QString> collectFolderTracks(const QStringList &entries) const {
        QSet<QString> tracks = hiddenFolderTracks;
        bool inFolder = false;
        for (const auto &entry : entries) {
            if (folderDivider(entry)) {
                inFolder = true;
                continue;
            }
            if (!divider(entry)) {
                if (inFolder)
                    tracks.insert(entry);
            } else if (!automaticDivider(entry)) {
                inFolder = false;
            }
        }
        return tracks;
    }
    QList<PlaylistPart> splitManualParts(const QStringList &entries) const {
        QList<PlaylistPart> parts;
        PlaylistPart current{QString{}, {}};
        for (const auto &entry : entries) {
            if (divider(entry)) {
                if (automaticDivider(entry))
                    continue;
                parts.append(current);
                current = {entry, {}};
            } else {
                current.second << entry;
            }
        }
        parts.append(current);
        return parts;
    }
    QStringList buildOrganizedEntries(const QList<PlaylistPart> &parts,
                                      const QSet<QString> &folderTracks,
                                      SortKey dividerKey) const {
        const bool albumLayout = dividerKey == SortKey::Album || dividerKey == SortKey::AlbumYear ||
                                 dividerKey == SortKey::FolderTrack;
        const bool yearLayout = dividerKey == SortKey::AlbumYear || dividerKey == SortKey::Modified;
        const bool artistLayout = dividerKey == SortKey::Artist;
        QHash<QString, TrackMeta> metas;
        QHash<QString, QSet<int>> albumDiscs;
        QHash<QString, QSet<QString>> folderAlbums;
        for (const auto &part : parts) {
            for (const auto &track : part.second) {
                const TrackMeta meta = mergedMetadata(track);
                metas.insert(track, meta);
                const QString album = meta.album.trimmed();
                if (!album.isEmpty()) {
                    if (meta.disc > 0)
                        albumDiscs[album.toCaseFolded()].insert(meta.disc);
                    const QString folder = trackFolder(track);
                    if (!folder.isEmpty())
                        folderAlbums[folder.toCaseFolded()].insert(album.toCaseFolded());
                }
            }
        }
        QStringList entries;
        for (const auto &part : parts) {
            if (!part.first.isEmpty())
                entries << part.first;
            QString lastFolder, lastAlbum, lastArtist;
            int lastDisc = -1;
            int lastYear = -1;
            for (const auto &track : part.second) {
                const TrackMeta meta = metas.value(track);
                const QString folder = trackFolder(track);
                const QString album = meta.album.trimmed();
                const bool hasFolderDivider =
                    folderDividersShown && folderTracks.contains(track) && !folder.isEmpty();
                const bool metadataAlbum = albumLayout && !album.isEmpty();
                bool emitFolderDivider = hasFolderDivider && folder != lastFolder;
                if (albumDividerSource == 1 && metadataAlbum)
                    emitFolderDivider = false;
                if (emitFolderDivider) {
                    entries << folderDividerPrefix() + folder;
                    lastFolder = folder;
                }
                if (yearLayout) {
                    int year = 0;
                    if (dividerKey == SortKey::AlbumYear) {
                        year = meta.year;
                    } else {
                        const qint64 modified = safeModifiedMs(track);
                        if (modified > 0)
                            year = QDateTime::fromMSecsSinceEpoch(modified).date().year();
                    }
                    if (year > 0 && year != lastYear) {
                        entries << yearDividerPrefix() + QString::number(year);
                        lastYear = year;
                    } else if (year == 0) {
                        lastYear = 0;
                    }
                }
                if (artistLayout) {
                    QString artist = meta.artist.trimmed();
                    if (artist.isEmpty())
                        artist = QStringLiteral("Unknown artist");
                    if (artist != lastArtist) {
                        entries << artistDividerPrefix() + artist;
                        lastArtist = artist;
                        lastAlbum.clear();
                        lastDisc = -1;
                    }
                }
                if (albumLayout) {
                    if (!album.isEmpty()) {
                        if (album != lastAlbum) {
                            lastAlbum = album;
                            lastDisc = -1;
                            bool emitAlbum = true;
                            if (albumDividerSource == 0 && hasFolderDivider) {
                                const bool mixedFolder =
                                    folderAlbums.value(folder.toCaseFolded()).size() > 1;
                                // The folder heading is already the album heading for
                                // single-album folders; metadata headings remain for
                                // folders that contain several albums.
                                emitAlbum = mixedFolder;
                            }
                            if (emitAlbum)
                                entries << albumDividerPrefix() + album;
                        }
                        const int discCount =
                            albumDiscs.value(album.toCaseFolded()).size();
                        if (meta.disc > 0 && discCount > 1 && meta.disc != lastDisc) {
                            entries << discDividerPrefix() +
                                           QString("Disc %1").arg(meta.disc);
                            lastDisc = meta.disc;
                        }
                    } else {
                        lastAlbum.clear();
                        lastDisc = -1;
                    }
                }
                entries << track;
            }
        }
        return entries;
    }
    void applyFolderDividerVisibility(QList<int> *previousRows = nullptr) {
        const bool show = folderDividerDepth > 0;
        if (show == folderDividersShown || scanCount != 0)
            return;
        folderDividersShown = show;
        QStringList entries;
        QList<int> rowMap;
        entries.reserve(queue.size());
        rowMap.reserve(queue.size());
        QString folder, pendingFolder;
        for (qsizetype i = 0; i < queue.size(); ++i) {
            const auto &entry = queue.at(i);
            if (folderDivider(entry)) {
                if (!show)
                    pendingFolder = folderDividerPath(entry);
                rowMap << -1;
                continue;
            }
            if (!show) {
                if (!divider(entry)) {
                    if (!pendingFolder.isEmpty()) {
                        if (trackFolder(entry) == pendingFolder)
                            hiddenFolderTracks.insert(entry);
                        pendingFolder.clear();
                    }
                } else if (!automaticDivider(entry)) {
                    pendingFolder.clear();
                }
                rowMap << int(entries.size());
                entries << entry;
                continue;
            }
            if (!divider(entry)) {
                const QString next =
                    hiddenFolderTracks.contains(entry) ? trackFolder(entry) : QString{};
                if (!next.isEmpty() && next != folder)
                    entries << folderDividerPrefix() + next;
                folder = next;
            } else if (automaticDivider(entry)) {
                // Keep a folder heading ahead of album/disc/year headings.
                qsizetype k = i + 1;
                while (k < queue.size() && divider(queue.at(k)) && automaticDivider(queue.at(k)))
                    ++k;
                if (k < queue.size() && !divider(queue.at(k))) {
                    const QString next = hiddenFolderTracks.contains(queue.at(k))
                                             ? trackFolder(queue.at(k))
                                             : QString{};
                    if (!next.isEmpty() && next != folder) {
                        entries << folderDividerPrefix() + next;
                        folder = next;
                    }
                }
            } else {
                folder.clear();
            }
            rowMap << int(entries.size());
            entries << entry;
        }
        if (show)
            hiddenFolderTracks.clear();
        if (entries == queue)
            return;
        if (previousRows) {
            previousRows->resize(entries.size(), -1);
            for (int row = 0; row < rowMap.size(); ++row)
                if (rowMap.at(row) >= 0)
                    (*previousRows)[rowMap.at(row)] = row;
        }
        replaceDividerRows(std::move(entries), rowMap);
    }
    void replaceDividerRows(QStringList entries, const QList<int> &rowMap) {
        auto mapped = [&](int row) { return rowMap.value(row, -1); };
        auto nearest = [&](int row) {
            for (int i = qMax(0, row); i < rowMap.size(); ++i)
                if (rowMap.at(i) >= 0)
                    return rowMap.at(i);
            return qMax(0, int(entries.size()) - 1);
        };
        if (source == 0)
            current = mapped(current);
        if (view == 0) {
            cancelListInteraction();
            QSet<int> retained;
            for (int row : std::as_const(selection))
                if (mapped(row) >= 0)
                    retained.insert(mapped(row));
            QList<int> marks;
            for (int row : std::as_const(markedRows))
                if (mapped(row) >= 0)
                    marks << mapped(row);
            selection = std::move(retained);
            markedRows = std::move(marks);
            selected = nearest(selected);
            selectionAnchor = nearest(selectionAnchor);
            top = nearest(top);
            if (selection.isEmpty() && !entries.isEmpty())
                selection.insert(selected);
        }
        queue = std::move(entries);
        if (view == 0)
            ensureCursorVisible();
        update();
    }
    QStringList legacyDividerSource;
    QList<int> legacyDividerRows;
    struct DividerConversion {
        QStringList before, after;
        QSet<QString> hiddenTracks;
        QList<int> previousRows;
        bool shown = true;
    } dividerConversion;
    const QList<int> &matchingLegacyDividers() {
        if (queue == legacyDividerSource)
            return legacyDividerRows;
        legacyDividerSource = queue;
        legacyDividerRows.clear();
        for (int row = 0; row + 1 < queue.size(); ++row) {
            const auto &entry = queue.at(row);
            if (!divider(entry) || automaticDivider(entry) || divider(queue.at(row + 1)))
                continue;
            const QString folder = trackFolder(queue.at(row + 1));
            if (folder.isEmpty() || dividerLabel(entry) != folderDividerLabel(folder, 1))
                continue;
            int end = row + 1;
            bool matches = true;
            for (; end < queue.size() && !divider(queue.at(end)); ++end)
                matches = matches && trackFolder(queue.at(end)) == folder;
            if (matches)
                legacyDividerRows << row;
            row = end - 1;
        }
        return legacyDividerRows;
    }
    void applyLegacyFolderDividers() {
        if (scanCount)
            return;
        const auto &matches = matchingLegacyDividers();
        if (matches.isEmpty())
            return;
        dividerConversion = {queue, {}, hiddenFolderTracks, {}, folderDividersShown};
        for (int row : matches)
            queue[row] = folderDividerPrefix() + trackFolder(queue.at(row + 1));
        if (!folderDividersShown) {
            folderDividersShown = true;
            applyFolderDividerVisibility(&dividerConversion.previousRows);
        }
        dividerConversion.after = queue;
        update();
        prefs.update();
    }
    bool canUndoDividerConversion() const {
        return !scanCount && !dividerConversion.before.isEmpty() &&
               folderDividersShown == dividerConversion.shown && queue == dividerConversion.after;
    }
    void undoDividerConversion() {
        if (!canUndoDividerConversion())
            return;
        auto conversion = std::exchange(dividerConversion, {});
        hiddenFolderTracks = std::move(conversion.hiddenTracks);
        if (conversion.previousRows.isEmpty())
            queue = std::move(conversion.before);
        else
            replaceDividerRows(std::move(conversion.before), conversion.previousRows);
        update();
        prefs.update();
    }
    static QString dividerPrefixForColor(int color) {
        static const char *prefixes[] = {"#HIPPO-DIVIDER:", "#HIPPO-DIVIDER:@blue:",
                                         "#HIPPO-DIVIDER:@black:", "#HIPPO-DIVIDER:@white:"};
        return QString::fromLatin1(prefixes[qBound(0, color, 3)]);
    }
    QString makeDivider(const QString &label, int color) const {
        return dividerPrefixForColor(color) + label;
    }
    int dividerColor(const QString &entry) const {
        if (folderDivider(entry) || albumDivider(entry) || discDivider(entry))
            return folderDividerColor;
        if (artistDivider(entry))
            return 1;
        if (yearDivider(entry))
            return 2;
        if (!divider(entry))
            return 0;
        const QString rest = entry.mid(dividerPrefix.size());
        if (!rest.startsWith('@'))
            return 0;
        const int colon = rest.indexOf(':');
        if (colon <= 0)
            return 0;
        const QString tag = rest.mid(1, colon - 1).toLower();
        if (tag == "blue")
            return 1;
        if (tag == "black")
            return 2;
        if (tag == "white")
            return 3;
        return 0;
    }
    QString dividerLabel(const QString &entry) const {
        if (folderDivider(entry))
            return folderDividerLabel(folderDividerPath(entry), qMax(1, folderDividerDepth));
        if (albumDivider(entry))
            return entry.mid(albumDividerPrefix().size());
        if (discDivider(entry))
            return entry.mid(discDividerPrefix().size());
        if (yearDivider(entry))
            return entry.mid(yearDividerPrefix().size());
        if (artistDivider(entry))
            return entry.mid(artistDividerPrefix().size());
        if (!divider(entry))
            return entry;
        const QString rest = entry.mid(dividerPrefix.size());
        if (rest.startsWith('@')) {
            const int colon = rest.indexOf(':');
            if (colon > 0) {
                const QString tag = rest.mid(1, colon - 1).toLower();
                if (tag == "blue" || tag == "black" || tag == "white")
                    return rest.mid(colon + 1);
            }
        }
        return rest;
    }
    static void dividerPalette(int color, QColor &background, QColor &foreground) {
        background = grey;
        foreground = black;
        if (color == 1) {
            background = blue;
            foreground = white;
        } else if (color == 2) {
            background = black;
            foreground = white;
        } else if (color == 3) {
            background = white;
            foreground = black;
        }
    }
    void ensureCursorVisible() {
        top = qBound(std::max(0, selected - rows() + 1), top, selected);
        top = std::min(top, std::max(0, int(list().size()) - rows()));
    }
    void select(int i) {
        if (list().isEmpty()) {
            selected = selectionAnchor = 0;
            selection.clear();
            top = 0;
            update();
            return;
        }
        selected = qBound(0, i, int(list().size()) - 1);
        selection.clear();
        selection.insert(selected);
        selectionAnchor = selected;
        ensureCursorVisible();
        update();
    }
    void setCursorKeepSelection(int i) {
        if (list().isEmpty())
            return;
        selected = qBound(0, i, int(list().size()) - 1);
        ensureCursorVisible();
        update();
    }
    QList<int> selectedRows() const {
        QList<int> result;
        for (int i : selection)
            if (i >= 0 && i < list().size())
                result << i;
        std::sort(result.begin(), result.end());
        return result;
    }
    QList<int> actionRows() const {
        auto result = selectedRows();
        if (result.isEmpty() && !list().isEmpty() && selected >= 0 && selected < list().size())
            result << selected;
        return result;
    }
    void applyRangeTo(int row, bool add) {
        if (list().isEmpty())
            return;
        if (selectionAnchor < 0 || selectionAnchor >= list().size())
            selectionAnchor = selected;
        const int first = std::min(selectionAnchor, row);
        const int last = std::max(selectionAnchor, row);
        if (!add)
            selection.clear();
        for (int i = first; i <= last; ++i)
            selection.insert(i);
        selected = row;
        ensureCursorVisible();
        update();
    }
    void toggleRow(int row) {
        if (selection.contains(row))
            selection.remove(row);
        else
            selection.insert(row);
        selected = row;
        selectionAnchor = row;
        ensureCursorVisible();
        update();
    }
    void handleRowSelect(int row, Qt::KeyboardModifiers mods) {
        if (view == 2) {
            select(row);
            return;
        }
        if (mods & Qt::ShiftModifier)
            applyRangeTo(row, (mods & Qt::ControlModifier) != 0);
        else if (mods & Qt::ControlModifier)
            toggleRow(row);
        else
            select(row);
    }
    void extendSelectionTo(int row) {
        if (view == 2) {
            select(row);
            return;
        }
        if (list().isEmpty())
            return;
        row = qBound(0, row, int(list().size()) - 1);
        if (selectionAnchor < 0 || selectionAnchor >= list().size())
            selectionAnchor = selected;
        applyRangeTo(row, false);
    }
    void selectAllRows() {
        if (view == 2 || list().isEmpty())
            return;
        selected = qBound(0, selected, int(list().size()) - 1);
        selection.clear();
        for (int i = 0; i < list().size(); ++i)
            selection.insert(i);
        selectionAnchor = selected;
        update();
    }
    void selectNoneRows() {
        if (view == 2)
            return;
        selection.clear();
        selectionAnchor = selected;
        update();
    }
    void invertSelection() {
        if (view == 2 || list().isEmpty())
            return;
        QSet<int> inverted;
        for (int i = 0; i < list().size(); ++i)
            if (!selection.contains(i))
                inverted.insert(i);
        selection = inverted;
        selectionAnchor = selected;
        update();
    }
    void toggleCursorRow() {
        if (view == 2 || list().isEmpty())
            return;
        toggleRow(selected);
    }
    void browse(QString path) {
        registerHvscRoot(path);
        directory = QDir(path).absolutePath();
        browser.clear();
        QDir dir(directory);
        if (!dir.isRoot())
            browser << QFileInfo(dir.absoluteFilePath("..")).absoluteFilePath();
        for (auto &f : dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                         QDir::DirsFirst | QDir::Name | QDir::IgnoreCase))
            if (f.isDir() || supported(f))
                browser << f.absoluteFilePath();
        // Select the first real entry rather than the "..." parent row.
        select((!dir.isRoot() && browser.size() > 1) ? 1 : 0);
    }
    void cancelScans() {
        cancelAlbumSort();
        if (!folderImports.isEmpty())
            scheduleImportCheckpoint();
        folderImports.clear();
        activeImport.reset();
        scanCount = 0;
        scanStatus.clear();
    }
    void addFolderAsync(const QString &path) {
        queueFolderImport({importSource(path)});
    }
    static QString originUrlForChild(const QString &base, const QString &root,
                                     const QString &absolutePath) {
        if (base.isEmpty())
            return {};
        QUrl parent(base);
        QString path = parent.path(QUrl::FullyEncoded);
        if (!path.endsWith('/'))
            path += '/';
        const QString relative = QDir(root).relativeFilePath(absolutePath);
        QStringList encoded;
        for (const auto &segment : relative.split('/', Qt::SkipEmptyParts))
            encoded << QString::fromLatin1(QUrl::toPercentEncoding(segment));
        path += encoded.join('/');
        parent.setPath(path, QUrl::StrictMode);
        return parent.toString(QUrl::FullyEncoded);
    }
    static DropStageResult readImportStep(const DropSource &source, const QString &relative) {
        DropStageResult result;
        if (source.source.startsWith("http://") || source.source.startsWith("https://")) {
            result.files << source.source;
            return result;
        }
        const QString path = relative.isEmpty() ? source.source : QDir(source.source).filePath(relative);
        const QFileInfo info(path);
        if (!info.exists() || !info.isReadable()) {
            result.error = "Import paused: cannot read " + info.fileName();
            return result;
        }
        if (!info.isDir()) {
            const auto suffix = info.suffix().toLower();
            if (relative.isEmpty() && info.isFile() &&
                (supported(info) || suffix == "m3u" || suffix == "m3u8" || suffix == "pls"))
                result.files << info.absoluteFilePath();
            else if (!relative.isEmpty())
                result.error = "Import paused: folder has changed: " + info.fileName();
            return result;
        }
        result.folder = true;
        const QDir dir(path);
        const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
                                               QDir::Name | QDir::IgnoreCase);
        for (const auto &entry : entries) {
            if (entry.isDir()) {
                // Don't follow nested symlinks, which may lead back to an ancestor.
                if (!entry.isSymLink())
                    result.directories << (relative.isEmpty() ? entry.fileName()
                                                              : relative + "/" + entry.fileName());
            } else if (entry.isFile() && entry.isReadable() && supported(entry)) {
                result.files << entry.absoluteFilePath();
            }
        }
        // A share or folder can disappear while the directory is being read.
        // An unsuccessful listing can look empty; keep it pending instead of
        // committing an empty directory and moving past its tracks.
        if (!QFileInfo(path).exists()) {
            result.files.clear();
            result.directories.clear();
            result.error = "Import paused: folder is no longer available: " + info.fileName();
        }
        return result;
    }
#ifdef Q_OS_LINUX
    void resolveWithKioFuse(const QUrl &url, int depth, std::function<void(QString)> ok,
                            std::function<void(QString)> unavailable) {
        auto connection = QDBusConnection::sessionBus();
        if (!connection.isConnected()) {
            unavailable({});
            return;
        }
        QDBusMessage message = QDBusMessage::createMethodCall(
            "org.kde.KIOFuse", "/org/kde/KIOFuse", "org.kde.KIOFuse.VFS", "mountUrl");
        message << url.toString(QUrl::FullyEncoded);
        auto *watcher =
            new QDBusPendingCallWatcher(connection.asyncCall(message, 60000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [this, watcher, url, depth, ok, unavailable](QDBusPendingCallWatcher *call) {
                    call->deleteLater();
                    const QDBusPendingReply<QString> reply = *call;
                    if (reply.isError()) {
                        unavailable({});
                        return;
                    }
                    const QString path = reply.value();
                    if (!path.isEmpty() && QFileInfo::exists(path)) {
                        ok(path);
                        return;
                    }
                    if (depth == 0) {
                        const QString encodedPath = url.path(QUrl::FullyEncoded);
                        const int slash = encodedPath.lastIndexOf('/');
                        if (slash > 0) {
                            const QString name =
                                QUrl::fromPercentEncoding(encodedPath.mid(slash + 1).toUtf8());
                            QUrl parent = url;
                            parent.setPath(encodedPath.left(slash), QUrl::StrictMode);
                            resolveWithKioFuse(
                                parent, 1,
                                [ok, unavailable, name](QString parentPath) {
                                    const QString candidate =
                                        QDir(parentPath).absoluteFilePath(name);
                                    if (QFileInfo::exists(candidate))
                                        ok(candidate);
                                    else
                                        unavailable({});
                                },
                                unavailable);
                            return;
                        }
                    }
                    unavailable({});
                });
    }
#endif
    void resolveRemoteDropUrl(const QUrl &url, std::function<void(QString)> ok,
                              std::function<void(QString)> fail) {
        const QString target = displayRemoteUrl(url);
        const QString alreadyMounted = mountedPathForUrl(url);
        if (!alreadyMounted.isEmpty()) {
            ok(alreadyMounted);
            return;
        }
#ifdef Q_OS_LINUX
        resolveWithKioFuse(url, 0, ok, [this, url, target, ok, fail](QString) {
            const QString gio = QStandardPaths::findExecutable("gio");
            if (gio.isEmpty()) {
                fail("Cannot open " + target +
                     ": install kio-fuse or mount the share in the file manager");
                return;
            }
            auto *process = new QProcess(this);
            auto completed = std::make_shared<bool>(false);
            auto finish = [this, process, completed, url, target, ok, fail](bool success) {
                if (*completed)
                    return;
                *completed = true;
                process->deleteLater();
                if (success) {
                    const QString path = gvfsPathForUrl(url);
                    if (!path.isEmpty()) {
                        ok(path);
                        return;
                    }
                }
                fail("Cannot open " + target +
                     ": mount the share in the file manager or install kio-fuse");
            };
            connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                    [finish](int code, QProcess::ExitStatus status) {
                        finish(code == 0 && status == QProcess::NormalExit);
                    });
            connect(process, &QProcess::errorOccurred, this,
                    [finish](QProcess::ProcessError error) {
                        if (error == QProcess::FailedToStart)
                            finish(false);
                    });
            QTimer::singleShot(30000, process, [process] {
                if (process->state() != QProcess::NotRunning)
                    process->kill();
            });
            process->start(gio, {"mount", url.toString(QUrl::FullyEncoded)});
        });
#else
        fail("Cannot open " + target + ": mount the network share first");
#endif
    }
    DropSource importSource(const QString &path) const {
        QString origin = remoteOrigins.value(path);
#ifdef Q_OS_LINUX
        if (origin.isEmpty())
            origin = originUrlForNetworkPath(path);
#endif
        return {path, origin};
    }

    void queueFolderImport(QList<DropSource> sources, int insertAt = -1,
                           bool replace = false, bool start = false, bool preserveView = true) {
        if (sources.isEmpty())
            return;
        QHash<QString, int> seen;
        QList<DropSource> unique;
        for (const auto &source : sources) {
            const auto it = seen.constFind(source.source);
            if (it == seen.constEnd()) {
                seen.insert(source.source, unique.size());
                unique.append(source);
            } else if (unique[it.value()].origin.isEmpty() && !source.origin.isEmpty()) {
                unique[it.value()].origin = source.origin;
            }
        }
        if (unique.size() == 1 && unique.first().origin.isEmpty() &&
            QFileInfo(unique.first().source).isDir()) {
            const QString root = validHvscRoot(unique.first().source);
            if (!root.isEmpty()) {
                registerHvscRoot(root);
                if (replace) {
                    cancelScans();
                    clearQueue();
                }
                resetSearchView();
                openHvscDirectory(hvscRoot, false);
                return;
            }
        }
        if (replace)
            cancelScans();
        auto job = std::make_shared<FolderImport>();
        job->sources = std::move(unique);
        job->insertAt = insertAt;
        job->replace = replace;
        job->start = start;
        job->preserveView = preserveView;
        folderImports.append(job);
        saveImportCheckpoint();
        continueFolderImports();
    }

    void scheduleImportCheckpoint() {
        if (restore && !importCheckpointTimer.isActive())
            importCheckpointTimer.start(2000);
    }

    void writeImportCheckpoint() {
        importCheckpointTimer.stop();
        if (!restore) {
            settings.remove("playlistImportCheckpoint");
            return;
        }
        QVariantList imports;
        for (const auto &job : std::as_const(folderImports)) {
            QVariantList sources;
            for (const auto &source : std::as_const(job->sources))
                sources << QVariantMap{{"path", source.source}, {"origin", source.origin}};
            imports << QVariantMap{{"sources", sources}, {"directories", job->directories},
                                   {"insertAt", job->insertAt}, {"replace", job->replace},
                                   {"start", job->start}, {"preserveView", job->preserveView},
                                   {"paused", job->paused}};
        }
        const QSet<QString> playlistPaths(queue.begin(), queue.end());
        QStringList hidden;
        for (const auto &path : std::as_const(hiddenFolderTracks))
            if (playlistPaths.contains(path))
                hidden << path;
        QVariantMap origins;
        QSet<QString> retained = playlistPaths;
        for (const auto &path : std::as_const(favourites))
            retained.insert(path);
        for (auto it = remoteOrigins.cbegin(); it != remoteOrigins.cend(); ++it)
            if (retained.contains(it.key()) || playing == it.key())
                origins.insert(it.key(), it.value());
        // The visible rows and the traversal position must come from the same
        // snapshot, so replaying an uncommitted directory can't duplicate rows.
        settings.setValue("playlistImportCheckpoint",
                          QVariantMap{{"version", 1}, {"queue", queue}, {"hidden", hidden},
                                      {"dividersShown", folderDividersShown},
                                      {"origins", origins}, {"imports", imports}});
    }

    void saveImportCheckpoint() {
        writeImportCheckpoint();
        settings.sync();
    }

    void restoreImportCheckpoint() {
        if (!restore || !settings.contains("playlistImportCheckpoint"))
            return;
        const auto raw = settings.value("playlistImportCheckpoint");
        const auto checkpoint = raw.toMap();
        if (raw.metaType() != QMetaType::fromType<QVariantMap>() ||
            checkpoint.value("version").toInt() != 1 ||
            checkpoint.value("queue").metaType() != QMetaType::fromType<QStringList>() ||
            checkpoint.value("hidden").metaType() != QMetaType::fromType<QStringList>() ||
            checkpoint.value("origins").metaType() != QMetaType::fromType<QVariantMap>() ||
            checkpoint.value("imports").metaType() != QMetaType::fromType<QVariantList>()) {
            scanStatus = "Import recovery data could not be read";
            return;
        }
        queue = checkpoint.value("queue").toStringList();
        const auto hidden = checkpoint.value("hidden").toStringList();
        hiddenFolderTracks = QSet<QString>(hidden.begin(), hidden.end());
        folderDividersShown = checkpoint.value("dividersShown", true).toBool();
        restoredImportDividers = true;
        remoteOrigins.clear();
        const auto origins = checkpoint.value("origins").toMap();
        for (auto it = origins.cbegin(); it != origins.cend(); ++it)
            if (isRemoteFileUrl(QUrl(it.value().toString())))
                remoteOrigins.insert(it.key(), it.value().toString());
        bool rejectedEntry = false;
        for (const auto &item : checkpoint.value("imports").toList()) {
            const auto fields = item.toMap();
            auto job = std::make_shared<FolderImport>();
            bool valid = true;
            for (const auto &entry : fields.value("sources").toList()) {
                const auto source = entry.toMap();
                const auto path = source.value("path").toString();
                const auto origin = source.value("origin").toString();
                if ((!QDir::isAbsolutePath(path) && !path.startsWith("http://") &&
                     !path.startsWith("https://") && (path != origin || origin.isEmpty())) ||
                    (!origin.isEmpty() && !isRemoteFileUrl(QUrl(origin)))) {
                    valid = false;
                    break;
                }
                job->sources << DropSource{path, origin};
            }
            job->directories = fields.value("directories").toStringList();
            for (const auto &relative : std::as_const(job->directories))
                if (relative.isEmpty() || QDir::isAbsolutePath(relative) ||
                    relative == "." || relative == ".." || relative.startsWith("../") ||
                    QDir::cleanPath(relative) != relative)
                    valid = false;
            if (!valid || job->sources.isEmpty()) {
                rejectedEntry = true;
                scanStatus = "Some import recovery data could not be read";
                continue;
            }
            job->insertAt = qMax(-1, fields.value("insertAt", -1).toInt());
            job->replace = fields.value("replace").toBool();
            job->start = false; // Restoring an import should not autoplay.
            job->preserveView = true;
            job->paused = fields.value("paused").toBool();
            job->resolveSource = true;
            folderImports.append(job);
        }
    }

    void pauseFolderImport(const std::shared_ptr<FolderImport> &job, const QString &error) {
        job->paused = true;
        scanStatus = error;
        activeImport.reset();
        scheduleImportCheckpoint();
        continueFolderImports();
    }

    void retryFolderImports() {
        for (const auto &job : std::as_const(folderImports)) {
            if (!job->paused)
                continue;
            job->paused = false;
            job->resolveSource = true;
        }
        scheduleImportCheckpoint();
        continueFolderImports();
    }

    void applyImportStep(const std::shared_ptr<FolderImport> &job, const DropSource &source,
                         DropStageResult result) {
        if (quitting || activeImport != job)
            return;
        if (!result.error.isEmpty()) {
            pauseFolderImport(job, result.error);
            return;
        }
        bool added = false;
        if (!result.files.isEmpty()) {
            const auto before = queue.size();
            if (result.folder) {
                const auto folder = QFileInfo(result.files.first()).absolutePath();
                QSet<QString> folderTracks;
                for (const auto &file : std::as_const(result.files)) {
                    if (!source.origin.isEmpty())
                        remoteOrigins.insert(file, originUrlForChild(source.origin, source.source, file));
                    if (!folderDividersShown)
                        folderTracks.insert(file);
                }
                if (folderDividersShown)
                    result.files.prepend(folderDividerPrefix() + folder);
                insertPlaylistItems(std::move(result.files), {}, folderTracks, job->replace,
                                    job->start, false, job->insertAt, job->preserveView);
                added = true;
            } else {
                if (!source.origin.isEmpty())
                    remoteOrigins.insert(result.files.first(), source.origin);
                added = add(std::move(result.files), job->replace, job->start,
                            false, job->insertAt, job->preserveView, true);
            }
            if (added && job->insertAt >= 0)
                job->insertAt += qMax(0, int(queue.size() - before));
        }
        if (added) {
            job->replace = job->start = false;
            job->preserveView = true;
        }
        if (!job->directories.isEmpty())
            job->directories.removeLast();
        for (auto it = result.directories.crbegin(); it != result.directories.crend(); ++it)
            job->directories.append(*it);
        if (job->directories.isEmpty()) {
            job->sources.removeFirst();
            job->resolveSource = true;
        }
        if (job->sources.isEmpty())
            folderImports.removeOne(job);
        activeImport.reset();
        scheduleImportCheckpoint();
        continueFolderImports();
    }

    void continueFolderImports() {
        if (quitting || activeImport)
            return;
        scanCount = std::count_if(folderImports.cbegin(), folderImports.cend(),
                                  [](const auto &job) { return !job->paused; });
        const auto next = std::find_if(folderImports.cbegin(), folderImports.cend(),
                                       [](const auto &job) { return !job->paused; });
        if (next == folderImports.cend()) {
            if (scanStatus.startsWith("Scanning ") || scanStatus.isEmpty())
                scanStatus = folderImports.isEmpty() ? QString{} : "Import paused";
            applyFolderDividerVisibility();
            update();
            return;
        }
        const auto job = *next;
        const auto source = job->sources.first();
        const auto relative = job->directories.isEmpty() ? QString{} : job->directories.last();
        const auto name = relative.isEmpty() ? QFileInfo(source.source).fileName()
                                             : relative.section('/', -1);
        activeImport = job;
        scanStatus = "Scanning " + name + "...";
        update();
        if (!source.origin.isEmpty() && (job->resolveSource || !QDir::isAbsolutePath(source.source))) {
            resolveRemoteDropUrl(
                QUrl(source.origin),
                [this, job](QString path) {
                    if (quitting || activeImport != job)
                        return;
                    if (!QDir::isAbsolutePath(path)) {
                        pauseFolderImport(job, "Import paused: network folder is unavailable");
                        return;
                    }
                    job->sources.first().source = std::move(path);
                    job->resolveSource = false;
                    activeImport.reset();
                    continueFolderImports();
                },
                [this, job](QString error) {
                    if (!quitting && activeImport == job)
                        pauseFolderImport(job, "Import paused: " + error);
                });
            return;
        }

        // A directory listing can block on a network filesystem. Leave it
        // uncommitted until it returns, and don't join it when quitting.
        const auto result = std::make_shared<DropStageResult>();
        auto *reader = QThread::create([source, relative, result] {
            *result = readImportStep(source, relative);
        });
        connect(reader, &QThread::finished, this, [this, job, source, result] {
            applyImportStep(job, source, std::move(*result));
        });
        connect(reader, &QThread::finished, reader, &QObject::deleteLater);
        reader->start();
    }
    void moveRows(const QList<int> &rowsIn, int insertAt, int cursorInBlock = 0) {
        defaultOrderPending = false;
        auto &entries = list();
        QList<int> rows;
        for (int i : rowsIn)
            if (i >= 0 && i < entries.size() && !rows.contains(i))
                rows << i;
        std::sort(rows.begin(), rows.end());
        if (rows.isEmpty())
            return;
        QStringList block, remaining;
        for (int i = 0; i < entries.size(); ++i) {
            if (rows.contains(i))
                block << entries.at(i);
            else
                remaining << entries.at(i);
        }
        insertAt = qBound(0, insertAt, int(remaining.size()));
        QStringList result = remaining;
        for (int k = 0; k < block.size(); ++k)
            result.insert(insertAt + k, block.at(k));
        markedRows.clear();
        if (result == entries) {
            update();
            return;
        }
        entries = result;
        selection.clear();
        for (int k = 0; k < block.size(); ++k)
            selection.insert(insertAt + k);
        selected = qBound(0, insertAt + qBound(0, cursorInBlock, int(block.size()) - 1),
                          std::max(0, int(entries.size()) - 1));
        selectionAnchor = selected;
        ensureCursorVisible();
        update();
    }
    void nudgeSelection(int delta) {
        if (view == 2 || list().isEmpty())
            return;
        defaultOrderPending = false;
        auto rows = actionRows();
        if (rows.isEmpty())
            return;
        auto &entries = list();
        const int n = entries.size();
        if ((delta < 0 && rows.first() == 0) || (delta > 0 && rows.last() == n - 1))
            return;
        QSet<int> rowSet, targets;
        for (int r : rows) {
            const int target = r + delta;
            if (target < 0 || target >= n)
                return;
            rowSet.insert(r);
            targets.insert(target);
        }
        const QStringList old = entries;
        QStringList result(n);
        int selectedItem = 0, unselectedItem = 0;
        QList<int> sortedTargets;
        for (int t : targets)
            sortedTargets << t;
        std::sort(sortedTargets.begin(), sortedTargets.end());
        int targetIndex = 0;
        for (int pos = 0; pos < n; ++pos) {
            if (targetIndex < sortedTargets.size() && sortedTargets.at(targetIndex) == pos) {
                result[pos] = old.at(rows.at(selectedItem++));
                ++targetIndex;
            } else {
                while (rowSet.contains(unselectedItem))
                    ++unselectedItem;
                result[pos] = old.at(unselectedItem++);
            }
        }
        entries = result;
        selection = targets;
        selected = qBound(0, selected + delta, n - 1);
        selectionAnchor = selection.contains(selected) ? selected : sortedTargets.first();
        markedRows.clear();
        ensureCursorVisible();
        update();
    }
    void deleteSelection() {
        defaultOrderPending = false;
        auto &entries = list();
        QList<int> rows = actionRows();
        if (view == 3) {
            QList<int> filtered;
            for (int i : rows)
                if (entries.value(i) != searchParentEntry)
                    filtered << i;
            rows = filtered;
        }
        if (rows.isEmpty())
            return;
        if (view == 1)
            for (int i : rows)
                favouriteSongs.remove(entries.at(i));
        const int first = rows.first();
        for (int k = rows.size() - 1; k >= 0; --k)
            entries.removeAt(rows[k]);
        markedRows.clear();
        const int cursor = entries.isEmpty() ? 0 : qBound(0, first, int(entries.size()) - 1);
        selection.clear();
        if (!entries.isEmpty())
            selection.insert(cursor);
        selected = cursor;
        selectionAnchor = cursor;
        ensureCursorVisible();
        update();
    }
    void cropToSelection() {
        if (view != 0 || queue.isEmpty())
            return;
        const auto rows = actionRows();
        if (rows.isEmpty())
            return;
        QStringList kept;
        int newCursor = 0;
        for (int i = 0; i < queue.size(); ++i) {
            if (!rows.contains(i))
                continue;
            if (i == selected)
                newCursor = kept.size();
            kept << queue.at(i);
        }
        queue = kept;
        selection.clear();
        for (int i = 0; i < queue.size(); ++i)
            selection.insert(i);
        selected = qBound(0, newCursor, int(queue.size()) - 1);
        selectionAnchor = selected;
        markedRows.clear();
        ensureCursorVisible();
        update();
    }
    void clearQueue() {
        cancelScans();
        stop();
        defaultOrderPending = false;
        queue.clear();
        hiddenFolderTracks.clear();
        selection.clear();
        markedRows.clear();
        selected = selectionAnchor = top = 0;
        setView(0);
    }
    TrackMeta mergedMetadata(const QString &entry) const {
        TrackMeta meta;
        auto fill = [&](const TrackMeta &source) {
            if (meta.title.isEmpty())
                meta.title = source.title;
            if (meta.artist.isEmpty())
                meta.artist = source.artist;
            if (meta.album.isEmpty())
                meta.album = source.album;
            if (meta.track == 0)
                meta.track = source.track;
            if (meta.disc == 0)
                meta.disc = source.disc;
            if (meta.year == 0)
                meta.year = source.year;
        };
        if (const auto it = playlistMetadata.constFind(entry);
            it != playlistMetadata.constEnd())
            fill(*it);
        if (const auto it = archiveMetadata.constFind(entry);
            it != archiveMetadata.constEnd())
            fill(*it);
        if (const auto it = metadataCache.constFind(entry); it != metadataCache.constEnd())
            fill(*it);
        return meta;
    }
    bool knownRemotePath(const QString &path) const {
        if (remoteOrigins.contains(path))
            return true;
        const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (!runtime.isEmpty() &&
            (path.startsWith(runtime + "/kio-fuse") || path.startsWith(runtime + "/gvfs/")))
            return true;
        return path.startsWith(QDir::homePath() + "/.gvfs/");
    }
    qint64 safeModifiedMs(const QString &path) const {
        // Statting a stale network mount on the GUI thread can block the whole UI.
        if (knownRemotePath(path))
            return 0;
        return QFileInfo(path).lastModified().toMSecsSinceEpoch();
    }
    void applySort(SortKey key, bool descending) {
        if (view == 2 || list().isEmpty())
            return;
        auto &entries = list();
        const QString cursorPath = entries.value(selected);
        QStringList selectedPaths;
        for (int row : selection)
            if (row >= 0 && row < entries.size())
                selectedPaths << entries.at(row);
        QList<PlaylistPart> parts = splitManualParts(entries);
        const QSet<QString> folderTracks = collectFolderTracks(entries);
        QHash<QString, TrackMeta> metas;
        QHash<QString, qint64> mtimes, folderTimes;
        const bool needsTimes = key == SortKey::FolderDate || key == SortKey::Modified;
        for (const auto &part : parts) {
            for (const auto &track : part.second) {
                const TrackMeta meta = mergedMetadata(track);
                metas.insert(track, meta);
                if (!needsTimes)
                    continue;
                const qint64 modified = safeModifiedMs(track);
                mtimes.insert(track, modified);
                const QString folder = folderKey(track);
                auto it = folderTimes.find(folder);
                if (it == folderTimes.end())
                    folderTimes.insert(folder, modified);
                else if (modified > it.value())
                    it.value() = modified;
            }
        }
        auto compareText = [&](const QString &a, const QString &b, bool reverse) {
            const int order = a.compare(b, Qt::CaseInsensitive);
            if (order == 0)
                return 0;
            return (order < 0) != reverse ? -1 : 1;
        };
        auto compareTrack = [](int a, int b) {
            if (a == b)
                return 0;
            if (a == 0)
                return 1;
            if (b == 0)
                return -1;
            return a < b ? -1 : 1;
        };
        std::function<bool(const QString &, const QString &)> less;
        if (key == SortKey::Folder) {
            less = [&](const QString &a, const QString &b) {
                const int order =
                    compareText(folderKey(a), folderKey(b), descending);
                if (order != 0)
                    return order < 0;
                return byName(a, b);
            };
        } else if (key == SortKey::FolderDate) {
            less = [&](const QString &a, const QString &b) {
                const qint64 ta = folderTimes.value(folderKey(a));
                const qint64 tb = folderTimes.value(folderKey(b));
                if (ta != tb)
                    return descending ? ta > tb : ta < tb;
                const int order =
                    compareText(folderKey(a), folderKey(b), false);
                if (order != 0)
                    return order < 0;
                return byName(a, b);
            };
        } else if (key == SortKey::FolderTrack) {
            less = [&](const QString &a, const QString &b) {
                int order = compareText(folderKey(a), folderKey(b), false);
                if (order != 0)
                    return order < 0;
                const TrackMeta ma = metas.value(a), mb = metas.value(b);
                const QString aa =
                    ma.album.trimmed().isEmpty() ? folderKey(a) : ma.album.trimmed();
                const QString ab =
                    mb.album.trimmed().isEmpty() ? folderKey(b) : mb.album.trimmed();
                order = compareText(aa, ab, false);
                if (order != 0)
                    return order < 0;
                if (ma.disc != mb.disc)
                    return ma.disc < mb.disc;
                order = compareTrack(ma.track, mb.track);
                if (order != 0)
                    return order < 0;
                return byName(a, b);
            };
        } else if (key == SortKey::Album || key == SortKey::AlbumYear ||
                   key == SortKey::Artist) {
            less = [&, key, descending](const QString &a, const QString &b) {
                const TrackMeta ma = metas.value(a), mb = metas.value(b);
                const QString aa =
                    ma.album.trimmed().isEmpty() ? folderKey(a) : ma.album.trimmed();
                const QString ab =
                    mb.album.trimmed().isEmpty() ? folderKey(b) : mb.album.trimmed();
                int order = 0;
                if (key == SortKey::Artist) {
                    order = compareText(ma.artist.trimmed(), mb.artist.trimmed(), descending);
                    if (order != 0)
                        return order < 0;
                }
                if (key == SortKey::AlbumYear) {
                    const int ya = ma.year, yb = mb.year;
                    if (ya != yb) {
                        if (ya == 0)
                            return false;
                        if (yb == 0)
                            return true;
                        return descending ? ya > yb : ya < yb;
                    }
                }
                if (key != SortKey::Artist) {
                    order = compareText(aa, ab, descending);
                    if (order != 0)
                        return order < 0;
                } else {
                    order = compareText(aa, ab, false);
                    if (order != 0)
                        return order < 0;
                }
                if (ma.disc != mb.disc)
                    return ma.disc < mb.disc;
                order = compareTrack(ma.track, mb.track);
                if (order != 0)
                    return order < 0;
                return byName(a, b);
            };
        } else if (key == SortKey::Modified) {
            less = [&, descending](const QString &a, const QString &b) {
                const qint64 ta = mtimes.value(a), tb = mtimes.value(b);
                if (ta != tb)
                    return descending ? ta > tb : ta < tb;
                return byName(a, b);
            };
        } else {
            less = [&, descending](const QString &a, const QString &b) {
                return descending ? byName(b, a) : byName(a, b);
            };
        }
        for (auto &part : parts)
            std::sort(part.second.begin(), part.second.end(), less);
        QStringList result = buildOrganizedEntries(parts, folderTracks, key);
        entries = result;
        markedRows.clear();
        int cursor = cursorPath.isEmpty() ? -1 : entries.indexOf(cursorPath);
        if (cursor < 0)
            cursor = qBound(0, selected, std::max(0, int(entries.size()) - 1));
        selection.clear();
        for (const auto &path : selectedPaths) {
            const int row = entries.indexOf(path);
            if (row >= 0)
                selection.insert(row);
        }
        if (selection.isEmpty() && !entries.isEmpty())
            selection.insert(cursor);
        selected = selectionAnchor = cursor;
        ensureCursorVisible();
        update();
    }
    void cancelAlbumSort() {
        albumMetadataNeeded.clear();
        albumMetadataInFlight.clear();
        albumSortWaiting = false;
    }
    static bool tagSort(SortKey key) {
        return key == SortKey::Album || key == SortKey::AlbumYear || key == SortKey::Artist ||
               key == SortKey::FolderTrack;
    }
    void maybeApplyDefaultOrder() {
        if (!defaultOrderPending)
            return;
        if (view != 0 || scanCount != 0 || metadataFetching || !metadataInFlight.isEmpty() ||
            !albumMetadataNeeded.isEmpty() || albumSortWaiting)
            return;
        if (std::any_of(queue.begin(), queue.end(),
                        [this](const QString &entry) { return needsMetadata(entry); }))
            return;
        if (queue.isEmpty()) {
            defaultOrderPending = false;
            return;
        }
        defaultOrderPending = false;
        currentSortKey = SortKey::FolderTrack;
        currentSortDescending = false;
        applySort(SortKey::FolderTrack, false);
    }
    void sortList(SortKey key = SortKey::Filename, bool descending = false) {
        if (view == 2 || list().isEmpty())
            return;
        defaultOrderPending = false;
        currentSortKey = key;
        currentSortDescending = descending;
        cancelAlbumSort();
        if (!tagSort(key)) {
            applySort(key, descending);
            return;
        }
        QSet<QString> seen;
        for (const auto &entry : list()) {
            if (!QDir::isAbsolutePath(entry) || seen.contains(entry) ||
                metadataRead.contains(entry) || metadataUnavailable.contains(entry) ||
                metadataResolving.contains(entry))
                continue;
            seen.insert(entry);
            if (metadataInFlight.contains(entry))
                albumMetadataInFlight.insert(entry);
            else
                albumMetadataNeeded << entry;
        }
        if (albumMetadataNeeded.isEmpty()) {
            applySort(key, descending);
            return;
        }
        pendingSortKey = key;
        pendingSortDescending = descending;
        albumSortWaiting = true;
        metadataFetching = true;
        requestMetadata();
        update();
    }
    void applyTrackOrder(const QList<PlaylistPart> &parts, const QSet<QString> &folderTracks,
                         const QString &cursorPath, const QStringList &selectedPaths) {
        auto &entries = list();
        entries = buildOrganizedEntries(parts, folderTracks, SortKey::None);
        markedRows.clear();
        int cursor = cursorPath.isEmpty() ? -1 : entries.indexOf(cursorPath);
        if (cursor < 0)
            cursor = qBound(0, selected, std::max(0, int(entries.size()) - 1));
        selection.clear();
        for (const auto &path : selectedPaths) {
            const int row = entries.indexOf(path);
            if (row >= 0)
                selection.insert(row);
        }
        if (selection.isEmpty() && !entries.isEmpty())
            selection.insert(cursor);
        selected = selectionAnchor = cursor;
        ensureCursorVisible();
        update();
    }
    void reverseList() {
        if (view == 2 || list().isEmpty())
            return;
        defaultOrderPending = false;
        auto &entries = list();
        const QString cursorPath = entries.value(selected);
        QStringList selectedPaths;
        for (int row : selection)
            if (row >= 0 && row < entries.size())
                selectedPaths << entries.at(row);
        const QSet<QString> folderTracks = collectFolderTracks(entries);
        QList<PlaylistPart> parts = splitManualParts(entries);
        for (auto &part : parts)
            std::reverse(part.second.begin(), part.second.end());
        applyTrackOrder(parts, folderTracks, cursorPath, selectedPaths);
    }
    void randomizeList() {
        if (view == 2 || list().isEmpty())
            return;
        defaultOrderPending = false;
        auto &entries = list();
        const QString cursorPath = entries.value(selected);
        QStringList selectedPaths;
        for (int row : selection)
            if (row >= 0 && row < entries.size())
                selectedPaths << entries.at(row);
        const QSet<QString> folderTracks = collectFolderTracks(entries);
        QList<PlaylistPart> parts = splitManualParts(entries);
        for (auto &part : parts) {
            for (qsizetype i = part.second.size() - 1; i > 0; --i)
                std::swap(part.second[i],
                          part.second[QRandomGenerator::global()->bounded(int(i + 1))]);
        }
        applyTrackOrder(parts, folderTracks, cursorPath, selectedPaths);
    }
    void removeDuplicates() {
        if (view == 2 || list().isEmpty())
            return;
        defaultOrderPending = false;
        auto &entries = list();
        const int oldCount = entries.size();
        QSet<QString> seen;
        QSet<int> keep;
        for (int i = 0; i < oldCount; ++i) {
            const auto &path = entries.at(i);
            if (divider(path) || !seen.contains(path)) {
                if (!divider(path))
                    seen.insert(path);
                keep.insert(i);
            }
        }
        if (keep.size() == oldCount)
            return;
        QStringList result;
        for (int i = 0; i < oldCount; ++i)
            if (keep.contains(i))
                result << entries.at(i);
        entries = result;
        markedRows.clear();
        const int cursor = qBound(0, selected, std::max(0, int(entries.size()) - 1));
        selection.clear();
        if (!entries.isEmpty())
            selection.insert(cursor);
        selected = selectionAnchor = cursor;
        ensureCursorVisible();
        update();
    }
    void setView(int n) {
        if (view != n)
            cancelAlbumSort();
        view = n;
        markedRows.clear();
        cancelListInteraction();
        if (n == 2)
            browse(directory);
        else
            select(0);
    }
    bool hasSearchParent() const {
        if (searchHistory.isEmpty())
            return false;
        const auto &previous = searchHistory.last().results;
        return !previous.isEmpty() &&
               !(previous.size() == 1 && previous.first() == searchParentEntry);
    }
    void pushSearchHistory() {
        if (view != 3)
            return;
        searchHistory.append({searchMode, results, {}, {}});
    }
    void goBackSearch() {
        if (searchHistory.isEmpty())
            return;
        const auto previous = searchHistory.takeLast();
        results = previous.results;
        searchMode = previous.mode;
        searchStatus.clear();
        if (view != 3)
            setView(3);
        select(!results.isEmpty() && results.first() == searchParentEntry && results.size() > 1
                   ? 1
                   : 0);
        update();
    }
    void setSearchResults(const QStringList &items, SearchMode mode, const QString &status) {
        results = items;
        if (hasSearchParent() &&
            (results.isEmpty() || results.first() != searchParentEntry))
            results.prepend(searchParentEntry);
        searchMode = mode;
        searchStatus = status;
        if (view != 3)
            setView(3);
        select(!results.isEmpty() && results.first() == searchParentEntry && results.size() > 1
                   ? 1
                   : 0);
        update();
    }
    void resetSearchView() {
        results.clear();
        searchHistory.clear();
        searchStatus.clear();
        if (view != 3)
            setView(3);
    }
    quint64 beginSearchWait(const QString &status = {}, bool youtube = false) {
        const quint64 serial = ++searchBusySerial;
        searchBusy = true;
        searchBusyYouTube = youtube;
        searchPulseClock.restart();
        lastSearchPulseStep = -1;
        if (!status.isEmpty())
            searchStatus = status;
        update();
        return serial;
    }
    void endSearchWait(quint64 serial) {
        if (serial != searchBusySerial)
            return;
        searchBusy = false;
        searchBusyYouTube = false;
        update();
    }
    QString searchWaitLabel() const {
        if (searchBusy && view == 3) {
            const QString yt = ytdlp.status();
            if (yt.startsWith("Loading YouTube albums") || yt.startsWith("Installing yt-dlp") ||
                yt.startsWith("Updating yt-dlp") || yt.startsWith("Installing JS runtime"))
                return yt;
        }
        return searchStatus.isEmpty() ? QString("Searching...") : searchStatus;
    }
    QColor searchPulseFill() const {
        const double period = 1.6;
        double t = searchPulseClock.isValid() ? searchPulseClock.elapsed() / 1000.0 : 0.0;
        t = 0.5 + 0.5 * std::sin(t * 2.0 * std::numbers::pi / period);
        const QColor dark("#3f5c85"), light("#7c9dc6");
        return QColor::fromRgbF(dark.redF() + (light.redF() - dark.redF()) * t,
                                dark.greenF() + (light.greenF() - dark.greenF()) * t,
                                dark.blueF() + (light.blueF() - dark.blueF()) * t);
    }
    void runModlandSearch(const QString &query, bool switchView) {
        lastModlandQuery = query;
        if (switchView) {
            resetSearchView();
            searchMode = SearchMode::Modland;
            setView(3);
        } else {
            results.clear();
            selected = 0;
            selection.clear();
            top = 0;
            update();
        }
        const quint64 searchSerial = beginSearchWait("Searching Modland...");
        catalogue.search(query, modlandFormats, [this, searchSerial](QStringList hits) {
            if (searchSerial != searchBusySerial)
                return;
            results = hits;
            searchMode = SearchMode::Modland;
            searchStatus.clear();
            if (view == 3)
                select(0);
            endSearchWait(searchSerial);
            update();
        });
    }
    QString searchCacheDir() {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
                            "/online-search";
        QDir().mkpath(dir);
        return dir;
    }
    void fetchCachedText(const QString &url, const QString &cachePath, int maxAgeHours,
                         std::function<void(QByteArray)> done, std::function<void(QString)> fail) {
        const bool exists = QFileInfo::exists(cachePath) && QFileInfo(cachePath).size() > 0;
        if (exists &&
            QFileInfo(cachePath).lastModified().secsTo(QDateTime::currentDateTime()) <
                maxAgeHours * 3600) {
            QFile cached(cachePath);
            if (cached.open(QIODevice::ReadOnly)) {
                done(cached.readAll());
                return;
            }
        }
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "HippoPlayer/" HIPPO_VERSION);
        request.setTransferTimeout(30000);
        QNetworkReply *reply = searchNetwork.get(request);
        connect(reply, &QNetworkReply::finished, this, [=, this] {
            reply->deleteLater();
            if (reply->error() == QNetworkReply::NoError) {
                const QByteArray data = reply->readAll();
                QDir().mkpath(QFileInfo(cachePath).absolutePath());
                QSaveFile file(cachePath);
                if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size())
                    file.commit();
                done(data);
                return;
            }
            QFile stale(cachePath);
            if (exists && stale.open(QIODevice::ReadOnly)) {
                done(stale.readAll());
                return;
            }
            fail(reply->errorString());
        });
    }
    void loadRadioIndex(std::function<void()> ready, std::function<void(QString)> fail = {}) {
        if (radioIndexLoaded) {
            ready();
            return;
        }
        radioIndexBusy = true;
        const quint64 searchSerial = beginSearchWait("Radio: loading curated playlists...");
        fetchCachedText(
            "https://raw.githubusercontent.com/AlonDrilich/radio-playlists/main/index.json",
            searchCacheDir() + "/radio-index.json", 24,
            [this, ready, searchSerial](QByteArray data) {
                QJsonDocument doc = QJsonDocument::fromJson(data);
                QJsonArray playlists;
                if (doc.isObject())
                    playlists = doc.object().value("playlists").toArray();
                else if (doc.isArray())
                    playlists = doc.array();
                if (playlists.isEmpty()) {
                    radioIndexBusy = false;
                    searchStatus = "Radio playlist index was empty";
                    endSearchWait(searchSerial);
                    update();
                    return;
                }
                radioThemeByKey.clear();
                for (const auto &value : playlists) {
                    const auto obj = value.toObject();
                    RadioTheme theme;
                    theme.type = obj.value("type").toString();
                    theme.id = obj.value("id").toString();
                    theme.name = obj.value("name").toString();
                    theme.path = obj.value("path").toString();
                    theme.url = obj.value("url").toString();
                    theme.stations = obj.value("stations").toInt();
                    if (theme.type.isEmpty() || theme.name.isEmpty() || theme.url.isEmpty())
                        continue;
                    theme.key = "radio-theme:" + theme.type + ":" + theme.id;
                    radioThemeByKey.insert(theme.key, theme);
                }
                radioIndexLoaded = true;
                radioIndexBusy = false;
                ready();
                endSearchWait(searchSerial);
            },
            [this, fail, searchSerial](QString error) {
                radioIndexBusy = false;
                if (fail)
                    fail(error);
                else {
                    searchStatus = "Radio index error: " + error;
                    update();
                }
                endSearchWait(searchSerial);
            });
    }
    static QString jsonValueText(const QJsonValue &value) {
        if (value.isString())
            return value.toString();
        if (value.isArray()) {
            QStringList parts;
            for (const auto &entry : value.toArray())
                if (entry.isString())
                    parts << entry.toString();
            return parts.join(", ");
        }
        return {};
    }
    void openRadioRoot() {
        pushSearchHistory();
        setSearchResults({"radio-cat:top", "radio-cat:genres", "radio-cat:countries"},
                         SearchMode::RadioRoot, "Radio: choose Top, Genres or Countries");
    }
    void openRadioCategory(const QString &category) {
        QStringList items;
        for (auto it = radioThemeByKey.constBegin(); it != radioThemeByKey.constEnd(); ++it) {
            const auto &theme = it.value();
            if (category == "genres" && theme.type == "genre")
                items << it.key();
            else if (category == "countries" && theme.type == "country")
                items << it.key();
            else if (category == "top" && (theme.type == "top" || theme.path.startsWith("top/")))
                items << it.key();
        }
        std::sort(items.begin(), items.end(), [&](const QString &a, const QString &b) {
            return radioThemeByKey.value(a).name.compare(radioThemeByKey.value(b).name,
                                                         Qt::CaseInsensitive) < 0;
        });
        pushSearchHistory();
        setSearchResults(items, SearchMode::RadioThemes,
                         "Radio: " + category + " - Enter opens, W saves M3U");
    }
    void openRadioTheme(const QString &key) {
        const RadioTheme theme = radioThemeByKey.value(key);
        if (theme.url.isEmpty())
            return;
        const QString cachePath = searchCacheDir() + "/playlists/" + theme.path;
        const quint64 searchSerial = beginSearchWait("Radio: loading " + theme.name + "...");
        fetchCachedText(
            theme.url, cachePath, 24,
            [this, theme, searchSerial](QByteArray data) {
                if (searchSerial != searchBusySerial)
                    return;
                QStringList items;
                QHash<QString, TrackMeta> meta;
                parseStationPlaylist(data, items, meta);
                for (auto it = meta.constBegin(); it != meta.constEnd(); ++it)
                    playlistMetadata.insert(it.key(), it.value());
                pushSearchHistory();
                setSearchResults(items, SearchMode::RadioStations,
                                 "Radio: " + theme.name + " - " +
                                     QString::number(items.size()) + " stations");
                endSearchWait(searchSerial);
            },
            [this, theme, searchSerial](QString error) {
                if (searchSerial != searchBusySerial)
                    return;
                searchStatus = "Radio playlist error: " + error;
                endSearchWait(searchSerial);
                update();
            });
    }
    void searchRadioStations(const QString &query) {
        QUrl url("https://all.api.radio-browser.info/json/stations/search");
        QUrlQuery params;
        params.addQueryItem("name", query);
        params.addQueryItem("limit", "100");
        params.addQueryItem("hidebroken", "true");
        params.addQueryItem("order", "votes");
        params.addQueryItem("reverse", "true");
        url.setQuery(params);
        resetSearchView();
        const quint64 searchSerial = beginSearchWait("Searching radio stations...");
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "HippoPlayer/" HIPPO_VERSION);
        request.setTransferTimeout(30000);
        QNetworkReply *reply = searchNetwork.get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, searchSerial] {
            reply->deleteLater();
            if (searchSerial != searchBusySerial)
                return;
            if (reply->error() != QNetworkReply::NoError) {
                searchStatus = "Radio search error: " + reply->errorString();
                endSearchWait(searchSerial);
                update();
                return;
            }
            const auto array = QJsonDocument::fromJson(reply->readAll()).array();
            QStringList items;
            for (const auto &value : array) {
                const auto station = value.toObject();
                QString stream = station.value("url_resolved").toString();
                if (stream.isEmpty())
                    stream = station.value("url").toString();
                if (!stream.startsWith("http://") && !stream.startsWith("https://"))
                    continue;
                if (!items.contains(stream))
                    items << stream;
                TrackMeta meta;
                meta.title = station.value("name").toString().trimmed();
                meta.artist = station.value("country").toString().trimmed();
                const QString tags = station.value("tags").toString().trimmed();
                if (!tags.isEmpty())
                    meta.album = tags.section(',', 0, 1).trimmed();
                if (!meta.isEmpty())
                    playlistMetadata.insert(stream, meta);
            }
            setSearchResults(items, SearchMode::RadioStations,
                             items.isEmpty() ? QString("No radio stations found")
                                             : QString("Radio: %1 stations").arg(items.size()));
            endSearchWait(searchSerial);
        });
    }
    void searchArchive(const QString &query, bool liveOnly) {
        QString q = "(" + query + ") AND ";
        q += liveOnly ? "collection:(etree) AND -mediatype:(collection)" : "mediatype:(audio)";
        QUrl url("https://archive.org/advancedsearch.php");
        QUrlQuery params;
        params.addQueryItem("q", q);
        for (const QString &field : {"identifier", "title", "creator", "date", "year"})
            params.addQueryItem("fl[]", field);
        params.addQueryItem("rows", "50");
        params.addQueryItem("page", "1");
        params.addQueryItem("output", "json");
        params.addQueryItem("sort[]", "downloads desc");
        url.setQuery(params);
        resetSearchView();
        const quint64 searchSerial = beginSearchWait("Searching Archive.org audio...");
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "HippoPlayer/" HIPPO_VERSION);
        request.setTransferTimeout(30000);
        QNetworkReply *reply = searchNetwork.get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, searchSerial] {
            reply->deleteLater();
            if (searchSerial != searchBusySerial)
                return;
            if (reply->error() != QNetworkReply::NoError) {
                searchStatus = "Archive.org error: " + reply->errorString();
                endSearchWait(searchSerial);
                update();
                return;
            }
            const auto docs =
                QJsonDocument::fromJson(reply->readAll()).object().value("response").toObject()
                    .value("docs").toArray();
            QStringList items;
            archiveItemByKey.clear();
            for (const auto &value : docs) {
                const auto obj = value.toObject();
                ArchiveItem item;
                item.identifier = obj.value("identifier").toString();
                if (item.identifier.isEmpty())
                    continue;
                item.key = "archive-item:" + item.identifier;
                item.title = jsonValueText(obj.value("title"));
                item.creator = jsonValueText(obj.value("creator"));
                item.date = obj.value("date").toString(obj.value("year").toString());
                archiveItemByKey.insert(item.key, item);
                items << item.key;
            }
            setSearchResults(items, SearchMode::ArchiveItems,
                             items.isEmpty() ? QString("No Archive.org audio items found")
                                             : QString("Archive.org: %1 items").arg(items.size()));
            endSearchWait(searchSerial);
        });
    }
    void openArchiveItem(const QString &key) {
        const ArchiveItem item = archiveItemByKey.value(key);
        if (item.identifier.isEmpty())
            return;
        const quint64 searchSerial = beginSearchWait("Archive.org: loading " + item.identifier + "...");
        QNetworkRequest request(QUrl("https://archive.org/metadata/" +
                                     QString::fromLatin1(QUrl::toPercentEncoding(item.identifier))));
        request.setHeader(QNetworkRequest::UserAgentHeader, "HippoPlayer/" HIPPO_VERSION);
        request.setTransferTimeout(30000);
        QNetworkReply *reply = archiveNetwork.get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, item, searchSerial] {
            reply->deleteLater();
            if (searchSerial != searchBusySerial)
                return;
            if (reply->error() != QNetworkReply::NoError) {
                searchStatus = "Archive.org error: " + reply->errorString();
                endSearchWait(searchSerial);
                update();
                return;
            }
            const auto root = QJsonDocument::fromJson(reply->readAll()).object();
            const auto itemMeta = root.value("metadata").toObject();
            const QString itemCreator = jsonValueText(itemMeta.value("creator"));
            const QString itemTitle = jsonValueText(itemMeta.value("title"));
            struct Candidate {
                QString name;
                TrackMeta meta;
                int rank = 99;
            };
            QHash<QString, Candidate> best;
            auto audioExt = [](const QString &name) {
                const QString ext = QFileInfo(name).suffix().toLower();
                return QStringList{"mp3", "flac", "ogg", "oga", "opus", "m4a", "aac", "wav", "aiff"}
                    .contains(ext);
            };
            for (const auto &value : root.value("files").toArray()) {
                const auto file = value.toObject();
                const QString name = file.value("name").toString();
                if (name.isEmpty() || !audioExt(name))
                    continue;
                const QString format = file.value("format").toString().toLower();
                if (format.contains("metadata") || format.contains("spectrogram"))
                    continue;
                TrackMeta meta;
                meta.title = jsonValueText(file.value("title"));
                if (meta.title.isEmpty())
                    meta.title = QFileInfo(name).completeBaseName();
                meta.artist = jsonValueText(file.value("creator"));
                if (meta.artist.isEmpty())
                    meta.artist = jsonValueText(file.value("artist"));
                if (meta.artist.isEmpty())
                    meta.artist = itemCreator;
                meta.album = jsonValueText(file.value("album"));
                if (meta.album.isEmpty())
                    meta.album = itemTitle;
                int rank = 4;
                const QString ext = QFileInfo(name).suffix().toLower();
                if (ext == "mp3" || format.contains("mp3"))
                    rank = 1;
                else if (ext == "ogg" || ext == "opus" || format.contains("ogg") ||
                         format.contains("opus"))
                    rank = 2;
                else if (ext == "flac" || format.contains("flac"))
                    rank = 3;
                const QString original = file.value("original").toString();
                const QString trackKey = original.isEmpty() ? name : original;
                if (!best.contains(trackKey) || rank < best.value(trackKey).rank)
                    best.insert(trackKey, {name, meta, rank});
            }
            QStringList tracks;
            QList<Candidate> ordered = best.values();
            std::sort(ordered.begin(), ordered.end(), [](const Candidate &a, const Candidate &b) {
                return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
            });
            for (const auto &candidate : ordered) {
                const QString encoded =
                    QString::fromLatin1(QUrl::toPercentEncoding(candidate.name, "/"));
                const QString stream =
                    "https://archive.org/download/" +
                    QString::fromLatin1(QUrl::toPercentEncoding(item.identifier)) + "/" + encoded;
                archiveMetadata.insert(stream, candidate.meta);
                tracks << stream;
            }
            if (tracks.isEmpty()) {
                searchStatus = "Archive.org: no playable audio tracks in this item";
                endSearchWait(searchSerial);
                update();
                return;
            }
            pushSearchHistory();
            setSearchResults(tracks, SearchMode::ArchiveTracks,
                             "Archive.org: " + item.title + " - " +
                                 QString::number(tracks.size()) + " tracks");
            endSearchWait(searchSerial);
        });
    }
    void saveRadioTheme(const QString &key) {
        const RadioTheme theme = radioThemeByKey.value(key);
        if (theme.url.isEmpty())
            return;
        auto safeName = theme.name;
        safeName.replace('/', '-');
        auto path = QFileDialog::getSaveFileName(
            this, "Save radio playlist",
            QDir(saveDialogStartDir()).absoluteFilePath("Radio - " + safeName + ".m3u"),
            "M3U (*.m3u)");
        if (path.isEmpty())
            return;
        rememberSaveDirectory(path);
        const QString cachePath = searchCacheDir() + "/playlists/" + theme.path;
        fetchCachedText(
            theme.url, cachePath, 24,
            [this, path](QByteArray data) {
                QSaveFile file(path);
                if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() ||
                    !file.commit()) {
                    QMessageBox::warning(this, "Save failed", "Could not save radio playlist");
                    return;
                }
                searchStatus = "Saved " + QFileInfo(path).fileName();
                update();
            },
            [this](QString error) {
                searchStatus = "Radio playlist error: " + error;
                update();
            });
    }
    static bool isArchiveDownloadUrl(const QString &url) {
        QString identifier, fileName;
        return archiveFileParts(url, identifier, fileName);
    }
    static QString safeFilenamePart(QString text, int maxBytes = 0) {
        text = text.simplified();
        QString cleaned;
        const QString invalid = "<>:\"/\\|?*";
        for (QChar ch : text) {
            if (ch.unicode() < 32 || invalid.contains(ch))
                cleaned += '_';
            else
                cleaned += ch;
        }
        cleaned = cleaned.trimmed();
        while (cleaned.endsWith('.'))
            cleaned.chop(1);
        if (maxBytes > 0) {
            while (!cleaned.isEmpty() && cleaned.toUtf8().size() > maxBytes)
                cleaned.chop(1);
            cleaned = cleaned.trimmed();
            while (cleaned.endsWith('.'))
                cleaned.chop(1);
        }
        return cleaned;
    }
    QString saveDialogStartDir() const {
        const QString saved = settings.value("saveDirectory").toString();
        if (!saved.isEmpty() && QDir(saved).exists())
            return saved;
        if (!directory.isEmpty() && QDir(directory).exists())
            return directory;
        return QDir::homePath();
    }
    void rememberSaveDirectory(const QString &path) {
        if (path.isEmpty())
            return;
        const QFileInfo info(path);
        const QString dir = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
        if (dir.isEmpty() || !QDir(dir).exists())
            return;
        settings.setValue("saveDirectory", dir);
        settings.sync();
    }
    QString archiveAlbumFolder(const QString &url) const {
        const TrackMeta meta = mergedMetadata(url);
        const QString album = safeFilenamePart(meta.album, 120);
        return album.isEmpty() ? QString("Archive-downloads") : album;
    }
    QString archiveSaveStem(const QString &url) const {
        const TrackMeta meta = mergedMetadata(url);
        const QString originalName = QUrl::fromPercentEncoding(QUrl(url).fileName().toUtf8());
        const QFileInfo originalInfo(originalName);
        QString artist = safeFilenamePart(meta.artist);
        if (artist.isEmpty())
            artist = "Unknown Artist";
        QString title = safeFilenamePart(meta.title);
        if (title.isEmpty())
            title = safeFilenamePart(originalInfo.completeBaseName());
        if (title.isEmpty())
            title = "Unknown Track";
        QString album = safeFilenamePart(meta.album, 120);
        if (album.isEmpty())
            album = "Archive-downloads";
        QString stem = artist + " - " + title + " - " + album;
        while (stem.toUtf8().size() > 220 && stem.size() > 3)
            stem.chop(1);
        stem = stem.trimmed();
        while (stem.endsWith('.'))
            stem.chop(1);
        if (stem.isEmpty())
            stem = "Archive-downloads";
        return stem;
    }
    void saveArchiveProcessNext() {
        if (archiveSaveQueue.isEmpty()) {
            archiveSaveBusy = false;
            const QString message =
                archiveSaveFailed > 0
                    ? QString("Saved %1 Archive.org tracks, %2 failed")
                          .arg(archiveSaveDone)
                          .arg(archiveSaveFailed)
                    : QString("Saved %1 Archive.org tracks").arg(archiveSaveDone);
            scanStatus = message;
            update();
            QTimer::singleShot(5000, this, [this, message] {
                if (scanStatus == message) {
                    scanStatus.clear();
                    update();
                }
            });
            return;
        }
        const QString url = archiveSaveQueue.takeFirst();
        const QString originalName = QUrl::fromPercentEncoding(QUrl(url).fileName().toUtf8());
        const QFileInfo originalInfo(QFileInfo(originalName).fileName());
        const QString suffix =
            originalInfo.suffix().isEmpty() ? QString() : "." + originalInfo.suffix();
        const QString folderName = archiveAlbumFolder(url);
        const QString targetDir = QDir(archiveSaveDir).absoluteFilePath(folderName);
        const QString base = archiveSaveStem(url);
        QString target = QDir(targetDir).absoluteFilePath(base + suffix);
        int counter = 2;
        while (QFileInfo::exists(target)) {
            target = QDir(targetDir).absoluteFilePath(
                QString("%1 (%2)%3").arg(base).arg(counter++).arg(suffix));
        }
        const int current = archiveSaveDone + archiveSaveFailed + 1;
        scanStatus = QString("Saving Archive.org %1/%2: %3/%4")
                         .arg(current)
                         .arg(archiveSaveTotal)
                         .arg(folderName, QFileInfo(target).fileName());
        update();
        if (!QDir().mkpath(targetDir)) {
            ++archiveSaveFailed;
            QTimer::singleShot(0, this, [this] { saveArchiveProcessNext(); });
            return;
        }
        auto *output = new QSaveFile(target);
        if (!output->open(QIODevice::WriteOnly)) {
            delete output;
            ++archiveSaveFailed;
            QTimer::singleShot(0, this, [this] { saveArchiveProcessNext(); });
            return;
        }
        QNetworkRequest request{QUrl(url)};
        request.setHeader(QNetworkRequest::UserAgentHeader, "HippoPlayer/" HIPPO_VERSION);
        request.setTransferTimeout(60000);
        QNetworkReply *reply = archiveNetwork.get(request);
        connect(reply, &QNetworkReply::readyRead, this, [reply, output] {
            const QByteArray data = reply->readAll();
            if (!data.isEmpty() && output->write(data) != data.size())
                output->cancelWriting();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, output] {
            const bool ok = reply->error() == QNetworkReply::NoError && output->commit();
            if (!ok && reply->error() == QNetworkReply::NoError)
                output->cancelWriting();
            reply->deleteLater();
            delete output;
            if (ok)
                ++archiveSaveDone;
            else
                ++archiveSaveFailed;
            QTimer::singleShot(0, this, [this] { saveArchiveProcessNext(); });
        });
    }
    void saveArchiveUrls(QStringList urls, const QString &destination = {}) {
        QStringList filtered;
        for (const auto &url : urls)
            if (isArchiveDownloadUrl(url) && !filtered.contains(url))
                filtered << url;
        if (filtered.isEmpty())
            return;
        if (archiveSaveBusy) {
            scanStatus = "An Archive.org save is already running";
            update();
            return;
        }
        QString dir = destination;
        if (dir.isEmpty()) {
            dir = QFileDialog::getExistingDirectory(this, "Save Archive.org tracks",
                                                    saveDialogStartDir());
            if (!dir.isEmpty())
                rememberSaveDirectory(dir);
        }
        if (dir.isEmpty())
            return;
        archiveSaveDir = QDir(dir).absolutePath();
        archiveSaveQueue = filtered;
        archiveSaveTotal = filtered.size();
        archiveSaveDone = archiveSaveFailed = 0;
        archiveSaveBusy = true;
        saveArchiveProcessNext();
    }
    QStringList archiveUrlsInRows(const QList<int> &rows) const {
        QStringList urls;
        for (int row : rows) {
            const QString value = list().value(row);
            if (isArchiveDownloadUrl(value) && !urls.contains(value))
                urls << value;
        }
        return urls;
    }
    QStringList allArchiveUrls() const {
        QStringList urls;
        for (int i = 0; i < list().size(); ++i) {
            const QString value = list().at(i);
            if (isArchiveDownloadUrl(value) && !urls.contains(value))
                urls << value;
        }
        return urls;
    }
    QStringList youtubeUrlsInRows(const QList<int> &rows) const {
        QStringList urls;
        for (int row : rows) {
            const QString value = list().value(row);
            if (ytdlp.isYoutubeUrl(value) && !urls.contains(value))
                urls << value;
        }
        return urls;
    }
    QStringList allYoutubeUrls() const {
        QStringList urls;
        for (const auto &value : list())
            if (ytdlp.isYoutubeUrl(value) && !urls.contains(value))
                urls << value;
        return urls;
    }
    void applyYoutubeMetadata(const QString &url, const YouTubeResult &info) {
        if (info.title.isEmpty())
            return;
        auto merge = [](QString &dst, const QString &src) {
            if (!src.isEmpty())
                dst = src;
        };
        auto &full = youtubeInfo[url];
        full.url = url;
        merge(full.id, info.id);
        merge(full.title, info.title);
        merge(full.channel, info.channel);
        merge(full.artist, info.artist);
        merge(full.album, info.album);
        merge(full.uploader, info.uploader);
        merge(full.uploadDate, info.uploadDate);
        if (info.duration > 0)
            full.duration = info.duration;
        if (info.totalDuration > 0)
            full.totalDuration = info.totalDuration;
        if (!info.tracks.isEmpty())
            full.tracks = info.tracks;
        if (info.playlist)
            full.playlist = true;
        if (info.count > 0)
            full.count = info.count;
        const QString artist = !full.artist.isEmpty() ? full.artist : full.channel;
        TrackMeta meta{full.title, artist, full.album};
        playlistMetadata.insert(url, meta);
        if (playing == url) {
            audio.title = meta.title;
            audio.artist = meta.artist;
            audio.album = meta.album;
            audio.displayName =
                meta.artist.isEmpty() ? meta.title : meta.title + " - " + meta.artist;
        }
    }
    void loadYoutubeSidecar(const QString &audioPath, const QString &url) {
        const QFileInfo fi(audioPath);
        QFile file(fi.absolutePath() + "/" + fi.completeBaseName() + ".meta.json");
        if (!file.open(QIODevice::ReadOnly))
            return;
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject())
            return;
        const auto obj = doc.object();
        YouTubeResult info;
        info.id = obj.value("id").toString();
        info.url = obj.value("webpage_url").toString();
        if (info.url.isEmpty())
            info.url = url;
        info.title = obj.value("title").toString();
        info.channel = obj.value("channel").toString();
        info.uploader = obj.value("uploader").toString();
        info.artist = obj.value("artist").toString();
        info.album = obj.value("album").toString();
        info.uploadDate = obj.value("upload_date").toString();
        info.duration = obj.value("duration").toInt();
        if (!info.title.isEmpty())
            applyYoutubeMetadata(url.isEmpty() ? info.url : url, info);
    }
    QString youtubeDescription(const QString &url) const {
        const YouTubeResult info = youtubeInfo.value(url);
        const TrackMeta meta = mergedMetadata(url);
        QStringList lines;
        const QString channel = !info.channel.isEmpty() ? info.channel : info.uploader;
        const QString artist = !info.artist.isEmpty() ? info.artist : meta.artist;
        // The channel/artist is already shown in the details line unless a
        // separate artist differs from the channel.
        if (!artist.isEmpty() && artist != channel)
            lines << "Artist: " + artist;
        if (!channel.isEmpty() && channel != artist)
            lines << "Channel: " + channel;
        const QString album = !info.album.isEmpty() ? info.album : meta.album;
        if (!album.isEmpty())
            lines << "Album: " + album;
        if (info.uploadDate.size() == 8)
            lines << QString("Uploaded: %1-%2-%3")
                         .arg(info.uploadDate.mid(0, 4), info.uploadDate.mid(4, 2),
                              info.uploadDate.mid(6, 2));
        if (info.duration > 0)
            lines << "Duration: " + clockText(qint64(info.duration) * 1000);
        if (!url.isEmpty())
            lines << "URL: " + url;
        return lines.join('\n');
    }
    void openYouTubeRoot(const QString &query = {}) {
        lastYouTubeQuery = query.trimmed();
        pushSearchHistory();
        setSearchResults({"yt-cat:songs", "yt-cat:albums", "yt-cat:playlists"},
                         SearchMode::YouTubeRoot,
                         "YouTube: choose Songs, Albums or Playlists");
    }
    void runYouTubeCategory(const QString &category, const QString &query) {
        QString text = query.trimmed();
        if (text.isEmpty()) {
            bool ok = false;
            text = QInputDialog::getText(this, "YouTube search",
                                         "Search " + category + " for:", QLineEdit::Normal,
                                         lastYouTubeQuery, &ok)
                       .trimmed();
            if (!ok || text.isEmpty())
                return;
        }
        lastYouTubeQuery = text;
        pushSearchHistory();
        const YtDlp::SearchCategory kind =
            category == "albums"    ? YtDlp::SearchCategory::Albums
            : category == "playlists" ? YtDlp::SearchCategory::Playlists
                                      : YtDlp::SearchCategory::Songs;
        if (view != 3)
            setView(3);
        const quint64 searchSerial =
            beginSearchWait("Searching YouTube " + category + "...", true);
        const auto guard = QPointer<Hippo>(this);
        ytdlp.search(text, kind, 25,
                     [this, guard, category, searchSerial](const QList<YouTubeResult> &items,
                                                           const QString &error) {
            if (!guard || searchSerial != searchBusySerial)
                return;
            if (!error.isEmpty()) {
                searchStatus = "YouTube: " + error;
                endSearchWait(searchSerial);
                update();
                return;
            }
            QStringList urls;
            for (const auto &item : items) {
                if (item.playlist)
                    youtubeLists.insert(item.url, item);
                else
                    youtubeLists.remove(item.url);
                applyYoutubeMetadata(item.url, item);
                if (!urls.contains(item.url))
                    urls << item.url;
            }
            const SearchMode mode = category == "albums"      ? SearchMode::YouTubeAlbums
                                    : category == "playlists" ? SearchMode::YouTubePlaylists
                                                              : SearchMode::YouTubeSongs;
            const QString status =
                mode == SearchMode::YouTubeAlbums
                    ? QString("YouTube albums: %1 - Enter opens, I lists tracks").arg(urls.size())
                    : QString("YouTube %1: %2 results").arg(category).arg(urls.size());
            setSearchResults(urls, mode, status);
            endSearchWait(searchSerial);
        });
    }
    void openYouTubeList(const QString &url, const QString &title = {}) {
        pushSearchHistory();
        if (view != 3)
            setView(3);
        const quint64 searchSerial =
            beginSearchWait(QString("Loading YouTube ") +
                                (youtubeLists.value(url).playlist ? "playlist" : "album") + "...",
                            true);
        const auto guard = QPointer<Hippo>(this);
        ytdlp.playlist(url, 50,
                       [this, guard, url, title, searchSerial](
                           const QList<YouTubeResult> &items, const QString &listTitle,
                           const QString &error) {
            if (!guard || searchSerial != searchBusySerial)
                return;
            if (!error.isEmpty()) {
                searchStatus = "YouTube: " + error;
                endSearchWait(searchSerial);
                update();
                return;
            }
            QStringList urls;
            for (const auto &item : items) {
                applyYoutubeMetadata(item.url, item);
                if (!urls.contains(item.url))
                    urls << item.url;
            }
            const QString name = !title.isEmpty()   ? title
                                 : !listTitle.isEmpty() ? listTitle
                                                        : mergedMetadata(url).title;
            setSearchResults(urls, SearchMode::YouTubePlaylistTracks,
                             QString("YouTube: %1 - %2 tracks")
                                 .arg(name.isEmpty() ? "playlist" : name)
                                 .arg(urls.size()));
            endSearchWait(searchSerial);
        });
    }
    void searchYoutube(const QString &text) {
        if (text.trimmed().isEmpty()) {
            openYouTubeRoot();
            return;
        }
        resetSearchView();
        lastYouTubeQuery = text.trimmed();
        results = {"yt-cat:songs", "yt-cat:albums", "yt-cat:playlists"};
        searchMode = SearchMode::YouTubeRoot;
        runYouTubeCategory("songs", text);
    }
    void expandYoutubeListInQueue(const QString &url) {
        scanStatus = "Loading YouTube playlist...";
        update();
        const auto guard = QPointer<Hippo>(this);
        ytdlp.playlist(url, 100, [this, guard, url](const QList<YouTubeResult> &items,
                                                    const QString &, const QString &error) {
            if (!guard || playing != url)
                return;
            if (!error.isEmpty()) {
                scanStatus = "YouTube: " + error;
                update();
                return;
            }
            QStringList urls;
            for (const auto &item : items) {
                applyYoutubeMetadata(item.url, item);
                if (ytdlp.isYoutubeUrl(item.url) && !urls.contains(item.url))
                    urls << item.url;
            }
            if (urls.isEmpty()) {
                scanStatus = "YouTube playlist is empty";
                update();
                return;
            }
            scanStatus.clear();
            if (const int idx = queue.indexOf(url); idx >= 0) {
                queue.removeAt(idx);
                for (int i = 0; i < urls.size(); ++i)
                    queue.insert(idx + i, urls[i]);
                if (view != 0)
                    setView(0);
                startTrack(idx);
                update();
                return;
            }
            if (view != 0)
                setView(0);
            playing = urls.first();
            const TrackMeta meta = mergedMetadata(playing);
            audio.displayName =
                meta.artist.isEmpty() ? meta.title : meta.title + " - " + meta.artist;
            startYouTubeTrack(playing, 0);
            update();
        });
    }
    QString youtubeCacheDir() const {
        return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/youtube";
    }
    void cancelYoutubePrefetch() {
        ++youtubePrefetchSerial;
        if (!youtubePrefetchingUrl.isEmpty()) {
            youtubePrefetcher.cancel();
            youtubePrefetchingUrl.clear();
        }
    }
    void scheduleYoutubePrefetch(const QString &currentUrl) {
        cancelYoutubePrefetch();
        if (!ytdlp.isYoutubeUrl(currentUrl))
            return;
        const int serial = youtubePlaySerial;
        QTimer::singleShot(2500, this, [this, serial, currentUrl]() {
            if (serial != youtubePlaySerial || playing != currentUrl || youtubeFetching)
                return;
            if (mode == 2 || mode == 3)
                return;
            auto &tracks = items(source);
            if (tracks.isEmpty())
                return;
            const int i = current >= 0 && tracks.value(current) == currentUrl
                              ? current
                              : int(tracks.indexOf(currentUrl));
            if (i < 0)
                return;
            int next = -1;
            const int count = int(tracks.size());
            if (mode == 1) {
                for (int step = 1; step < count; ++step) {
                    const int candidate = (i + step) % count;
                    if (!divider(tracks[candidate])) {
                        next = candidate;
                        break;
                    }
                }
            } else {
                for (int candidate = i + 1; candidate < count; ++candidate) {
                    if (!divider(tracks[candidate])) {
                        next = candidate;
                        break;
                    }
                }
            }
            if (next < 0)
                return;
            const QString nextUrl = tracks.at(next);
            if (!ytdlp.isYoutubeUrl(nextUrl) || ytdlp.isYoutubeListUrl(nextUrl) ||
                nextUrl == currentUrl)
                return;
            const QString cache = youtubeCacheDir();
            if (!YtDlp::cachedAudioPath(nextUrl, cache).isEmpty())
                return;
            const quint64 prefetchSerial = ++youtubePrefetchSerial;
            youtubePrefetchingUrl = nextUrl;
            const auto guard = QPointer<Hippo>(this);
            youtubePrefetcher.preparePlayback(
                nextUrl, cache,
                [this, guard, prefetchSerial, nextUrl](const QString &path, const QString &error) {
                    if (!guard || prefetchSerial != youtubePrefetchSerial)
                        return;
                    youtubePrefetchingUrl.clear();
                    if (error.isEmpty())
                        loadYoutubeSidecar(path, nextUrl);
                });
        });
    }
    static bool youtubeErrorIsDefinitive(const QString &error) {
        const QString s = error.toLower();
        return s.contains("drm-protected") || s.contains("drm protected") ||
               s.contains("unsupported youtube") || s.contains("video unavailable") ||
               s.contains("this video is unavailable") || s.contains("has been removed") ||
               s.contains("private video") || s.contains("members-only") ||
               s.contains("members only") || s.contains("not available in your country") ||
               s.contains("playlist is empty") || s.contains("copyright");
    }
    void startYouTubeTrack(const QString &url, int sub) {
        const int serial = ++youtubePlaySerial;
        youtubeFetching = true;
        const auto guard = QPointer<Hippo>(this);
        auto attempt = std::make_shared<int>(0);
        auto tryFetch = std::make_shared<std::function<void()>>();
        *tryFetch = [this, guard, serial, url, sub, attempt, tryFetch]() {
            if (!guard || serial != youtubePlaySerial || playing != url)
                return;
            scanStatus = *attempt == 0
                             ? QString("Fetching YouTube audio...")
                             : QString("Retrying YouTube audio (%1/3)...").arg(*attempt + 1);
            update();
            const QString cache = youtubeCacheDir();
            ytdlp.preparePlayback(
                url, cache,
                [this, guard, serial, url, sub, attempt, tryFetch](const QString &path,
                                                                   const QString &error) {
                    if (!guard || serial != youtubePlaySerial)
                        return;
                    if (!error.isEmpty()) {
                        if (error.contains("cancelled", Qt::CaseInsensitive) ||
                            error.contains("canceled", Qt::CaseInsensitive)) {
                            youtubeFetching = false;
                            scanStatus = "YouTube: " + error;
                            audio.error = scanStatus;
                            update();
                            return;
                        }
                        const bool definitive = youtubeErrorIsDefinitive(error);
                        if (!definitive && *attempt < 2) {
                            const int used = (*attempt)++;
                            const int delayMs = used == 0 ? 4000 : 10000;
                            scanStatus =
                                QString("YouTube retry %1/2: %2").arg(*attempt).arg(error);
                            update();
                            QTimer::singleShot(
                                delayMs, this, [this, guard, serial, url, tryFetch]() {
                                    if (!guard || serial != youtubePlaySerial || playing != url)
                                        return;
                                    (*tryFetch)();
                                });
                            return;
                        }
                        youtubeFetching = false;
                        scanStatus = "YouTube: " + error;
                        audio.error = scanStatus;
                        // Track-specific errors can advance to the next result;
                        // transient failures stay put instead of cascading skips.
                        if (definitive)
                            advance = true;
                        update();
                        return;
                    }
                    youtubeFetching = false;
                    scanStatus.clear();
                    if (playing != url) {
                        update();
                        return;
                    }
                    loadYoutubeSidecar(path, url);
                    const TrackMeta meta = mergedMetadata(url);
                    audio.setMetadataOverride(meta.title, meta.artist, meta.album,
                                              youtubeDescription(url));
                    audio.play(path, sub);
                    if (!meta.title.isEmpty()) {
                        audio.title = meta.title;
                        audio.artist = meta.artist;
                        audio.album = meta.album;
                        audio.displayName =
                            meta.artist.isEmpty() ? meta.title : meta.title + " - " + meta.artist;
                    }
                    scheduleYoutubePrefetch(url);
                    update();
                });
        };
        const TrackMeta known = mergedMetadata(url);
        if (!known.title.isEmpty()) {
            audio.title = known.title;
            audio.displayName =
                known.artist.isEmpty() ? known.title : known.title + " - " + known.artist;
            (*tryFetch)();
            return;
        }
        scanStatus = "Fetching YouTube info...";
        update();
        ytdlp.info(url, [this, guard, serial, url, tryFetch](const YouTubeResult &info,
                                                             const QString &) {
            if (!guard || serial != youtubePlaySerial || playing != url)
                return;
            applyYoutubeMetadata(url, info);
            if (view == 0 || view == 1 || view == 3)
                update();
            (*tryFetch)();
        });
    }
    QString youtubeTrackLabel(const QString &url) const {
        const YouTubeResult info = youtubeInfo.value(url);
        const TrackMeta meta = mergedMetadata(url);
        const QString title = !meta.title.isEmpty() ? meta.title : info.title;
        QString artist = !meta.artist.isEmpty() ? meta.artist : info.artist;
        if (artist.isEmpty())
            artist = !info.channel.isEmpty() ? info.channel : info.uploader;
        if (title.isEmpty())
            return url;
        return artist.isEmpty() ? title : artist + " - " + title;
    }
    void saveYoutubeProcessNext() {
        if (youtubeDownloadQueue.isEmpty()) {
            if (!youtubeRetryQueue.isEmpty()) {
                scanStatus = QString("Retrying %1 YouTube track(s)...")
                                 .arg(youtubeRetryQueue.size());
                update();
                QTimer::singleShot(3000, this, [this] {
                    if (!youtubeDownloadQueue.isEmpty() || youtubeRetryQueue.isEmpty())
                        return;
                    youtubeDownloadQueue = youtubeRetryQueue;
                    youtubeRetryQueue.clear();
                    saveYoutubeProcessNext();
                });
                return;
            }
            {
                youtubeDownloadBusy = false;
                const int failed = youtubeDownloadFailureList.size();
                const QString message =
                    failed > 0 ? QString("Saved %1 YouTube tracks, %2 failed")
                                     .arg(youtubeDownloadDone)
                                     .arg(failed)
                               : QString("Saved %1 YouTube tracks").arg(youtubeDownloadDone);
                scanStatus = message;
                update();
                if (failed > 0) {
                    QStringList details;
                    for (const auto &entry : youtubeDownloadFailureList)
                        details << QString("%1\n  %2").arg(entry.first, entry.second);
                    QMessageBox::warning(
                        this, "YouTube downloads",
                        QString("Saved %1 YouTube track(s); %2 failed after retry:\n\n%3")
                            .arg(youtubeDownloadDone)
                            .arg(failed)
                            .arg(details.join("\n\n")));
                }
                youtubeDownloadFailureList.clear();
                QTimer::singleShot(6000, this, [this, message] {
                    if (scanStatus == message) {
                        scanStatus.clear();
                        update();
                    }
                });
                return;
            }
        }
        const QString url = youtubeDownloadQueue.takeFirst();
        const bool isRetry = youtubeRetryUsed.contains(url);
        const QString label = youtubeTrackLabel(url);
        const int processed = youtubeDownloadDone + youtubeDownloadFailed;
        scanStatus = isRetry ? QString("Retrying YouTube audio: %1").arg(label)
                             : QString("Downloading YouTube audio %1/%2: %3")
                                   .arg(processed + 1)
                                   .arg(youtubeDownloadTotal)
                                   .arg(label);
        update();
        const auto guard = QPointer<Hippo>(this);
        youtubeDownloader.download(url, youtubeDownloadDir,
                       [this, guard, url](bool ok, const QString &message) {
                           if (!guard)
                               return;
                           if (!ok && (message.contains("cancelled", Qt::CaseInsensitive) ||
                                       message.contains("canceled", Qt::CaseInsensitive))) {
                               youtubeDownloadQueue.clear();
                               youtubeRetryQueue.clear();
                               youtubeRetryUsed.clear();
                               youtubeDownloadFailureList.clear();
                               youtubeDownloadFailed = 0;
                               youtubeDownloadBusy = false;
                               const QString cancelled = "YouTube download cancelled";
                               scanStatus = cancelled;
                               update();
                               QTimer::singleShot(4000, this, [this, cancelled] {
                                   if (scanStatus == cancelled) {
                                       scanStatus.clear();
                                       update();
                                   }
                               });
                               return;
                           }
                           if (ok) {
                               ++youtubeDownloadDone;
                           } else if (!youtubeRetryUsed.contains(url)) {
                               youtubeRetryUsed.insert(url);
                               youtubeRetryQueue << url;
                           } else {
                               ++youtubeDownloadFailed;
                               youtubeDownloadFailureList.append(
                                   {youtubeTrackLabel(url), message});
                           }
                           QTimer::singleShot(0, this, [this] { saveYoutubeProcessNext(); });
                       },
                       [this, guard](const QString &status) {
                           if (!guard)
                               return;
                           scanStatus = status;
                           update();
                       });
    }
    void beginYoutubeDownloads(const QStringList &filtered, const QString &dir) {
        youtubeDownloadDir = QDir(dir).absolutePath();
        youtubeDownloadQueue = filtered;
        youtubeRetryQueue.clear();
        youtubeRetryUsed.clear();
        youtubeDownloadFailureList.clear();
        youtubeDownloadTotal = filtered.size();
        youtubeDownloadDone = youtubeDownloadFailed = 0;
        youtubeDownloadBusy = true;
        saveYoutubeProcessNext();
    }
    void downloadYoutubeUrls(QStringList urls, const QString &destination = {}) {
        QStringList filtered;
        for (const auto &url : urls)
            if (ytdlp.isYoutubeUrl(url) && !filtered.contains(url))
                filtered << url;
        if (filtered.isEmpty())
            return;
        if (youtubeDownloadBusy) {
            scanStatus = "A YouTube download is already running";
            update();
            return;
        }
        QString dir = destination;
        if (dir.isEmpty()) {
            dir = QFileDialog::getExistingDirectory(this, "Save YouTube audio",
                                                    saveDialogStartDir());
            if (!dir.isEmpty())
                rememberSaveDirectory(dir);
        }
        if (dir.isEmpty())
            return;
        QStringList lists;
        for (const auto &url : filtered)
            if (ytdlp.isYoutubeListUrl(url))
                lists << url;
        if (lists.isEmpty()) {
            beginYoutubeDownloads(filtered, dir);
            return;
        }
        auto tracks = std::make_shared<QStringList>();
        for (const auto &url : filtered)
            if (!ytdlp.isYoutubeListUrl(url))
                *tracks << url;
        scanStatus = "Loading YouTube playlist for download...";
        update();
        const auto guard = QPointer<Hippo>(this);
        auto expandLists = std::make_shared<std::function<void(int)>>();
        *expandLists = [this, guard, lists, dir, tracks, expandLists](int index) {
            if (index >= lists.size()) {
                if (tracks->isEmpty())
                    scanStatus = "YouTube playlist is empty";
                else
                    beginYoutubeDownloads(*tracks, dir);
                update();
                return;
            }
            youtubeDownloader.playlist(lists.at(index), 50,
                           [this, guard, lists, dir, index, tracks, expandLists](
                               const QList<YouTubeResult> &items, const QString &,
                               const QString &error) {
                               if (!guard)
                                   return;
                               if (!error.isEmpty()) {
                                   scanStatus = "YouTube: " + error;
                                   update();
                                   return;
                               }
                               for (const auto &item : items) {
                                   applyYoutubeMetadata(item.url, item);
                                   if (!tracks->contains(item.url))
                                       *tracks << item.url;
                               }
                               (*expandLists)(index + 1);
                           });
        };
        (*expandLists)(0);
    }
    void youtubeInstallOrUpdate() {
        const auto guard = QPointer<Hippo>(this);
        scanStatus = QFileInfo::exists(ytdlp.binaryPath()) ? "Updating yt-dlp..."
                                                           : "Installing yt-dlp...";
        update();
        ytdlp.update([this, guard](bool ok, const QString &error) {
            if (!guard)
                return;
            scanStatus = ok ? QString("yt-dlp ready") : QString("yt-dlp: %1").arg(error);
            prefs.update();
            update();
        });
    }
    void deleteYtdlp() {
        const auto answer = QMessageBox::question(
            this, "Delete yt-dlp",
            "Remove the downloaded yt-dlp and QuickJS runtime from HippoPlayer's application "
            "data?\n\nCached YouTube audio is kept. The next YouTube action will ask to download "
            "yt-dlp again.",
            QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Ok)
            return;
        if (youtubeDownloadBusy) {
            youtubeDownloader.cancel();
            youtubeDownloadQueue.clear();
            youtubeRetryQueue.clear();
            youtubeRetryUsed.clear();
            youtubeDownloadFailureList.clear();
            youtubeDownloadBusy = false;
        }
        cancelYoutubePrefetch();
        if (youtubeFetching)
            stop();
        if (searchBusy && searchBusyYouTube) {
            ++searchBusySerial;
            searchBusy = false;
            searchBusyYouTube = false;
            searchStatus.clear();
        }
        youtubeDownloader.cancel();
        youtubePrefetcher.cancel();
        QString error;
        if (!ytdlp.removeManaged(&error)) {
            scanStatus = "Delete yt-dlp failed: " + error;
            update();
            prefs.update();
            return;
        }
        scanStatus = "yt-dlp deleted";
        update();
        prefs.update();
        QTimer::singleShot(4000, this, [this] {
            if (scanStatus == "yt-dlp deleted") {
                scanStatus.clear();
                update();
            }
        });
    }
    void setYtdlpConfig(const YtDlp::Config &cfg) {
        ytdlp.configure(cfg);
        youtubeDownloader.configure(cfg);
        youtubePrefetcher.configure(cfg);
        settings.setValue("ytdlpAutoUpdate", cfg.autoUpdate);
        settings.setValue("ytdlpCookies", cfg.cookiesBrowser);
        settings.setValue("ytdlpExtraArgs", cfg.extraArgs);
    }
    void editYtdlpOptions() {
        QDialog dialog(&prefs);
        dialog.setWindowTitle("yt-dlp options");
        auto *layout = new QVBoxLayout(&dialog);
        layout->addWidget(new QLabel(
            "Extra arguments passed to every yt-dlp call, e.g.\n"
            "--js-runtimes node or --proxy http://127.0.0.1:8080\n"
            "Browser cookies are set on the YouTube preferences tab.",
            &dialog));
        auto *edit = new QLineEdit(ytdlp.config().extraArgs, &dialog);
        layout->addWidget(edit);
        auto *buttons =
            new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted)
            return;
        auto cfg = ytdlp.config();
        cfg.extraArgs = edit->text().trimmed();
        setYtdlpConfig(cfg);
    }
    void cycleYtdlpCookies() {
        QStringList options{"off", "auto"};
        for (const auto &browser : YtDlp::detectedBrowsers())
            if (!options.contains(browser))
                options << browser;
        auto cfg = ytdlp.config();
        const int index = options.indexOf(cfg.cookiesBrowser);
        cfg.cookiesBrowser = options.value((index + 1) % options.size(), "off");
        setYtdlpConfig(cfg);
    }
    QString validHvscRoot(QString path) const {
        if (path.isEmpty())
            return {};
        const QDir dir(path);
        if (QFileInfo::exists(path + "/C64Music"))
            return QDir(path + "/C64Music").absolutePath();
        if (dir.dirName().compare("C64Music", Qt::CaseInsensitive) == 0 ||
            (QFileInfo::exists(path + "/MUSICIANS") && QFileInfo::exists(path + "/GAMES")))
            return dir.absolutePath();
        return {};
    }
    bool registerHvscRoot(const QString &path) {
        const QString root = validHvscRoot(path);
        if (root.isEmpty())
            return false;
        if (hvscRoot != root) {
            hvscRoot = root;
            hvscSongLengths.clear();
            hvscLengthsLoaded = false;
            hvscStil.clear();
            hvscStilLoaded = false;
        }
        settings.setValue("hvscRoot", hvscRoot);
        settings.sync();
        return true;
    }
    bool ensureHvscRoot() {
        if (registerHvscRoot(hvscRoot))
            return true;
        const QString picked = QFileDialog::getExistingDirectory(
            this, "Locate HVSC folder (HVSC or C64Music)", directory);
        if (picked.isEmpty())
            return false;
        if (!registerHvscRoot(picked)) {
            QMessageBox::warning(this, "HVSC", "That folder does not look like an HVSC collection.");
            return false;
        }
        return true;
    }
    void loadHvscSongLengths() {
        if (hvscLengthsLoaded)
            return;
        hvscLengthsLoaded = true;
        QFile file(hvscRoot + "/DOCUMENTS/Songlengths.md5");
        if (!file.open(QIODevice::ReadOnly))
            return;
        while (!file.atEnd()) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            const int eq = line.indexOf('=');
            if (eq <= 0)
                continue;
            QVector<qint64> lengths;
            for (const auto &part : line.mid(eq + 1).split(' ', Qt::SkipEmptyParts)) {
                const auto pieces = part.split(':');
                if (pieces.size() != 2)
                    continue;
                const double secs = pieces[0].toDouble() * 60. + pieces[1].toDouble();
                lengths << qint64(secs * 1000.);
            }
            if (!lengths.isEmpty())
                hvscSongLengths.insert(line.left(eq).trimmed().toLower(), lengths);
        }
    }
    void applyHvscSongLength(const QString &path, int sub) {
        if (hvscRoot.isEmpty() || !path.startsWith(hvscRoot) ||
            QFileInfo(path).suffix().toLower() != "sid")
            return;
        loadHvscSongLengths();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return;
        const QString md5 =
            QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Md5)
                                    .toHex());
        const auto lengths = hvscSongLengths.value(md5);
        if (!lengths.isEmpty())
            audio.duration = lengths.at(qBound(0, sub, int(lengths.size()) - 1));
    }
    void openHvscDirectory(const QString &path, bool recordHistory = true) {
        QDir dir(path);
        QStringList items;
        for (const auto &info :
             dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                               QDir::DirsFirst | QDir::Name | QDir::IgnoreCase)) {
            if (info.isDir()) {
                items << "hvsc-dir:" + info.absoluteFilePath();
            } else {
                const QString ext = info.suffix().toLower();
                if (ext == "sid" || ext == "rsid")
                    items << info.absoluteFilePath();
            }
        }
        if (recordHistory)
            pushSearchHistory();
        const QString relative = QDir(hvscRoot).relativeFilePath(path);
        const QString label =
            relative.isEmpty() || relative == "." ? QFileInfo(hvscRoot).fileName() : relative;
        setSearchResults(items, SearchMode::Hvsc, "HVSC: " + label);
    }
    void openHvscRoot() {
        openHvscDirectory(hvscRoot, false);
    }
    void searchHvsc(const QString &query) {
        resetSearchView();
        const quint64 searchSerial = beginSearchWait("Searching HVSC...");
        const QString root = hvscRoot;
        const QStringList terms = query.split(' ', Qt::SkipEmptyParts);
        QPointer<Hippo> guard(this);
        auto *watcher = new QFutureWatcher<QStringList>(this);
        connect(watcher, &QFutureWatcher<QStringList>::finished, this,
                [this, watcher, guard, searchSerial] {
                    const QStringList hits = watcher->result();
                    watcher->deleteLater();
                    if (!guard || searchSerial != searchBusySerial)
                        return;
                    setSearchResults(
                        hits, SearchMode::Hvsc,
                        hits.isEmpty() ? QString("HVSC: no matches")
                                       : QString("HVSC: %1 matches").arg(hits.size()));
                    endSearchWait(searchSerial);
                });
        watcher->setFuture(QtConcurrent::run([root, terms] {
            QHash<QString, QString> stil;
            QFile stilFile(root + "/DOCUMENTS/STIL.txt");
            if (stilFile.open(QIODevice::ReadOnly)) {
                QString current;
                QStringList block;
                while (!stilFile.atEnd()) {
                    const QString line = QString::fromUtf8(stilFile.readLine()).trimmed();
                    if (line.startsWith('/')) {
                        if (!current.isEmpty())
                            stil.insert(current.toLower(), block.join(' '));
                        current = line;
                        block.clear();
                    } else if (!line.isEmpty()) {
                        block << line;
                    }
                }
                if (!current.isEmpty())
                    stil.insert(current.toLower(), block.join(' '));
            }
            QStringList hits;
            QDirIterator it(root, {"*.sid", "*.SID", "*.rsid", "*.RSID"}, QDir::Files,
                            QDirIterator::Subdirectories);
            while (it.hasNext() && hits.size() < 2000) {
                it.next();
                const QString rel = QDir(root).relativeFilePath(it.filePath());
                bool match = true;
                for (const QString &term : terms) {
                    QString needle = term.toLower();
                    const QString path = rel.toLower();
                    if (!path.contains(needle)) {
                        const QString notes = stil.value("/" + rel, stil.value(rel));
                        if (!notes.contains(needle, Qt::CaseInsensitive)) {
                            match = false;
                            break;
                        }
                    }
                }
                if (match)
                    hits << it.filePath();
            }
            std::sort(hits.begin(), hits.end(), [&](const QString &a, const QString &b) {
                return QDir(root).relativeFilePath(a).compare(
                           QDir(root).relativeFilePath(b), Qt::CaseInsensitive) < 0;
            });
            return hits;
        }));
    }
    void onlineSearch() {
        QDialog dialog(this);
        dialog.setWindowTitle("Online Search");
        auto *layout = new QVBoxLayout(&dialog);
        auto *form = new QFormLayout();
        auto *source = new QComboBox(&dialog);
        source->addItem("Modland");
        source->addItem("Radio");
        source->addItem("Archive.org audio");
        source->addItem("HVSC (local)");
        source->addItem("YouTube (yt-dlp)");
        auto *query = new QLineEdit(&dialog);
        query->setPlaceholderText("Artist, title or station");
        source->setCurrentIndex(qBound(0, settings.value("searchSource", 0).toInt(), 4));
        auto *live = new QCheckBox("Live Music Archive only", &dialog);
        form->addRow("Source", source);
        form->addRow("Search", query);
        form->addRow(QString(), live);
        layout->addLayout(form);
        auto *buttons =
            new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        auto updateFields = [&] {
            const int src = source->currentIndex();
            live->setVisible(src == 2);
            query->setPlaceholderText(
                src == 1   ? "Station name (empty: browse curated lists)"
                : src == 2 ? "Archive.org audio search"
                : src == 3 ? "HVSC composer, game or title (empty: browse)"
                : src == 4 ? "YouTube video, artist or title"
                           : "Modland artist or title");
        };
        connect(source, &QComboBox::currentIndexChanged, &dialog, [&] { updateFields(); });
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        updateFields();
        if (dialog.exec() != QDialog::Accepted)
            return;
        settings.setValue("searchSource", source->currentIndex());
        const QString text = query->text().trimmed();
        if (source->currentIndex() == 0) {
            if (!text.isEmpty())
                runModlandSearch(text, true);
        } else if (source->currentIndex() == 1) {
            if (!text.isEmpty())
                searchRadioStations(text);
            else {
                resetSearchView();
                setView(3);
                searchStatus = "Radio: loading curated playlists...";
                update();
                loadRadioIndex([this] { openRadioRoot(); });
            }
        } else if (source->currentIndex() == 2) {
            if (!text.isEmpty())
                searchArchive(text, live->isChecked());
        } else if (source->currentIndex() == 3) {
            if (!ensureHvscRoot())
                return;
            if (!text.isEmpty()) {
                searchHvsc(text);
            } else {
                resetSearchView();
                setView(3);
                openHvscRoot();
            }
        } else {
            resetSearchView();
            searchYoutube(text);
        }
    }
    void search() {
        onlineSearch();
    }
    void saveModule() {
        auto url = list().value(selected);
        if (!url.startsWith(Modland::base))
            return;
        auto dest = QFileDialog::getSaveFileName(
            this, "Download", QDir(saveDialogStartDir()).absoluteFilePath(nameOf(url)));
        if (dest.isEmpty())
            return;
        rememberSaveDirectory(dest);
        download.fetch(url, [this, dest, url](QString path) {
            if (Modland::stereoPair(url)) {
                const auto companion = QFileInfo(dest).absoluteDir().filePath(
                    QFileInfo(dest).completeBaseName() + ".str");
                if (!dest.endsWith(".mus", Qt::CaseInsensitive) ||
                    !QFile::copy(path.chopped(3) + "str", companion)) {
                    QMessageBox::warning(this, "Download",
                                         "Choose a .mus filename with an unused .str companion name.");
                    return;
                }
            }
            QFile f(path);
            QSaveFile out(dest);
            if (!f.open(QFile::ReadOnly) || !out.open(QFile::WriteOnly) ||
                out.write(f.readAll()) != f.size() || !out.commit()) {
                if (Modland::stereoPair(url))
                    QFile::remove(dest.chopped(3) + "str");
                QMessageBox::warning(this, "Download", "Could not save file");
            }
        });
    }
    static bool supported(const QFileInfo &f) {
        static const QStringList exts =
            QString("mp3 mp2 ogg oga opus aac m4a flac wav aiff aif wma alac wv ape ac3 mka au caf "
                    "mp4 webm ay gbs gym hes kss nsf nsfe sap spc vgm vgz fur"
#ifdef WITH_SID
                    " sid rsid"
#endif
                    )
                .split(' ');
        auto ext = f.suffix().toLower();
        if (ext == "ftm")
            return isFamiTrackerFile(f.absoluteFilePath());
        if (ext == "mus")
            return isAlternateMus(f.absoluteFilePath())
#ifdef WITH_SID
                   || isC64SidplayerMus(f.absoluteFilePath())
#endif
                ;
#ifdef WITH_LIBKSS
        if (ext == "mgs" || ext == "mbm" || ext == "bgm")
            return true;
#endif
        return exts.contains(ext) || isModule(f);
    }
    static bool byName(const QString &a, const QString &b) {
        static const QCollator collator = [] {
            QCollator c;
            c.setNumericMode(true);
            c.setCaseSensitivity(Qt::CaseInsensitive);
            return c;
        }();
        const int order = collator.compare(nameOf(a), nameOf(b));
        return order == 0 ? a < b : order < 0;
    }
    static QString folderKey(const QString &entry) {
        if (entry.startsWith("http://") || entry.startsWith("https://"))
            return QUrl(entry).adjusted(QUrl::RemoveFilename).toString(QUrl::RemoveQuery);
        return QFileInfo(entry).absolutePath();
    }
    static bool byFolderThenName(const QString &a, const QString &b) {
        const QString fa = folderKey(a), fb = folderKey(b);
        const int order = fa.compare(fb, Qt::CaseInsensitive);
        if (order != 0)
            return order < 0;
        return byName(a, b);
    }
    void requestArchiveMetadata() {
        auto jsonText = [](const QJsonValue &value) {
            if (value.isString())
                return value.toString();
            if (value.isArray()) {
                for (const auto &entry : value.toArray())
                    if (entry.isString())
                        return entry.toString();
            }
            return QString();
        };
        auto scan = [&](const QStringList &entries) {
            for (const auto &entry : entries) {
                if (!entry.startsWith("http://") && !entry.startsWith("https://"))
                    continue;
                if (archiveMetadata.contains(entry))
                    continue;
                QString identifier, fileName;
                if (!archiveFileParts(entry, identifier, fileName) ||
                    archiveRequests.contains(identifier))
                    continue;
                archiveRequests.insert(identifier);
                QNetworkRequest request(
                    QUrl("https://archive.org/metadata/" +
                         QString::fromLatin1(QUrl::toPercentEncoding(identifier))));
                request.setHeader(QNetworkRequest::UserAgentHeader, "HippoPlayer/" HIPPO_VERSION);
                QNetworkReply *reply = archiveNetwork.get(request);
                connect(reply, &QNetworkReply::finished, this,
                        [this, reply, identifier, jsonText] {
                    reply->deleteLater();
                    if (reply->error() != QNetworkReply::NoError) {
                        archiveRequests.remove(identifier);
                        return;
                    }
                    const auto document = QJsonDocument::fromJson(reply->readAll());
                    if (!document.isObject())
                        return;
                    const auto root = document.object();
                    const auto item = root.value("metadata").toObject();
                    const QString itemCreator = jsonText(item.value("creator"));
                    const QString itemTitle = jsonText(item.value("title"));
                    QHash<QString, TrackMeta> byName;
                    for (const auto &value : root.value("files").toArray()) {
                        const auto file = value.toObject();
                        const QString name = file.value("name").toString();
                        if (name.isEmpty())
                            continue;
                        TrackMeta meta;
                        meta.title = jsonText(file.value("title"));
                        meta.artist = jsonText(file.value("creator"));
                        if (meta.artist.isEmpty())
                            meta.artist = jsonText(file.value("artist"));
                        if (meta.artist.isEmpty())
                            meta.artist = itemCreator;
                        meta.album = jsonText(file.value("album"));
                        if (meta.album.isEmpty())
                            meta.album = itemTitle;
                        if (!meta.isEmpty())
                            byName.insert(name, meta);
                    }
                    if (byName.isEmpty())
                        return;
                    QStringList entries = queue + favourites;
                    entries.removeDuplicates();
                    for (const auto &entry : entries) {
                        QString id, name;
                        if (archiveFileParts(entry, id, name) && id == identifier) {
                            const auto it = byName.constFind(name);
                            if (it != byName.constEnd())
                                archiveMetadata.insert(entry, *it);
                        }
                    }
                    update();
                });
            }
        };
        scan(queue);
        scan(favourites);
    }
    bool add(QStringList paths, bool replace = false, bool start = false, bool insert = false,
             int insertAt = -1, bool preserveView = false, bool fromImport = false) {
        QStringList items;
        QSet<QString> importedFolderTracks;
        // File pickers and drops may deliver a directory as an unordered
        // selection of files. Sort both forms, but keep playlists and URLs in place.
        qsizetype batchStart = 0;
        auto sortBatch = [&] {
            std::sort(items.begin() + batchStart, items.end(), byFolderThenName);
        };
        QHash<QString, TrackMeta> imported;
        QString importedFolder;
        auto appendFile = [&](const QFileInfo &file, const TrackMeta &meta = {}) {
            if (!supported(file) || !file.isFile() || !file.isReadable())
                return;
            const QString absolute = file.absoluteFilePath();
            items << absolute;
            if (!importedFolder.isEmpty()) {
                if (file.absolutePath() == importedFolder)
                    importedFolderTracks.insert(absolute);
                else
                    importedFolder.clear();
            }
            if (!meta.isEmpty())
                imported.insert(absolute, meta);
        };
        int directoryCount = 0;
        for (const auto &path : paths) {
            if (divider(path) || path.startsWith("http://") || path.startsWith("https://"))
                continue;
            if (QFileInfo(path).isDir())
                ++directoryCount;
        }
        if (directoryCount > 1) {
            QStringList dirs, others;
            for (const auto &path : paths) {
                if (!divider(path) && !path.startsWith("http://") &&
                    !path.startsWith("https://") && QFileInfo(path).isDir())
                    dirs << path;
                else
                    others << path;
            }
            std::sort(dirs.begin(), dirs.end(), [](const QString &a, const QString &b) {
                const int order = QFileInfo(a).fileName().compare(QFileInfo(b).fileName(),
                                                                  Qt::CaseInsensitive);
                return order == 0 ? a < b : order < 0;
            });
            paths = dirs + others;
        }
        auto addDirectoryGroups = [&](const QString &rootPath) {
            std::function<void(const QDir &)> visit = [&](const QDir &dir) {
                QStringList folderFiles;
                for (const auto &info :
                     dir.entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase)) {
                    if (supported(info) && info.isFile() && info.isReadable())
                        folderFiles << info.absoluteFilePath();
                }
                if (!folderFiles.isEmpty()) {
                    sortBatch();
                    if (folderDividersShown)
                        items << folderDividerPrefix() + dir.absolutePath();
                    else
                        for (const auto &file : std::as_const(folderFiles))
                            importedFolderTracks.insert(file);
                    items += folderFiles;
                    batchStart = items.size();
                }
                for (const auto &sub :
                     dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot,
                                       QDir::Name | QDir::IgnoreCase))
                    visit(QDir(sub.absoluteFilePath()));
            };
            visit(QDir(rootPath));
        };
        auto appendDivider = [&](const QString &entry) {
            if (!folderDividersShown && folderDivider(entry))
                importedFolder = folderDividerPath(entry);
            else {
                items << entry;
                importedFolder.clear();
            }
        };
        for (auto path : paths) {
            if (divider(path)) {
                sortBatch();
                appendDivider(path);
                batchStart = items.size();
                continue;
            }
            if (path.startsWith("http://") || path.startsWith("https://")) {
                sortBatch();
                items << path;
                importedFolder.clear();
                batchStart = items.size();
                continue;
            }
            QFileInfo fi(path);
            if (fi.isDir()) {
                addDirectoryGroups(path);
            } else if (QStringList{"m3u", "m3u8", "pls"}.contains(fi.suffix().toLower())) {
                QFile f(path);
                if (!f.open(QFile::ReadOnly))
                    continue;
                sortBatch();
                auto addEntry = [&](const QString &raw, const TrackMeta &meta) {
                    const QString entry = raw.trimmed();
                    if (entry.isEmpty() || divider(entry))
                        return;
                    if (entry.startsWith("http://") || entry.startsWith("https://")) {
                        items << entry;
                        if (!meta.isEmpty())
                            imported.insert(entry, meta);
                        return;
                    }
                    QFileInfo target;
                    if (entry.startsWith("file:", Qt::CaseInsensitive))
                        target = QFileInfo(QUrl(entry).toLocalFile());
                    else if (QDir::isAbsolutePath(entry))
                        target = QFileInfo(entry);
                    else
                        target = QFileInfo(fi.dir(), entry);
                    appendFile(target, meta);
                };
                if (fi.suffix().toLower() == "pls") {
                    QMap<int, QString> files;
                    QHash<int, TrackMeta> metas;
                    while (!f.atEnd()) {
                        const QString line = QString::fromUtf8(f.readLine()).trimmed();
                        const auto eq = line.indexOf('=');
                        if (eq <= 0)
                            continue;
                        const QString key = line.left(eq).trimmed();
                        const QString value = line.mid(eq + 1).trimmed();
                        auto indexed = [&](const QString &prefix, int &index) {
                            if (!key.startsWith(prefix, Qt::CaseInsensitive))
                                return false;
                            bool ok = false;
                            index = key.mid(prefix.size()).toInt(&ok);
                            return ok;
                        };
                        int index = -1;
                        if (indexed("File", index))
                            files[index] = value;
                        else if (indexed("Title", index)) {
                            metas[index].title = value;
                        } else if (indexed("Artist", index)) {
                            metas[index].artist = value;
                        } else if (indexed("Album", index)) {
                            metas[index].album = value;
                        }
                    }
                    for (auto it = files.constBegin(); it != files.constEnd(); ++it)
                        addEntry(it.value(), metas.value(it.key()));
                } else {
                    TrackMeta pending;
                    bool hasPending = false;
                    while (!f.atEnd()) {
                        QString line = QString::fromUtf8(f.readLine()).trimmed();
                        if (line.startsWith(QChar(0xFEFF)))
                            line.remove(0, 1);
                        if (divider(line)) {
                            appendDivider(line);
                            pending = {};
                            hasPending = false;
                            continue;
                        }
                        if (line.isEmpty())
                            continue;
                        if (line.startsWith('#')) {
                            if (line.startsWith("#EXTINF:", Qt::CaseInsensitive)) {
                                pending = parseExtInf(line.mid(8));
                                hasPending = true;
                            } else if (line.startsWith("#EXTART:", Qt::CaseInsensitive)) {
                                pending.artist = line.mid(8).trimmed();
                                hasPending = true;
                            } else if (line.startsWith("#EXTALB:", Qt::CaseInsensitive)) {
                                pending.album = line.mid(8).trimmed();
                                hasPending = true;
                            }
                            continue;
                        }
                        addEntry(line, hasPending ? pending : TrackMeta{});
                        pending = {};
                        hasPending = false;
                    }
                }
                batchStart = items.size();
            } else
                appendFile(fi);
        }
        sortBatch();
        if (items.isEmpty())
            return false;
        if (replace && !fromImport)
            cancelScans();
        insertPlaylistItems(std::move(items), imported, importedFolderTracks, replace,
                            start, insert, insertAt, preserveView);
        return true;
    }

    void insertPlaylistItems(QStringList items, const QHash<QString, TrackMeta> &imported,
                             const QSet<QString> &importedFolderTracks, bool replace, bool start,
                             bool insert, int insertAt, bool preserveView) {
        const bool folderGrouped =
            !importedFolderTracks.isEmpty() ||
            std::any_of(items.begin(), items.end(),
                        [](const QString &item) { return folderDivider(item); });
        QString preservedCursor;
        QString preservedTop;
        QStringList preservedSelection;
        if (preserveView) {
            if (view != 0)
                setView(0);
            const auto &before = list();
            preservedCursor = before.value(selected);
            preservedTop = before.value(top);
            for (int row : selection)
                if (row >= 0 && row < before.size())
                    preservedSelection << before.at(row);
        }
        invalidateFileMetadata(items);
        if (replace) {
            stop();
            queue.clear();
            hiddenFolderTracks.clear();
        }
        hiddenFolderTracks.unite(importedFolderTracks);
        const int count = int(queue.size());
        int index;
        if (insertAt >= 0)
            index = qBound(0, insertAt, count);
        else if (insert)
            index = std::min(selected + 1, count);
        else
            index = count;
        if (index < count) {
            queue = queue.mid(0, index) + items + queue.mid(index);
            if (source == 0 && current >= index)
                current += items.size();
        } else
            queue += items;
        if (view != 0)
            setView(0);
        for (auto it = imported.constBegin(); it != imported.constEnd(); ++it)
            if (!it.value().isEmpty())
                playlistMetadata.insert(it.key(), it.value());
        if (preserveView) {
            auto &entries = list();
            if (preservedCursor.isEmpty() || !entries.contains(preservedCursor)) {
                selected = qBound(0, index, std::max(0, int(entries.size()) - 1));
                selection.clear();
                if (!entries.isEmpty())
                    selection.insert(selected);
            } else {
                selected = entries.indexOf(preservedCursor);
                selection.clear();
                for (const auto &path : preservedSelection) {
                    const int row = entries.indexOf(path);
                    if (row >= 0)
                        selection.insert(row);
                }
                if (selection.isEmpty())
                    selection.insert(selected);
            }
            selectionAnchor = selected;
            if (!preservedTop.isEmpty() && entries.contains(preservedTop))
                top = entries.indexOf(preservedTop);
            else
                top = qBound(0, top, std::max(0, int(entries.size()) - rows()));
            if (start) {
                selected = qBound(0, index, std::max(0, int(entries.size()) - 1));
                selection.clear();
                selection.insert(selected);
                selectionAnchor = selected;
                play();
            }
            update();
        } else {
            select(index);
            if (start)
                play();
        }
        if (std::any_of(items.begin(), items.end(), [](const QString &item) {
                return item.startsWith("http://") || item.startsWith("https://");
            }))
            requestArchiveMetadata();
        if (folderGrouped)
            defaultOrderPending = true;
        maybeApplyDefaultOrder();
    }
    QStringList pickPaths(const QString &caption, const QStringList &filters = {}) {
        QString viewedDirectory;
#ifdef Q_OS_MACOS
        Q_UNUSED(filters);
        const auto paths =
            MacWindow::openFilesAndFolders(this, caption, directory, &viewedDirectory);
#else
        HippoOpenDialog dialog(this, caption, directory);
        if (!filters.isEmpty())
            dialog.setNameFilters(filters);
        const bool accepted = dialog.exec() == QDialog::Accepted;
        const auto paths = accepted ? dialog.paths() : QStringList{};
        viewedDirectory = dialog.directory().absolutePath();
#endif
        // Keep the browsed location, independent of which items were accepted.
        if (!viewedDirectory.isEmpty() && QFileInfo(viewedDirectory).isDir())
            directory = QDir(viewedDirectory).absolutePath();
        settings.setValue("directory", directory);
        settings.sync();
        return paths;
    }
    void choose(bool replace = false) {
        importPickedPaths(pickPaths(replace ? "New list" : "Add music"), replace, replace);
    }

    void importPickedPaths(const QStringList &paths, bool replace = false, bool start = false,
                           bool insert = false) {
        QList<DropSource> directories, files;
        for (const auto &path : paths) {
            if (QFileInfo(path).isDir())
                directories << importSource(QFileInfo(path).absoluteFilePath());
            else
                files << importSource(path);
        }
        if (directories.isEmpty()) {
            add(paths, replace, start, insert);
            return;
        }
        std::sort(directories.begin(), directories.end(), [](const auto &a, const auto &b) {
            const int order = QFileInfo(a.source).fileName().compare(
                QFileInfo(b.source).fileName(), Qt::CaseInsensitive);
            return order == 0 ? a.source < b.source : order < 0;
        });
        queueFolderImport(directories + files, insert ? qMin(selected + 1, int(queue.size())) : -1,
                          replace, start, false);
    }
    void program(bool save) {
        if (!save) {
            const auto paths = pickPaths("Load program",
                                         {"Playlists (*.m3u *.m3u8 *.pls)", "All files (*)"});
            importPickedPaths(paths, true);
            return;
        }
        if (view == 3 && searchMode == SearchMode::RadioThemes) {
            if (selected >= 0 && selected < results.size())
                saveRadioTheme(results.at(selected));
            return;
        }
        auto path = QFileDialog::getSaveFileName(
            this, "Save program", QDir(saveDialogStartDir()).absoluteFilePath("Hippo.m3u8"),
            "M3U (*.m3u8 *.m3u)");
        if (path.isEmpty())
            return;
        rememberSaveDirectory(path);
        QStringList lines{"#EXTM3U"};
        for (const auto &entry : list()) {
            if (divider(entry))
                continue;
            if (entry == searchParentEntry)
                continue;
            if (entry.startsWith("radio-cat:") || entry.startsWith("hvsc-cat:") ||
                entry.startsWith("hvsc-dir:") || entry.startsWith("yt-cat:") ||
                radioThemeByKey.contains(entry) || archiveItemByKey.contains(entry) ||
                youtubeLists.contains(entry))
                continue;
            TrackMeta meta;
            auto fill = [&](const TrackMeta &source) {
                if (meta.title.isEmpty())
                    meta.title = source.title;
                if (meta.artist.isEmpty())
                    meta.artist = source.artist;
                if (meta.album.isEmpty())
                    meta.album = source.album;
            };
            if (const auto it = playlistMetadata.constFind(entry);
                it != playlistMetadata.constEnd())
                fill(*it);
            if (const auto it = archiveMetadata.constFind(entry);
                it != archiveMetadata.constEnd())
                fill(*it);
            if (const auto it = metadataCache.constFind(entry); it != metadataCache.constEnd())
                fill(*it);
            if (!meta.artist.isEmpty() && !meta.title.isEmpty())
                lines << "#EXTINF:-1," + meta.artist + " - " + meta.title;
            else if (!meta.title.isEmpty())
                lines << "#EXTINF:-1," + meta.title;
            if (!meta.artist.isEmpty())
                lines << "#EXTART:" + meta.artist;
            if (!meta.album.isEmpty())
                lines << "#EXTALB:" + meta.album;
            lines << entry;
        }
        QSaveFile f(path);
        auto bytes = (lines.join('\n') + "\n").toUtf8();
        if (!f.open(QFile::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
            QMessageBox::warning(this, "Save failed", f.errorString());
    }
    void stop() {
        if (auto *pending = streamWrapperReply.data()) {
            streamWrapperReply.clear();
            pending->abort();
        }
        download.cancel();
        ++youtubePlaySerial;
        cancelYoutubePrefetch();
        if (youtubeFetching && !youtubeDownloadBusy) {
            ytdlp.cancel();
            youtubeFetching = false;
            if (scanStatus.startsWith("Fetching YouTube") ||
                scanStatus.startsWith("Retrying YouTube") ||
                scanStatus.startsWith("YouTube retry"))
                scanStatus.clear();
        }
        audio.stop();
        advance = false;
        playing.clear();
        current = -1;
        markedRows.clear();
    }
    void playStreamOrWrapper(const QString &url, int sub) {
        const QString lower = url.toLower();
        const bool wrapper =
            (lower.contains(".m3u") && !lower.contains(".m3u8")) || lower.contains(".pls");
        if (streamResolveCache.contains(url)) {
            audio.play(streamResolveCache.value(url), sub);
            return;
        }
        if (!wrapper) {
            audio.play(url, sub);
            return;
        }
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::UserAgentHeader, "HippoPlayer/" HIPPO_VERSION);
        request.setTransferTimeout(15000);
        QNetworkReply *reply = searchNetwork.get(request);
        streamWrapperReply = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, url, sub] {
            reply->deleteLater();
            if (streamWrapperReply != reply)
                return;
            streamWrapperReply.clear();
            QString resolved;
            if (reply->error() == QNetworkReply::NoError) {
                const QString text = QString::fromUtf8(reply->readAll());
                for (QString line : text.split('\n')) {
                    line = line.trimmed();
                    if (line.startsWith("File", Qt::CaseInsensitive) && line.contains('='))
                        line = line.section('=', 1).trimmed();
                    if (line.startsWith("http://") || line.startsWith("https://")) {
                        resolved = line;
                        break;
                    }
                }
            }
            if (!resolved.isEmpty())
                streamResolveCache.insert(url, resolved);
            audio.play(resolved.isEmpty() ? url : resolved, sub);
        });
    }
    void startTrack(int index) {
        auto &tracks = items(source);
        if (index < 0)
            return;
        while (index < tracks.size() &&
               (divider(tracks[index]) || tracks[index] == searchParentEntry))
            ++index;
        if (index >= tracks.size())
            return;
        if (view == source)
            select(index);
        stop();
        current = index;
        infoTop = 0;
        playing = items(source).value(index);
        metadataRefreshWhilePlaying.clear();
        audio.displayName = nameOf(playing);
        int sub = source == 1 ? favouriteSongs.value(playing).toInt() : 0;
        if (ytdlp.isYoutubeListUrl(playing))
            expandYoutubeListInQueue(playing);
        else if (ytdlp.isYoutubeUrl(playing))
            startYouTubeTrack(playing, sub);
        else if (playing.startsWith(Modland::base))
            download.fetch(playing, [this, sub](QString path) { audio.play(path, sub); });
        else if (playing.startsWith("http://") || playing.startsWith("https://"))
            playStreamOrWrapper(playing, sub);
        else {
            audio.play(playing, sub);
            QTimer::singleShot(0, this, [this, path = playing, sub] {
                applyHvscSongLength(path, sub);
            });
        }
    }
    void play() {
        if (searchBusy && view == 3 && results.isEmpty())
            return;
        if (view == 3 && selected >= 0 && selected < results.size()) {
            const QString item = results.at(selected);
            if (item == searchParentEntry) {
                goBackSearch();
                return;
            }
            if (item.startsWith("radio-cat:")) {
                openRadioCategory(item.mid(10));
                return;
            }
            if (radioThemeByKey.contains(item)) {
                openRadioTheme(item);
                return;
            }
            if (archiveItemByKey.contains(item)) {
                openArchiveItem(item);
                return;
            }
            if (item.startsWith("hvsc-cat:")) {
                const QString cat = item.mid(9);
                openHvscDirectory(hvscRoot + "/" + (cat == "composers" ? "MUSICIANS"
                                                                    : cat == "games" ? "GAMES"
                                                                                     : "DEMOS"));
                return;
            }
            if (item.startsWith("hvsc-dir:")) {
                openHvscDirectory(item.mid(9));
                return;
            }
            if (item.startsWith("yt-cat:")) {
                runYouTubeCategory(item.mid(7), lastYouTubeQuery);
                return;
            }
            if (youtubeLists.contains(item)) {
                openYouTubeList(item);
                return;
            }
        }
        if (list().isEmpty()) {
            choose(true);
            return;
        }
        auto path = list().value(selected);
        if (view == 2 && QFileInfo(path).isDir()) {
            browse(path);
            return;
        }
        source = view;
        failedTracks.clear();
        direction = 1;
        startTrack(selected);
    }
    void step(int delta, bool automatic = false, bool random = false) {
        advance = false;
        const QString error = automatic ? audio.error : QString();
        // A failed item must not repeat in Song mode, or trap a loop/shuffle
        // playlist containing nothing playable. Reset after a real track ends.
        if (error.isEmpty()) {
            failedTracks.clear();
            direction = delta;
        } else {
            failedTracks.insert(playing);
            delta = direction;
        }
        if (random || (!automatic && playing.isEmpty()))
            source = view;
        auto &tracks = items(source);
        if (tracks.isEmpty()) {
            stop();
            return;
        }
        int i =
            current >= 0 && tracks.value(current) == playing ? current : tracks.indexOf(playing);
        if (automatic && mode == 2 && error.isEmpty()) {
            audio.play(audio.file, audio.song);
            return;
        }
        if (i < 0 && automatic) {
            stop();
            return;
        }
        int count = tracks.size();
        if ((random || mode == 3) && count > 1)
            i = (i + 1 + QRandomGenerator::global()->bounded(count - 1)) % count;
        else
            i = i < 0 ? (source == view ? selected : 0) : i + delta;
        for (int tries = 0; tries < count; ++tries, i += delta) {
            if (automatic && mode == 0 && (i >= count || i < 0))
                break;
            i = (i + count) % count;
            if (!failedTracks.contains(tracks[i]) && !divider(tracks[i]) &&
                tracks[i] != searchParentEntry &&
                !(source == 2 && QFileInfo(tracks[i]).isDir())) {
                startTrack(i);
                return;
            }
        }
        if (automatic) {
            stop();
            audio.error = error;
        }
    }
    void favourite() {
        auto path = list().value(selected);
        if (path.isEmpty() || path == searchParentEntry || divider(path) ||
            QFileInfo(path).isDir() || path.startsWith("radio-cat:") ||
            path.startsWith("hvsc-cat:") || path.startsWith("hvsc-dir:") ||
            path.startsWith("yt-cat:") || radioThemeByKey.contains(path) ||
            archiveItemByKey.contains(path) || youtubeLists.contains(path))
            return;
        if (!favourites.removeAll(path)) {
            favourites << path;
            if (playing == path)
                favouriteSongs[path] = audio.song;
        } else
            favouriteSongs.remove(path);
        update();
    }
    void find(bool again = false) {
        if (!again || lastFind.isEmpty())
            lastFind =
                QInputDialog::getText(this, "Find", "Name contains:", QLineEdit::Normal, lastFind);
        if (lastFind.isEmpty())
            return;
        for (int j = 1; j <= list().size(); j++) {
            int i = (selected + j) % list().size();
            if (nameOf(list()[i]).contains(lastFind, Qt::CaseInsensitive)) {
                select(i);
                return;
            }
        }
    }
    void toggle(Window &win) {
        if (win.isVisible())
            win.hide();
        else {
            win.show();
            win.raise();
        }
        win.saveOpenState(win.isVisible());
    }
    void hideWindow(Window &win) {
        win.hide();
        win.saveOpenState(false);
    }
    QString visualizerLabel() const {
        if (audio.file.isEmpty())
            return {};
        if (audio.streaming && !audio.title.isEmpty())
            return audio.title;
        const QString key = playing.isEmpty() ? audio.file : playing;
        const TrackMeta meta = mergedMetadata(key);
        QString title = meta.title.isEmpty() ? audio.title.trimmed() : meta.title.trimmed();
        if (title.isEmpty())
            title = nameOf(key);
        QString artist = meta.artist.isEmpty() ? audio.artist.trimmed() : meta.artist.trimmed();
        QString album = meta.album.isEmpty() ? audio.album.trimmed() : meta.album.trimmed();
        QStringList parts;
        if (!artist.isEmpty())
            parts << artist;
        if (!title.isEmpty())
            parts << title;
        if (!album.isEmpty())
            parts << album;
        if (!parts.isEmpty())
            return parts.join(" - ");
        return displayLabel(key);
    }
    QWindow *visualizerWindowHandle() const {
        if (!visualizerWindow)
            return nullptr;
        if (auto *win = qobject_cast<QWindow *>(visualizerWindow.data()))
            return win;
        if (auto *widget = qobject_cast<QWidget *>(visualizerWindow.data()))
            return widget->windowHandle();
        return nullptr;
    }
    bool visualizerVisible() const {
        if (!visualizerWindow)
            return false;
        if (auto *win = qobject_cast<QWindow *>(visualizerWindow.data()))
            return win->isVisible();
        if (auto *widget = qobject_cast<QWidget *>(visualizerWindow.data()))
            return widget->isVisible();
        return false;
    }
    bool visualizerExposed() const {
        if (auto *widget = qobject_cast<QWidget *>(visualizerWindow.data()))
            return widgetIsExposed(*widget);
        if (auto *win = qobject_cast<QWindow *>(visualizerWindow.data()))
            return win->isVisible() && !(win->windowStates() & Qt::WindowMinimized) &&
                   win->isExposed();
        return false;
    }
    QScreen *visualizerScreen() const {
        if (auto *widget = qobject_cast<QWidget *>(visualizerWindow.data()))
            return widget->screen();
        if (auto *win = qobject_cast<QWindow *>(visualizerWindow.data()))
            return win->screen();
        return nullptr;
    }
    void closeVisualizer() {
        if (auto *widget = qobject_cast<QWidget *>(visualizerWindow.data()))
            widget->close();
        else if (auto *win = qobject_cast<QWindow *>(visualizerWindow.data()))
            win->close();
    }
    void toggleVisualizer() {
        if (visualizerWindow && visualizerVisible()) {
            closeVisualizer();
            return;
        }
        visualizerWindow = nullptr;
        QScreen *screen = windowHandle() ? windowHandle()->screen() : QGuiApplication::primaryScreen();
        openVisualizer(visualizerSettings.engine, screen);
    }
    void switchVisualizer() {
        const auto previous = visualizerWindow;
        if (!previous)
            return;
        const int engine = 1 - activeVisualEngine;
        QTimer::singleShot(0, this, [this, previous, engine] {
            if (!previous || visualizerWindow != previous || !visualizerVisible())
                return;
            const QPointer<QScreen> screen = visualizerScreen();
            closeVisualizer();
            visualizerWindow = nullptr;
            openVisualizer(engine, screen ? screen.data() : QGuiApplication::primaryScreen());
        });
    }
    void openVisualizer(int engine, QScreen *screen) {
        audio.setVisualizerDemand(true);
        auto openBuiltIn = [this, screen = QPointer<QScreen>(screen)] {
            activeVisualEngine = 0;
            auto *window = new VisualizerWindow(
                visualizerSettings, screen ? screen.data() : QGuiApplication::primaryScreen(),
                [this] { return audio.takeVisualizerPcm(); },
                [this] { return visualizerLabel(); },
                [this] { audio.pause(); },
                [this](int effect) {
                    visualizerSettings.effect = effect;
                    settings.setValue("visualEffect", effect);
                }, !audio.file.isEmpty() && !audio.paused);
            visualizerWindow = window;
            window->showFullScreen();
        };
#ifdef WITH_PROJECTM
        if (engine == 1) {
            activeVisualEngine = 1;
            audio.takeVisualizerPcm();
            auto fallback = [this, openBuiltIn] {
                if (activeVisualEngine != 1 || !visualizerWindow || !visualizerVisible())
                    return;
                searchStatus = "projectM could not start; using the built-in demoscene visualizer";
                closeVisualizer();
                visualizerWindow = nullptr;
                QTimer::singleShot(0, this, [this, openBuiltIn] {
                    if (!visualizerWindow)
                        openBuiltIn();
                });
            };
            auto *projectm = new ProjectMVisualizerWindow(
                visualizerSettings, screen,
                [this] { return audio.takeVisualizerPcm(); },
                [this] { return visualizerLabel(); },
                [this] { audio.pause(); },
                [this](QString preset) {
                    visualizerSettings.preset = preset;
                    settings.setValue("visualProjectMPreset", preset);
                },
                fallback);
            visualizerWindow = projectm;
            projectm->showFullScreen();
            return;
        }
#endif
        Q_UNUSED(engine);
        openBuiltIn();
    }
    void applyWindowshade(bool enabled) {
        windowshade = enabled;
        setShadeEnabled(enabled);
        info.setShadeEnabled(enabled);
        prefs.setShadeEnabled(enabled);
        for (auto &scope : scopes)
            scope.setShadeEnabled(enabled);
    }
    void restoreSavedFold(Window &win) {
        const QString prefix = "windows/" + win.objectName() + "/";
        win.restoreFoldedState(settings.value(prefix + "folded", false).toBool(),
                               settings.value(prefix + "unfoldedHeight", 0).toInt());
    }
    void restoreOpenWindows() {
        auto restore = [this](Window &win) {
            restoreSavedFold(win);
            const QString key = "windows/" + win.objectName() + "/open";
            if (!settings.value(key, false).toBool())
                return;
            win.setAttribute(Qt::WA_ShowWithoutActivating, true);
            win.show();
            win.setAttribute(Qt::WA_ShowWithoutActivating, false);
        };
        restore(info);
        restore(prefs);
        for (auto &scope : scopes)
            restore(scope);
    }
    static QString remoteMountRoot(const QString &path) {
#ifdef Q_OS_LINUX
        const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        const QStringList prefixes{runtime + "/kio-fuse", runtime + "/gvfs/",
                                   QDir::homePath() + "/.gvfs/"};
        for (const auto &prefix : prefixes) {
            if (!path.startsWith(prefix))
                continue;
            const int slash = path.indexOf('/', prefix.size());
            return slash < 0 ? path : path.left(slash);
        }
#else
        Q_UNUSED(path);
#endif
        return {};
    }
    void replaceOriginPath(const QString &oldPath, const QString &newPath, const QString &origin) {
        if (oldPath.isEmpty() || newPath.isEmpty() || oldPath == newPath)
            return;
        for (auto &path : queue)
            if (path == oldPath)
                path = newPath;
        for (auto &path : favourites)
            if (path == oldPath)
                path = newPath;
        if (playing == oldPath)
            playing = newPath;
        if (favouriteSongs.contains(oldPath)) {
            const QVariant sub = favouriteSongs.take(oldPath);
            favouriteSongs.insert(newPath, sub);
        }
        if (playlistMetadata.contains(oldPath)) {
            const auto tags = playlistMetadata.take(oldPath);
            if (!playlistMetadata.contains(newPath))
                playlistMetadata.insert(newPath, tags);
        }
        if (metadataCache.contains(oldPath)) {
            const auto tags = metadataCache.take(oldPath);
            if (!metadataCache.contains(newPath) || !metadataRead.contains(newPath))
                metadataCache.insert(newPath, tags);
        }
        if (metadataRead.remove(oldPath))
            metadataRead.insert(newPath);
        metadataUnavailable.remove(oldPath);
        if (metadataInFlight.remove(oldPath))
            ++metadataGeneration[oldPath];
        if (albumMetadataInFlight.remove(oldPath) && needsMetadata(newPath) &&
            !albumMetadataNeeded.contains(newPath))
            albumMetadataNeeded.append(newPath);
        std::replace(albumMetadataNeeded.begin(), albumMetadataNeeded.end(), oldPath, newPath);
        remoteOrigins.remove(oldPath);
        remoteOrigins.insert(newPath, origin);
    }
    void resolveNextOriginGroup() {
        if (pendingOriginGroups.isEmpty())
            return;
        const OriginGroup group = pendingOriginGroups.takeFirst();
        const auto next = [this, group] {
            for (const auto &item : group.items)
                metadataResolving.remove(item.first);
            lastMetadataTop = -1;
            metadataQueueIndex = 0;
            QTimer::singleShot(0, this, [this] { resolveNextOriginGroup(); });
        };
        if (group.items.isEmpty()) {
            next();
            return;
        }
        auto resolveFirst = [this, group, next] {
            const QString oldPath = group.items.first().first;
            const QString origin = group.items.first().second;
            const QUrl url(origin);
            if (!url.isValid()) {
                next();
                return;
            }
            resolveRemoteDropUrl(
                url,
                [this, group, oldPath, origin, next](QString newPath) {
                    if (newPath == oldPath) {
                        next();
                        return;
                    }
                    QString newRoot;
                    if (!group.root.isEmpty()) {
                        const QString suffix = oldPath.mid(group.root.size());
                        if (!suffix.isEmpty() && newPath.endsWith(suffix))
                            newRoot = newPath.left(newPath.size() - suffix.size());
                    }
                    bool changed = false;
                    for (const auto &item : group.items) {
                        QString replacement = item.first;
                        if (item.first == oldPath)
                            replacement = newPath;
                        else if (!newRoot.isEmpty())
                            replacement = newRoot + item.first.mid(group.root.size());
                        if (replacement != item.first) {
                            replaceOriginPath(item.first, replacement, item.second);
                            changed = true;
                        }
                    }
                    if (changed)
                        update();
                    next();
                },
                [this, group, next](QString) {
                    for (const auto &item : group.items)
                        metadataUnavailable.insert(item.first);
                    next();
                });
        };
        // Ask KIOFuse/GVFS for the current mount path without touching the old
        // network mount synchronously; a stale FUSE root can block for minutes.
        resolveFirst();
    }
    void restoreRemoteOrigins() {
        pendingOriginGroups.clear();
        metadataResolving.clear();
        QHash<QString, int> groupIndex;
        const auto saved = remoteOrigins;
        for (auto it = saved.constBegin(); it != saved.constEnd(); ++it) {
            const QString oldPath = it.key();
            if (!queue.contains(oldPath) && !favourites.contains(oldPath) && playing != oldPath)
                continue;
            metadataResolving.insert(oldPath);
            const QString root = remoteMountRoot(oldPath);
            const QString groupKey = root.isEmpty() ? "path:" + oldPath : root;
            auto existing = groupIndex.constFind(groupKey);
            if (existing == groupIndex.constEnd()) {
                groupIndex.insert(groupKey, pendingOriginGroups.size());
                pendingOriginGroups.append({root, {{oldPath, it.value()}}});
            } else {
                pendingOriginGroups[existing.value()].items.append({oldPath, it.value()});
            }
        }
        QTimer::singleShot(0, this, [this] { resolveNextOriginGroup(); });
    }
    // HippoPlayer 2.59 rightButtonActionsList. Keep the marker and tooltip
    // tied to the same secondary action, including mode-specific availability.
    QString alternateAction(int i) {
        switch (i) {
        case 3: return "Play a random track";
        case 4: return "Skip forward one minute";
        case 9: return "About HippoPlayer";
        case 10: return "Clear main list";
        case 11: return view == 0 ? "Insert files after selection" : "";
        case 12:
            if (view != 0 || queue.value(selected).startsWith("http"))
                return {};
            return divider(queue.value(selected)) ? "Remove section from playlist"
                                                   : "Move local file to Trash...";
        case 13: return "Save playlist";
        case 14: return view == 0 ? "Add divider" : "";
        case 15: return "Find in list";
        case 16: return "Hide or show playlist";
        default: return {};
        }
    }
    void removeSectionOrTrash() {
        if (queue.isEmpty())
            return;
        const QString path = queue.at(selected);
        if (divider(path)) {
            int end = selected + 1;
            while (end < queue.size() && !divider(queue[end]))
                ++end;
            if (QMessageBox::question(this, "Remove section", "Remove this section from the playlist?",
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            queue.remove(selected, end - selected);
        } else {
            if (!QFileInfo(path).isFile())
                return;
            if (QMessageBox::question(this, "Move file to Trash",
                                      "Remove this file from the playlist and move it to Trash?\n" + path,
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            QFile file(path);
            if (!file.moveToTrash()) {
                QMessageBox::warning(this, "Could not move file to Trash", file.errorString());
                return;
            }
            if (playing == path)
                stop();
            queue.removeAll(path);
            favourites.removeAll(path);
            favouriteSongs.remove(path);
        }
        markedRows.clear();
        select(selected);
    }
    void action(int i, bool right = false) {
        if (right && alternateAction(i).isEmpty())
            return;
        switch (i) {
        case 0:
            step(-1);
            break;
        case 1:
        case 5:
            if (audio.songs > 1)
                audio.play(audio.file,
                           (audio.song + audio.songs + (i == 1 ? -1 : 1)) % audio.songs);
            break;
        case 2:
        case 4:
            audio.seek(audio.position + (i == 2 ? -1 : 1) * (right ? 60000 : 10000));
            break;
        case 3:
            if (right)
                step(1, false, true);
            else
                play();
            break;
        case 6:
            step(1);
            break;
        case 7:
            audio.pause();
            break;
        case 8:
            stop();
            break;
        case 9:
            if (right)
                QMessageBox::about(this, "About HippoPlayer",
                                   QString("HippoPlayer v" HIPPO_VERSION "\n"
                                           "Desktop recreation of the Amiga player by K-P Koljonen.\n\n"
                                           "Licensed under the GNU General Public License v2 or later.\n"
                                           "DMF/FTM playback uses the embedded Furnace engine."));
            else
                toggle(info);
            break;
        case 10:
            if (right)
                clearQueue();
            else
                choose(true);
            break;
        case 11:
            if (view == 3 && selected >= 0 && selected < results.size() &&
                (results.at(selected) == searchParentEntry ||
                 results.at(selected).startsWith("radio-cat:") ||
                 results.at(selected).startsWith("hvsc-cat:") ||
                 results.at(selected).startsWith("hvsc-dir:") ||
                 results.at(selected).startsWith("yt-cat:") ||
                 radioThemeByKey.contains(results.at(selected)) ||
                 archiveItemByKey.contains(results.at(selected)) ||
                 youtubeLists.contains(results.at(selected)))) {
                play();
                break;
            }
            if (right)
                importPickedPaths(pickPaths("Insert music"), false, false, true);
            else if (view == 2 && !list().isEmpty()) {
                const auto path = list().at(selected);
                const QFileInfo info(path);
                const auto parent = QDir(directory).absoluteFilePath("..");
                if (info.isDir()) {
                    // Never recursively import the "..." parent entry. Real
                    // folders are scanned off the GUI thread so large trees
                    // cannot freeze the window while Add is pressed.
                    if (info.absoluteFilePath() != QFileInfo(parent).absoluteFilePath())
                        addFolderAsync(path);
                } else {
                    add({path});
                }
            } else if (view && !list().isEmpty()) {
                QStringList paths;
                for (int i : actionRows()) {
                    const QString &entry = list().at(i);
                    if (!divider(entry) && entry != searchParentEntry)
                        paths << entry;
                }
                importPickedPaths(paths);
            } else if (QApplication::keyboardModifiers() & Qt::ShiftModifier) {
                auto dir = QFileDialog::getExistingDirectory(this, "Add directory", directory);
                if (!dir.isEmpty()) {
                    directory = QDir(dir).absolutePath();
                    settings.setValue("directory", directory);
                    settings.sync();
                    addFolderAsync(dir);
                }
            } else
                choose();
            break;
        case 12:
            if (right)
                removeSectionOrTrash();
            else if (view == 2)
                browse(QDir(directory).absoluteFilePath(".."));
            else
                deleteSelection();
            break;
        case 13:
            program(right);
            break;
        case 14:
            if (view == 2 || list().isEmpty())
                break;
            if (right) {
                QDialog dialog(this);
                dialog.setWindowTitle("Add divider");
                auto *layout = new QVBoxLayout(&dialog);
                auto *form = new QFormLayout();
                auto *nameEdit = new QLineEdit(&dialog);
                auto *colorBox = new QComboBox(&dialog);
                colorBox->addItems({"Default", "Blue", "Black", "White"});
                colorBox->setCurrentIndex(qBound(0, folderDividerColor, 3));
                auto *preview = new QLabel(&dialog);
                preview->setAlignment(Qt::AlignCenter);
                auto updatePreview = [&] {
                    QColor background, foreground;
                    dividerPalette(colorBox->currentIndex(), background, foreground);
                    preview->setText("-- Preview --");
                    preview->setStyleSheet(QString("background-color:%1;color:%2;padding:4px;")
                                               .arg(background.name(), foreground.name()));
                };
                connect(colorBox, &QComboBox::currentIndexChanged, &dialog,
                        [&] { updatePreview(); });
                updatePreview();
                form->addRow("Section name", nameEdit);
                form->addRow("Colour", colorBox);
                form->addRow("Preview", preview);
                layout->addLayout(form);
                auto *buttons =
                    new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
                layout->addWidget(buttons);
                connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                if (dialog.exec() == QDialog::Accepted) {
                    queue.insert(selected + 1,
                                 makeDivider(nameEdit->text(), colorBox->currentIndex()));
                    if (source == 0 && current > selected)
                        ++current;
                    markedRows.clear();
                    select(selected + 1);
                }
                break;
            }
            if (!markedRows.isEmpty()) {
                QList<int> rows;
                for (int r : markedRows)
                    if (r >= 0 && r < list().size() && !rows.contains(r))
                        rows << r;
                std::sort(rows.begin(), rows.end());
                markedRows.clear();
                if (rows.isEmpty())
                    break;
                if (rows.size() == 1) {
                    const int from = rows.first();
                    const int to = qBound(0, selected, int(list().size()) - 1);
                    if (from != to)
                        list().move(from, to);
                    selection.clear();
                    selection.insert(to);
                    selected = selectionAnchor = to;
                    ensureCursorVisible();
                    update();
                } else {
                    int before = 0;
                    for (int r : rows)
                        if (r < selected)
                            ++before;
                    const int insertAt =
                        qBound(0, selected - before, int(list().size() - rows.size()));
                    moveRows(rows, insertAt, 0);
                }
            } else {
                markedRows = actionRows();
                update();
            }
            break;
        case 15:
            if (right)
                find();
            else
                sortList();
            break;
        case 16:
            if (right)
                toggleListBox();
            else
                toggle(prefs);
            break;
        }
    }
    int volumeId = -1, seekId = -1, scrollId = -1;
    static constexpr int transportY = titleHeight + 25;
    static constexpr int toolsY = transportY + 14;
    static constexpr int seekY = toolsY + 15;
    int paintedSeekPixel = 0, requestedSeekPixel = 0;
    QElapsedTimer seekRefresh;
    static QRect seekSliderRect(int width) { return {7, seekY, width - 70, 11}; }
    static QRect statusRect(int width) { return {7, titleHeight + 1, width - 14, 22}; }
    bool canSeek() const { return !audio.file.isEmpty() && audio.duration > 0; }
    int seekPixel(QRect slider) const {
        return canSeek() ? qRound((slider.width() - 15) *
                                    qBound(0., double(audio.position) / audio.duration, 1.)) : 0;
    }
    static QRect sliderThumbRect(QRect slider, int offset) {
        return {slider.x() + 2 + offset, slider.y() + 2, 11, slider.height() - 4};
    }
    static void drawSlider(QPainter &p, QRect r, int offset, bool held) {
        sliderFrame(p, r);
        static const QBrush stipple = [] {
            QImage tile(2, 2, QImage::Format_ARGB32_Premultiplied);
            tile.fill(Qt::transparent);
            tile.setPixelColor(0, 0, Qt::black);
            tile.setPixelColor(1, 1, Qt::black);
            return QBrush(tile);
        }();
        p.setBrushOrigin(r.left(), 0);
        p.fillRect(r.adjusted(2, 2, -2, -2), stipple);
        p.setBrushOrigin(0, 0);
        bevel(p, sliderThumbRect(r, offset), held);
    }
    void showShortcuts() {
        if (shortcutsWindow) {
            if (shortcutsWindow->folded)
                shortcutsWindow->unfoldWindow();
            shortcutsWindow->show();
            shortcutsWindow->raise();
            shortcutsWindow->activateWindow();
            return;
        }
        struct Shortcut {
            const char *keys;
            const char *description;
        };
        static constexpr Shortcut shortcuts[] = {
            {nullptr, "Player windows"},
            {"1/Z, 2, 3, 4", "Waveform, spectrum, pattern, meters"},
            {"5", "Open or close the full-screen visualiser"},
            {"I / R", "Information / Preferences"},
            {"Esc", "Close an auxiliary window or dialog"},
            {"Ctrl+Q", "Save and quit from the main player"},
            {nullptr, "Playback"},
            {"Enter / Space", "Play selected / play or pause"},
            {"K / L", "Previous / next track"},
            {"Left / Right", "Subsong back / forward; seek if only one"},
            {"Shift+Left/Right or , / .", "Seek back / forward 10 seconds"},
            {"Tab or Esc", "Eject (Esc cancels an active drag first)"},
            {"+ / -", "Volume up / down"},
            {"Media keys", "Play / pause, previous, next, stop"},
            {nullptr, "Playlists and file browser"},
            {"O or N / A", "Replace and play / add files or results"},
            {"Shift+A", "Add a folder from the main playlist"},
            {"P / W", "Load / save playlist"},
            {"Shift+M / Ctrl+F", "Cycle list views / toggle favourite"},
            {"Up/Down, Home/End, PgUp/PgDn", "Move cursor (Shift extends selection)"},
            {"Ctrl+A, Ctrl+Shift+A, Ctrl+I", "Select all, select none, invert"},
            {"Ctrl+Space / Alt+Up/Down", "Toggle cursor row / move selected rows"},
            {"M / S", "Mark then move / sort by filename"},
            {"F / Shift+F", "Find / find next"},
            {"D, Del or Backspace", "Remove selected rows (browser: up)"},
            {"Ctrl+Del / Ctrl+Shift+Del", "Crop to selection / clear main list"},
            {nullptr, "Radio, Archive.org and online search"},
            {"Ctrl+U", "Open an HTTP(S) stream"},
            {"Ctrl+S", "Search Modland, Radio, Archive, HVSC or YouTube"},
            {"Enter", "Open Archive item/group or play result"},
            {"Del or Backspace", "Return to previous search results"},
            {"A / W", "Add results / save radio theme as M3U"},
            {"Ctrl+G", "Save Modland/Archive or download YouTube audio"},
            {nullptr, "Full-screen visualiser"},
            {"5 or Esc / Tab", "Close / switch Built-in and projectM"},
            {"K / L / Space", "Previous / next track / pause or resume"},
            {"Left / Right", "Previous / next effect or preset"},
            {"A or T / I", "Track overlay / effect or preset name"},
            {"X", "Lock / unlock automatic cycling"},
            {"C / R", "Built-in palette / random projectM preset"},
            {"Shift+C", "Regenerate the built-in Random palette"},
        };
        constexpr int width = 614;
        constexpr int height = titleHeight + int(std::size(shortcuts)) * 9 + 29;
        auto *help = new Window("Keyboard shortcuts");
        shortcutsWindow = help;
        help->setParent(this, help->windowFlags());
        help->setAttribute(Qt::WA_DeleteOnClose);
        help->allowResize = false;
        help->setShadeEnabled(windowshade);
        const QRect available = screen()->availableGeometry().adjusted(8, 8, -8, -8);
        const qreal factor = qMin(scale, qMin(qreal(available.width()) / width,
                                               qreal(available.height()) / height));
        help->dimensions(width, height, factor);
        help->setMaximumWidth(help->width());
        help->setNormalHeightRange(help->height(), help->height());
        help->move(available.center() - QPoint(help->width(), help->height()) / 2);
        help->draw = [help](QPainter &p, int w, int h) {
            int y = titleHeight + 4;
            bevel(p, {7, y - 2, w - 14, h - y - 20}, true);
            for (const auto &shortcut : shortcuts) {
                if (!shortcut.keys) {
                    p.fillRect(10, y, w - 20, 9, blue);
                    text(p, 14, y, QString::fromLatin1(shortcut.description), white);
                } else {
                    text(p, 14, y, QString::fromLatin1(shortcut.keys));
                    text(p, 270, y, QString::fromLatin1(shortcut.description));
                }
                y += 9;
            }
            help->gadget(p, {w / 2 - 33, h - 17, 66, 13}, "Close", "Close shortcuts",
                         [help](bool) { help->close(); });
        };
        help->show();
        help->activateWindow();
    }
    void drawMainStatus(QPainter &p, int w) {
        bevel(p, statusRect(w), true);
        int chars = (w - 24) / 8;
        QString first = audio.file.isEmpty() ? QString("HippoPlayer v" HIPPO_VERSION) : nameOf(playing);
        QString second = audio.file.isEmpty()
                             ? QString("List: %1  Vol: %2%").arg(queue.size()).arg(audio.volume)
                             : (audio.paused ? "Paused  " : "") + clockText(audio.position) +
                                   " / " + clockText(audio.duration) +
                                   QString("  %1/%2").arg(audio.song + 1).arg(audio.songs);
        if (queue.isEmpty() && view == 0 && audio.file.isEmpty())
            second = "Amiga original by K-P Koljonen";
        if (!audio.title.isEmpty())
            first = audio.title;
        const auto module = audio.moduleStatus();
        if (module.available && !audio.file.isEmpty() && !audio.paused) {
            second = QString("Pos:%1/%2  Row:%3  Song:%4/%5")
                         .arg(module.order + 1)
                         .arg(module.orders)
                         .arg(module.row)
                         .arg(audio.song + 1)
                         .arg(audio.songs);
        }
        if (view == 2)
            first = directory.right(chars);
        if (view == 3 && (searchBusy || audio.file.isEmpty()))
            second = searchBusy ? searchWaitLabel()
                                : (searchStatus.isEmpty() ? catalogue.status : searchStatus);
        if (!download.status.isEmpty())
            second = download.status;
        if (!scanStatus.isEmpty())
            second = scanStatus;
        else if (metadataFetching)
            second = "Fetching data";
        if (audio.streaming) {
            if (!audio.title.isEmpty())
                first = audio.title;
            const QString info = audio.streamSubtitle.isEmpty() ? "Live stream" : audio.streamSubtitle;
            second = (audio.paused ? "Paused  " : "") + info + "  " + clockText(audio.position);
        }
        if (!markedRows.isEmpty())
            second = QString("%1 marked  M: move").arg(markedRows.size());
        else if (selection.size() > 1)
            second = QString("%1 selected").arg(selection.size());
        if (!audio.error.isEmpty()) {
            first = "Playback error";
            second = audio.error;
            setStatusTip(second);
        }
        if (held == volumeId && held >= 0)
            second = QString("Volume: %1%").arg(audio.volume);
        text(p, 12, titleHeight + 3, first.left(chars));
        text(p, 12, titleHeight + 12, second.left(chars));
    }
    void mainPanel(QPainter &p, int w, int h) {
        int extra = w - 264;
        static const auto texture = [] {
            QImage tile(2, 2, QImage::Format_RGB32);
            tile.fill(grey);
            tile.setPixelColor(0, 0, blue);
            tile.setPixelColor(1, 1, blue);
            return QBrush(tile);
        }();
        p.fillRect(4, titleHeight, w - 9, h - titleHeight - 3, texture);
        drawMainStatus(p, w);
        const char *hints[] = {"Previous track",
                               "Previous subsong",
                               "Back 10s",
                               "Play",
                               "Forward 10s",
                               "Next subsong",
                               "Next track",
                               "Pause / continue",
                               "Eject (stop)",
                               "Information",
                               "New list",
                               "Add / Shift: add folder",
                               "Remove from list",
                               "Load playlist (P) / right-click: Save playlist (W)",
                               "Move: mark, select destination, press again",
                               "Sort",
                               "Preferences and scopes"};
        int xs[] = {8, 34, 62, 88, 114, 140, 166, 192, 218, 244, 68, 102, 136, 170, 204, 220, 236};
        int widths[] = {24, 26, 24, 24, 24, 24, 24, 24, 24, 12, 32, 32, 32, 32, 14, 14, 20};
        int offsets[] = {4, 8, 5, 9, 5, 8, 4, 7, 6, 3};
        QStringList labels{"New", "Add", "Del", "Prg", "M", "S", "Pr"};
        for (int i = 0; i < 17; i++) {
            int x = xs[i] + (i < 10 ? extra * i / 10 : extra);
            int width = widths[i] + (i < 10 ? extra * (i + 1) / 10 - extra * i / 10 : 0);
            gadget(
                p, {x, i < 10 ? transportY : toolsY, width, 13}, i < 10 ? "" : labels[i - 10], hints[i],
                [this, i](bool r) { action(i, r); },
                (i == 7 && audio.paused) || (i == 14 && !markedRows.isEmpty()),
                alternateAction(i));
            if (i < 10) {
                p.setPen(black);
                for (int y = 0; y < 9; y++)
                    for (int j = 0; j < 16; j++)
                        if (buttons[i][y] & (0x8000 >> j))
                            p.drawPoint(x + offsets[i] + (width - widths[i]) / 2 + j,
                                        transportY + (i == 9 ? 2 : 3) + y);
            }
        }
        auto slider = [&](QRect r, double value, QString hint) {
            int idx = gadgets.size();
            gadgets.append({r, hint, {}});
            drawSlider(p, r, qRound((r.width() - 15) * value), idx == held);
            return idx;
        };
        volumeId = slider({7, toolsY, 58 + extra, 13}, audio.volume / 100., "Volume");
        const QRect seekRect = seekSliderRect(w);
        const bool seekable = canSeek();
        const int positionGadget = gadgets.size();
        gadgets.append({seekRect, seekable ? "Position" : "Seeking unavailable", {}});
        seekId = seekable ? positionGadget : -1;
        paintedSeekPixel = seekPixel(seekRect);
        drawSlider(p, seekRect, paintedSeekPixel, seekable && held == seekId);
        gadget(p, {w - 60, seekY, 14, 11}, "?", "Show shortcuts",
               [this](bool) { showShortcuts(); });
        gadget(p, {w - 44, seekY, 36, 11}, modes[mode], "Play mode",
               [this](bool r) { mode = (mode + (r ? 3 : 1)) % 4; }, false, "Previous play mode");
        scrollId = -1;
        if (!allowResize)
            return;
        const int y0 = listY();
        gadget(p, {9, y0, 18, 13}, "", "Cycle views", [this](bool r) {
                    if (r)
                        viewPopup();
                    else
                        setView((view + 1) % 4);
                }, false, "Choose list view");
        p.setPen(black);
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 10; ++x)
                if (listIcons[view][y] & (0x8000 >> x))
                    p.drawPoint(13 + x, y0 + 3 + y);
        QRect bar(8, y0 + 14, 20, h - y0 - 18);
        scrollId = gadgets.size();
        gadgets.append({bar, "Scroll", {}});
        sliderFrame(p, bar);
        // Loading a track inserts a seek row; keep the selection in the shorter
        // viewport, except while a drag is auto-scrolling the list.
        if (!listDragging && !externalDragActive)
            top = qBound(0, std::max(top, selected - rows() + 1),
                         std::max(0, int(list().size()) - rows()));
        int knob =
            qBound(6, int((bar.height() - 4) * rows() / std::max<qsizetype>(rows(), list().size())),
                   bar.height() - 4);
        bevel(p,
              {10, bar.y() + 2 + (bar.height() - 4 - knob) * top / std::max(1, int(list().size()) - rows()),
               16, knob});
        QRect pane(29, y0, w - 36, h - y0 - 4);
        bevel(p, pane);
        const bool searchWaiting = searchBusy && view == 3 && !externalDragActive;
        const QColor waitingFill = searchWaiting ? searchPulseFill() : blue;
        for (int i = 0; i < rows() && i + top < list().size(); i++) {
            int j = top + i, y = y0 + 2 + i * 9;
            const auto &file = list().at(j);
            QString label = view == 2 ? nameOf(file) : displayLabel(file);
            QColor dividerBg = grey, dividerFg = black;
            const int dColor = dividerColor(file);
            if (divider(file)) {
                label = "-- " + dividerLabel(file) + " --";
                dividerPalette(dColor, dividerBg, dividerFg);
            } else if (view == 2 && QFileInfo(file).isDir()) {
                label = (j == 0 && !QDir(directory).isRoot()) ? "..." : "[" + nameOf(file) + "]";
            }
            // While dragging external files in, keep the list visually quiet so
            // the single blue insertion line is unambiguous.
            const bool cursorRow = j == selected;
            const bool rowSelected = !externalDragActive && selection.contains(j);
            const bool waitingRow = searchWaiting && (rowSelected || cursorRow);
            if (rowSelected) {
                p.fillRect(31, y - 1, w - 40, 9,
                           searchWaiting && cursorRow ? waitingFill : blue);
            } else {
                if (divider(file) && dColor > 0)
                    p.fillRect(31, y - 1, w - 40, 9, dividerBg);
                if (!externalDragActive && cursorRow) {
                    if (searchWaiting) {
                        p.fillRect(31, y - 1, w - 40, 9, waitingFill);
                    } else {
                        p.fillRect(31, y - 1, w - 40, 1, blue);
                        p.fillRect(31, y + 7, w - 40, 1, blue);
                        p.fillRect(31, y - 1, 1, 9, blue);
                        p.fillRect(w - 10, y - 1, 1, 9, blue);
                    }
                }
            }
            const QChar marker = file == playing             ? QChar('>')
                                 : markedRows.contains(j)     ? QChar('M')
                                 : favourites.contains(file)  ? QChar('*')
                                                              : QChar(' ');
            text(p, 31, y, QString(marker) + label.left((w - 48) / 8),
                 rowSelected || waitingRow ? white : divider(file) ? dividerFg : black);
            gadgets.append({{30, y - 1, w - 40, 9}, file, {}});
        }
        const bool externalDrop =
            externalDragActive && externalDropGap >= 0 && view == 0;
        const int activeGap = listDragging ? dragGap : externalDropGap;
        if ((listDragging || externalDrop) && activeGap >= top &&
            activeGap <= top + rows() && activeGap <= list().size()) {
            const int gy = y0 + (activeGap - top) * 9;
            if (gy >= y0 && gy < h - 4)
                p.fillRect(30, gy, w - 40, 2, blue);
        }
        if (list().isEmpty() && view == 0) {
            p.drawImage(pane.x() + (pane.width() - logo.width()) / 2,
                        pane.y() + (pane.height() - logo.height()) / 2, logo);
        } else if (list().isEmpty() && view == 3 && searchBusy) {
            p.fillRect(31, y0 + 1, w - 40, 9, searchPulseFill());
            text(p, 31, y0 + 2, (" " + searchWaitLabel()).left((w - 48) / 8), white);
        } else if (list().isEmpty()) {
            text(p, 32, y0 + 4,
                 view == 1   ? "No favourites"
                 : view == 3 ? "Ctrl+S: Search online"
                             : "Drop files here or use Add");
        }
    }
    bool isWindowsInstalledUpdate() const {
        return updatePlatformKey == "windows-x64-installed";
    }
    bool isWindowsPortableUpdate() const {
        return updatePlatformKey == "windows-x64-portable";
    }
    bool isMacUpdate() const { return updatePlatformKey.startsWith("macos-"); }
    bool isLinuxUpdate() const { return updatePlatformKey.startsWith("linux-"); }
    QString updateManifestUrl() const {
        const QString override = qEnvironmentVariable("HIPPO_UPDATE_MANIFEST_URL").trimmed();
        if (!override.isEmpty())
            return override;
        return "https://github.com/Trez-zerT/hippoplayer-multiplatform/releases/latest/download/update-manifest.json";
    }
    QString updateReleaseUrl() const {
        return updateInfo.releaseUrl.isEmpty() ? Updater::releasePageUrl() : updateInfo.releaseUrl;
    }
    QString macFixCommand() const {
        QString path;
#ifdef Q_OS_MACOS
        path = Updater::macBundlePath();
        if (path.isEmpty() || !Updater::isMacInApplications())
            path = "/Applications/HippoPlayer.app";
#else
        path = "/Applications/HippoPlayer.app";
#endif
        auto quote = [](QString value) {
            value.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
            return "'" + value + "'";
        };
        return "xattr -dr com.apple.quarantine " + quote(path) + " && open " + quote(path);
    }
    static QStringList wrapUpdateText(const QString &value, int chars) {
        QStringList result;
        const QStringList paragraphs = value.split('\n');
        for (const QString &paragraph : paragraphs) {
            const QStringList words = paragraph.simplified().split(' ', Qt::SkipEmptyParts);
            if (words.isEmpty()) {
                result << QString();
                continue;
            }
            QString line;
            for (const QString &word : words) {
                if (line.isEmpty())
                    line = word;
                else if (line.size() + 1 + word.size() <= chars)
                    line += " " + word;
                else {
                    result << line;
                    line = word;
                }
            }
            if (!line.isEmpty())
                result << line;
        }
        return result;
    }
    void refreshUpdateUi() {
        if (updateNotice.isVisible())
            updateNotice.update();
        if (prefs.isVisible())
            prefs.update();
    }
    void placeUpdateNotice() {
        QScreen *screen = windowHandle() ? windowHandle()->screen()
                                          : QGuiApplication::primaryScreen();
        if (!screen) {
            updateNotice.move(geometry().topRight() + QPoint(12, 0));
            return;
        }
        const QRect available = screen->availableGeometry();
        int x = geometry().right() + 12;
        int y = geometry().top();
        if (x + updateNotice.width() > available.right() - 8)
            x = geometry().left();
        x = qBound(available.left() + 8, x, available.right() - updateNotice.width() - 8);
        y = qBound(available.top() + 8, y, available.bottom() - updateNotice.height() - 8);
        updateNotice.move(x, y);
    }
    void showUpdateNotice(bool force = false) {
        if (updateInfo.version.isEmpty())
            return;
        if (!force && updateNoticeDismissedVersion == updateInfo.version)
            return;
        if (!updateNotice.isVisible()) {
            placeUpdateNotice();
            updateNotice.setAttribute(Qt::WA_ShowWithoutActivating, true);
            updateNotice.show();
        }
        updateNotice.update();
    }
    QString updatePrimaryShortLabel() const {
        if (updatePhase == UpdatePhase::Downloading)
            return "Downloading";
        if (updatePhase == UpdatePhase::Downloaded) {
            if (isWindowsInstalledUpdate())
                return "Install";
            if (isWindowsPortableUpdate())
                return "Open folder";
            if (isMacUpdate())
                return "Open installer";
            return "Release page";
        }
        if (isLinuxUpdate() || !updateAsset.isValid())
            return "Release page";
        if (isWindowsInstalledUpdate())
            return "Download";
        if (isWindowsPortableUpdate())
            return "Download";
        return isMacUpdate() ? "Download PKG" : "Release page";
    }
    QString updatePrimaryLabel() const {
        if (updatePhase == UpdatePhase::Downloading)
            return QString("Downloading %1%").arg(updateProgress);
        if (updatePhase == UpdatePhase::Downloaded) {
            if (isWindowsInstalledUpdate())
                return "Install update";
            if (isWindowsPortableUpdate())
                return "Open Downloads folder";
            if (isMacUpdate())
                return "Open downloaded installer";
            return "Open release page";
        }
        if (isLinuxUpdate() || !updateAsset.isValid())
            return "Open release page";
        if (isWindowsInstalledUpdate())
            return "Download Windows installer";
        if (isWindowsPortableUpdate())
            return "Download portable ZIP";
        return isMacUpdate() ? "Download macOS PKG" : "Open release page";
    }
    void openUpdateReleasePage() {
        QDesktopServices::openUrl(QUrl(updateReleaseUrl()));
    }
    void copyMacFixCommand() {
        QGuiApplication::clipboard()->setText(macFixCommand());
        updateStatus = "Terminal command copied to clipboard";
        refreshUpdateUi();
    }
    void drawUpdateNotice(QPainter &p, int w, int h) {
        const int y = titleHeight + 5;
        const int chars = (w - 18) / 8;
        text(p, 9, y, ("HippoPlayer " + updateInfo.version + " is available").left(chars));
        text(p, 9, y + 10, ("Installed: " + QString(HIPPO_VERSION)).left(chars));
        QStringList lines;
        if (updatePhase == UpdatePhase::Downloading)
            lines << QString("Downloading update: %1%").arg(updateProgress);
        else if (updatePhase == UpdatePhase::Downloaded)
            lines << "Downloaded and verified.";
        else if (updatePhase == UpdatePhase::Error)
            lines << updateStatus;
        else if (isWindowsInstalledUpdate())
            lines << "Download when you are ready to update.";
        else if (isWindowsPortableUpdate())
            lines << "Download the new portable ZIP; current copy stays untouched.";
        else if (isMacUpdate())
            lines << "Download the PKG installer; you authenticate the install.";
        else
            lines << "Open the release page to download manually.";
        if (updatePhase == UpdatePhase::Downloaded && !updateDownloadPath.isEmpty()) {
            lines << "Saved: " + QFileInfo(updateDownloadPath).fileName();
        }
        const auto wrapped = wrapUpdateText(lines.join(' '), chars);
        int lineY = y + 23;
        for (int i = 0; i < wrapped.size() && i < 3; ++i, lineY += 9)
            text(p, 9, lineY, wrapped.at(i).left(chars));
        const int buttonY = h - 22;
        const bool hasPrimary = updateInfo.version.size() && updatePhase != UpdatePhase::Downloading;
        if (hasPrimary) {
            const int primaryWidth = isMacUpdate() ? 102 : 120;
            updateNotice.gadget(p, {9, buttonY, primaryWidth, 14}, updatePrimaryShortLabel(),
                                "Update action", [this](bool) { performUpdatePrimary(); },
                                true, {}, {}, white);
        }
        if (isMacUpdate()) {
            updateNotice.gadget(p, {117, buttonY, 94, 14}, "Copy fix command",
                                "Copy the xattr command and open command to the clipboard",
                                [this](bool) { copyMacFixCommand(); });
        }
        updateNotice.gadget(p, {w - 55, buttonY, 46, 14}, "Later",
                            "Dismiss until the next update check", [this](bool) { updateNotice.close(); });
    }
    void downloadUpdate() {
        if (!updateAsset.isValid()) {
            openUpdateReleasePage();
            return;
        }
        if (updatePhase == UpdatePhase::Downloading)
            return;
        QString directory;
        if (isWindowsInstalledUpdate()) {
            directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
                        "/updates";
        } else {
            directory = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
            if (directory.isEmpty())
                directory = QDir::homePath() + "/Downloads";
        }
        QDir().mkpath(directory);
        const QString destination = QDir(directory).absoluteFilePath(updateAsset.asset);
        updateDownloadPath.clear();
        updateProgress = 0;
        updatePhase = UpdatePhase::Downloading;
        updateStatus = "Downloading update... 0%";
        refreshUpdateUi();
        const auto guard = QPointer<Hippo>(this);
        updater.download(
            updateAsset, destination,
            [this, guard, expected = updateAsset.size](qint64 received, qint64 total) {
                if (!guard)
                    return;
                const qint64 full = total > 0 ? total : expected;
                const int percent =
                    full > 0 ? int(qBound<qint64>(qint64(0), received * 100 / full, qint64(100))) : 0;
                if (percent == updateProgress)
                    return;
                updateProgress = percent;
                updateStatus = QString("Downloading update... %1%").arg(percent);
                refreshUpdateUi();
            },
            [this, guard](bool ok, const QString &saved, const QString &error) {
                if (!guard)
                    return;
                if (!ok) {
                    updatePhase = UpdatePhase::Error;
                    updateStatus = "Download failed: " + error;
                    refreshUpdateUi();
                    return;
                }
                updateDownloadPath = saved;
                updateProgress = 100;
                updatePhase = UpdatePhase::Downloaded;
                if (isWindowsInstalledUpdate())
                    updateStatus = "Update downloaded and verified. Ready to install.";
                else if (isWindowsPortableUpdate())
                    updateStatus = "Portable ZIP saved to " + saved;
                else if (isMacUpdate())
                    updateStatus = "Installer saved to " + saved;
                else
                    updateStatus = "Downloaded to " + saved;
                updateNoticeDismissedVersion.clear();
                showUpdateNotice(true);
                refreshUpdateUi();
            });
    }
    void installWindowsUpdate() {
#ifdef Q_OS_WIN
        if (updateDownloadPath.isEmpty() || !QFileInfo::exists(updateDownloadPath)) {
            updatePhase = UpdatePhase::Error;
            updateStatus = "The downloaded installer is missing. Download it again.";
            refreshUpdateUi();
            return;
        }
        QStringList args{"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART",
                         "/CLOSEAPPLICATIONS", "/RELAUNCH=1",
                         updateInstall.allUsers ? "/ALLUSERS" : "/CURRENTUSER"};
        save();
        bool launched = false;
        if (updateInstall.allUsers) {
            const std::wstring verb = L"runas";
            const std::wstring file = QDir::toNativeSeparators(updateDownloadPath).toStdWString();
            const std::wstring params = args.join(' ').toStdWString();
            SHELLEXECUTEINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = SEE_MASK_NOCLOSEPROCESS;
            info.lpVerb = verb.c_str();
            info.lpFile = file.c_str();
            info.lpParameters = params.c_str();
            info.nShow = SW_SHOWNORMAL;
            launched = ShellExecuteExW(&info) != FALSE;
            if (launched && info.hProcess)
                CloseHandle(info.hProcess);
        } else {
            launched = QProcess::startDetached(updateDownloadPath, args);
        }
        if (!launched) {
            updatePhase = UpdatePhase::Error;
            updateStatus = updateInstall.allUsers
                               ? "Could not start the installer (UAC may have been cancelled)."
                               : "Could not start the installer.";
            refreshUpdateUi();
            return;
        }
        QTimer::singleShot(120, this, [this] { close(); });
#else
        Q_UNUSED(updateDownloadPath);
#endif
    }
    void openDownloadedMacInstaller() {
#ifdef Q_OS_MACOS
        if (updateDownloadPath.isEmpty() || !QFileInfo::exists(updateDownloadPath)) {
            updatePhase = UpdatePhase::Error;
            updateStatus = "The downloaded installer is missing. Download it again.";
            refreshUpdateUi();
            return;
        }
        save();
        if (!QProcess::startDetached("/usr/bin/open", {updateDownloadPath})) {
            updatePhase = UpdatePhase::Error;
            updateStatus = "Could not open the downloaded installer.";
            refreshUpdateUi();
            return;
        }
        QTimer::singleShot(120, this, [this] { close(); });
#endif
    }
    void performUpdatePrimary() {
        if (updatePhase == UpdatePhase::Downloading)
            return;
        if (updatePhase == UpdatePhase::Downloaded) {
            if (isWindowsInstalledUpdate()) {
                installWindowsUpdate();
            } else if (isWindowsPortableUpdate()) {
                QDesktopServices::openUrl(
                    QUrl::fromLocalFile(QFileInfo(updateDownloadPath).absolutePath()));
            } else if (isMacUpdate()) {
                openDownloadedMacInstaller();
            } else {
                openUpdateReleasePage();
            }
            return;
        }
        if (updatePhase == UpdatePhase::Available || updatePhase == UpdatePhase::Error) {
            if (isLinuxUpdate() || !updateAsset.isValid())
                openUpdateReleasePage();
            else
                downloadUpdate();
        }
    }
    void checkForUpdates(bool manual) {
        if (updatePhase == UpdatePhase::Checking || updatePhase == UpdatePhase::Downloading)
            return;
        if (!manual && !updateChecks)
            return;
        if (manual)
            updateNoticeDismissedVersion.clear();
        updatePhase = UpdatePhase::Checking;
        updateStatus = "Checking for updates...";
        refreshUpdateUi();
        const auto guard = QPointer<Hippo>(this);
        updater.check(updateManifestUrl(),
                      [this, guard, manual](bool ok, const UpdateInfo &info,
                                            const QString &error) {
            if (!guard)
                return;
            settings.setValue("updateLastCheck", QDateTime::currentSecsSinceEpoch());
            if (!ok) {
                updatePhase = UpdatePhase::Error;
                updateStatus = "Update check failed: " + error;
                refreshUpdateUi();
                return;
            }
            if (info.version.isEmpty()) {
                updatePhase = UpdatePhase::Idle;
                updateInfo = {};
                updateAsset = {};
                updateDownloadPath.clear();
                updateStatus = "No update information published yet";
                refreshUpdateUi();
                update();
                return;
            }
            if (!Updater::versionNewer(info.version, HIPPO_VERSION)) {
                updatePhase = UpdatePhase::Idle;
                updateInfo = {};
                updateAsset = {};
                updateDownloadPath.clear();
                updateStatus = "HippoPlayer is up to date (" HIPPO_VERSION ")";
                refreshUpdateUi();
                update();
                return;
            }
            updateInfo = info;
            updateAsset = info.assets.value(updatePlatformKey);
            updateDownloadPath.clear();
            updateProgress = 0;
            updatePhase = UpdatePhase::Available;
            updateStatus = "HippoPlayer " + info.version + " is available";
            if (manual || updateNoticeDismissedVersion != info.version)
                showUpdateNotice();
            refreshUpdateUi();
            update();
        });
    }
    static constexpr int prefsPageY = titleHeight + 49;
    void resizeAll(qreal z) {
        if (!allowResize)
            toggleListBox();
        dimensions(264, titleHeight + 126, z);
        info.dimensions(264, 100, z);
        prefs.dimensions(264, prefsPageY + 164, z);
        updateNotice.dimensions(300, 108, z);
        for (int i = 0; i < 4; i++)
            scopes[i].dimensions(i == 2 ? 360 : 264, 96, z);
    }
    void preferences(QPainter &p, int, int) {
        const QString tabs[] = {"General", "SID", "Modland", "List", "Visualizer", "Scrobble",
                                "YouTube", "Updates"};
        const int tabX[] = {9, 87, 177}, tabW[] = {78, 90, 78};
        for (int i = 0; i < 8; ++i) {
            const int col = i % 3;
            prefs.gadget(p, {tabX[col], titleHeight + 2 + (i / 3) * 15, tabW[col], 13},
                         tabs[i], tabs[i] + " preferences",
                         [this, i](bool) { prefsTab = i; }, prefsTab == i);
        }

        constexpr int y0 = prefsPageY;
        if (prefsTab == 0) {
            text(p, 9, y0 + 4, "Scale");
            for (int i = 0; i < int(scales.size()); ++i) {
                const auto factor = scales[i];
                prefs.gadget(
                    p, {57 + 40 * i, y0 + 1, 38, 13}, QString::number(factor) + "x",
                    "Pixel scale", [this, factor](bool) { resizeAll(factor); }, factor == scale);
            }
            prefs.gadget(p, {9, y0 + 16, 120, 13}, audio.amiga ? "Paula: On" : "Paula: Off",
                         "Amiga resampling", [this](bool) { audio.filter(!audio.amiga); });
            prefs.gadget(p, {132, y0 + 16, 123, 13}, restore ? "Keep list: Yes" : "Keep list: No",
                         "Restore playlist on startup", [this](bool) { restore = !restore; });
            for (int i = 0; i < 4; i++)
                prefs.gadget(
                    p, {9 + (i % 2) * 123, y0 + 32 + (i / 2) * 16, 120, 14}, scopes[i].caption,
                    "Toggle scope", [this, i](bool) { toggle(scopes[i]); }, scopes[i].isVisible());
            prefs.gadget(p, {9, y0 + 67, 120, 14}, "Open URL", "HTTP(S) radio stream",
                         [this](bool) { url(); });
            prefs.gadget(p, {132, y0 + 67, 123, 14}, "Browse", "Open directory",
                         [this](bool) { setView(2); });
            prefs.gadget(p, {9, y0 + 84, 120, 14}, "Play: " + modes[mode], "Playback mode",
                         [this](bool) { mode = (mode + 1) % 4; });
            prefs.gadget(p, {9, y0 + 101, 246, 14},
                         windowshade ? "Windowshade: On" : "Windowshade: Off",
                         "Double-click a title bar to fold or unfold the window",
                         [this](bool) { applyWindowshade(!windowshade); });
        } else if (prefsTab == 1) {
            const int rowY = y0 + 3;
            static const QStringList sidModels{"Auto", "6581", "8580"};
            static const QStringList c64Models{"Auto", "PAL", "NTSC", "Old NTSC", "Drean", "PAL-M"};
            const QStringList engines = Audio::sidFastSupported()
                                            ? QStringList{"Auto", "reSIDfp", "reSID fast"}
                                            : QStringList{"Auto", "reSIDfp"};
            auto sidRow = [&](int row, const QString &label, const QString &value,
                              const QString &hint, std::function<void(bool)> action) {
                text(p, 9, rowY + row * 17 + 3, label.left(15));
                prefs.gadget(p, {132, rowY + row * 17, 123, 13}, value, hint,
                             std::move(action));
            };
            sidRow(0, "SID chip", sidModels[qBound(0, audio.sidSettings.model, 2)],
                   "SID chip model (applies on next SID load)", [this](bool) {
                       audio.sidSettings.model = (audio.sidSettings.model + 1) % 3;
                   });
            sidRow(1, "C64 model", c64Models[qBound(0, audio.sidSettings.c64Model, 5)],
                   "C64 model / clock (applies on next SID load)", [this](bool) {
                       audio.sidSettings.c64Model = (audio.sidSettings.c64Model + 1) % 6;
                   });
            QString engineValue;
            if (audio.sidSettings.engine == 2 && !Audio::sidFastSupported())
                engineValue = "reSIDfp";
            else
                engineValue = engines.value(audio.sidSettings.engine, "Auto");
            sidRow(2, "SID engine", engineValue, "SID emulation engine (applies on next SID load)",
                   [this](bool) {
                       const int maxEngine = Audio::sidFastSupported() ? 2 : 1;
                       if (audio.sidSettings.engine >= maxEngine)
                           audio.sidSettings.engine = 0;
                       else
                           ++audio.sidSettings.engine;
                   });
            sidRow(3, "8580 boost", audio.sidSettings.digiBoost ? "On" : "Off",
                   "Enable digi boost for 8580 SID", [this](bool) {
                       audio.sidSettings.digiBoost = !audio.sidSettings.digiBoost;
                   });
            sidRow(4, "SID filter", audio.sidSettings.filter ? "On" : "Off",
                   "Enable SID filter emulation", [this](bool) {
                       audio.sidSettings.filter = !audio.sidSettings.filter;
                   });
            const QString headerLine = audio.sidHeader.isEmpty() ? "Header: no SID loaded" : audio.sidHeader;
            const QString usingLine = audio.sidUsing.isEmpty() ? "Using: --" : audio.sidUsing;
            const QString engineLine = audio.sidEngine.isEmpty() ? "Engine: --" : audio.sidEngine;
            const int statusY = rowY + 5 * 17 + 3;
            text(p, 9, statusY, headerLine.left(30));
            text(p, 9, statusY + 9, usingLine.left(30));
            text(p, 9, statusY + 18, engineLine.left(30));
        } else if (prefsTab == 2) {
            text(p, 9, y0 + 4, "Format filters");
            auto formatToggle = [&](int x, int y, int w, const QString &label, int bit,
                                    const QString &hint) {
                prefs.gadget(p, {x, y0 + y, w, 14}, label, hint,
                             [this, bit](bool) {
                                 modlandFormats ^= bit;
                                 if (view == 3 && !lastModlandQuery.isEmpty())
                                     runModlandSearch(lastModlandQuery, false);
                             },
                             (modlandFormats & bit) != 0);
            };
            formatToggle(9, 16, 120, "Trackers", Modland::Trackers,
                         "Include tracker modules in Modland searches");
            formatToggle(132, 16, 123, "SID", Modland::Sid,
                         "Include SID and RealSID tunes in Modland searches");
            formatToggle(9, 32, 120, "Chiptunes", Modland::Chiptunes,
                         "Include console chiptune formats in Modland searches");
            formatToggle(132, 32, 123, "DMF/FTM/FUR", Modland::Furnace,
                         "Include DefleMask, FamiTracker and Furnace modules in Modland searches");

            QStringList enabled;
            if (modlandFormats & Modland::Trackers)
                enabled << "Trackers";
            if (modlandFormats & Modland::Sid)
                enabled << "SID";
            if (modlandFormats & Modland::Chiptunes)
                enabled << "Chiptunes";
            if (modlandFormats & Modland::Furnace)
                enabled << "DMF/FTM/FUR";
            QStringList summaryLines;
            if (enabled.isEmpty())
                summaryLines << "Enabled: none";
            else if (enabled.size() == 4)
                summaryLines << "Enabled: all formats";
            else {
                QString line = "Enabled:";
                for (const auto &name : enabled) {
                    if (line.size() + 1 + name.size() > 30) {
                        summaryLines << line;
                        line = "  " + name;
                    } else {
                        line += " " + name;
                    }
                }
                if (!line.isEmpty())
                    summaryLines << line;
            }
            for (int i = 0; i < summaryLines.size() && i < 3; ++i)
                text(p, 9, y0 + 55 + i * 9, summaryLines[i]);

            prefs.gadget(p, {9, y0 + 89, 120, 14}, "Search online",
                         "Modland, radio, Archive.org, HVSC or YouTube",
                         [this](bool) { search(); });
            prefs.gadget(p, {132, y0 + 89, 123, 14}, "Save selection",
                         "Save the selected Modland result to a file",
                         [this](bool) { saveModule(); });
        } else if (prefsTab == 3) {
            const QString labels[] = {"Default", "Blue", "Black", "White"};
            text(p, 9, y0, "Folder divider colour");
            for (int i = 0; i < 4; ++i) {
                QColor background, foreground;
                dividerPalette(i, background, foreground);
                prefs.gadget(p, {9 + 60 * i, y0 + 12, 58, 14}, labels[i],
                             "Colour for automatic folder dividers",
                             [this, i](bool) { folderDividerColor = i; update(); },
                             folderDividerColor == i, {}, background, foreground);
            }
            text(p, 9, y0 + 30, "Folder divider depth");
            const QString depths[] = {"Off", "1", "2", "3"};
            for (int depth = 0; depth < 4; ++depth)
                prefs.gadget(p, {9 + 60 * depth, y0 + 42, 58, 14}, depths[depth],
                             "Trailing folder names in an automatic divider",
                             [this, depth](bool) {
                                 folderDividerDepth = depth;
                                 applyFolderDividerVisibility();
                                 if (view == 0 && !queue.isEmpty())
                                     sortList(currentSortKey, currentSortDescending);
                                 update();
                             }, folderDividerDepth == depth);
            int row = y0 + 60;
            bool conversionShown = false;
            if (canUndoDividerConversion()) {
                prefs.gadget(p, {9, row, 246, 14}, "Undo divider conversion",
                             "Restore the previous headings",
                             [this](bool) { undoDividerConversion(); });
                conversionShown = true;
            } else if (!scanCount) {
                const auto count = matchingLegacyDividers().size();
                if (count > 0) {
                    prefs.gadget(p, {9, row, 246, 14},
                                 QString("Apply to %1 divider(s)").arg(count),
                                 "Apply to all older headings that exactly match their folder",
                                 [this](bool) { applyLegacyFolderDividers(); });
                    conversionShown = true;
                }
            }
            if (conversionShown)
                row += 16;
            prefs.gadget(p, {9, row, 246, 14}, ("Format: " + listFormat.pattern()).left(29),
                         "Edit playlist row format", [this](bool) { editListFormat(); });
            row += 19;
            const QRect preview{9, row, 246, 18};
            p.fillRect(preview, black);
            p.fillRect(preview.adjusted(1, 1, -1, -1), white);
            p.fillRect(preview.adjusted(2, 2, -2, -2), grey);
            text(p, preview.x() + 5, preview.y() + 5, formatSample(listFormat).left(29));
            row += 23;
            text(p, 9, row, "Album divider names");
            const QString albumSources[] = {"Folder names", "Album tags"};
            for (int i = 0; i < 2; ++i)
                prefs.gadget(
                    p, {i == 0 ? 9 : 132, row + 11, i == 0 ? 120 : 123, 14},
                    albumSources[i],
                    i == 0 ? "Use folder names for album headings, falling back to album tags "
                             "for folders containing several albums"
                           : "Use embedded album tags for album headings and hide matching "
                             "folder headings",
                    [this, i](bool) {
                        albumDividerSource = i;
                        if (view == 0 && !queue.isEmpty())
                            sortList(currentSortKey, currentSortDescending);
                        update();
                    },
                    albumDividerSource == i);
        } else if (prefsTab == 4) {
            const QStringList engines{"Built-in", "projectM"};
            const QStringList effects = visualizerEffectNames();
            const QStringList overlays{"On change", "Always", "Off"};
            const QList<int> intervals{5, 10, 15, 30, 60, 120, 300};
            auto row = [&](int y, const QString &label, const QString &value,
                           std::function<void(bool)> click,
                           const QString &hint = "Full-screen visualizer option") {
                text(p, 9, y + 3, label);
                prefs.gadget(p, {132, y, 123, 14}, value, hint,
                             [click](bool right) { click(right); });
            };
            row(y0, "Visualizer", engines.value(visualizerSettings.engine),
                [this](bool) { visualizerSettings.engine = (visualizerSettings.engine + 1) % 2; });
            row(y0 + 16, "Built-in effect", effects.value(visualizerSettings.effect, "Auto"),
                [this](bool) {
                    const int count = effectCount();
                    const int effect = visualizerSettings.effect;
                    visualizerSettings.effect = effect > count ? 1 : (effect + 1) % (count + 1);
                });
            const QString presetName = visualizerSettings.preset.isEmpty()
                                           ? QString("Random")
                                           : QFileInfo(visualizerSettings.preset).completeBaseName();
            row(y0 + 32, "projectM preset", presetName.left(15),
                [this](bool right) {
                    if (right) {
                        visualizerSettings.preset.clear();
                        return;
                    }
                    QString start;
                    for (const auto &candidate : projectMPresetCandidates())
                        if (QFileInfo::exists(candidate + "/presets")) {
                            start = candidate + "/presets";
                            break;
                        }
                    const QString picked = QFileDialog::getOpenFileName(
                        this, "Default projectM preset", start,
                        "MilkDrop presets (*.milk *.prjm)");
                    if (!picked.isEmpty())
                        visualizerSettings.preset = picked;
                },
                "Choose default projectM preset (right-click: Random)");
            row(y0 + 48, "Change every", QString("%1 s").arg(visualizerSettings.interval),
                [this, intervals](bool) {
                    int next = intervals.first();
                    for (int v : intervals)
                        if (v > visualizerSettings.interval) {
                            next = v;
                            break;
                        }
                    visualizerSettings.interval = next;
                });
            row(y0 + 64, "Overlay", overlays.value(visualizerSettings.overlay),
                [this](bool) { visualizerSettings.overlay = (visualizerSettings.overlay + 1) % 3; });
            text(p, 9, y0 + 84, "Arrows: cycle  X: lock/unlock");
            text(p, 9, y0 + 96, "C: palette  Shift+C: reroll");
            text(p, 9, y0 + 107, "Tab: engine  K/L: prev/next");
        } else if (prefsTab == 5) {
            const auto url = scrobbler.serverUrl();
            prefs.gadget(p, {9, y0, 246, 14},
                         scrobbler.isEnabled() ? "Scrobbling: On" : "Scrobbling: Off",
                         "Send Now Playing and qualifying listens", [this](bool) {
                             scrobbler.setEnabled(!scrobbler.isEnabled());
                         }, scrobbler.isEnabled());
            prefs.gadget(p, {9, y0 + 17, 246, 14}, "URL: " + url.left(25), url,
                         [this](bool) {
                             bool ok;
                             const auto value = QInputDialog::getText(
                                 &prefs, "ListenBrainz server",
                                 "API base URL (without /1). Changing it clears the token.\n"
                                 "Use HTTPS unless testing on a trusted local network.",
                                 QLineEdit::Normal, scrobbler.serverUrl(), &ok);
                             if (ok && !scrobbler.setServer(value))
                                 QMessageBox::warning(&prefs, "Invalid server", "Enter an HTTP or HTTPS base URL.");
                         });
            prefs.gadget(p, {9, y0 + 34, 120, 14}, scrobbler.hasToken() ? "Replace token" : "Set token",
                         "Enter your personal token", [this](bool) {
                             bool ok;
                             const auto value = QInputDialog::getText(
                                 &prefs, "Scrobbling token",
                                 "Personal token for " + scrobbler.serverUrl() + "\nLeave blank to clear.",
                                 QLineEdit::Password, {}, &ok);
                             if (ok && !scrobbler.setToken(value))
                                 QMessageBox::warning(&prefs, "Invalid token", "Use a token without spaces.");
                         });
            prefs.gadget(p, {132, y0 + 34, 123, 14},
                         scrobbler.remembersToken() ? "Remember: Yes" : "Remember: No",
                         "Store token in local settings (unencrypted)", [this](bool) {
                             scrobbler.setRemember(!scrobbler.remembersToken());
                         }, scrobbler.remembersToken());
            prefs.gadget(p, {9, y0 + 51, 246, 14}, "Test connection",
                         "Validate token without submitting a listen",
                         [this](bool) { scrobbler.testConnection(); });
            text(p, 9, y0 + 71, scrobbler.connectionStatus().left(30));
            text(p, 9, y0 + 85, scrobbler.submissionStatus().left(30));
            text(p, 9, y0 + 103, scrobbler.remembersToken() ? "Token saved unencrypted" : "Token for this session only");
        } else if (prefsTab == 6) {
            const bool installed = QFileInfo::exists(ytdlp.binaryPath());
            const bool runtime = !ytdlp.runtimePath().isEmpty();
            text(p, 9, y0 + 4, QString("yt-dlp: %1   JS: %2")
                                   .arg(installed ? "Ready" : "Missing",
                                        runtime ? "QuickJS" : "System"));
            prefs.gadget(p, {9, y0 + 16, 120, 14},
                         installed ? "Update yt-dlp" : "Install yt-dlp",
                         "Download the official nightly yt-dlp and QuickJS runtime",
                         [this](bool) { youtubeInstallOrUpdate(); });
            prefs.gadget(p, {132, y0 + 16, 123, 14}, "Delete yt-dlp",
                         "Remove downloaded yt-dlp and QuickJS runtime (cached audio is kept)",
                         [this](bool) { deleteYtdlp(); });
            prefs.gadget(p, {9, y0 + 33, 120, 14},
                         ytdlp.config().autoUpdate ? "Auto-update: On" : "Auto-update: Off",
                         "Check for yt-dlp updates weekly and on YouTube errors",
                         [this](bool) {
                             auto cfg = ytdlp.config();
                             cfg.autoUpdate = !cfg.autoUpdate;
                             setYtdlpConfig(cfg);
                         }, ytdlp.config().autoUpdate);
            prefs.gadget(p, {132, y0 + 33, 123, 14},
                         "Cookies: " + YtDlp::cookiesLabel(ytdlp.config().cookiesBrowser),
                         "Optional browser cookies for YouTube bot checks (auto-detects browsers)",
                         [this](bool) { cycleYtdlpCookies(); });
            prefs.gadget(p, {9, y0 + 50, 246, 14}, "Extra options...",
                         "Additional yt-dlp arguments",
                         [this](bool) { editYtdlpOptions(); });
            text(p, 9, y0 + 70, "Ctrl+S: Songs / Albums / Playlists");
            text(p, 9, y0 + 82, "Ctrl+G: download selected YouTube audio");
            text(p, 9, y0 + 94, "Cookies may risk account restrictions");
            text(p, 9, y0 + 106, ytdlp.status().left(30));
        } else if (prefsTab == 7) {
            prefs.gadget(p, {9, y0, 246, 14},
                         updateChecks ? "Automatic update checks: On" : "Automatic update checks: Off",
                         "Check GitHub Releases after launch for newer versions",
                         [this](bool) {
                             updateChecks = !updateChecks;
                             settings.setValue("updateCheck", updateChecks);
                             if (!updateChecks) {
                                 updater.cancel();
                                 if (updatePhase == UpdatePhase::Checking ||
                                     updatePhase == UpdatePhase::Downloading) {
                                     updatePhase = UpdatePhase::Idle;
                                     updateStatus = "Automatic update checks are off";
                                 }
                             } else if (updatePhase == UpdatePhase::Idle) {
                                 updateStatus = "Automatic update checks are on";
                             }
                             refreshUpdateUi();
                         },
                         updateChecks);
            prefs.gadget(p, {9, y0 + 17, 120, 14}, "Check now",
                         "Check GitHub Releases for a newer version",
                         [this](bool) { checkForUpdates(true); });
            prefs.gadget(p, {132, y0 + 17, 123, 14}, "Release page",
                         "Open the latest GitHub release in a browser",
                         [this](bool) { openUpdateReleasePage(); });
            if (!updateInfo.version.isEmpty() &&
                updatePhase != UpdatePhase::Checking && updatePhase != UpdatePhase::Idle) {
                prefs.gadget(p, {9, y0 + 34, 246, 14}, updatePrimaryLabel(),
                             "Download or install the available update",
                             [this](bool) { performUpdatePrimary(); });
            }
            QStringList statusLines;
            if (!updateStatus.isEmpty())
                statusLines = wrapUpdateText(updateStatus, 30);
            else
                statusLines << "Not checked yet";
            for (int i = 0; i < statusLines.size() && i < 4; ++i)
                text(p, 9, y0 + 55 + i * 9, statusLines.at(i).left(30));
            const bool hasUpdate =
                !updateInfo.version.isEmpty() && updatePhase != UpdatePhase::Checking &&
                updatePhase != UpdatePhase::Idle;
            if (isMacUpdate()) {
                prefs.gadget(p, {9, y0 + 86, 246, 14}, "Copy Terminal fix command",
                             "Copy xattr and open command to launch the updated app from Applications",
                             [this](bool) { copyMacFixCommand(); });
                const QStringList commandLines = wrapUpdateText(macFixCommand(), 30);
                for (int i = 0; i < commandLines.size() && i < 4; ++i)
                    text(p, 9, y0 + 104 + i * 8, commandLines.at(i).left(30));
            } else {
                QString helpText;
                if (hasUpdate && isWindowsPortableUpdate())
                    helpText = "Portable copy: download only; your current folder is not changed.";
                else if (hasUpdate && isWindowsInstalledUpdate())
                    helpText = "Installed copy: restart after update. Unsigned builds may show a UAC prompt.";
                else if (hasUpdate)
                    helpText = "Manual AppImage installs can open the release page to download.";
                else
                    helpText = "Checks GitHub Releases for newer versions in the background.";
                const QStringList helpLines = wrapUpdateText(helpText, 29);
                for (int i = 0; i < helpLines.size() && i < 4; ++i)
                    text(p, 9, y0 + 91 + i * 9, helpLines.at(i).left(29));
            }
        }

        prefs.gadget(p, {9, y0 + 145, 120, 14}, "Save", "Save settings", [this](bool) {
            save();
            hideWindow(prefs);
        });
        prefs.gadget(p, {132, y0 + 145, 123, 14}, "Close", "Close preferences",
                     [this](bool) { hideWindow(prefs); });
    }
    void url() {
        auto address = QInputDialog::getText(this, "Open stream", "HTTP or HTTPS URL:").trimmed();
        if (address.startsWith("http://") || address.startsWith("https://"))
            add({address}, false, true);
    }
    void information(QPainter &p, int w, int h) {
        QStringList lines;
        const YouTubeResult selectedAlbum =
            (view == 3 && selected >= 0 && selected < results.size())
                ? youtubeInfo.value(results.at(selected))
                : YouTubeResult{};
        if (!selectedAlbum.tracks.isEmpty()) {
            lines << selectedAlbum.title;
            QString artist = !selectedAlbum.artist.isEmpty() ? selectedAlbum.artist
                                                              : selectedAlbum.channel;
            QString summary = artist;
            const int count =
                selectedAlbum.count > 0 ? selectedAlbum.count : int(selectedAlbum.tracks.size());
            if (count > 0)
                summary += (summary.isEmpty() ? "" : " - ") +
                           QString("%1 tracks").arg(count);
            if (selectedAlbum.totalDuration >= 60)
                summary += ", " +
                           QString("%1 min").arg(qRound(selectedAlbum.totalDuration / 60.0));
            if (!summary.isEmpty())
                lines << summary;
            lines << QString();
            for (int i = 0; i < selectedAlbum.tracks.size(); ++i)
                lines << QString("%1. %2").arg(i + 1).arg(selectedAlbum.tracks[i]);
            if (count > selectedAlbum.tracks.size())
                lines << QString("... %1 more tracks").arg(count - selectedAlbum.tracks.size());
        } else if (audio.file.isEmpty())
            lines << "HippoPlayer" << "Amiga original: K-P Koljonen" << ""
                  << "A: Add  Shift+A: Add folder  N: New  O: Open"
                  << "P: Load playlist   W: Save playlist"
                  << "Space: Pause   F: Find   I: Info   R: Prefs"
                  << "1-4: Toggle scopes   5: Visualizer   Shift+M: Cycle lists"
                  << "Ctrl+F: Favourite   Ctrl+U: Stream   Ctrl+S: Search online"
                  << "Right-click list: file and playlist commands";
        else if (audio.streaming) {
            lines << (audio.title.isEmpty() ? QString("Live stream") : audio.title)
                  << audio.streamSubtitle << "" << audio.description.split('\n');
        } else if (ytdlp.isYoutubeUrl(playing) && !audio.title.isEmpty()) {
            lines << audio.title;
            QString details;
            if (!audio.artist.isEmpty() && !audio.album.isEmpty())
                details = audio.artist + " - " + audio.album;
            else
                details = !audio.artist.isEmpty() ? audio.artist : audio.album;
            if (!details.isEmpty() && details != audio.title)
                lines << details;
            lines << audio.description.split('\n');
        } else {
            lines << nameOf(playing) << audio.title;
            QString details;
            if (!audio.artist.isEmpty() && !audio.album.isEmpty())
                details = audio.artist + " - " + audio.album;
            else
                details = !audio.artist.isEmpty() ? audio.artist : audio.album;
            if (!details.isEmpty())
                lines << details;
            lines << QString("Subsong %1 / %2").arg(audio.song + 1).arg(audio.songs)
                  << audio.description.split('\n');
        }
        int visible = (h - titleHeight - 5) / 9;
        infoTop = qBound(0, infoTop, std::max(0, int(lines.size()) - visible));
        for (int i = 0; i < visible; i++)
            text(p, 6, titleHeight + 2 + i * 9, lines.value(i + infoTop).left((w - 12) / 8));
    }
    void scope(QPainter &p, int w, int h, int type) {
        p.translate(3, titleHeight);
        w -= 6;
        h -= titleHeight + 3;
        p.fillRect(0, 0, w, h, black);
        if (audio.file.isEmpty()) {
            p.drawImage((w - logo.width()) / 2, (h - logo.height()) / 2, logo);
            return;
        }
        if (type == 1) {
            spectrum(p, audio.pcm, w, h);
            return;
        }
        const auto module = audio.moduleStatus();
        if (type == 2) {
            if (!module.available) {
                text(p, 6, 8, "PatternScope needs a module", white);
                return;
            }
            const int pattern = module.pattern, current = module.row;
            const int channels = std::min(module.channels, std::max(1, (w - 25) / 72));
            const int len = std::min(14, (w - 25) / (8 * channels));
            for (int y = 0; y < h / 9; y++) {
                int row = current + y - h / 18;
                if (row < 0 || row >= module.rows)
                    continue;
                const QString line = audio.patternLine(pattern, row, channels, len);
                if (row == current)
                    p.fillRect(0, y * 9, w, 9, blue);
                text(p, 0, y * 9 + 1, line, row == current ? white : grey);
            }
            return;
        }
        if (type == 3) {
            int n = module.available ? module.channels : 2;
            const auto peaks = module.available ? audio.channelPeaks() : decltype(audio.channelPeaks()){};
            for (int i = 0; i < n; i++) {
                float peak = 0;
                if (module.available) {
                    if (i < int(peaks.size()))
                        peak = peaks[i];
                } else {
                    for (int j = i; j < int(audio.pcm.size()); j += 2)
                        peak = std::max(peak, std::abs(audio.pcm[j] / 32768.f));
                }
                for (int y = 1; y < h * std::min(peak, 1.f); y += 4)
                    p.fillRect(i * w / n + 1, h - y - 2, std::max(1, w / n - 2), 3,
                               y > h * .8 ? Qt::red : Qt::green);
            }
            return;
        }
        p.setPen(QColor("#66ff88"));
        for (int channel = 0; channel < 2; channel++) {
            int base = h * (1 + 2 * channel) / 4;
            int prev = base;
            for (int x = 0; x < w; x++) {
                int y = base - int(audio.pcm[(x * int(audio.pcm.size() / 2) / w) * 2 + channel] *
                                       double(h) / 131072.);
                p.drawLine(std::max(0, x - 1), prev, x, y);
                prev = y;
            }
        }
    }
    QImage logo{assetPath("hippo.png")};
    Hippo() : Window("HippoPlayer") {
        hasZoomButton = true;
        setAcceptDrops(true);
        qApp->installEventFilter(this);
#ifdef WITH_MPRIS
        auto keys = new MediaKeys(this, audio);
        keys->action = [this](int n) {
            if (n != 3 || !list().isEmpty())
                action(n);
        };
        keys->open = [this](QString path) { importPickedPaths({path}, false, true); };
#endif
        audio.finished = [this] { advance = true; };
        scrobbler.load(settings);
        updateChecks = settings.value("updateCheck", true).toBool();
        updateInstall = Updater::detectInstall();
        updatePlatformKey = Updater::platformKey(updateInstall.installed);
        updateStatus = updateChecks ? "Not checked yet"
                                    : "Automatic update checks are off";
        audio.mediaProgress = [this](quint64 serial, qint64 delta) {
            if (!scrobbler.isEnabled() || !scrobbler.hasToken())
                return;
            syncAudioMetadata();
            scrobbler.progress(serial, delta, audio.duration,
                               mergedMetadata(ytdlp.isYoutubeUrl(playing) ? playing : audio.file));
        };
        {
            YtDlp::Config yc;
            yc.extraArgs = settings.value("ytdlpExtraArgs").toString();
            yc.cookiesBrowser = settings.value("ytdlpCookies", "off").toString();
            yc.autoUpdate = settings.value("ytdlpAutoUpdate", true).toBool();
            ytdlp.configure(yc);
            youtubeDownloader.configure(yc);
            youtubePrefetcher.configure(yc);
        }
        {
            auto confirmDownload = [this](const QString &message) {
                return QMessageBox::question(this, "Download yt-dlp", message,
                                             QMessageBox::Ok | QMessageBox::Cancel,
                                             QMessageBox::Ok) == QMessageBox::Ok;
            };
            ytdlp.confirmDownload = confirmDownload;
            youtubeDownloader.confirmDownload = confirmDownload;
            youtubePrefetcher.confirmDownload = confirmDownload;
        }
        audio.setVolume(settings.value("volume", 80).toInt());
        audio.filter(settings.value("amiga", true).toBool());
        audio.sidSettings.model = qBound(0, settings.value("sidModel", 0).toInt(), 2);
        audio.sidSettings.c64Model = qBound(0, settings.value("c64Model", 0).toInt(), 5);
        audio.sidSettings.engine = qBound(0, settings.value("sidEngine", 0).toInt(), 2);
        audio.sidSettings.digiBoost = settings.value("digiBoost", false).toBool();
        audio.sidSettings.filter = settings.value("sidFilter", true).toBool();
        modlandFormats =
            settings.value("modlandFormats", int(Modland::AllFormats)).toInt() & Modland::AllFormats;
        folderDividerColor = qBound(0, settings.value("folderDividerColor", 0).toInt(), 3);
        folderDividerDepth = qBound(0, settings.value("folderDividerDepth", 2).toInt(), 3);
        albumDividerSource = qBound(0, settings.value("albumDividerSource", 0).toInt(), 1);
        int savedSortKey = settings.value("sortKey", int(SortKey::FolderTrack)).toInt();
        if (settings.value("sortVersion", 0).toInt() < 1 &&
            savedSortKey == int(SortKey::Filename))
            savedSortKey = int(SortKey::FolderTrack);
        currentSortKey = static_cast<SortKey>(
            qBound(1, savedSortKey, int(SortKey::FolderTrack)));
        currentSortDescending = settings.value("sortDescending", false).toBool();
        const auto hiddenTracks = settings.value("hiddenFolderTracks").toStringList();
        hiddenFolderTracks = QSet<QString>(hiddenTracks.begin(), hiddenTracks.end());
        listFormat = ListFormat(settings.value("listFormat").toString());
        if (!settings.contains("visualEngineVersion")) {
            visualizerSettings.engine = 1;
            settings.setValue("visualEngine", 1);
            settings.setValue("visualEngineVersion", 1);
        } else {
            visualizerSettings.engine = qBound(0, settings.value("visualEngine", 1).toInt(), 1);
        }
        visualizerSettings.effect = qBound(0, settings.value("visualEffect", 0).toInt(), 7);
        visualizerSettings.overlay = qBound(0, settings.value("visualOverlay", 0).toInt(), 2);
        visualizerSettings.interval = qBound(1, settings.value("visualInterval", 15).toInt(), 600);
        visualizerSettings.preset = settings.value("visualProjectMPreset").toString();
        restore = settings.value("restore", true).toBool();
        windowshade = settings.value("windowshade", true).toBool();
        hvscRoot = settings.value("hvscRoot").toString();
        directory = settings.value("directory", QDir::homePath()).toString();
        mode = qBound(0, settings.value("mode", 0).toInt(), 3);
        favourites = settings.value("favourites").toStringList();
        favouriteSongs = settings.value("subSongs").toMap();
        if (restore)
            queue = settings.value("queue").toStringList();
        const auto savedOrigins = settings.value("remoteOrigins").toMap();
        for (auto it = savedOrigins.constBegin(); it != savedOrigins.constEnd(); ++it)
            if (!it.key().isEmpty() && !it.value().toString().isEmpty())
                remoteOrigins.insert(it.key(), it.value().toString());
        restoreImportCheckpoint();
        if (!restoredImportDividers)
            folderDividersShown = hiddenFolderTracks.isEmpty();
        scanCount = std::count_if(folderImports.cbegin(), folderImports.cend(),
                                  [](const auto &job) { return !job->paused; });
        importCheckpointTimer.setSingleShot(true);
        connect(&importCheckpointTimer, &QTimer::timeout, this, &Hippo::saveImportCheckpoint);
        const auto savedPlaylistMeta = settings.value("playlistMetadata").toMap();
        for (auto it = savedPlaylistMeta.constBegin(); it != savedPlaylistMeta.constEnd(); ++it) {
            const auto meta = metadataFromFields(it.value().toMap());
            if (!it.key().isEmpty() && !meta.isEmpty())
                playlistMetadata.insert(it.key(), meta);
        }
        const bool metadataFormatCurrent = settings.value("fileMetadataVersion", 1).toInt() >= 2;
        const auto savedFileMeta = settings.value("fileMetadata").toMap();
        for (auto it = savedFileMeta.constBegin(); it != savedFileMeta.constEnd(); ++it) {
            const auto fields = it.value().toMap();
            const auto meta = metadataFromFields(fields);
            if (!meta.isEmpty())
                metadataCache.insert(it.key(), meta);
            if (fields.value("read").toBool() && metadataFormatCurrent)
                metadataRead.insert(it.key());
        }
        pruneRedundantAlbumDividers(queue);
        bool hasFolderGroups = !hiddenFolderTracks.isEmpty();
        if (!hasFolderGroups)
            hasFolderGroups = std::any_of(queue.begin(), queue.end(),
                                          [](const QString &entry) { return folderDivider(entry); });
        if (currentSortKey == SortKey::FolderTrack && hasFolderGroups &&
            settings.value("defaultFolderOrderVersion", 0).toInt() < 1)
            defaultOrderPending = true;
        // The old geometry included a permanently visible seek bar and oversized default.
        const auto factor = settings.value("compact/scale", 1).toDouble();
        resizeAll(std::find(scales.begin(), scales.end(), factor) != scales.end() ? factor : 1);
        resize(settings.value("compact/size", size()).toSize());
        applyWindowshade(windowshade);
        restoreSavedFold(*this);
        select(settings.value("selected", 0).toInt());
        applyFolderDividerVisibility();
        draw = [this](auto &p, int w, int h) { mainPanel(p, w, h); };
        drawPlayback = [this](QPainter &p, int w) {
            const auto clip = p.clipRegion();
            if (clip.intersects(statusRect(w)))
                drawMainStatus(p, w);
            const QRect seekRect = seekSliderRect(w);
            if (clip.intersects(seekRect)) {
                paintedSeekPixel = requestedSeekPixel;
                drawSlider(p, seekRect, paintedSeekPixel, seekId >= 0 && held == seekId);
            }
        };
        prefs.draw = [this](auto &p, int w, int h) { preferences(p, w, h); };
        info.draw = [this](auto &p, int w, int h) { information(p, w, h); };
        updateNotice.setObjectName(QString());
        updateNotice.allowResize = false;
        updateNotice.draw = [this](auto &p, int w, int h) { drawUpdateNotice(p, w, h); };
        updateNotice.closed = [this] {
            if (!updateInfo.version.isEmpty())
                updateNoticeDismissedVersion = updateInfo.version;
        };
        for (int i = 0; i < 4; i++)
            scopes[i].draw = [this, i](auto &p, int w, int h) { scope(p, w, h, i); };
        auto bindClosed = [this](Window &win) {
            win.closed = [this, &win] {
                if (!quitting)
                    win.saveOpenState(false);
            };
        };
        bindClosed(info);
        bindClosed(prefs);
        for (auto &scope : scopes)
            bindClosed(scope);
        info.scroll = [this](int delta) {
            infoTop += delta;
            info.update();
        };
        scroll = [this](int n) { select(selected + n); };
        drag = [this](QPoint pt) {
            if (held < 0 || held >= gadgets.size())
                return;
            auto rect = gadgets[held].rect;
            if (held == volumeId || held == seekId) {
                auto fraction = qBound(0., (pt.x() - rect.x() - 7.) / (rect.width() - 15), 1.);
                if (held == volumeId)
                    audio.setVolume(qRound(fraction * 100));
                else
                    audio.seek(qRound64(fraction * audio.duration));
            } else if (held == scrollId)
                select(qRound(double(pt.y() - rect.y()) / rect.height() * list().size()));
            update();
        };
        connect(&timer, &QTimer::timeout, this,
                [this, lastDisplay = PlaybackDisplay{},
                 lastInfo = std::tuple<QString, QString, QString, QString, QString, QString,
                                             int, int, bool, int, int, QString>{},
                 lastPrefs = std::array<QString, 3>{},
                 lastDividerAction = qsizetype(-3),
                 lastScope = std::tuple<QString, qint64, bool>{}]() mutable {
            if (searchBusy && view == 3) {
                const int step = int(searchPulseClock.elapsed() / 80);
                if (step != lastSearchPulseStep) {
                    lastSearchPulseStep = step;
                    update();
                }
            }
            if (listDragging || externalDragActive)
                autoScrollListDrag();
            if (listPressButton == Qt::RightButton && !rightHoldOpened &&
                listPressClock.isValid() && listPressClock.elapsed() >= 500) {
                rightHoldOpened = true;
                const QPoint globalPos = listPressGlobal;
                cancelListInteraction();
                update();
                viewPopup(globalPos);
            }
            if (advance)
                step(1, true);
            applyFolderDividerVisibility();
            if (!allowResize) {
                const int compactHeight = qCeil((listY() + 3) * scale);
                const bool needsUpdate =
                    normalMinHeight != compactHeight || normalMaxHeight != compactHeight ||
                    (folded ? unfoldedHeight != compactHeight : height() != compactHeight);
                if (needsUpdate) {
                    setNormalHeightRange(compactHeight, compactHeight);
                    if (folded)
                        unfoldedHeight = compactHeight;
                    else
                        resize(width(), compactHeight);
                }
            }
            syncAudioMetadata();
            requestMetadata();
            maybeApplyDefaultOrder();
            if (exposed()) {
                QString counter = clockText(audio.position);
                if (!audio.file.isEmpty() && !audio.streaming)
                    counter += " / " + (audio.duration ? clockText(audio.duration) : "--:--");
                QString metadata = folded ? playingMetadataLine() : QString{};
                const bool counterChanged = counter != caption;
                const bool foldedMetaChanged = metadata != foldedMeta;
                caption = std::move(counter);
                foldedMeta = std::move(metadata);
                if (folded) {
                    if (counterChanged || foldedMetaChanged)
                        update();
                } else {
                    const int w = qFloor(width() / scale);
                    const auto module = audio.paused ? ModuleStatus{} : audio.moduleStatus();
                    PlaybackDisplay display{
                        audio.file, audio.title, audio.error, audio.streamSubtitle, catalogue.status,
                        download.status, module.order, module.orders,
                        module.available ? module.row : -1, audio.song, audio.songs,
                        audio.volume, mode, audio.paused, canSeek()};
                    const bool layoutChanged = display.file != lastDisplay.file ||
                                    display.paused != lastDisplay.paused ||
                                    display.seekable != lastDisplay.seekable ||
                                    display.volume != lastDisplay.volume ||
                                    display.mode != lastDisplay.mode;
                    const bool statusChanged = counterChanged || display != lastDisplay;
                    lastDisplay = std::move(display);
                    if (layoutChanged) {
                        update();
                    } else {
                        QRegion damage;
                        if (counterChanged)
                            damage += titleCaptionRect(w);
                        if (statusChanged)
                            damage += statusRect(w);
                        const QRect seekRect = seekSliderRect(w);
                        const int position = seekPixel(seekRect);
                        if (position != paintedSeekPixel &&
                            (!seekRefresh.isValid() || seekRefresh.elapsed() >= 83)) {
                            requestedSeekPixel = position;
                            damage += sliderThumbRect(seekRect, paintedSeekPixel);
                            damage += sliderThumbRect(seekRect, requestedSeekPixel);
                            seekRefresh.start();
                        }
                        if (!damage.isEmpty())
                            updatePlayback(damage);
                    }
                }
            }
            if (info.exposed() && !info.folded) {
                auto details = std::make_tuple(audio.file, audio.title, audio.artist, audio.album,
                                               audio.streamSubtitle, audio.description, audio.song,
                                               audio.songs, audio.streaming, view, selected,
                                               view == 3 ? results.value(selected) : QString());
                if (details != lastInfo) {
                    lastInfo = std::move(details);
                    info.update();
                }
            }
            if (prefs.exposed() && !prefs.folded) {
                std::array<QString, 3> status{};
                bool dividerActionChanged = false;
                if (prefsTab == 5)
                    status = {scrobbler.connectionStatus(), scrobbler.submissionStatus(), {}};
                else if (prefsTab == 6)
                    status = {ytdlp.status(), {}, {}};
                else if (prefsTab == 1)
                    status = {audio.sidHeader, audio.sidUsing, audio.sidEngine};
                else if (prefsTab == 0) {
                    status[0] = modes[mode];
                    for (const auto &scope : scopes)
                        status[1] += scope.isVisible() ? u'1' : u'0';
                } else if (prefsTab == 3) {
                    qsizetype action = -2; // Folder import in progress.
                    if (!scanCount)
                        action = canUndoDividerConversion() ? -1 : matchingLegacyDividers().size();
                    dividerActionChanged = action != lastDividerAction;
                    lastDividerAction = action;
                }
                if (status != lastPrefs || dividerActionChanged) {
                    lastPrefs = std::move(status);
                    prefs.update();
                }
            }
            audio.setVisualizerDemand(visualizerWindow && visualizerExposed());
            const auto scopeVisible = [this](int index) {
                return scopes[index].exposed() && !scopes[index].folded;
            };
            const bool meters = scopeVisible(3);
            const bool moduleMeters = meters && audio.moduleStatus().available;
            audio.setScopeDemand(scopeVisible(0) || scopeVisible(1) || (meters && !moduleMeters),
                                 moduleMeters);
            const auto scopeState = std::make_tuple(audio.file, audio.position, audio.paused);
            const bool scopeChanged = scopeState != lastScope;
            lastScope = scopeState;
            for (int i = 0; i < int(scopes.size()); ++i)
                if (scopeVisible(i) && (scopeChanged || (!audio.file.isEmpty() && !audio.paused)))
                    scopes[i].update();
        });
        timer.start(33);
        requestArchiveMetadata();
        updateCheckTimer.setInterval(6 * 60 * 60 * 1000);
        connect(&updateCheckTimer, &QTimer::timeout, this, [this] {
            if (safeStartMode || !updateChecks)
                return;
            const qint64 last = settings.value("updateLastCheck", 0).toLongLong();
            if (QDateTime::currentSecsSinceEpoch() - last >= 24 * 60 * 60)
                checkForUpdates(false);
        });
        updateCheckTimer.start();
        QTimer::singleShot(8000, this, [this] {
            if (safeStartMode || !updateChecks)
                return;
            const qint64 last = settings.value("updateLastCheck", 0).toLongLong();
            if (QDateTime::currentSecsSinceEpoch() - last >= 24 * 60 * 60)
                checkForUpdates(false);
        });
    }
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            const auto blocked = Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;
            auto *widget = qobject_cast<QWidget *>(watched);
            auto *window = qobject_cast<QWindow *>(watched);
            while (window && window->parent())
                window = window->parent();
            const QWindow *visualizerWin = visualizerWindowHandle();
            const bool onVisualizer =
                (widget && visualizerWindow && widget->window() == visualizerWindow.data()) ||
                (window && visualizerWin && window == visualizerWin);
            if (visualizerWindow && onVisualizer &&
                !(key->modifiers() & (blocked | Qt::ShiftModifier)) &&
                (key->key() == Qt::Key_Tab || key->key() == Qt::Key_K || key->key() == Qt::Key_L)) {
                if (!key->isAutoRepeat()) {
                    if (key->key() == Qt::Key_Tab)
                        switchVisualizer();
                    else
                        action(key->key() == Qt::Key_K ? 0 : 6);
                }
                return true;
            }
            if (key->key() >= Qt::Key_1 && key->key() <= Qt::Key_5 &&
                !(key->modifiers() & blocked)) {
                bool auxiliary = visualizerWindow && onVisualizer;
                if (widget) {
                    QWidget *top = widget->window();
                    auxiliary = auxiliary || top == &info || top == &prefs ||
                                top == shortcutsWindow;
                    for (auto &scope : scopes)
                        auxiliary = auxiliary || top == &scope;
                }
                if (auxiliary) {
                    if (key->key() == Qt::Key_5)
                        toggleVisualizer();
                    else
                        toggle(scopes[key->key() - Qt::Key_1]);
                    return true;
                }
            }
        }
        return Window::eventFilter(watched, event);
    }
    void save() {
        scrobbler.save(settings);
        saveWindowState();
        info.saveWindowState();
        prefs.saveWindowState();
        for (auto &scope : scopes)
            scope.saveWindowState();
        info.saveOpenState(info.isVisible());
        prefs.saveOpenState(prefs.isVisible());
        for (auto &scope : scopes)
            scope.saveOpenState(scope.isVisible());
        settings.setValue("windowshade", windowshade);
        settings.setValue("hvscRoot", hvscRoot);
        settings.setValue("volume", audio.volume);
        settings.setValue("compact/scale", scale);
        settings.setValue("amiga", audio.amiga);
        settings.setValue("sidModel", audio.sidSettings.model);
        settings.setValue("c64Model", audio.sidSettings.c64Model);
        settings.setValue("sidEngine", audio.sidSettings.engine);
        settings.setValue("digiBoost", audio.sidSettings.digiBoost);
        settings.setValue("sidFilter", audio.sidSettings.filter);
        settings.setValue("modlandFormats", modlandFormats);
        settings.setValue("folderDividerColor", folderDividerColor);
        settings.setValue("folderDividerDepth", folderDividerDepth);
        settings.setValue("albumDividerSource", albumDividerSource);
        settings.setValue("updateCheck", updateChecks);
        settings.setValue("sortKey", int(currentSortKey));
        settings.setValue("sortDescending", currentSortDescending);
        settings.setValue("sortVersion", 1);
        settings.setValue("defaultFolderOrderVersion", 1);
        settings.setValue("fileMetadataVersion", 2);
        QStringList hiddenTracks;
        if (restore)
            for (const auto &entry : std::as_const(queue))
                if (hiddenFolderTracks.contains(entry))
                    hiddenTracks << entry;
        hiddenTracks.removeDuplicates();
        settings.setValue("hiddenFolderTracks", hiddenTracks);
        settings.setValue("listFormat", listFormat.pattern());
        settings.setValue("ytdlpAutoUpdate", ytdlp.config().autoUpdate);
        settings.setValue("ytdlpCookies", ytdlp.config().cookiesBrowser);
        settings.setValue("ytdlpExtraArgs", ytdlp.config().extraArgs);
        settings.setValue("visualEngine", visualizerSettings.engine);
        settings.setValue("visualEngineVersion", 1);
        settings.setValue("visualEffect", visualizerSettings.effect);
        settings.setValue("visualOverlay", visualizerSettings.overlay);
        settings.setValue("visualInterval", visualizerSettings.interval);
        settings.setValue("visualProjectMPreset", visualizerSettings.preset);
        settings.setValue("compact/size", allowResize ? size() : QSize(width(), expandedHeight));
        settings.setValue("mode", mode);
        settings.setValue("directory", directory);
        settings.setValue("restore", restore);
        settings.setValue("favourites", favourites);
        settings.setValue("subSongs", favouriteSongs);
        settings.setValue("queue", restore ? queue : QStringList{});
        QSet<QString> playlistPaths(queue.begin(), queue.end());
        for (const auto &path : std::as_const(favourites))
            playlistPaths.insert(path);
        QVariantMap origins;
        for (auto it = remoteOrigins.constBegin(); it != remoteOrigins.constEnd(); ++it)
            if (playlistPaths.contains(it.key()) || playing == it.key())
                origins.insert(it.key(), it.value());
        remoteOrigins = [&] {
            QHash<QString, QString> kept;
            for (auto it = origins.constBegin(); it != origins.constEnd(); ++it)
                kept.insert(it.key(), it.value().toString());
            return kept;
        }();
        settings.setValue("remoteOrigins", origins);
        // Keep metadata for rows still visible in the search view/history even
        // though only queue/favourite entries are persisted across restarts.
        QSet<QString> retainedPlaylistPaths = playlistPaths;
        if (!playing.isEmpty())
            retainedPlaylistPaths.insert(playing);
        for (const auto &entry : std::as_const(results))
            retainedPlaylistPaths.insert(entry);
        for (const auto &snapshot : std::as_const(searchHistory))
            for (const auto &entry : snapshot.results)
                retainedPlaylistPaths.insert(entry);
        QVariantMap playlistMeta;
        QHash<QString, TrackMeta> keptPlaylistMeta;
        for (auto it = playlistMetadata.constBegin(); it != playlistMetadata.constEnd(); ++it) {
            if (!retainedPlaylistPaths.contains(it.key()))
                continue;
            keptPlaylistMeta.insert(it.key(), it.value());
            if (playlistPaths.contains(it.key()))
                playlistMeta.insert(it.key(), metadataFields(it.value()));
        }
        playlistMetadata = keptPlaylistMeta;
        settings.setValue("playlistMetadata", playlistMeta);
        const QSet<QString> favouritePaths(favourites.begin(), favourites.end());
        QVariantMap fileMeta;
        for (const auto &path : playlistPaths) {
            if (!restore && !favouritePaths.contains(path))
                continue;
            const auto meta = metadataCache.value(path);
            const bool read = metadataRead.contains(path);
            if (meta.isEmpty() && !read)
                continue;
            auto fields = metadataFields(meta);
            fields.insert("read", read);
            fileMeta.insert(path, fields);
        }
        settings.setValue("fileMetadata", fileMeta);
        settings.setValue("selected", view == 0 ? selected : 0);
        writeImportCheckpoint();
        settings.sync();
    }
    void closeEvent(QCloseEvent *) override {
        if (quitting)
            return;
        quitting = true;
        save();
        // Native Quit can close this window while AppKit is already terminating.
        // Let that close finish before requesting quit ourselves.
        QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    }
    bool listPanePointPx(const QPoint &pt, int *row = nullptr) const {
        if (row)
            *row = -1;
        if (!allowResize)
            return false;
        const int w = qFloor(width() / scale), h = qFloor(height() / scale), y0 = listY();
        if (pt.x() < 29 || pt.x() >= w - 7 || pt.y() < y0 || pt.y() >= h - 4)
            return false;
        if (row) {
            if (pt.x() < 30 || pt.x() >= w - 10)
                return false;
            const int rel = pt.y() - (y0 + 1);
            if (rel < 0)
                return false;
            const int slot = rel / 9;
            if (slot < 0 || slot >= rows())
                return false;
            const int index = top + slot;
            if (index < 0 || index >= list().size())
                return false;
            *row = index;
        }
        return true;
    }
    bool listPanePoint(QPointF pos, int *row = nullptr) const {
        return listPanePointPx(pixel(pos), row);
    }
    int dropGapForPoint(const QPoint &pt) const {
        const int y0 = listY();
        const double pos = (pt.y() - (y0 + 1)) / 9.0;
        const int gapSlot = int(std::floor(pos + 0.5));
        return qBound(0, top + qBound(0, gapSlot, rows()), std::max(0, int(list().size())));
    }
    void updateDragGap(QPoint pt) {
        if (!listDragging)
            return;
        dragGap = dropGapForPoint(pt);
    }
    void updateExternalDropGap(const QPoint &pt) {
        lastExternalDragPoint = pt;
        if (view == 0 && listPanePointPx(pt))
            externalDropGap = dropGapForPoint(pt);
        else
            externalDropGap = -1;
    }
    void autoScrollListDrag() {
        const bool external = !listDragging && externalDragActive;
        if (!listDragging && !external)
            return;
        if (external && externalDropGap < 0)
            return;
        const QPoint &point = external ? lastExternalDragPoint : lastDragPoint;
        const int h = qFloor(height() / scale), y0 = listY();
        const int topEdge = y0 + 1 + 9;
        const int bottomEdge = h - 6 - 9;
        bool changed = false;
        if (point.y() < topEdge && top > 0) {
            --top;
            changed = true;
        } else if (point.y() >= bottomEdge && top + rows() < list().size()) {
            ++top;
            changed = true;
        }
        if (changed) {
            top = qBound(0, top, std::max(0, int(list().size()) - rows()));
            if (external)
                updateExternalDropGap(point);
            else
                updateDragGap(point);
            update();
        }
    }
    void clearExternalDrag() {
        externalDragActive = false;
        externalDropGap = -1;
    }
    void cancelListInteraction() {
        listDragging = false;
        dragRows.clear();
        dragGap = -1;
        listPressButton = Qt::NoButton;
        listPressRow = -1;
        listPressClock.invalidate();
        rightHoldOpened = false;
    }
    void finalizeListDrop(QPointF pos) {
        updateDragGap(pixel(pos));
        const auto rows = dragRows;
        const int gap = dragGap;
        const int pressed = listPressRow;
        cancelListInteraction();
        if (rows.isEmpty() || gap < 0) {
            update();
            return;
        }
        int before = 0;
        for (int r : rows)
            if (r < gap)
                ++before;
        const int insertAt =
            qBound(0, gap - before, std::max(0, int(list().size() - rows.size())));
        moveRows(rows, insertAt, std::max(0, int(rows.indexOf(pressed))));
    }
    void mousePressEvent(QMouseEvent *e) override {
        int row = -1;
        const QPointF pos = e->position();
        if (listPanePoint(pos, &row)) {
            held = -1;
            listPressRow = row;
            listPressButton = e->button();
            listPressPos = pixel(pos);
            listDragging = false;
            dragRows.clear();
            dragGap = -1;
            listPressGlobal = mapToGlobal(pos.toPoint());
            if (e->button() == Qt::RightButton) {
                listPressClock.restart();
                rightHoldOpened = false;
            } else {
                listPressClock.invalidate();
                rightHoldOpened = false;
            }
            if (e->button() == Qt::LeftButton) {
                handleRowSelect(row, e->modifiers());
            } else if (e->button() == Qt::RightButton) {
                if (!selection.contains(row))
                    select(row);
                else
                    setCursorKeepSelection(row);
                update();
            }
            return;
        }
        if (listPanePoint(pos)) {
            if (e->button() == Qt::LeftButton) {
                held = -1;
                if (!selection.isEmpty()) {
                    selection.clear();
                    update();
                }
                return;
            }
            if (e->button() == Qt::RightButton) {
                held = -1;
                viewPopup();
                return;
            }
        }
        Window::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (listPressButton == Qt::LeftButton) {
            const QPoint pt = pixel(e->position());
            if (!listDragging && (pt - listPressPos).manhattanLength() >= 4 &&
                listPressRow >= 0 && listPressRow < list().size() &&
                selection.contains(listPressRow)) {
                dragRows = selectedRows();
                if (dragRows.isEmpty())
                    dragRows << listPressRow;
                listDragging = true;
                lastDragPoint = pt;
                updateDragGap(pt);
                update();
            }
            if (listDragging) {
                lastDragPoint = pt;
                updateDragGap(pt);
                update();
                return;
            }
        }
        if (listPressButton == Qt::RightButton) {
            if ((pixel(e->position()) - listPressPos).manhattanLength() > 8)
                listPressClock.invalidate();
            return;
        }
        Window::mouseMoveEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (listPressButton != Qt::NoButton) {
            const auto button = listPressButton;
            const int pressed = listPressRow;
            if (listDragging) {
                if (button == Qt::LeftButton && e->button() == Qt::LeftButton)
                    finalizeListDrop(e->position());
                else {
                    cancelListInteraction();
                    update();
                }
                return;
            }
            int row = -1;
            const bool onRow = listPanePoint(e->position(), &row);
            cancelListInteraction();
            if (button == Qt::RightButton && e->button() == Qt::RightButton && onRow &&
                row == pressed)
                favourite();
            update();
            return;
        }
        Window::mouseReleaseEvent(e);
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        int row = -1;
        if (e->button() == Qt::LeftButton && listPanePoint(e->position(), &row)) {
            cancelListInteraction();
            held = -1;
            select(row);
            play();
            return;
        }
        Window::mouseDoubleClickEvent(e);
    }
    QPoint dragLocalPoint(const QPointF &eventPos) const { return pixel(eventPos); }
    bool acceptableDrop(const QMimeData *mime) const {
        if (!mime || !mime->hasUrls())
            return false;
        for (const auto &url : mime->urls()) {
            const QString scheme = url.scheme().toLower();
            if (url.isLocalFile() || scheme == "http" || scheme == "https" ||
                isRemoteFileUrl(url))
                return true;
        }
        return false;
    }
    void dragEnterEvent(QDragEnterEvent *e) override {
        if (!acceptableDrop(e->mimeData()) || !(e->possibleActions() & Qt::CopyAction)) {
            e->ignore();
            return;
        }
        externalDragActive = true;
        updateExternalDropGap(dragLocalPoint(e->position()));
        update();
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
    void dragMoveEvent(QDragMoveEvent *e) override {
        if (!acceptableDrop(e->mimeData()) || !(e->possibleActions() & Qt::CopyAction)) {
            e->ignore();
            return;
        }
        externalDragActive = true;
        updateExternalDropGap(dragLocalPoint(e->position()));
        update();
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
    void dragLeaveEvent(QDragLeaveEvent *e) override {
        clearExternalDrag();
        update();
        QWidget::dragLeaveEvent(e);
    }
    void dropEvent(QDropEvent *e) override {
        if (!acceptableDrop(e->mimeData()) || !(e->possibleActions() & Qt::CopyAction)) {
            clearExternalDrag();
            update();
            e->ignore();
            return;
        }
        const QPoint pt = dragLocalPoint(e->position());
        int insertAt = -1;
        if (view == 0 && listPanePointPx(pt))
            insertAt = dropGapForPoint(pt);
        clearExternalDrag();
        if (scanCount == 0)
            scanStatus.clear();
        QList<DropSource> sources;
        for (const auto &url : e->mimeData()->urls()) {
            if (url.isLocalFile())
                sources << importSource(url.toLocalFile());
            else if (url.scheme() == "http" || url.scheme() == "https")
                sources << DropSource{url.toString(), {}};
            else if (isRemoteFileUrl(url)) {
                const auto remote = url.toString(QUrl::FullyEncoded);
                sources << DropSource{remote, remote};
            } else if (!url.scheme().isEmpty())
                scanStatus = "Cannot open " + displayRemoteUrl(url);
        }
        queueFolderImport(std::move(sources), insertAt);
        update();
        e->setDropAction(Qt::CopyAction);
        e->accept();
    }
    void keyPressEvent(QKeyEvent *e) override {
        const bool ctrl = e->modifiers() & Qt::ControlModifier,
                   shift = e->modifiers() & Qt::ShiftModifier,
                   alt = e->modifiers() & Qt::AltModifier;
        switch (e->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            play();
            break;
        case Qt::Key_Space:
            if (ctrl)
                toggleCursorRow();
            else if (audio.file.isEmpty())
                play();
            else
                audio.pause();
            break;
        case Qt::Key_MediaPlay:
        case Qt::Key_MediaTogglePlayPause:
            if (audio.file.isEmpty())
                play();
            else
                audio.pause();
            break;
        case Qt::Key_Up:
            if (alt)
                nudgeSelection(-1);
            else if (shift)
                extendSelectionTo(selected - 1);
            else
                select(selected - 1);
            break;
        case Qt::Key_Down:
            if (alt)
                nudgeSelection(1);
            else if (shift)
                extendSelectionTo(selected + 1);
            else
                select(selected + 1);
            break;
        case Qt::Key_Home:
            if (shift)
                extendSelectionTo(0);
            else
                select(0);
            break;
        case Qt::Key_End:
            if (shift)
                extendSelectionTo(list().size() - 1);
            else
                select(list().size() - 1);
            break;
        case Qt::Key_PageUp:
            if (shift)
                extendSelectionTo(selected - rows());
            else
                select(selected - rows());
            break;
        case Qt::Key_PageDown:
            if (shift)
                extendSelectionTo(selected + rows());
            else
                select(selected + rows());
            break;
        case Qt::Key_Left:
            action(shift || audio.songs <= 1 ? 2 : 1);
            break;
        case Qt::Key_Right:
            action(shift || audio.songs <= 1 ? 4 : 5);
            break;
        case Qt::Key_Comma:
            action(2);
            break;
        case Qt::Key_Period:
            action(4);
            break;
        case Qt::Key_Z:
            toggle(scopes[0]);
            break;
        case Qt::Key_Tab:
            action(8);
            break;
        case Qt::Key_W:
            program(true);
            break;
        case Qt::Key_R:
            action(16);
            break;
        case Qt::Key_Plus:
            audio.setVolume(audio.volume + 5);
            break;
        case Qt::Key_Minus:
            audio.setVolume(audio.volume - 5);
            break;
        case Qt::Key_1:
        case Qt::Key_2:
        case Qt::Key_3:
        case Qt::Key_4:
            toggle(scopes[e->key() - Qt::Key_1]);
            break;
        case Qt::Key_5:
            toggleVisualizer();
            break;
        case Qt::Key_MediaNext:
        case Qt::Key_L:
            action(6);
            break;
        case Qt::Key_MediaPrevious:
        case Qt::Key_K:
            action(0);
            break;
        case Qt::Key_N:
            action(10);
            break;
        case Qt::Key_I:
            if (ctrl)
                invertSelection();
            else
                action(9);
            break;
        case Qt::Key_P:
            program(false);
            break;
        case Qt::Key_A:
            if (ctrl) {
                if (shift)
                    selectNoneRows();
                else
                    selectAllRows();
            } else
                action(11);
            break;
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            if (view == 3 && !searchHistory.isEmpty()) {
                goBackSearch();
                break;
            }
            if (ctrl && shift) {
                if (view == 0)
                    clearQueue();
            } else if (ctrl) {
                if (view == 0)
                    cropToSelection();
            } else
                action(12);
            break;
        case Qt::Key_D:
            action(12);
            break;
        case Qt::Key_O:
            choose(true);
            break;
        case Qt::Key_M:
            if (ctrl)
                break;
            if (shift)
                setView((view + 1) % 4);
            else
                action(14);
            break;
        case Qt::Key_F:
            if (ctrl)
                favourite();
            else
                find(shift);
            break;
        case Qt::Key_U:
            if (ctrl)
                url();
            break;
        case Qt::Key_S:
            if (ctrl)
                search();
            else
                action(15);
            break;
        case Qt::Key_G:
            if (ctrl) {
                const QStringList youtube = youtubeUrlsInRows(actionRows());
                if (list().value(selected).startsWith(Modland::base))
                    saveModule();
                else if (!youtube.isEmpty())
                    downloadYoutubeUrls(youtube);
                else
                    saveArchiveUrls(archiveUrlsInRows(actionRows()));
            }
            break;
        case Qt::Key_Escape:
            if (listDragging || listPressButton != Qt::NoButton) {
                cancelListInteraction();
                update();
            } else
                action(8);
            break;
        case Qt::Key_MediaStop:
            action(8);
            break;
        case Qt::Key_Q:
            if (ctrl)
                close();
            break;
        }
    }
};

// Handled before QApplication so packaging smoke tests do not require a display
// server or Qt platform plugin just to verify that the executable loads.
static bool printVersion(int argc, char **argv) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--version") == 0) {
            std::fprintf(stdout, "HippoPlayer " HIPPO_VERSION "\n");
            return true;
        }
    return false;
}

#ifdef Q_OS_LINUX
// Native Wayland forbids clients from positioning ordinary windows or lowering
// them. On Wayland desktops that provide XWayland, use its X11 backend so saved
// window positions and the depth gadget work. HIPPO_NATIVE_WAYLAND=1 opts out.
static void preferXWaylandForWindowManagement() {
    if (!qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") || qEnvironmentVariableIsSet("HIPPO_NATIVE_WAYLAND"))
        return;
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") || qEnvironmentVariableIsEmpty("DISPLAY"))
        return;
    const QString display = qEnvironmentVariable("DISPLAY");
    if (!display.startsWith(':'))
        return;
    const QString number = display.mid(1).section('.', 0, 0);
    if (!number.isEmpty() && QFileInfo::exists("/tmp/.X11-unix/X" + number))
        qputenv("QT_QPA_PLATFORM", "xcb");
}
#endif

int main(int argc, char **argv) {
    if (printVersion(argc, argv))
        return 0;
    const bool safeFlag = std::any_of(argv + 1, argv + argc, [](const char *arg) {
        return std::strcmp(arg, "--safe-start") == 0;
    });
#ifdef Q_OS_LINUX
    preferXWaylandForWindowManagement();
#endif
    QApplication app(argc, argv);
    app.setOrganizationName("HippoPlayer");
    app.setApplicationName("HippoPlayer");
    app.setApplicationVersion(HIPPO_VERSION);
    // Safe start uses an isolated profile: closing it can't overwrite the saved
    // session or its folder-import checkpoint. Also accept Shift from the launcher.
    const bool safeStart = safeFlag ||
        (QApplication::queryKeyboardModifiers() & Qt::ShiftModifier);
    QTemporaryDir safeProfile;
    if (safeStart) {
        if (!safeProfile.isValid()) {
            std::fprintf(stderr, "HippoPlayer: could not create temporary safe-start settings\n");
            return 1;
        }
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, safeProfile.path());
    }
#ifdef HIPPO_PROJECTM_SMOKE
    if (app.arguments().value(1) == "--projectm-smoke")
        return projectMSmoke(app);
#endif
    if (app.arguments().contains("--startup-smoke"))
        QTimer::singleShot(1200, &app, &QCoreApplication::quit);
    QString lockDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (lockDir.isEmpty())
        lockDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(lockDir);
    const QString instanceId =
        QString::fromLatin1(QCryptographicHash::hash(QDir::homePath().toUtf8(),
                                                     QCryptographicHash::Sha256)
                                .toHex()
                                .left(16));
    const QString serverName = "hippoplayer-" + instanceId + (safeStart ? "-safe" : "");
    QLockFile instanceLock(lockDir + "/" + serverName + ".lock");
    if (!instanceLock.tryLock(0)) {
        QLocalSocket socket;
        socket.connectToServer(serverName);
        if (socket.waitForConnected(700)) {
            socket.write("raise\n");
            socket.waitForBytesWritten(500);
            socket.disconnectFromServer();
        }
        return 0;
    }
    Hippo hip;
    hip.safeStartMode = safeStart;
    app.setDesktopFileName("hippoplayer");
    app.setWindowIcon(QIcon(assetPath("hippo-blue.png")));
    QLocalServer instanceServer;
    QLocalServer::removeServer(serverName);
    if (instanceServer.listen(serverName)) {
        QObject::connect(&instanceServer, &QLocalServer::newConnection, &app, [&] {
            while (QLocalSocket *socket = instanceServer.nextPendingConnection()) {
                QObject::connect(socket, &QLocalSocket::disconnected, socket,
                                 &QObject::deleteLater);
                QObject::connect(socket, &QLocalSocket::readyRead, &hip, [&hip, socket] {
                    if (!socket->readAll().contains("raise"))
                        return;
                    if (hip.isMinimized())
                        hip.showNormal();
                    hip.show();
                    hip.raise();
                    hip.activateWindow();
                    if (hip.windowHandle())
                        hip.windowHandle()->requestActivate();
                });
            }
        });
    }
    hip.show();
    hip.restoreOpenWindows();
    hip.restoreRemoteOrigins();
    hip.continueFolderImports();
    QStringList files;
    for (const auto &arg : app.arguments().mid(1))
        if (!arg.startsWith("--"))
            files << arg;
    if (!files.isEmpty())
        hip.importPickedPaths(files, false, true);
    return app.exec();
}
