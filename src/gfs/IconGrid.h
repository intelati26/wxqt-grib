// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#ifndef GFS_ICONGRID_H
#define GFS_ICONGRID_H

#include <memory>
#include <string>
#include <vector>
#include "gfs/GfsGrid.h"

// DWD's ICON puts its fields on a triangular (icosahedral) grid of points: a field is the values point by point, and the places of the points are in two more files of the model (CLAT and CLON, degrees).
// This puts such a field on a regular latitude / longitude grid: each cell takes the value of the nearest point (the points are about 13 km apart, the cells 0.125 degrees). The choice of point for
// every cell is made once for a model and a box and kept, so a field costs one pass over the cells.
namespace IconGrid {
    struct Coordinates {
        std::vector<float> lat, lon;   // degrees, lon east positive
    };
    // the box the cells fill (as a model's warp: west, south, east, north in degrees, west-negative longitude) and their step; `key` names the model and its grid
    struct Box {
        double west{-180}, south{0}, east{180}, north{90}, step{0.125};
    };
    // the nearest point of each cell (row 0 the northernmost), -1 where the nearest point is farther than `reach` degrees (off the grid of a regional model)
    struct Map {
        int columns{0}, rows{0};
        std::vector<int> point;
    };
    std::shared_ptr<const Map> mapFor(const std::string& key, const Coordinates& coordinates, const Box& box, double reach);
    // the field on the cells, or false when the values are not of the grid the map was made for (a different count of points)
    bool toGrid(const std::vector<float>& values, const Map& map, const Box& box, GfsGrid::Grid& out);
}

#endif  // GFS_ICONGRID_H
