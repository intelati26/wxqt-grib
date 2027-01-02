// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

// Named points (A to J) and baselines (A-A' to J-J') kept on the map, as AWIPS's interactive points and baselines: set down from the right-click menu, moved by dragging, read by the tools.

#ifndef MAPMARKS_H
#define MAPMARKS_H

#include <functional>
#include <optional>
#include <QPainter>
#include <QPointF>
#include <QString>
#include <vector>
#include "mapkit/MapMeasure.h"

namespace MapMarks {

    struct Mark {
        bool line{false};
        char letter{'A'};
        MapMeasure::Point a;
        MapMeasure::Point b;   // a baseline's other end, "A'"
        QString name() const;  // "Point B" or "Baseline B-B'"
    };

    constexpr int most = 10;   // of each kind, A to J

    // adds with the first letter free among its kind; nothing when all ten are taken
    std::optional<size_t> add(std::vector<Mark>& marks, bool line, const MapMeasure::Point& a, const MapMeasure::Point& b = {});

    struct Handle {
        size_t mark{0};
        int end{0};   // 0: the point, or a baseline's first end; 1: its other end
    };
    // the end nearest `at` within `km`
    std::optional<Handle> near(const std::vector<Mark>& marks, const MapMeasure::Point& at, double km);
    void move(std::vector<Mark>& marks, const Handle& handle, const MapMeasure::Point& to);

    QString toText(const std::vector<Mark>& marks);            // one a line; for the settings
    std::vector<Mark> fromText(const QString& text);           // lines that make no sense are left out

    // `unit`: one screen pixel in the painter's units
    void draw(QPainter& painter, const std::function<QPointF(double, double)>& toMap, const std::vector<Mark>& marks, double unit);

}

#endif  // MAPMARKS_H
