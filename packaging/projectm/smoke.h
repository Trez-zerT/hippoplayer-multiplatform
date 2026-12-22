// Compiled into manual CI builds only. Run before single-instance handling,
// settings or audio initialization, with the same renderer as the packaged app.
#include <QThread>
#include <cstdlib>

static QString projectMSmokeCase(QApplication &app, const QString &preset, const QString &prefix);

static int projectMSmoke(QApplication &app) {
    qputenv("HIPPO_PROJECTM_DEBUG", "1");
    app.setQuitOnLastWindowClosed(false);
    auto result = [](int status, const QString &message) {
        projectMLog(message);
        QFile file("result.txt");
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return 1;
        file.write(message.toUtf8() + "\n");
        return status;
    };
    {
        QOpenGLContext context;
        QSurfaceFormat fmt;
        fmt.setRenderableType(QSurfaceFormat::OpenGL);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
#ifdef Q_OS_MACOS
        fmt.setVersion(4, 1);
#else
        fmt.setVersion(3, 3);
#endif
        context.setFormat(fmt);
        if (!context.create() || context.isOpenGLES() || context.format().version() < fmt.version())
            return result(77, "UNTESTED: requested desktop OpenGL version unavailable");
        QOffscreenSurface surface;
        surface.setFormat(context.format());
        surface.create();
        if (!surface.isValid() || !context.makeCurrent(&surface))
            return result(77, "UNTESTED: no current offscreen context");
        QOpenGLFramebufferObject red(64, 64), green(64, 64);
        if (!red.bind())
            return result(1, "FAIL: first framebuffer");
        glClearColor(1, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        if (!green.bind())
            return result(1, "FAIL: second framebuffer");
        glClearColor(0, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        context.extraFunctions()->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, red.handle());
        QImage image(64, 64, QImage::Format_RGBA8888);
        if (!ProjectMRenderer::readTarget(red.handle(), image) || image.pixel(0, 0) != qRgb(255, 0, 0))
            return result(1, "FAIL: split read/draw framebuffer check");
        projectMLog("Split framebuffer readback passed");
    }

    const QString agitator = "projectM/Aderrasi - Agitator.milk";
    if (!app.arguments().contains("--matrix")) {
        const auto message = projectMSmokeCase(app, agitator, {});
        return result(message.startsWith("PASS:") ? 0 : 1, message);
    }

    // Exercise the runtime's actual decimal separator, not just Qt's QLocale.
    const QStringList presets{agitator, "eyetune/Geiss - Mega Swirl 3.milk",
                              "eyetune/Goody - Vertigo.milk"};
    for (bool danish : {false, true}) {
#ifdef Q_OS_WIN
        const char *name = danish ? "da-DK" : "en-US";
#else
        const char *name = danish ? "da_DK.UTF-8" : "en_US.UTF-8";
#endif
        const ProjectMNumericLocale locale(name);
        const auto expected = danish ? 0.0 : 0.5;
        if (!locale || std::strtod("0.5", nullptr) != expected)
            return result(1, QString("FAIL: numeric locale unavailable: %1").arg(name));
        for (const auto &preset : presets) {
            const auto prefix = QString("%1-%2-").arg(name, QFileInfo(preset).completeBaseName());
            const auto message = projectMSmokeCase(app, preset, prefix);
            projectMLog(prefix + message);
            if (!message.startsWith("PASS:"))
                return result(1, message + " " + prefix);
            if (std::strtod("0.5", nullptr) != expected)
                return result(1, "FAIL: numeric locale leaked after " + prefix);
        }
    }
    return result(0, "PASS: three presets in English and Danish numeric locales");
}

static QString projectMSmokeCase(QApplication &app, const QString &preset, const QString &prefix) {
    VisualizerSettings settings;
    settings.overlay = 2;
    settings.interval = 300;
    for (const QString &dir : projectMPresetCandidates()) {
        const auto path = dir + "/presets/" + preset;
        if (QFileInfo::exists(path)) {
            settings.preset = path;
            break;
        }
    }
    if (settings.preset.isEmpty())
        return "FAIL: bundled test preset missing: " + preset;
    auto pcm = [phase = 0]() mutable {
        int16_t samples[1024];
        for (int i = 0; i < 1024; i += 2) {
            samples[i] = samples[i + 1] = int16_t(24000 * std::sin(6.283185307 * phase * 110 / 48000));
            phase = (phase + 1) % 48000;
        }
        return QByteArray(reinterpret_cast<const char *>(samples), sizeof(samples));
    };
    bool failed = false;
    ProjectMVisualizerWindow window(settings, app.primaryScreen(), pcm, [] { return QString(); },
                                    [] {}, {}, [&] { failed = true; });
    window.setAttribute(Qt::WA_DeleteOnClose, false);
    window.showFullScreen();
    QElapsedTimer clock;
    clock.start();
    QImage first;
    qint64 captured = 0;
    while (!failed && clock.elapsed() < 20000) {
        app.processEvents(QEventLoop::AllEvents, 25);
        QThread::msleep(10);
        if (!window.projectMReady() || clock.elapsed() - captured < 500)
            continue;
        if (window.presetName() != QFileInfo(preset).completeBaseName())
            return "FAIL: unexpected fallback to " + window.presetName();
        captured = clock.elapsed();
        auto image = window.grabFrame().scaled(320, 180).convertToFormat(QImage::Format_RGB32);
        if (image.isNull())
            continue;
        if (first.isNull()) {
            first = image;
            first.save(prefix + "first.png");
            continue;
        }
        int low = 255, high = 0, changed = 0;
        int bands[3] = {};
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const int brightness = qGray(image.pixel(x, y));
                low = qMin(low, brightness);
                high = qMax(high, brightness);
                if (std::abs(brightness - qGray(first.pixel(x, y))) > 2) {
                    ++changed;
                    ++bands[y / 60];
                }
            }
        image.save(prefix + "last.png");
        // A moving strip at the bottom used to pass the whole-image check.
        if (high - low > 8 && bands[0] > 192 && bands[1] > 192 && bands[2] > 192 &&
            (prefix.isEmpty() || captured >= 3000)) {
            window.close();
            return QString("PASS: luma %1..%2, %3/57600 changed, bands %4/%5/%6")
                .arg(low).arg(high).arg(changed).arg(bands[0]).arg(bands[1]).arg(bands[2]);
        }
    }
    return failed ? "FAIL: projectM initialization/rendering" : "FAIL: insufficient full-frame motion";
}
