// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifdef WXQT_MAPLIBRE   // (the whole file: without MapLibre there is no such layer)

#include "mapkit/OfflineMapLayer.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <QFileInfo>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QMapLibre/Map>
#include <QMapLibre/Settings>
#include "radar/MapView.h"
#include "util/Utility.h"

namespace {
    const char * const lightStyle =
#include "mapkit/OfflineMapStyle.inc"
    ;

    QString folder() {
        const auto chosen = QString::fromStdString(Utility::readPref("MM_OFFLINE_MAP_DIR", ""));
        return chosen.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/basemap" : chosen;
    }

    double latOfMercator(double y) {   // MapView::mercator() the other way
        return (std::atan(std::exp(y * std::numbers::pi / 180.0)) - std::numbers::pi / 4.0) * 360.0 / std::numbers::pi;
    }
}

// OpenGL and MapLibre: made at the first drawing. The map is declared after the context, so that it goes first.
struct OfflineMapLayer::Engine {
    QOffscreenSurface surface;
    QOpenGLContext context;
    std::unique_ptr<QOpenGLFramebufferObject> frame;
    std::unique_ptr<QMapLibre::Map> map;
    double ratio{1.0};
    ~Engine() {
        if (context.isValid()) {
            context.makeCurrent(&surface);
            map.reset();
            frame.reset();
            context.doneCurrent();
        }
    }
};

OfflineMapLayer::OfflineMapLayer() = default;

OfflineMapLayer::~OfflineMapLayer() {
    *alive = false;
}

bool OfflineMapLayer::View::near(const View& o) const {
    const double fine = std::abs(east - west) / std::max(1, width) / 2.0;   // half a pixel
    return width == o.width && height == o.height && ratio == o.ratio && std::abs(west - o.west) < fine && std::abs(east - o.east) < fine &&
           std::abs(north - o.north) < fine && std::abs(south - o.south) < fine;
}

void OfflineMapLayer::paint(QPainter& painter, MapHost& host) {
    if (!host.viewIsShown() || !problem.empty()) {
        return;
    }
    auto& view = host.view();
    View now;
    now.width = view.pixelWidth();
    now.height = view.pixelHeight();
    now.ratio = host.hostWindow()->devicePixelRatioF();
    const auto topLeft = view.toLatLonRaw(QPointF{0.0, 0.0});
    const auto bottomRight = view.toLatLonRaw(QPointF{static_cast<double>(now.width), static_cast<double>(now.height)});
    now.north = std::min(topLeft.first, 85.0);
    now.west = topLeft.second;
    now.south = std::max(bottomRight.first, -85.0);
    now.east = bottomRight.second;
    if (!picture.isNull()) {   // (while the view moves, the last picture where its ground now is)
        const auto t = view.transform();
        painter.save();
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(QRectF{t(drawn.north, drawn.west), t(drawn.south, drawn.east)}.normalized(), picture);
        painter.restore();
    }
    wanted = now;
    if (!busy && !queued && (picture.isNull() || !wanted.near(drawn))) {   // OpenGL work is kept out of the paint event
        queued = true;
        QTimer::singleShot(0, [this, &host, alive = alive] {
            if (*alive) {
                queued = false;
                draw(host);
            }
        });
    }
}

void OfflineMapLayer::draw(MapHost& host) {
    const View v = wanted;
    if (busy || v.width < 2 || v.height < 2 || v.east <= v.west || v.north <= v.south) {
        return;
    }
    const auto dir = folder();
    const auto file = dir + "/basemap.pmtiles";
    if (!QFileInfo::exists(file)) {
        problem = "no map file at " + file.toStdString();
        host.redraw();
        return;
    }
    if (!engine) {
        auto made = std::make_unique<Engine>();
        made->surface.create();
        if (!made->context.create() || !made->context.makeCurrent(&made->surface)) {
            problem = "this computer gives no OpenGL, which the offline map needs";
            host.redraw();
            return;
        }
        engine = std::move(made);
    }
    if (!engine->context.makeCurrent(&engine->surface)) {
        problem = "OpenGL was lost";
        return;
    }
    // MapLibre counts the world as 512 * 2^zoom pixels across. The picture is asked for with its scale (the same both ways) taken from the longitudes, and as
    // tall as the latitudes of the view need at that scale: put back on the view by its corners, it lines up whatever the map's own two scales are
    const double perDegree = v.width / (v.east - v.west);
    const double top = MapView::mercator(v.north), bottom = MapView::mercator(v.south);
    const QSize size{v.width, std::clamp(static_cast<int>(std::lround((top - bottom) * perDegree)), 2, 8192)};
    const QSize device = size * v.ratio;
    const bool fresh = !engine->map || engine->ratio != v.ratio;
    if (fresh) {
        engine->map.reset();
        engine->frame.reset();
    }
    if (!engine->frame || engine->frame->size() != device) {
        engine->frame = std::make_unique<QOpenGLFramebufferObject>(device, QOpenGLFramebufferObject::CombinedDepthStencil);
    }
    if (fresh) {
        QMapLibre::Settings settings;
        settings.setMapMode(QMapLibre::Settings::Static);
        settings.setCacheDatabasePath(":memory:");
        engine->ratio = v.ratio;
        engine->map = std::make_unique<QMapLibre::Map>(nullptr, settings, size, v.ratio);
        auto * map = engine->map.get();
        auto * e = engine.get();
        QObject::connect(map, &QMapLibre::Map::needsRendering, map, [e] {
            e->context.makeCurrent(&e->surface);
            e->map->render();
        });
        QObject::connect(map, &QMapLibre::Map::staticRenderFinished, map, [this, e, &host, alive = alive] (const QString& error) {
            if (!*alive) {
                return;
            }
            busy = false;
            if (!error.isEmpty()) {
                problem = "the offline map could not be drawn: " + error.toStdString();
            } else {
                e->context.makeCurrent(&e->surface);
                picture = e->frame->toImage();
                drawn = asked;
            }
            host.redraw();   // (a view that has moved on meanwhile is asked for by the painting)
        });
        QObject::connect(map, &QMapLibre::Map::mapLoadingFailed, map, [this, &host, alive = alive] (QMapLibre::Map::MapLoadingFailure, const QString& why) {
            if (*alive) {
                busy = false;
                problem = "the offline map could not be read: " + why.toStdString();
                host.redraw();
            }
        });
        map->createRenderer(nullptr);
        map->updateRenderer(size, v.ratio, engine->frame->handle());
        auto style = QString::fromUtf8(lightStyle);
        style.replace("{{FONTS}}", QUrl::fromLocalFile(dir + "/fonts").toString());
        style.replace("{{AREA}}", QUrl::fromLocalFile(file).toString());
        map->setStyleJson(style);
    } else {
        engine->map->resize(size, v.ratio);
        engine->map->updateRenderer(size, v.ratio, engine->frame->handle());
    }
    asked = v;
    busy = true;
    engine->map->setCoordinateZoom({latOfMercator((top + bottom) / 2.0), (v.west + v.east) / 2.0}, std::log2(perDegree * 360.0 / 512.0));
    engine->map->startStaticRender();
}

bool OfflineMapLayer::working() const {
    return enabled() && problem.empty() && (busy || queued);
}

string OfflineMapLayer::summary() const {
    return !problem.empty() ? problem : "drawn from " + (folder() + "/basemap.pmtiles").toStdString();
}

#endif  // WXQT_MAPLIBRE
