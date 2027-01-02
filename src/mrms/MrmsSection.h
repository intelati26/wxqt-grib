// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef MRMSSECTION_H
#define MRMSSECTION_H

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <QDateTime>
#include <QPainter>
#include <QPointF>
#include <QString>

// A vertical slice through the MRMS 3D mosaic along a line: reflectivity, correlation coefficient and differential reflectivity at its 33 heights (0.5 to 19 km above sea level), from NOAA's open data
// bucket. The mosaic is already on a grid (about 1 km), so a slice is the values of the grid's cells under the line, height by height. Every call blocks (network and GDAL).
namespace MrmsSection {
    struct Point {
        double lat{0.0};
        double lon{0.0};
    };
    constexpr int fields = 3;   // 0 reflectivity (dBZ), 1 correlation coefficient, 2 differential reflectivity (dB)
    const std::array<const char *, fields>& products();
    const std::vector<std::string>& levels();   // "00.50" ... "19.00", lowest first
    double heightKm(int level);
    double kilometers(const Point& from, const Point& to);
    // the places read along the line, ends included: about one a kilometer, at least 2, at most 600
    std::vector<Point> path(const Point& from, const Point& to);
    // a value of the files as it is drawn: NaN for "nothing there" (their -99 and -999) and for a correlation outside 0 to 1.05
    float clean(int field, double value);

    struct Section {
        std::vector<Point> points;
        double length{0.0};                                       // km
        QDateTime utc;                                            // the reflectivity's time
        std::array<std::vector<std::vector<float>>, fields> values;   // [field][level][point], NaN: nothing
        int missing{0};                                           // files that could not be had
    };
    // the values under the line from local .grib2.gz files, `file(field, level)` ("": that one is not there, its row stays empty)
    Section read(const Point& from, const Point& to, const std::function<QString(int, int)>& file);
    // the newest mosaic (or, with `when`, the one near it) downloaded and read
    bool fetch(const Point& from, const Point& to, const QDateTime& when, Section& out, std::string& error);
    // the line on the map: "A" at the start alone while the other end is not picked, then the line (along the places read) and "B". `place` is the map's own, latitude and longitude to the
    // painter's coordinates; `unit` is one screen pixel in them.
    void drawOnMap(QPainter& painter, const std::function<QPointF(double, double)>& place, const Point& from, const std::optional<Point>& to, double unit);
}

#endif  // MRMSSECTION_H
