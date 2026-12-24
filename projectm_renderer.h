#pragma once

#include "projectm_debug.h"
#include "projectm_locale.h"
#include <QDirIterator>
#include <QElapsedTimer>
#include <QOpenGLExtraFunctions>
#include <QRandomGenerator>
#include <QPointer>
#include <QImage>
#include <cmath>
#include <cstring>
#include <functional>
#include <utility>
#include <vector>
#include <projectM-4/audio.h>
#include <projectM-4/core.h>
#include <projectM-4/callbacks.h>
#include <projectM-4/parameters.h>
#include <projectM-4/render_opengl.h>
#ifdef Q_OS_WIN
#include <windows.h>
QString initializeProjectMGlew();
#else
#include <dlfcn.h>
#endif

class ProjectMRenderer {
    projectm_handle pm = nullptr;
    QPointer<QOpenGLContext> owner;
    QStringList files;
    int current = -1, pending = -1;
    bool rememberPending = false, loadFailed = false;
    QElapsedTimer presetClock, statsClock;
    QSize pixels;
    QByteArray remainder;
    std::vector<int16_t> samples;
    int frames = 0, pcmPeak = 0;
    qint64 pcmFrames = 0;
    double pcmPower = 0;
    QImage previousSample;

    void loadPreset(const QString &path) {
        const ProjectMNumericLocale locale;
        if (!locale) {
            projectMLog("Cannot select C numeric locale for preset loading");
            loadFailed = true;
            return;
        }
        projectm_load_preset_file(pm, path.toUtf8().constData(), false);
    }

    bool loadPending(const std::function<void(QString)> &remember) {
        if (pending < 0)
            return current >= 0;
        const int requested = std::exchange(pending, -1) % files.size();
        const bool save = std::exchange(rememberPending, false);
        presetClock.restart();
        // 4.1.8 reports load errors synchronously, via the callback rather
        // than a return value. Never persist an unsuccessful selection.
        for (int attempt = 0; attempt < qMin(3, int(files.size())); ++attempt) {
            const int index = (requested + attempt) % files.size();
            loadFailed = false;
            projectMLog("loading " + files.at(index));
            loadPreset(files.at(index));
            if (!loadFailed) {
                current = index;
                if (save && remember)
                    remember(files.at(index));
                return true;
            }
        }
        return current >= 0;
    }

    void feed(QByteArray chunk, bool report) {
        if (!remainder.isEmpty())
            chunk.prepend(remainder);
        const qsizetype end = chunk.size() / 4 * 4;
        remainder = chunk.mid(end);
        const auto count = qMin<qsizetype>(end / 4, projectm_pcm_get_max_samples());
        if (count) {
            if (samples.size() < size_t(count * 2))
                samples.resize(count * 2);
            std::memcpy(samples.data(), chunk.constData() + end - count * 4, count * 4);
            projectm_pcm_add_int16(pm, samples.data(), count, PROJECTM_STEREO);
        }
        if (projectMDebug()) {
            pcmFrames += count;
            for (qsizetype i = 0; i < count * 2; ++i) {
                const int s = samples[i];
                pcmPower += double(s) * s;
                pcmPeak = qMax(pcmPeak, std::abs(s));
            }
            if (report) {
                projectMLog(QString("PCM frames=%1 peak=%2 rms=%3").arg(pcmFrames).arg(pcmPeak)
                            .arg(pcmFrames ? std::sqrt(pcmPower / (2 * pcmFrames)) : 0));
                pcmPeak = 0;
                pcmPower = 0;
                pcmFrames = 0;
            }
        }
    }

