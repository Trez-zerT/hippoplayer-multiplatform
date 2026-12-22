// Compiled into manual CI builds only. Run before single-instance handling,
// settings or audio initialization, with the same renderer as the packaged app.
#include <QThread>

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

    VisualizerSettings settings;
    settings.overlay = 2;
    settings.interval = 300;
    for (const QString &dir : projectMPresetCandidates()) {
        const auto path = dir + "/presets/projectM/Aderrasi - Agitator.milk";
        if (QFileInfo::exists(path)) {
            settings.preset = path;
            break;
        }
    }
    if (settings.preset.isEmpty())
        return result(1, "FAIL: bundled test preset missing");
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
        captured = clock.elapsed();
        auto image = window.grabFrame().scaled(320, 180).convertToFormat(QImage::Format_RGB32);
        if (image.isNull())
            continue;
        if (first.isNull()) {
            first = image;
            first.save("first.png");
            continue;
        }
        int low = 255, high = 0, changed = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const int brightness = qGray(image.pixel(x, y));
                low = qMin(low, brightness);
                high = qMax(high, brightness);
                changed += std::abs(brightness - qGray(first.pixel(x, y))) > 2;
            }
        image.save("last.png");
        if (high - low > 8 && changed > 576) {
            window.close();
            return result(0, QString("PASS: luma %1..%2, %3/57600 pixels changed")
                             .arg(low).arg(high).arg(changed));
        }
    }
    return result(1, failed ? "FAIL: projectM initialization/rendering" : "FAIL: no changing image");
}
