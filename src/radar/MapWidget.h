// *****************************************************************************
// * Copyright (c) 2020, 2021, 2022, 2023, 2024 joshua.tee@gmail.com. All rights reserved.
// *
// * Refer to the COPYING file of the official project for license.
// *****************************************************************************

#ifndef MAPWIDGET_H
#define MAPWIDGET_H

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <QAction>
#include <QGestureEvent>
#include <QLabel>
#include <QLineF>
#include <QPainter>
#include <QPinchGesture>
#include "objects/FileStorage.h"
#include "radar/JobGuard.h"
#include "objects/LatLon.h"
#include "radar/MapDraw.h"
#include "mapkit/GpuParticles.h"
#include "radar/MapTextObject.h"
#include "radar/MapState.h"
#include "radar/PolygonType.h"
#include "radar/ProjectionNumbers.h"
#include "ui/TextViewMetal.h"
#include "ui/Window.h"

using std::function;
using std::string;
using std::unordered_map;
using std::vector;

// The map every map screen is built on: the state, county and highway lines, cities, the location dot and the overlays (warnings, watches
// and discussions, outlooks, fronts, observations), panned and zoomed by its owner. The owner paints what it shows on it with `dataLayer`
// (under the lines, in map coordinates) and `topLayer` (over everything, in window units).
class MapGlSurface;

class MapWidget : public QWidget {
public:
    // owner callbacks: zoom by a factor (wheel, pinch, click) and pan by pixels (drag); the numbers 0 / 1 / true are the pane and the
    // projection's radar site: the map is centred on `radarToUse`
    MapWidget(
        Window *, int, int, bool, const string&, int, int,
        const function<void(double, int)>&,
        const function<void(double, double, int)>&
    );
    ~MapWidget() override;
    // Run `work` on a worker thread, then `done` on the UI thread. The widget is kept alive until the work has finished (its
    // destructor waits), and `done` is skipped if the widget has gone by then.
    void runJob(const function<void()>& work, const function<void()>& done);
    void processWarnings(PolygonType);
    void process(PolygonType);
    void constructSwo();
    void constructFire();
    void constructWBLines();
    void constructWpcFronts();
    void draw();
    FileStorage fileStorage;
    MapState mapState;
    MapTextObject mapTextObject;
    MapDraw mapDraw;
    function<void(QPainter&)> dataLayer;
    function<void(QPainter&)> topLayer;
    // Shown through the GPU (OpenGL): the map is drawn as before, on the processor, into a picture, and a surface of its own laid over the widget shows that picture. A pan or zoom
    // only moves and scales the picture on the GPU (no drawing); the map is drawn again a few times a second while the view moves and once when it stops, and at once for any
    // other change. At rest it is the same picture as without. false: OpenGL could not be started here (the widget paints itself as before). Off again: as before.
    bool useOpenGL(bool on);
    bool usesOpenGL() const { return gl != nullptr; }
    // paint again: with the GPU surface, the surface (the widget under it is not painted while covered, so Qt's own update of it would not reach the map). Everything that asks
    // for the map to be painted asks this (a MapWidget's update), not QWidget's
    void update();
    void markViewMoved() { viewMoved = true; }          // (the owner's pan and zoom: the next painting may only move the picture)
    bool takeViewMoved() { const bool was = viewMoved; viewMoved = false; return was; }
    bool paintsOn(const QPaintDevice * device) const { return device == this || (device != nullptr && device == drawingOn); }   // the painter is making the map on the screen, not a picture of it (an export)
    void paintAll(QPainter& painter, const QRect& area);   // the map, onto `painter`
    const QPaintDevice * drawingOn{nullptr};            // the picture the GPU surface is having drawn (paintsOn)
    // Wind particles on the GPU surface (GpuParticles), about 30 frames a second while there is a wind: the map's picture is not drawn again for them. nullptr: none.
    void setGpuWind(std::shared_ptr<const GpuParticles::Wind> wind);
    // what draws the moving wind here, in words: the GPU that OpenGL is on, "software OpenGL" when that is the processor pretending (the case that is slow), or the processor's own particles
    static std::string particleBackend();
    bool gpuParticlesFailed() const { return gpuParticlesBroken; }   // the GPU could not do them (the owner draws its own on the processor)
    bool gpuParticlesBroken{false};
    std::function<std::pair<double, double>(const QPointF&)> pixelToLatLon;   // (the owner's: latitude, longitude under a pixel, the longitude unwrapped)
    // when set, a plain click goes to it first (the point in widget pixels); true means it was used, and the click does not zoom
    function<bool(const QPointF&)> clickHandler;
    std::function<void(const QPointF&)> rightClickHandler;   // a menu for the place: the right button then neither moves nor zooms the map

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    bool event(QEvent *) override;
    bool gestureEvent(QGestureEvent *);
    void wheelEvent(QWheelEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;

private slots:
    void performSingleClickAction();

private:
    void drawSwo();
    void drawFire();
    void drawWpcFronts();
    void drawWarnings();
    void drawWatch();
    void pinchTriggered(QPinchGesture *);
    double mouseStartX{};
    double mouseStartY{};
    QPointF clickAt;
    function<void(double, int)> fnZoom;
    function<void(double, double, int)> fnPosition;
    unordered_map<int, QVector<QLineF>> swoLinesMap;
    unordered_map<int, QVector<QLineF>> fireLinesMap;
    std::shared_ptr<JobGuard> jobGuard{std::make_shared<JobGuard>()};
    unordered_map<PolygonType, QVector<QLineF>> polygons;
    vector<vector<double>> windBarbCirclesTransformed;
    vector<QColor> windBarbCircleColors;
    QVector<QLineF> wbLines;
    QVector<QLineF> wbGustLines;
    string lastMouseType;
    // used by pinch zoom
    int rotationAngle{};
    int currentStepScaleFactor{};
    int scaleFactor{};
    Window * parent;
    MapGlSurface * gl{nullptr};
    bool viewMoved{false};
};

#endif  // MAPWIDGET_H
