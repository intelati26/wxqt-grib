// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MAPMEASURE_H
#define MAPMEASURE_H

#include <functional>
#include <optional>
#include <QPainter>
#include <QPointF>
#include <QString>
#include <vector>

// A measuring line on the map: how far and which way, and, when its two ends were picked at two different map times (a storm where it was, then where it is), how fast that is and when it gets to a
// third place. Distances are great circle; the line is drawn straight on the map.
namespace MapMeasure {
    struct Point {
        double lat{0.0};
        double lon{0.0};
        long time{0};   // the map's time (seconds, UTC) when it was picked; 0: not known
    };
    double kilometers(const Point& from, const Point& to);
    // degrees clockwise from north, 0 to 360, at `from`, toward `to`
    double bearing(const Point& from, const Point& to);
    QString compass(double degrees);   // "N", "NNE" ... "NNW"

    struct Motion {
        double kmh{0.0};
        double toward{0.0};   // degrees
        Point earlier;
        Point later;
    };
    // nothing unless both ends have times at least a minute apart and are not the same place; the ends are taken in the order of their times
    std::optional<Motion> motion(const Point& a, const Point& b);

    struct Arrival {
        long time{0};            // seconds, UTC
        double offTrackKm{0.0};  // how far the place is to the side of the line of travel
    };
    // when what is moving so is abreast of `place`; nothing when the place is behind it
    std::optional<Arrival> arrival(const Motion& motion, const Point& place);

    // "45 mi (72 km), 075 deg (ENE)" and, with a motion, a second line with the speed; `us`: miles and mph first
    QString describe(const Point& from, const Point& to, bool us);
    // "arrives 14:35Z, 3 mi off the track" or "behind it: already past"
    QString describeArrival(const Motion& motion, const Point& place, bool us);

    // the place `km` from `from` at the bearing `degrees`
    Point destination(const Point& from, double degrees, double km);
    // the radii of the range rings, in miles (`us`) or kilometers
    const std::vector<int>& ringRadii(bool us);
    // circles round a place, each with its radius written at its north side
    void drawRings(QPainter& painter, const std::function<QPointF(double, double)>& toMap, const Point& center, bool us, double unit);
    struct ScaleBar {
        double pixels{0.0};
        QString label;
    };
    // the longest 1, 2 or 5 times a power of ten (miles or kilometers) that fits in `room` pixels, where one pixel is `kmPerPixel`
    ScaleBar scaleBar(double kmPerPixel, double room, bool us);

    // the start alone while the other end is not picked, else the line with its words by the end; with `place`, a third mark with its own words. `to_map` is the map's own, latitude and
    // longitude to the painter's coordinates; `unit` is one screen pixel in them.
    void drawOnMap(QPainter& painter, const std::function<QPointF(double, double)>& toMap, const Point& from, const std::optional<Point>& to, const std::optional<Point>& place, bool us, double unit);
}

#endif  // MAPMEASURE_H
