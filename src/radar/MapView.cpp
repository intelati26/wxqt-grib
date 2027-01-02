// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "radar/MapView.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QWheelEvent>
#include "radar/Projection.h"
#include "settings/Location.h"

MapView::MapView(Window * parent, int side) {
    widget = new MapWidget{
        parent, 0, 1, true, Location::radarSite(), side, side,
        [this] (double factor, [[maybe_unused]] int pane) { zoomBy(factor); },
        [this] (double dx, double dy, [[maybe_unused]] int pane) { panBy(dx, dy); }};
    widget->setFixedSize(side, side);
    widget->mapState.setRadar(Location::radarSite());
    widget->mapState.reset();
    widget->mapDraw.initGeom();
    widget->setMouseTracking(true);
    widget->installEventFilter(this);
    widget->pixelToLatLon = [this] (const QPointF& pixels) { return toLatLonRaw(pixels); };   // (the GPU surface's particles: where a pixel is)
    setParent(widget);
}

double MapView::mercator(double lat) {
    return 180.0 / std::numbers::pi * std::log(std::tan(std::numbers::pi / 4.0 + lat * std::numbers::pi / 360.0));
}

// the size the map is being drawn at: the widget's, or the picture's while one is drawn for something else (the globe's texture)
int MapView::pixelWidth() const {
    return renderWidth > 0 ? renderWidth : paneCount > 1 ? std::max(1, widget->width() / 2) : widget->width();
}

int MapView::pixelHeight() const {
    return renderHeight > 0 ? renderHeight : paneCount == 4 ? std::max(1, widget->height() / 2) : widget->height();
}

void MapView::setPanes(int count) {
    count = count == 2 || count == 4 ? count : 1;
    // two panels side by side are taller in units than the one map: moved by half the difference, so that the middle stays the middle
    const double high = 500.0 * widget->height() / std::max(1, widget->width());
    widget->mapState.yPos += (count == 2 ? high : 0.0) - (paneCount == 2 ? high : 0.0);
    paneCount = count;
    pointerPane = 0;
    widget->mapTextObject.add();
    widget->update();
}

int MapView::paneAt(const QPointF& at) const {
    if (paneCount == 1) {
        return 0;
    }
    return 1 + (at.x() >= widget->width() / 2 ? 1 : 0) + (paneCount == 4 && at.y() >= widget->height() / 2 ? 2 : 0);
}

QPointF MapView::paneOrigin(int pane) const {
    if (pane < 1 || pane > paneCount || paneCount == 1) {
        return {};
    }
    return {(pane - 1) % 2 * static_cast<double>(widget->width() / 2), (pane - 1) / 2 * static_cast<double>(widget->height() / 2)};
}

QPointF MapView::inPane(const QPointF& at) const {
    return at - paneOrigin(paneAt(at));
}

MapView::SavedState MapView::saveState() const {
    const auto& s = widget->mapState;
    return {s.zoom, s.xPos, s.yPos, keepRegion, regionMinLat, regionMaxLat, regionMinLon, regionMaxLon};
}

void MapView::restoreState(const SavedState& saved) {
    auto& s = widget->mapState;
    s.zoom = saved.zoom;
    s.xPos = saved.xPos;
    s.yPos = saved.yPos;
    keepRegion = saved.keepRegion;
    regionMinLat = saved.minLat;
    regionMaxLat = saved.maxLat;
    regionMinLon = saved.minLon;
    regionMaxLon = saved.maxLon;
}

MapView::Coefficients MapView::coefficients() const {
    const auto& pn = widget->mapState.getPn();
    const auto project = [&pn] (double lat, double lon) {
        return Projection::computeMercatorNumbersFromLatLon(LatLon{lat, lon}.reverseLon(), pn);
    };
    const auto a = project(30.0, -100.0);
    const auto b = project(30.0, -99.0);
    const auto c = project(40.0, -100.0);
    const double ax = b[0] - a[0];
    const double ay = (c[1] - a[1]) / (mercator(40.0) - mercator(30.0));
    return {ax, a[0] + 100.0 * ax, ay, a[1] - ay * mercator(30.0)};
}

MapView::Transform MapView::transform() const {
    const auto k = coefficients();
    const auto& state = widget->mapState;
    return {k.ax, k.bx + k.ax * 360.0 * worldCopy, k.ay, k.by, state.zoom, state.xPos, state.yPos};
}

double MapView::worldWidthUnits() const {
    const auto k = coefficients();
    return std::abs(k.ax * 360.0) * widget->mapState.zoom;
}

QPointF MapView::toUnits(double lat, double lon) const {
    return transform()(lat, lon);
}

QPointF MapView::toPixels(double lat, double lon) const {
    const auto u = toUnits(lat, lon);
    const double perUnit = std::max(1, pixelWidth()) / 1000.0;   // pixels per unit, the same down as across
    return QPointF{(u.x() + 500.0) * perUnit, (u.y() + 250.0) * perUnit};
}

std::pair<double, double> MapView::toLatLon(const QPointF& pixels) const {
    auto [lat, lon] = toLatLonRaw(pixels);
    lon = std::fmod(lon + 180.0, 360.0);
    if (lon < 0.0) {
        lon += 360.0;
    }
    return {lat, lon - 180.0};
}

std::pair<double, double> MapView::toLatLonRaw(const QPointF& pixels) const {
    const auto t = transform();
    const double u = pixels.x() * 1000.0 / std::max(1, pixelWidth()) - 500.0;
    const double v = pixels.y() * 1000.0 / std::max(1, pixelWidth()) - 250.0;
    const double lon = ((u - t.xPos) / t.zoom - t.bx) / t.ax;
    const double merc = ((v - t.yPos) / t.zoom - t.by) / t.ay;   // Mercator "degrees"
    const double lat = (2.0 * std::atan(std::exp(merc * std::numbers::pi / 180.0)) - std::numbers::pi / 2.0) * 180.0 / std::numbers::pi;
    return {lat, lon};
}

