// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef WINDPARTICLES_H
#define WINDPARTICLES_H

#include <functional>
#include <random>
#include <vector>
#include <QImage>
#include <QPainter>
#include "radar/MapView.h"

// Wind as moving particles over the map: a few thousand points carried along by the wind, each leaving a trail that fades, faster wind drawn stronger. The points move on the screen (a
// Mercator map is the same scale both ways at a place and north is up, so the wind's direction on the screen is its direction on the earth); the speed on the screen is the wind's, the same
// at any zoom. Each lives a few seconds and starts again somewhere else in the view. A pan or zoom keeps the points where they are on the earth and starts the trails afresh.
class WindParticles {
public:
    // the wind (m/s, toward the east and the north) at a place; false: none there
    using Wind = std::function<bool(double lon, double lat, double& u, double& v)>;
    void step(MapView& view, const Wind& wind);   // one frame: the points moved, the trails faded and drawn on
    void paint(QPainter& painter) const;          // the trails over what is on the painter (its transform is set aside: the trails are in the screen's pixels)
    void reset() { points.clear(); trails = QImage{}; }

private:
    struct Point {
        double x{0}, y{0};       // screen pixels
        double lat{0}, lon{0};
        int age{0}, life{0};
    };
    void seed(Point& p, MapView& view, const Wind& wind);
    std::vector<Point> points;
    QImage trails;
    MapView::SavedState lastView{};
    int lastWidth{0}, lastHeight{0};
    std::mt19937 random{12345};
};

#endif  // WINDPARTICLES_H
