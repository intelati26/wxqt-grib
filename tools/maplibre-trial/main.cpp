#include <QGuiApplication>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QTimer>
#include <QEventLoop>
#include <cstdio>
#include <QMapLibre/Map>
#include <QMapLibre/Settings>

int main(int argc, char ** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    QGuiApplication app{argc, argv};
    QOffscreenSurface surface;
    surface.create();
    QOpenGLContext context;
    if (!context.create() || !context.makeCurrent(&surface)) { std::puts("no OpenGL context"); return 1; }
    std::printf("GL %s: %s\n", reinterpret_cast<const char *>(context.functions()->glGetString(GL_VERSION)), reinterpret_cast<const char *>(context.functions()->glGetString(GL_RENDERER)));
    const QSize size{1400, 900};
    QOpenGLFramebufferObject fbo{size, QOpenGLFramebufferObject::CombinedDepthStencil};
    QMapLibre::Settings settings;
    settings.setMapMode(QMapLibre::Settings::Static);
    settings.setCacheDatabasePath(":memory:");
    QMapLibre::Map map{nullptr, settings, size, 1.0};
    QObject::connect(&map, &QMapLibre::Map::needsRendering, &map, [&] { context.makeCurrent(&surface); map.render(); });
    QObject::connect(&map, &QMapLibre::Map::mapLoadingFailed, [] (auto, const QString& why) { std::printf("load failed: %s\n", qPrintable(why)); });
    map.createRenderer(nullptr);
    map.updateRenderer(size, 1.0, fbo.handle());
    struct View { const char * style; const char * out; double lat, lon, zoom; };
    const View views[] = {{"light", "light-region", 39.80, -104.95, 8.0}, {"light", "light-county", 39.74, -104.99, 10.5}, {"light", "light-close", 39.74, -104.99, 12.5},
                          {"dark", "dark-region", 39.80, -104.95, 8.0}, {"dark", "dark-county", 39.74, -104.99, 10.5}};
    QString loaded;
    int failed = 0;
    for (const auto& v : views) {
        QElapsedTimer clock;
        clock.start();
        if (loaded != v.style) {
            QFile file{QString{v.style} + ".json"};
            if (!file.open(QIODevice::ReadOnly)) { return 1; }
            // (@HERE@ in the style is the folder the test runs in, so the folder can be moved to another computer; "file://C:/dir" and not file:///C:/dir: this MapLibre's file reader leaves the slash before the drive letter and Windows rejects it)
            map.setStyleJson(QString::fromUtf8(file.readAll()).replace("@HERE@", "file://" + QDir::currentPath()));
            loaded = v.style;
        }
        map.setCoordinateZoom({v.lat, v.lon}, v.zoom);
        QEventLoop loop;
        QString error = "timed out";
        const auto done = QObject::connect(&map, &QMapLibre::Map::staticRenderFinished, &loop, [&] (const QString& e) { error = e; loop.quit(); });
        QTimer::singleShot(20000, &loop, &QEventLoop::quit);
        context.makeCurrent(&surface);
        map.startStaticRender();
        loop.exec();
        QObject::disconnect(done);
        const auto ms = clock.elapsed();
        context.makeCurrent(&surface);
        const auto image = fbo.toImage();
        const auto total = clock.elapsed();
        failed += error.isEmpty() ? 0 : 1;
        image.save(QString{v.out} + ".png");
        std::printf("%s: render %lld ms, with read-back %lld ms %s\n", v.out, static_cast<long long>(ms), static_cast<long long>(total), qPrintable(error));
    }
    return failed == 0 ? 0 : 1;
}
