// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MAPVIEW_H
#define MAPVIEW_H

#include <functional>
#include <utility>
#include <QObject>
#include <QPointF>
#include "radar/MapWidget.h"
#include "ui/Window.h"

// What every screen that puts its own data on a MapWidget needs, in one place: the map is a square that fills its window, panned and zoomed
// by the owner, with latitude / longitude <-> pixel conversion (the radar projection is Mercator: u = (ax * lon + bx) * zoom + xPos,
// v = (ay * mercator(lat) + by) * zoom + yPos, in window units that are 1000 wide from -500 and 1000 tall from -250), the pointer position
// for zooming about it, and a hover callback. The paint callbacks stay with the owner (`map()->dataLayer` / `topLayer`).
// (The MRMS and Rivers screens each still carry their own copy of this; they can move onto it.)
class MapView : public QObject {
public:
    MapView(Window * parent, int side);
    MapWidget * map() const { return widget; }

    // lat / lon -> window units (what `topLayer` paints in) for many points: the projection is read once, the pan / zoom as it is now
    struct Transform {
        double ax, bx, ay, by, zoom, xPos, yPos;
        QPointF operator()(double lat, double lon) const {
            return QPointF{(ax * lon + bx) * zoom + xPos, (ay * mercator(lat) + by) * zoom + yPos};
        }
    };
    Transform transform() const;
    // The world repeats east and west, as a web map's does: a screen that draws the same world more than once sets the copy it is drawing (0 is the middle one, 1 the next east): transform() and
    // toPixels() then put everything in that copy. Set back to 0 after.
    void setWorldCopy(int copy) { worldCopy = copy; }
    int worldCopyNow() const { return worldCopy; }
    double worldWidthUnits() const;                                   // the width of the world (360 degrees) in window units at this zoom
    std::pair<double, double> toLatLonRaw(const QPointF& pixels) const;   // the longitude as it falls, beyond -180 .. 180 when the map is scrolled round the world
    QPointF toUnits(double lat, double lon) const;
    QPointF toPixels(double lat, double lon) const;    // widget pixels (what a click or the pointer gives)
    std::pair<double, double> toLatLon(const QPointF& pixels) const;   // the other way: (latitude, longitude east positive, within -180 .. 180) under a widget pixel
    double unitsPerPixel() const;
    // The map drawn at another size than the widget's (a picture of a region for the globe's skin): while a size is set the pixel conversions, units per pixel and the region's fit are those of
    // that picture. 0, 0 clears it.
    void setRenderSize(int width, int height) { renderWidth = width; renderHeight = height; }
    int pixelWidth() const;
    // Four panels, two by two, of the one map: each shows the same view, so a pan or a zoom in one is all of them. While on, pixelWidth() and pixelHeight() are a panel's, and the
    // pointer's place (onPointer, and what zooming holds still) is counted from its panel's corner. The owner paints the panels.
    void setSplit(bool on) { setPanes(on ? 4 : 1); }
    void setPanes(int count);                             // 1, 2 (side by side) or 4
    int panes() const { return paneCount; }
    bool split() const { return paneCount > 1; }
    int paneAt(const QPointF& widgetPixels) const;        // 1 to 4 (top left, top right, bottom left, bottom right; two: left, right); 0 when not split
    QPointF paneOrigin(int pane) const;                   // its corner in widget pixels; (0, 0) for 0
    QPointF inPane(const QPointF& widgetPixels) const;    // counted from the corner of the panel it is in
    int pointerPane{0};                                   // the panel the pointer was last in
    int pixelHeight() const;
    struct SavedState {
        double zoom, xPos, yPos;
        bool keepRegion;
        double minLat, maxLat, minLon, maxLon;
    };
    SavedState saveState() const;
    void restoreState(const SavedState&);
    bool inView(const QPointF& units, double margin = 20.0) const;
    void showRegion(double minLat, double maxLat, double minLon, double maxLon);   // the box fills the square, centred
    void fit(int availableWidth, int availableHeight);                              // a square no larger than the space
    void fitRectangle(int availableWidth, int availableHeight);                     // the whole space, the same scale both ways
    // The map takes whatever room its layout gives it (the controls are laid out first, the map gets what is left, whatever shape that is): no size is computed by hand. The region last shown
    // (showRegion) is kept in view as the map is resized, until the person pans or zooms.
    void useLayoutSpace();
    void zoomBy(double factor);
    void panBy(double dxPixels, double dyPixels);

    std::function<void(const QPointF&)> onPointer;   // the pointer moved over the map (pixels)
    std::function<void()> onLeave;
    bool pointerInside{false};
    QPointF pointer;

    static double mercator(double lat);

private:
    int renderWidth{0}, renderHeight{0};
    int paneCount{1};
    struct Coefficients {
        double ax;
        double bx;
        double ay;
        double by;
    };
    Coefficients coefficients() const;
    bool eventFilter(QObject *, QEvent *) override;

    MapWidget * widget{};
    bool layoutSized{false};
    int worldCopy{0};
    bool keepRegion{false};
    double regionMinLat{0}, regionMaxLat{0}, regionMinLon{0}, regionMaxLon{0};
};

#endif  // MAPVIEW_H