double MapView::unitsPerPixel() const {
    return 1000.0 / std::max(1, pixelWidth());
}

bool MapView::inView(const QPointF& units, double margin) const {
    return units.x() > -500.0 - margin && units.x() < 500.0 + margin && units.y() > -250.0 - margin && units.y() < -250.0 + 1000.0 * pixelHeight() / std::max(1, pixelWidth()) + margin;
}

void MapView::showRegion(double minLat, double maxLat, double minLon, double maxLon) {
    minLat = std::clamp(minLat, -85.0, 85.0);   // (Mercator has no poles: past 85 the view came out empty)
    maxLat = std::clamp(maxLat, -85.0, 85.0);
    auto& state = widget->mapState;
    const auto k = coefficients();
    const double centerLon = (minLon + maxLon) / 2.0;
    const double centerMerc = (mercator(minLat) + mercator(maxLat)) / 2.0;
    const double lonSpan = std::max(1.0, maxLon - minLon);
    const double mercSpan = std::max(1.0, mercator(maxLat) - mercator(minLat));
    const double unitsTall = 1000.0 * pixelHeight() / std::max(1, pixelWidth());   // 1000 for the square
    state.zoom = std::min(1000.0 / (std::abs(k.ax) * lonSpan), unitsTall / (std::abs(k.ay) * mercSpan));
    state.xPos = -(k.ax * centerLon + k.bx) * state.zoom;
    state.yPos = (-250.0 + unitsTall / 2.0) - (k.ay * centerMerc + k.by) * state.zoom;
    widget->mapTextObject.add();
    widget->update();
    regionMinLat = minLat;
    regionMaxLat = maxLat;
    regionMinLon = minLon;
    regionMaxLon = maxLon;
    keepRegion = true;
}

void MapView::useLayoutSpace() {
    layoutSized = true;
    widget->setMinimumSize(300, 200);
    widget->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
    widget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    widget->mapState.rectangular = true;
    widget->mapState.originalWidth = std::max(1, widget->width());
    widget->mapState.originalHeight = std::max(1, widget->height());
}

void MapView::fitRectangle(int availableWidth, int availableHeight) {
    const int w = std::max(300, availableWidth), h = std::max(200, availableHeight);
    if (widget->width() != w || widget->height() != h || !widget->mapState.rectangular) {
        widget->setFixedSize(w, h);
        widget->mapState.originalWidth = w;
        widget->mapState.originalHeight = h;
        widget->mapState.rectangular = true;
        widget->mapTextObject.add();
        widget->update();
    }
}

void MapView::fit(int availableWidth, int availableHeight) {
    const int side = std::max(300, std::min(availableWidth, availableHeight));
    if (widget->width() != side) {
        widget->setFixedSize(side, side);
        widget->mapState.originalWidth = side;
        widget->mapState.originalHeight = side;
        widget->mapTextObject.add();
    }
}

void MapView::zoomBy(double factor) {
    keepRegion = false;
    auto& state = widget->mapState;
    if (factor < 1.0 && state.zoom <= 0.02) {
        return;
    }
    const double oldZoom = state.zoom;
    state.zoom = std::min(state.zoom * factor, 60.0);
    const double change = state.zoom / oldZoom;
    double u = 0.0;
    double v = 0.0;
    if (pointerInside) {
        u = pointer.x() * 1000.0 / std::max(1, pixelWidth()) - 500.0;
        v = pointer.y() * 1000.0 / std::max(1, pixelWidth()) - 250.0;
    }
    state.xPos = u - (u - state.xPos) * change;
    state.yPos = v - (v - state.yPos) * change;
    widget->mapTextObject.add();
    widget->markViewMoved();
    widget->update();
}

void MapView::panBy(double dx, double dy) {
    keepRegion = false;
    auto& state = widget->mapState;
    const double perPixel = unitsPerPixel();
    state.xPos += dx * perPixel;
    state.yPos += dy * perPixel;
    widget->mapTextObject.add();
    widget->markViewMoved();
    widget->update();
}

bool MapView::eventFilter(QObject * object, QEvent * event) {
    if (object != widget) {
        return false;
    }
    switch (event->type()) {
        case QEvent::MouseMove:
            pointerPane = paneAt(static_cast<QMouseEvent *>(event)->position());
            pointer = inPane(static_cast<QMouseEvent *>(event)->position());
            pointerInside = true;
            if (onPointer) {
                onPointer(pointer);
            }
            break;
        case QEvent::Wheel:
            pointerPane = paneAt(static_cast<QWheelEvent *>(event)->position());
            pointer = inPane(static_cast<QWheelEvent *>(event)->position());
            pointerInside = true;
            break;
        case QEvent::Resize:
            if (layoutSized) {   // the layout gave the map a new size: the map's own numbers follow, and the region it was set to show stays in view
                const auto size = static_cast<QResizeEvent *>(event)->size();
                widget->mapState.originalWidth = std::max(1, size.width());
                widget->mapState.originalHeight = std::max(1, size.height());
                widget->mapState.rectangular = true;
                if (keepRegion) {
                    const bool keep = keepRegion;
                    showRegion(regionMinLat, regionMaxLat, regionMinLon, regionMaxLon);
                    keepRegion = keep;
                }
                widget->mapTextObject.add();
            }
            break;
        case QEvent::Leave:
            pointerInside = false;
            if (onLeave) {
                onLeave();
            }
            break;
        default:
            break;
    }
    return false;
}
