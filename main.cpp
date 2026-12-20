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
#include "modland.h"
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
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QDirIterator>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSettings>
#include <QScreen>
#include <QSet>
#include <QWindow>
#include <QMouseEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QMenu>
#include <numbers>
#include <complex>
#include <cstdio>
#include <cstring>
#include <memory>

#ifndef HIPPO_VERSION
#define HIPPO_VERSION "1.0.5"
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
    return QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(name);
}
QString clockText(qint64 ms) {
    return QString("%1:%2")
        .arg(ms / 60000, 2, 10, QChar('0'))
        .arg(ms / 1000 % 60, 2, 10, QChar('0'));
}
QString nameOf(const QString &file) {
    if (file.startsWith(Modland::base))
        return QUrl(file).fileName();
    return file.startsWith("http") ? file : QFileInfo(file).fileName();
}
void text(QPainter &p, int x, int y, QString s, QColor ink = black) {
    // The A1200 raw font stores topaz.font/8 in an 8x16 cell, with each
    // scanline repeated. Recover the eight logical rows before display scaling.
    static const QByteArray topaz = [] {
        QFile file(assetPath("Topaz_a1200_v1.0.raw"));
        return file.open(QFile::ReadOnly) && file.size() == 256 * 16 ? file.readAll() : QByteArray{};
    }();
    p.setPen(ink);
    for (QChar ch : s) {
        const auto code = ch.unicode();
        if (!topaz.isEmpty() && ((code >= 32 && code < 127) || (code > 160 && code < 256))) {
            const auto *glyph = topaz.constData() + 16 * code;
            for (int j = 0; j < 8; j++)
                for (int i = 0; i < 8; i++)
                    if (glyph[2 * j] & (0x80 >> i))
                        p.drawPoint(x + i, y + j);
        } else {
            QFont f("monospace");
            f.setPixelSize(8);
            p.setFont(f);
            p.drawText(x, y + 7, QString(ch));
        }
        x += 8;
    }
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

// Coordinates are in original Amiga pixels. Scale only the finished bitmap.
class Window : public QWidget {
  public:
    static constexpr std::array<qreal, 5> scales{1, 1.5, 2, 3, 4};
    static constexpr int titleHeight = 17;
    static constexpr int titleButtonWidth = 23;
    bool hasZoomButton = false;
    qreal scale = 1;
    QString caption;
    struct Gadget {
        QRect rect;
        QString hint;
        std::function<void(bool)> click;
    };
    QList<Gadget> gadgets;
    int held = -1;
    bool allowResize = true;
    bool positionRestored = false;
    std::function<void(QPainter &, int, int)> draw;
    std::function<void(QPoint)> drag;
    std::function<void(int)> scroll;
    Window(QString name) : QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint), caption(name) {
        setWindowTitle(name);
        setObjectName(name);
        setMouseTracking(true);
    }
    void saveWindowState() {
        // Never persist a default position for a window that hasn't been shown.
        if (objectName().isEmpty() || !positionRestored)
            return;
        QSettings s;
        s.setValue("windows/" + objectName() + "/position", pos());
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
        QWidget::closeEvent(e);
    }
    bool event(QEvent *e) override {
        const bool handled = QWidget::event(e);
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
        setMinimumSize(qCeil(x * z), qCeil(y * z));
        resize(minimumSize());
        update();
    }
    QPoint pixel(QPointF point) const {
        return {qFloor(point.x() / scale), qFloor(point.y() / scale)};
    }
    bool gadget(QPainter &p, QRect r, QString label, QString hint, std::function<void(bool)> action,
                bool active = false, QString alternate = {}) {
        bool down = held == gadgets.size();
        if (!alternate.isEmpty())
            hint += "\nRight-click: " + alternate;
        // doDrawButtonFrame extends a gadget by one pixel on either side.
        r.adjust(-1, 0, 1, 0);
        gadgets.append({r, hint, action});
        bevel(p, r, down, down || active ? blue : grey);
        text(p, r.x() + (r.width() - 8 * label.size()) / 2, r.y() + (r.height() - 7) / 2, label);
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
        int captionEnd = depthX;
        if (hasZoomButton) {
            int x = depthX - titleButtonWidth;
            captionEnd = x;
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
        text(p, 34, 5, caption.left((captionEnd - 36) / 8));
    }
    void paintEvent(QPaintEvent *) override {
        int w = qFloor(width() / scale), h = qFloor(height() / scale);
        QImage canvas(w, h, QImage::Format_RGB32);
        QPainter p(&canvas);
        gadgets.clear();
        drawTitle(p, w, h);
        p.fillRect(4, titleHeight, w - 8, h - titleHeight - 3, grey);
        draw(p, w, h);
        if (allowResize)
            blit(p, w - 6, h - 6, 6, resizePlanes);
        p.end();
        QPainter target(this);
        target.fillRect(rect(), grey);
        // At e.g. 125% desktop scaling, nearest-neighbour would double arbitrary
        // strokes of the 8px font. Area-average the fractional pixel edges instead.
        const qreal density = devicePixelRatioF() * scale;
        if (!qFuzzyCompare(density, qreal(qRound(density)))) {
            const auto physical = canvas.size() * density;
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
        if (allowResize && pos.x() >= width() / scale - 9 && pos.y() >= height() / scale - 9) {
            windowHandle()->startSystemResize(Qt::BottomEdge | Qt::RightEdge);
            return;
        }
        held = hit(pos);
        if (held < 0 && pos.y() < titleHeight)
            windowHandle()->startSystemMove();
        if (drag)
            drag(pos);
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        const auto pos = pixel(e->position());
        if (hasZoomButton && pos.y() < titleHeight && hit(pos) < 0) {
            zoomWindow();
            return;
        }
        mousePressEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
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

void spectrum(QPainter &p, const std::array<short, 2048> &pcm, int w, int h) {
    constexpr int n = 1024;
    std::array<std::complex<double>, n> a;
    for (int i = 0, j = 0; i < n; i++) {
        a[j] =
            (pcm[2 * i] + pcm[2 * i + 1]) / 65536. * (.5 - .5 * cos(2 * std::numbers::pi * i / n));
        int bit = n / 2;
        while (bit && (j & bit)) {
            j ^= bit;
            bit >>= 1;
        }
        j |= bit;
    }
    for (int len = 2; len <= n; len *= 2) {
        auto step = std::polar(1., -2 * std::numbers::pi / len);
        for (int i = 0; i < n; i += len) {
            std::complex<double> phase = 1;
            for (int j = i; j < i + len / 2; j++) {
                auto b = a[j + len / 2] * phase;
                a[j + len / 2] = a[j] - b;
                a[j] += b;
                phase *= step;
            }
        }
    }
    int bars = w / 5;
    for (int i = 0; i < bars; i++) {
        int start = pow(480., double(i) / bars), end = pow(480., double(i + 1) / bars);
        double peak = 0;
        for (int j = start; j < std::max(start + 1, end); j++)
            peak = std::max(peak, abs(a[j]));
        int height = qBound(0, int(h * log1p(peak * 5) / 7), h);
        for (int y = 0; y < height; y += 3)
            p.fillRect(i * 5, h - y - 2, 4, 2, y > h * .8 ? QColor("#ff8844") : QColor("#55ee88"));
    }
}

class Hippo : public Window {
  public:
    Audio audio;
    Modland catalogue, download;
    QSettings settings;
    QTimer timer;
    Window info{"Module Information"}, prefs{"HippoPlayer Preferences"};
    std::array<Window, 4> scopes{Window("HippoScope"), Window("Spectrum"), Window("PatternScope"),
                                 Window("Channel meters")};
    QStringList queue, favourites, browser, results;
    QHash<QString, TrackMeta> metadataCache;
    QSet<QString> metadataPending;
    bool metadataJobRunning = false;
    int source = 0, current = -1;
    QString playing;
    QVariantMap favouriteSongs;
    QString directory, lastFind, scanStatus, lastModlandQuery;
    int scanCount = 0;
    int modlandFormats = Modland::AllFormats;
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
    QSet<QString> failedTracks;
    int direction = 1;
    const QStringList modes{"Once", "Loop", "Song", "Rand"};
    QStringList &items(int n) {
        return n == 1 ? favourites : n == 2 ? browser : n == 3 ? results : queue;
    }
    QStringList &list() { return items(view); }
    const QStringList &list() const {
        return view == 1 ? favourites : view == 2 ? browser : view == 3 ? results : queue;
    }
    int listY() const { return titleHeight + (audio.file.isEmpty() ? 53 : 67); }
    int rows() const { return std::max(1, (qFloor(height() / scale) - listY() - 6) / 9); }
    int expandedHeight = 0;

    QString displayLabel(const QString &file) const {
        if (file.startsWith("http") || file.startsWith(Modland::base) || divider(file))
            return nameOf(file);
        const auto it = metadataCache.constFind(file);
        if (it == metadataCache.constEnd() || it->isEmpty())
            return nameOf(file);
        const TrackMeta &m = *it;
        QString label = m.title.isEmpty() ? nameOf(file) : m.title;
        QString details;
        if (!m.artist.isEmpty() && !m.album.isEmpty())
            details = m.artist + " - " + m.album;
        else
            details = !m.artist.isEmpty() ? m.artist : m.album;
        if (!details.isEmpty())
            label += " (" + details + ")";
        return label;
    }

    void syncAudioMetadata() {
        if (audio.file.isEmpty() || audio.file.startsWith("http") ||
            audio.file.startsWith(Modland::base))
            return;
        TrackMeta current{audio.title.trimmed(), audio.artist.trimmed(), audio.album.trimmed()};
        if (current.isEmpty())
            return;
        auto &cached = metadataCache[audio.file];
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

    void requestVisibleMetadata() {
        if (metadataJobRunning)
            return;
        const auto &current = list();
        QStringList batch;
        const int last = std::min<int>(int(current.size()), top + rows() + 2);
        for (int i = std::max(0, top); i < last; ++i) {
            const QString &file = current[i];
            if (file.startsWith("http") || file.startsWith(Modland::base) || divider(file) ||
                metadataCache.contains(file) || metadataPending.contains(file))
                continue;
            const QFileInfo info(file);
            if (!info.isFile() || !info.isReadable())
                continue;
            metadataPending.insert(file);
            batch << file;
            if (batch.size() >= 8)
                break;
        }
        if (batch.isEmpty())
            return;
        metadataJobRunning = true;
        auto results = std::make_shared<QList<QPair<QString, TrackMeta>>>();
        auto *watcher = new QFutureWatcher<void>(this);
        connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher, batch, results] {
            watcher->deleteLater();
            bool changed = false;
            for (const auto &entry : *results) {
                TrackMeta merged = entry.second;
                const auto existing = metadataCache.constFind(entry.first);
                if (existing != metadataCache.constEnd()) {
                    if (merged.title.isEmpty())
                        merged.title = existing->title;
                    if (merged.artist.isEmpty())
                        merged.artist = existing->artist;
                    if (merged.album.isEmpty())
                        merged.album = existing->album;
                    if (!(merged == *existing)) {
                        metadataCache.insert(entry.first, merged);
                        changed = true;
                    }
                } else {
                    metadataCache.insert(entry.first, merged);
                    changed = true;
                }
            }
            for (const auto &path : batch)
                metadataPending.remove(path);
            metadataJobRunning = false;
            if (changed)
                update();
        });
        watcher->setFuture(QtConcurrent::run([batch, results] {
            for (const auto &path : batch)
                results->append({path, readTrackMetadata(path)});
        }));
    }
    void toggleListBox() {
        if (allowResize) {
            expandedHeight = height();
            allowResize = false;
            setFixedHeight(qCeil((listY() + 3) * scale));
        } else {
            allowResize = true;
            setMaximumHeight(QWIDGETSIZE_MAX);
            setMinimumHeight(qCeil((titleHeight + 126) * scale));
            resize(width(), expandedHeight);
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
        menu.addSeparator();
        add("Reverse order", canMove && list().size() > 1, [this] { reverseList(); });
        add("Randomize order", canMove && list().size() > 1, [this] { randomizeList(); });
        add("Sort by filename\tS", canMove, [this] { sortList(); });
        menu.exec(globalPos.isNull() ? mapToGlobal(QPoint(9, listY() + 14) * scale) : globalPos);
    }
    const QString dividerPrefix = "#HIPPO-DIVIDER:";
    bool divider(const QString &entry) const { return entry.startsWith(dividerPrefix); }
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
        directory = QDir(path).absolutePath();
        browser.clear();
        QDir dir(directory);
        if (!dir.isRoot())
            browser << QFileInfo(dir.absoluteFilePath("..")).absoluteFilePath();
        for (auto &f : dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                         QDir::DirsFirst | QDir::Name | QDir::IgnoreCase))
            if (f.isDir() || supported(f))
                browser << f.absoluteFilePath();
        // Select the first real entry rather than the "[..]" parent row.
        select((!dir.isRoot() && browser.size() > 1) ? 1 : 0);
    }
    static QStringList scanFolder(const QString &path) {
        QStringList files;
        QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const auto info = it.fileInfo();
            if (supported(info) && info.isFile() && info.isReadable())
                files << info.absoluteFilePath();
        }
        return files;
    }
    void addFolderAsync(const QString &path) {
        ++scanCount;
        scanStatus = "Scanning folder...";
        update();
        auto *watcher = new QFutureWatcher<QStringList>(this);
        connect(watcher, &QFutureWatcher<QStringList>::finished, this, [this, watcher] {
            const auto files = watcher->result();
            watcher->deleteLater();
            if (--scanCount == 0)
                scanStatus.clear();
            if (!files.isEmpty())
                add(files);
            update();
        });
        watcher->setFuture(QtConcurrent::run([path] { return scanFolder(path); }));
    }
    void moveRows(const QList<int> &rowsIn, int insertAt, int cursorInBlock = 0) {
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
        auto &entries = list();
        const auto rows = actionRows();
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
        stop();
        queue.clear();
        selection.clear();
        markedRows.clear();
        selected = selectionAnchor = top = 0;
        setView(0);
    }
    void sortList() {
        if (view == 2 || list().isEmpty())
            return;
        auto &entries = list();
        const QString cursorPath = entries.value(selected);
        int first = 0;
        for (int j = 0; j <= entries.size(); ++j) {
            if (j < entries.size() && !divider(entries[j]))
                continue;
            std::sort(entries.begin() + first, entries.begin() + j, byName);
            first = j + 1;
        }
        markedRows.clear();
        int cursor = entries.indexOf(cursorPath);
        if (cursor < 0)
            cursor = qBound(0, selected, int(entries.size()) - 1);
        selection.clear();
        selection.insert(cursor);
        selected = selectionAnchor = cursor;
        ensureCursorVisible();
        update();
    }
    void reverseList() {
        if (view == 2 || list().isEmpty())
            return;
        auto &entries = list();
        const int n = entries.size();
        std::reverse(entries.begin(), entries.end());
        QSet<int> reversedSelection;
        for (int i : selection)
            if (i >= 0 && i < n)
                reversedSelection.insert(n - 1 - i);
        selection = reversedSelection;
        selected = qBound(0, n - 1 - selected, n - 1);
        selectionAnchor = qBound(0, n - 1 - selectionAnchor, n - 1);
        markedRows.clear();
        ensureCursorVisible();
        update();
    }
    void randomizeList() {
        if (view == 2 || list().isEmpty())
            return;
        auto &entries = list();
        const int n = entries.size();
        std::vector<int> order(n);
        for (int i = 0; i < n; ++i)
            order[i] = i;
        for (int i = n - 1; i > 0; --i)
            std::swap(order[i], order[QRandomGenerator::global()->bounded(i + 1)]);
        const QStringList old = entries;
        for (int i = 0; i < n; ++i)
            entries[i] = old.at(order[i]);
        std::vector<int> inverse(n);
        for (int i = 0; i < n; ++i)
            inverse[order[i]] = i;
        QSet<int> newSelection;
        for (int i : selection)
            if (i >= 0 && i < n)
                newSelection.insert(inverse[i]);
        selection = newSelection;
        selected = qBound(0, inverse[qBound(0, selected, n - 1)], n - 1);
        selectionAnchor = qBound(0, inverse[qBound(0, selectionAnchor, n - 1)], n - 1);
        markedRows.clear();
        ensureCursorVisible();
        update();
    }
    void removeDuplicates() {
        if (view == 2 || list().isEmpty())
            return;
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
        view = n;
        markedRows.clear();
        cancelListInteraction();
        if (n == 2)
            browse(directory);
        else
            select(0);
    }
    void runModlandSearch(const QString &query, bool switchView) {
        lastModlandQuery = query;
        if (switchView) {
            results.clear();
            setView(3);
        } else {
            results.clear();
            selected = 0;
            selection.clear();
            top = 0;
            update();
        }
        catalogue.search(query, modlandFormats, [this](QStringList hits) {
            results = hits;
            if (view == 3)
                select(0);
            update();
        });
    }
    void search() {
        auto query = QInputDialog::getText(this, "Search Modland", "Artist or title:").trimmed();
        if (query.isEmpty())
            return;
        runModlandSearch(query, true);
    }
    void saveModule() {
        auto url = list().value(selected);
        if (!url.startsWith(Modland::base))
            return;
        auto dest = QFileDialog::getSaveFileName(this, "Download", directory + "/" + nameOf(url));
        if (dest.isEmpty())
            return;
        download.fetch(url, [this, dest](QString path) {
            QFile f(path);
            QSaveFile out(dest);
            if (!f.open(QFile::ReadOnly) || !out.open(QFile::WriteOnly) ||
                out.write(f.readAll()) != f.size() || !out.commit())
                QMessageBox::warning(this, "Download", "Could not save file");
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
        return exts.contains(ext) || isModule(f);
    }
    static bool byName(const QString &a, const QString &b) {
        const int order = nameOf(a).compare(nameOf(b), Qt::CaseInsensitive);
        return order == 0 ? a < b : order < 0;
    }
    void add(QStringList paths, bool replace = false, bool start = false, bool insert = false,
             int insertAt = -1) {
        QStringList items;
        // File pickers and drops may deliver a directory as an unordered
        // selection of files. Sort both forms, but keep playlists and URLs in place.
        qsizetype batchStart = 0;
        auto sortBatch = [&] {
            std::sort(items.begin() + batchStart, items.end(), byName);
        };
        auto appendFile = [&](const QFileInfo &file) {
            if (supported(file) && file.isFile() && file.isReadable())
                items << file.absoluteFilePath();
        };
        for (auto path : paths) {
            if (path.startsWith("http://") || path.startsWith("https://")) {
                sortBatch();
                items << path;
                batchStart = items.size();
                continue;
            }
            QFileInfo fi(path);
            if (fi.isDir()) {
                QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
                while (it.hasNext()) {
                    it.next();
                    appendFile(it.fileInfo());
                }
            } else if (QStringList{"m3u", "m3u8", "pls"}.contains(fi.suffix().toLower())) {
                QFile f(path);
                if (!f.open(QFile::ReadOnly))
                    continue;
                sortBatch();
                while (!f.atEnd()) {
                    QString line = QString::fromUtf8(f.readLine()).trimmed();
                    if (fi.suffix().toLower() == "pls") {
                        if (!line.startsWith("File", Qt::CaseInsensitive))
                            continue;
                        line = line.section('=', 1);
                    }
                    if (divider(line)) {
                        items << line;
                        continue;
                    }
                    if (line.isEmpty() || line.startsWith('#'))
                        continue;
                    if (line.startsWith("http://") || line.startsWith("https://"))
                        items << line;
                    else if (line.startsWith("file:", Qt::CaseInsensitive))
                        appendFile(QFileInfo(QUrl(line).toLocalFile()));
                    else
                        appendFile(QFileInfo(fi.dir(), line));
                }
                batchStart = items.size();
            } else
                appendFile(fi);
        }
        sortBatch();
        if (items.isEmpty())
            return;
        if (replace) {
            stop();
            queue.clear();
        }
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
        select(index);
        if (start)
            play();
    }
    QStringList pickPaths(const QString &caption, const QStringList &filters = {}) {
#ifdef Q_OS_MACOS
        Q_UNUSED(filters);
        QString viewedDirectory;
        const auto paths =
            MacWindow::openFilesAndFolders(this, caption, directory, &viewedDirectory);
        if (!paths.isEmpty()) {
            const QFileInfo first(paths.first());
            directory = first.isDir() ? first.absoluteFilePath() : first.absolutePath();
        } else if (!viewedDirectory.isEmpty() && QFileInfo(viewedDirectory).isDir()) {
            directory = QDir(viewedDirectory).absolutePath();
        }
#else
        HippoOpenDialog dialog(this, caption, directory);
        if (!filters.isEmpty())
            dialog.setNameFilters(filters);
        const bool accepted = dialog.exec() == QDialog::Accepted;
        const auto paths = accepted ? dialog.paths() : QStringList{};
        if (!paths.isEmpty()) {
            const QFileInfo first(paths.first());
            directory = first.isDir() ? first.absoluteFilePath() : first.absolutePath();
        } else {
            // Remember where the dialog was left even when it was cancelled.
            const QDir viewed(dialog.directory());
            if (viewed.exists() && QFileInfo(viewed.absolutePath()).isDir())
                directory = viewed.absolutePath();
        }
#endif
        settings.setValue("directory", directory);
        settings.sync();
        return paths;
    }
    void choose(bool replace = false) {
        const auto paths = pickPaths(replace ? "New list" : "Add music");
        if (!paths.isEmpty())
            add(paths, replace, replace);
    }
    void program(bool save) {
        if (!save) {
            const auto paths = pickPaths("Load program",
                                         {"Playlists (*.m3u *.m3u8 *.pls)", "All files (*)"});
            if (!paths.isEmpty())
                add(paths, true);
            return;
        }
        auto path = QFileDialog::getSaveFileName(this, "Save program", directory + "/Hippo.m3u8",
                                                 "M3U (*.m3u8 *.m3u)");
        if (path.isEmpty())
            return;
        QSaveFile f(path);
        auto bytes = ("#EXTM3U\n" + list().join('\n') + "\n").toUtf8();
        if (!f.open(QFile::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit())
            QMessageBox::warning(this, "Save failed", f.errorString());
    }
    void stop() {
        download.cancel();
        audio.stop();
        advance = false;
        playing.clear();
        current = -1;
        markedRows.clear();
    }
    void startTrack(int index) {
        auto &tracks = items(source);
        while (index < tracks.size() && divider(tracks[index]))
            ++index;
        if (index >= tracks.size())
            return;
        if (view == source)
            select(index);
        stop();
        current = index;
        infoTop = 0;
        playing = items(source).value(index);
        audio.displayName = nameOf(playing);
        int sub = source == 1 ? favouriteSongs.value(playing).toInt() : 0;
        if (playing.startsWith(Modland::base))
            download.fetch(playing, [this, sub](QString path) { audio.play(path, sub); });
        else
            audio.play(playing, sub);
    }
    void play() {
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
        if (path.isEmpty() || divider(path) || QFileInfo(path).isDir())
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
            if (right)
                add(pickPaths("Insert music"), false, false, true);
            else if (view == 2 && !list().isEmpty()) {
                const auto path = list().at(selected);
                const QFileInfo info(path);
                const auto parent = QDir(directory).absoluteFilePath("..");
                if (info.isDir()) {
                    // Never recursively import the "[..]" parent entry. Real
                    // folders are scanned off the GUI thread so large trees
                    // cannot freeze the window while Add is pressed.
                    if (info.absoluteFilePath() != QFileInfo(parent).absoluteFilePath())
                        addFolderAsync(path);
                } else {
                    add({path});
                }
            } else if (view && !list().isEmpty()) {
                QStringList paths;
                for (int i : actionRows())
                    if (!divider(list().at(i)))
                        paths << list().at(i);
                add(paths);
            } else if (QApplication::keyboardModifiers() & Qt::ShiftModifier) {
                auto dir = QFileDialog::getExistingDirectory(this, "Add directory", directory);
                if (!dir.isEmpty()) {
                    directory = QDir(dir).absolutePath();
                    settings.setValue("directory", directory);
                    settings.sync();
                    add({dir});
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
                bool ok = false;
                auto label = QInputDialog::getText(this, "Add divider", "Section name:",
                                                   QLineEdit::Normal, {}, &ok);
                if (ok) {
                    queue.insert(selected + 1, dividerPrefix + label);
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
        constexpr int transportY = titleHeight + 25;
        constexpr int toolsY = transportY + 14;
        constexpr int seekY = toolsY + 15;
        bevel(p, {7, titleHeight + 1, w - 14, 22}, true);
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
        if (view == 3)
            second = catalogue.status;
        if (!download.status.isEmpty())
            second = download.status;
        if (!scanStatus.isEmpty())
            second = scanStatus;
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
                               "Load program",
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
            sliderFrame(p, r);
            p.setPen(black);
            for (int y = r.top() + 2; y < r.bottom() - 1; ++y)
                for (int x = r.left() + 2 + (y & 1); x < r.right() - 1; x += 2)
                    p.drawPoint(x, y);
            bevel(p, {r.x() + 2 + qRound((r.width() - 15) * value), r.y() + 2, 11, r.height() - 4},
                  idx == held);
            return idx;
        };
        volumeId = slider({7, toolsY, 58 + extra, 13}, audio.volume / 100., "Volume");
        seekId = -1;
        if (!audio.file.isEmpty()) {
            seekId = slider({7, seekY, w - 54, 11},
                            audio.duration ? qBound(0., double(audio.position) / audio.duration, 1.) : 0,
                            "Position");
            gadget(p, {w - 44, seekY, 36, 11}, modes[mode], "Play mode",
                   [this](bool r) { mode = (mode + (r ? 3 : 1)) % 4; }, false, "Previous play mode");
        }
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
        for (int i = 0; i < rows() && i + top < list().size(); i++) {
            int j = top + i, y = y0 + 2 + i * 9;
            auto &file = list()[j];
            QString label = displayLabel(file);
            if (divider(file))
                label = "-- " + file.mid(dividerPrefix.size()) + " --";
            else if (view == 2 && QFileInfo(file).isDir())
                label = (j == 0 && !QDir(directory).isRoot()) ? "[..]" : "[" + nameOf(file) + "]";
            // While dragging external files in, keep the list visually quiet so
            // the single blue insertion line is unambiguous.
            const bool rowSelected = !externalDragActive && selection.contains(j);
            if (rowSelected) {
                p.fillRect(31, y - 1, w - 40, 9, blue);
            } else if (!externalDragActive && j == selected) {
                p.fillRect(31, y - 1, w - 40, 1, blue);
                p.fillRect(31, y + 7, w - 40, 1, blue);
                p.fillRect(31, y - 1, 1, 9, blue);
                p.fillRect(w - 10, y - 1, 1, 9, blue);
            }
            const QChar marker = file == playing             ? QChar('>')
                                 : markedRows.contains(j)     ? QChar('M')
                                 : favourites.contains(file)  ? QChar('*')
                                                              : QChar(' ');
            text(p, 31, y, QString(marker) + label.left((w - 48) / 8),
                 rowSelected ? white : black);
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
        } else if (list().isEmpty()) {
            text(p, 32, y0 + 4,
                 view == 1   ? "No favourites"
                 : view == 3 ? "Ctrl+S: Search Modland"
                             : "Drop files here or use Add");
        }
    }
    void resizeAll(qreal z) {
        if (!allowResize)
            toggleListBox();
        dimensions(264, titleHeight + 126, z);
        info.dimensions(264, 100, z);
        prefs.dimensions(264, 177, z);
        for (int i = 0; i < 4; i++)
            scopes[i].dimensions(i == 2 ? 360 : 264, 96, z);
    }
    void preferences(QPainter &p, int, int) {
        const QString tabs[] = {"General", "SID", "Modland"};
        for (int i = 0; i < 3; ++i)
            prefs.gadget(p, {9 + 83 * i, titleHeight + 2, 80, 13}, tabs[i], "Preferences page",
                         [this, i](bool) { prefsTab = i; }, prefsTab == i);

        if (prefsTab == 0) {
            text(p, 9, titleHeight + 23, "Scale");
            for (int i = 0; i < int(scales.size()); ++i) {
                const auto factor = scales[i];
                prefs.gadget(
                    p, {57 + 40 * i, titleHeight + 20, 38, 13}, QString::number(factor) + "x",
                    "Pixel scale", [this, factor](bool) { resizeAll(factor); }, factor == scale);
            }
            prefs.gadget(p, {9, 52, 120, 13}, audio.amiga ? "Paula: On" : "Paula: Off",
                         "Amiga resampling", [this](bool) { audio.filter(!audio.amiga); });
            prefs.gadget(p, {132, 52, 123, 13}, restore ? "Keep list: Yes" : "Keep list: No",
                         "Restore playlist on startup", [this](bool) { restore = !restore; });
            for (int i = 0; i < 4; i++)
                prefs.gadget(
                    p, {9 + (i % 2) * 123, 68 + (i / 2) * 16, 120, 14}, scopes[i].caption,
                    "Toggle scope", [this, i](bool) { toggle(scopes[i]); }, scopes[i].isVisible());
            prefs.gadget(p, {9, 103, 120, 14}, "Open URL", "HTTP(S) radio stream",
                         [this](bool) { url(); });
            prefs.gadget(p, {132, 103, 123, 14}, "Browse", "Open directory",
                         [this](bool) { setView(2); });
            prefs.gadget(p, {9, 120, 120, 14}, "Play: " + modes[mode], "Playback mode",
                         [this](bool) { mode = (mode + 1) % 4; });
        } else if (prefsTab == 1) {
            const int rowY = titleHeight + 22;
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
        } else {
            text(p, 9, titleHeight + 23, "Format filters");
            auto formatToggle = [&](int x, int y, int w, const QString &label, int bit,
                                    const QString &hint) {
                prefs.gadget(p, {x, y, w, 14}, label, hint,
                             [this, bit](bool) {
                                 modlandFormats ^= bit;
                                 if (view == 3 && !lastModlandQuery.isEmpty())
                                     runModlandSearch(lastModlandQuery, false);
                             },
                             (modlandFormats & bit) != 0);
            };
            formatToggle(9, 52, 120, "Trackers", Modland::Trackers,
                         "Include tracker modules in Modland searches");
            formatToggle(132, 52, 123, "SID", Modland::Sid,
                         "Include SID and RealSID tunes in Modland searches");
            formatToggle(9, 68, 120, "Chiptunes", Modland::Chiptunes,
                         "Include console chiptune formats in Modland searches");
            formatToggle(132, 68, 123, "DMF/FTM/FUR", Modland::Furnace,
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
                text(p, 9, 91 + i * 9, summaryLines[i]);

            prefs.gadget(p, {9, 125, 120, 14}, "Search Modland", "Search Modland modules",
                         [this](bool) { search(); });
            prefs.gadget(p, {132, 125, 123, 14}, "Save selection",
                         "Save the selected Modland result to a file",
                         [this](bool) { saveModule(); });
        }

        prefs.gadget(p, {9, 155, 120, 14}, "Save", "Save settings", [this](bool) {
            save();
            prefs.hide();
        });
        prefs.gadget(p, {132, 155, 123, 14}, "Close", "Close preferences",
                     [this](bool) { prefs.hide(); });
    }
    void url() {
        auto address = QInputDialog::getText(this, "Open stream", "HTTP or HTTPS URL:").trimmed();
        if (address.startsWith("http://") || address.startsWith("https://"))
            add({address}, false, true);
    }
    void information(QPainter &p, int w, int h) {
        QStringList lines;
        if (audio.file.isEmpty())
            lines << "HippoPlayer" << "Amiga original: K-P Koljonen" << ""
                  << "A: Add    Space: Pause" << "F: Find   I: Info   R: Prefs"
                  << "1-4: Toggle scopes" << "Shift+M: Cycle lists" << "Ctrl+F: Favourite"
                  << "Ctrl+U: Stream" << "Ctrl+S: Modland search";
        else if (audio.streaming) {
            lines << (audio.title.isEmpty() ? QString("Live stream") : audio.title)
                  << audio.streamSubtitle << "" << audio.description.split('\n');
        } else
            lines << nameOf(playing) << audio.title
                  << QString("Subsong %1 / %2").arg(audio.song + 1).arg(audio.songs)
                  << audio.description.split('\n');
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
            for (int i = 0; i < n; i++) {
                float peak = 0;
                if (module.available)
                    peak = audio.channelPeak(i);
                else
                    for (int j = i; j < 2048; j += 2)
                        peak = std::max(peak, std::abs(audio.pcm[j] / 32768.f));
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
                int y = base - int(audio.pcm[(x * 1024 / w) * 2 + channel] * double(h) / 131072.);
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
        keys->open = [this](QString path) { add({path}, false, true); };
#endif
        audio.finished = [this] { advance = true; };
        audio.setVolume(settings.value("volume", 80).toInt());
        audio.filter(settings.value("amiga", true).toBool());
        audio.sidSettings.model = qBound(0, settings.value("sidModel", 0).toInt(), 2);
        audio.sidSettings.c64Model = qBound(0, settings.value("c64Model", 0).toInt(), 5);
        audio.sidSettings.engine = qBound(0, settings.value("sidEngine", 0).toInt(), 2);
        audio.sidSettings.digiBoost = settings.value("digiBoost", false).toBool();
        audio.sidSettings.filter = settings.value("sidFilter", true).toBool();
        modlandFormats =
            settings.value("modlandFormats", int(Modland::AllFormats)).toInt() & Modland::AllFormats;
        restore = settings.value("restore", true).toBool();
        directory = settings.value("directory", QDir::homePath()).toString();
        mode = qBound(0, settings.value("mode", 0).toInt(), 3);
        favourites = settings.value("favourites").toStringList();
        favouriteSongs = settings.value("subSongs").toMap();
        if (restore)
            queue = settings.value("queue").toStringList();
        // The old geometry included a permanently visible seek bar and oversized default.
        const auto factor = settings.value("compact/scale", 1).toDouble();
        resizeAll(std::find(scales.begin(), scales.end(), factor) != scales.end() ? factor : 1);
        resize(settings.value("compact/size", size()).toSize());
        select(settings.value("selected", 0).toInt());
        draw = [this](auto &p, int w, int h) { mainPanel(p, w, h); };
        prefs.draw = [this](auto &p, int w, int h) { preferences(p, w, h); };
        info.draw = [this](auto &p, int w, int h) { information(p, w, h); };
        for (int i = 0; i < 4; i++)
            scopes[i].draw = [this, i](auto &p, int w, int h) { scope(p, w, h, i); };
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
        connect(&timer, &QTimer::timeout, this, [this] {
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
            if (!allowResize && height() != qCeil((listY() + 3) * scale))
                setFixedHeight(qCeil((listY() + 3) * scale));
            syncAudioMetadata();
            requestVisibleMetadata();
            caption = clockText(audio.position);
            if (!audio.file.isEmpty() && !audio.streaming)
                caption += " / " +
                           (audio.duration ? clockText(audio.duration) : "--:--");
            update();
            if (info.isVisible())
                info.update();
            if (prefs.isVisible())
                prefs.update();
            for (auto &s : scopes)
                if (s.isVisible())
                    s.update();
        });
        timer.start(33);
    }
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            const auto blocked = Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier;
            if (key->key() >= Qt::Key_1 && key->key() <= Qt::Key_4 &&
                !(key->modifiers() & blocked)) {
                auto *widget = qobject_cast<QWidget *>(watched);
                if (widget) {
                    QWidget *top = widget->window();
                    bool auxiliary = top == &info || top == &prefs;
                    for (auto &scope : scopes)
                        auxiliary = auxiliary || top == &scope;
                    if (auxiliary) {
                        toggle(scopes[key->key() - Qt::Key_1]);
                        return true;
                    }
                }
            }
        }
        return Window::eventFilter(watched, event);
    }
    void save() {
        saveWindowState();
        info.saveWindowState();
        prefs.saveWindowState();
        for (auto &scope : scopes)
            scope.saveWindowState();
        settings.setValue("volume", audio.volume);
        settings.setValue("compact/scale", scale);
        settings.setValue("amiga", audio.amiga);
        settings.setValue("sidModel", audio.sidSettings.model);
        settings.setValue("c64Model", audio.sidSettings.c64Model);
        settings.setValue("sidEngine", audio.sidSettings.engine);
        settings.setValue("digiBoost", audio.sidSettings.digiBoost);
        settings.setValue("sidFilter", audio.sidSettings.filter);
        settings.setValue("modlandFormats", modlandFormats);
        settings.setValue("compact/size", allowResize ? size() : QSize(width(), expandedHeight));
        settings.setValue("mode", mode);
        settings.setValue("directory", directory);
        settings.setValue("restore", restore);
        settings.setValue("favourites", favourites);
        settings.setValue("subSongs", favouriteSongs);
        settings.setValue("queue", restore ? queue : QStringList{});
        settings.setValue("selected", view == 0 ? selected : 0);
        settings.sync();
    }
    void closeEvent(QCloseEvent *) override {
        save();
        QApplication::quit();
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
    void dragEnterEvent(QDragEnterEvent *e) override {
        if (e->mimeData()->hasUrls()) {
            externalDragActive = true;
            updateExternalDropGap(dragLocalPoint(e->position()));
            update();
            e->acceptProposedAction();
        }
    }
    void dragMoveEvent(QDragMoveEvent *e) override {
        if (e->mimeData()->hasUrls()) {
            externalDragActive = true;
            updateExternalDropGap(dragLocalPoint(e->position()));
            update();
            e->acceptProposedAction();
        }
    }
    void dragLeaveEvent(QDragLeaveEvent *e) override {
        clearExternalDrag();
        update();
        QWidget::dragLeaveEvent(e);
    }
    void dropEvent(QDropEvent *e) override {
        const QPoint pt = dragLocalPoint(e->position());
        int insertAt = -1;
        if (view == 0 && listPanePointPx(pt))
            insertAt = dropGapForPoint(pt);
        clearExternalDrag();
        QStringList paths;
        for (auto url : e->mimeData()->urls()) {
            QString path;
            if (url.isLocalFile())
                path = url.toLocalFile();
            else if (url.scheme().startsWith("http"))
                path = url.toString();
            if (!path.isEmpty() && !paths.contains(path))
                paths << path;
        }
        update();
        add(paths, false, audio.file.isEmpty(), false, insertAt);
        e->acceptProposedAction();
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
        case Qt::Key_Equal:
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
        case Qt::Key_MediaNext:
        case Qt::Key_L:
            action(6);
            break;
        case Qt::Key_MediaPrevious:
        case Qt::Key_K:
        case Qt::Key_B:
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
                search();
            else if (shift)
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
            if (ctrl)
                saveModule();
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
#ifdef Q_OS_LINUX
    preferXWaylandForWindowManagement();
#endif
    QApplication app(argc, argv);
    app.setOrganizationName("HippoPlayer");
    app.setApplicationName("HippoPlayer");
    app.setApplicationVersion(HIPPO_VERSION);
    Hippo hip;
    app.setDesktopFileName("hippoplayer");
    app.setWindowIcon(QIcon(assetPath("hippo-blue.png")));
    hip.show();
    if (argc > 1)
        hip.add(app.arguments().mid(1), false, true);
    return app.exec();
}