    static void bindings(const QString &stage) {
        auto *f = QOpenGLContext::currentContext()->extraFunctions();
        GLint read = 0, draw = 0;
        f->glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        f->glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        projectMLog(QString("%1 read=%2 status=%3 draw=%4 status=%5").arg(stage)
                    .arg(read).arg(f->glCheckFramebufferStatus(GL_READ_FRAMEBUFFER), 0, 16)
                    .arg(draw).arg(f->glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER), 0, 16));
    }

    static bool checkErrors(const char *stage) {
        bool ok = true;
        for (int i = 0; i < 16; ++i) {
            const GLenum error = glGetError();
            if (!error)
                break;
            projectMLog(QString("%1 GL error=0x%2").arg(stage).arg(error, 0, 16));
            ok = false;
        }
        return ok;
    }

    void logImage(const QImage &image) {
        const auto sample = image.scaled(64, 36, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        double sum = 0, squares = 0, delta = 0;
        for (int y = 0; y < sample.height(); ++y) {
            for (int x = 0; x < sample.width(); ++x) {
                const int luma = qGray(sample.pixel(x, y));
                sum += luma;
                squares += luma * luma;
                if (!previousSample.isNull())
                    delta += std::abs(luma - qGray(previousSample.pixel(x, y)));
            }
        }
        const double n = sample.width() * sample.height();
        const double mean = sum / n;
        projectMLog(QString("luma=%1 variance=%2 delta=%3").arg(mean)
                    .arg(squares / n - mean * mean).arg(delta / n));
        previousSample = sample;
    }

  public:
    bool locked = false;
    bool ready = false;

    QString name() const {
        return current < 0 ? QString() : QFileInfo(files.at(current)).completeBaseName();
    }
    void toggleLock(const std::function<void(QString)> &remember) {
        locked = !locked;
        if (!locked) {
            presetClock.start();
        } else if (pending >= 0) {
            rememberPending = true;
        } else if (current >= 0 && remember) {
            remember(files.at(current));
        }
    }
    void select(int index, bool save = false) {
        pending = qMax(0, index);
        rememberPending = save;
    }
    void next(int delta, bool save = true) {
        if (files.isEmpty())
            return;
        const int base = pending >= 0 ? pending : current;
        select(delta ? (base + delta + files.size()) % files.size()
                     : QRandomGenerator::global()->bounded(int(files.size())), save);
    }
    bool active() const { return pm != nullptr; }
    void release() {
        if (pm && owner && owner->isValid() && owner == QOpenGLContext::currentContext())
            projectm_destroy(pm);
        else if (pm)
            projectMLog("Context lost; skipping unsafe GL destruction");
        pm = nullptr;
        owner.clear();
        current = pending = -1;
        rememberPending = ready = false;
        files.clear();
        remainder.clear();
    }

    bool initialize(QOpenGLContext *ctx, const QSurfaceFormat &requested, QSize size,
                    const QStringList &candidates, const QString &preferred, int fps) {
        if (!ctx || !ctx->isValid() || ctx != QOpenGLContext::currentContext()) {
            projectMLog("Missing, invalid or non-current OpenGL context");
            return false;
        }
        owner = ctx;
        const auto fmt = ctx->format();
        if (projectMDebug()) {
            int major, minor, patch;
            projectm_get_version_components(&major, &minor, &patch);
            QString lib;
#ifdef Q_OS_WIN
            wchar_t path[MAX_PATH] = {};
            if (auto module = GetModuleHandleW(L"libprojectM-4-4.dll")) {
                const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
                lib = QString::fromWCharArray(path, length);
            }
#else
            Dl_info info{};
            if (dladdr(reinterpret_cast<void *>(&projectm_create), &info))
                lib = QString::fromLocal8Bit(info.dli_fname);
#endif
            projectMLog(QString("Qt %1 projectM %2.%3.%4 %5").arg(qVersion()).arg(major).arg(minor).arg(patch).arg(lib));
            projectMLog(QString("GL requested=%1.%2 profile=%3 current=%4.%5 profile=%6 GLES=%7")
                        .arg(requested.majorVersion()).arg(requested.minorVersion()).arg(int(requested.profile()))
                        .arg(fmt.majorVersion()).arg(fmt.minorVersion()).arg(int(fmt.profile())).arg(ctx->isOpenGLES()));
            for (GLenum key : {GL_VENDOR, GL_RENDERER, GL_VERSION, GL_SHADING_LANGUAGE_VERSION})
                projectMLog(QString::fromLatin1(reinterpret_cast<const char *>(glGetString(key))));
        }
        if (ctx->isOpenGLES() || fmt.version() < qMakePair(3, 3)) {
            projectMLog("Desktop OpenGL 3.3 or later required");
            return false;
        }
#ifdef Q_OS_WIN
        if (fmt.profile() != QSurfaceFormat::CoreProfile) {
            projectMLog("Expected a Windows OpenGL core profile");
            return false;
        }
        projectMLog("glewInit");
        const QString error = initializeProjectMGlew();
        if (!error.isEmpty()) {
            projectMLog(error);
            return false;
        }
#endif
        QString dir;
        for (const auto &candidate : candidates) {
            if (QDir(candidate + "/presets").exists()) {
                dir = candidate + "/presets";
                break;
            }
        }
        if (dir.isEmpty()) {
            projectMLog("Missing projectM preset directory");
            return false;
        }
        QDirIterator it(dir, {"*.milk", "*.prjm"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
            files << it.next();
        files.sort(Qt::CaseInsensitive);
        projectMLog(QString("presets=%1 count=%2").arg(dir).arg(files.size()));
        if (files.isEmpty())
            return false;
        QList<QByteArray> paths{dir.toUtf8()};
        QDirIterator dirs(dir, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (dirs.hasNext())
            paths << dirs.next().toUtf8();
        std::vector<const char *> textures;
        for (const auto &path : std::as_const(paths))
            textures.push_back(path.constData());
        projectMLog("projectm_create");
        pm = projectm_create();
        if (!pm)
            return false;
        pixels = size;
        projectm_set_window_size(pm, pixels.width(), pixels.height());
        projectm_set_mesh_size(pm, 48, 36);
        projectm_set_fps(pm, fps);
        projectm_set_preset_duration(pm, 18.0);
        projectm_set_aspect_correction(pm, true);
        projectm_set_beat_sensitivity(pm, 1.2f);
        projectm_set_texture_search_paths(pm, textures.data(), textures.size());
        projectm_set_preset_switch_failed_event_callback(pm, [](const char *file, const char *why, void *data) {
            static_cast<ProjectMRenderer *>(data)->loadFailed = true;
            projectMLog(QString("preset failed: %1: %2").arg(QString::fromUtf8(file), QString::fromUtf8(why)));
        }, this);
        int start = files.indexOf(preferred);
        if (start < 0 && !preferred.isEmpty()) {
            const QString wanted = QFileInfo(preferred).fileName();
            for (int i = 0; i < files.size(); ++i)
                if (QFileInfo(files.at(i)).fileName() == wanted) {
                    start = i;
                    break;
                }
        }
        if (pending < 0)
            select(start < 0 ? QRandomGenerator::global()->bounded(int(files.size())) : start);
        checkErrors("initialize");
        statsClock.start();
        return true;
    }

    static bool readTarget(GLuint target, QImage &image) {
        auto *f = QOpenGLContext::currentContext()->extraFunctions();
        f->glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
        if (target)
            f->glReadBuffer(GL_COLOR_ATTACHMENT0);
        if (image.isNull() || f->glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return false;
        f->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glReadPixels(0, 0, image.width(), image.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
        return checkErrors("readback");
    }

    bool render(GLuint target, QSize logical, QSize size, int interval,
                const std::function<void(QString)> &remember, QByteArray pcm, QImage *output = nullptr) {
        if (!pm || !owner || owner != QOpenGLContext::currentContext())
            return false;
        const bool report = projectMDebug() && (!ready || statsClock.elapsed() >= 2000);
        if (pixels != size) {
            pixels = size;
            projectm_set_window_size(pm, size.width(), size.height());
        }
        if (pending < 0 && !locked && presetClock.isValid() && presetClock.elapsed() > qint64(interval) * 1000)
            next(1, false);
        if (!loadPending(remember))
            return false;
        feed(std::move(pcm), report);
        auto *f = owner->extraFunctions();
        checkErrors("preset");
        f->glBindFramebuffer(GL_FRAMEBUFFER, target);
        if (f->glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            return false;
        glViewport(0, 0, size.width(), size.height());
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_BLEND);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        QElapsedTimer timer;
        if (report) {
            bindings("before");
            timer.start();
        }
        projectm_opengl_render_frame(pm);
        const auto renderMs = report ? timer.elapsed() : 0;
        if (report)
            bindings("after");
        if (!checkErrors("render"))
            return false;
        QImage diagnosticFrame;
        if (output) {
            // The pinned patch leaves the final composite bound for drawing.
            // Stock 4.1.8 draws to zero, leaving our cleared target untouched.
            GLint draw = 0;
            f->glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
            if (GLuint(draw) != target) {
                projectMLog(QString("Wrong composite target: expected %1, got %2").arg(target).arg(draw));
                return false;
            }
            if (!readTarget(target, *output))
                return false;
        } else {
            // Restore Qt's read target as well, before overlays or screenshots.
            f->glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
            if (report) {
                diagnosticFrame = QImage(size, QImage::Format_RGBA8888);
                if (readTarget(target, diagnosticFrame))
                    output = &diagnosticFrame;
            }
        }
        if (projectMDebug())
            ++frames;
        if (report) {
            projectMLog(QString("logical=%1x%2 pixels=%3x%4 render=%5ms read=%6ms fps=%7")
                        .arg(logical.width()).arg(logical.height()).arg(size.width()).arg(size.height())
                        .arg(renderMs).arg(timer.elapsed() - renderMs)
                        .arg(frames * 1000.0 / qMax<qint64>(1, statsClock.restart())));
            frames = 0;
            if (output)
                logImage(*output);
        }
        ready = true;
        return true;
    }
};
